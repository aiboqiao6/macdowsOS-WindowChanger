#include "adapter-registry.h"
#include "adapter-window-role.h"
#include "module-capabilities.h"
#include "mfc-ribbon-role.h"
#include "win32-frame-role.h"
#include "startup-window-role.h"
#include <cwchar>
#include <algorithm>
#include <appmodel.h>
#include <tlhelp32.h>
namespace styler {
// Extra kits share the primary adapter's directory, toolkit and build revision.
// The registry contains version numbers only, never alternate paths.
static bool ReadQtKits(AdapterRegistration &r, const std::wstring &versions) {
    if (versions.empty())
        return true;
    if (r.framework != L"qt" || r.qtVersion.empty() || versions.back() == L',' || (r.id != 256 && r.id != 257))
        return false;
    const std::wstring prefix = r.id == 256 ? L"MacdowsQtInline64-" : L"MacdowsQtQuickInline64-";
    if (!r.file.starts_with(prefix))
        return false;
    for (size_t start = 0; start < versions.size();) {
        const auto end = versions.find(L',', start);
        const auto v = versions.substr(start, end - start);
        if (!v.starts_with(L"6.") || v.size() < 5 || v.size() > 16 ||
            v.find_first_not_of(L"0123456789.") != std::wstring::npos || std::count(v.begin(), v.end(), L'.') != 2 ||
            v.back() == L'.' || v.find(L"..") != std::wstring::npos || v == r.qtVersion)
            return false;
        const std::string key(v.begin(), v.end());
        if (std::any_of(r.qtMsvcKits.begin(), r.qtMsvcKits.end(), [&](const auto &kit) { return kit.version == key; }))
            return false;
        r.qtMsvcKits.push_back({key, prefix + v + L"-" + r.file.substr(prefix.size())});
        if (end == std::wstring::npos)
            break;
        start = end + 1;
    }
    return true;
}

const std::wstring *AdapterRegistration::QtTitleLibrary(HWND window, const char *version, bool mingw) const {
    if (!version || qtVersion.empty())
        return nullptr;
    if (qt5ExtraPatch) {
        // Class and runtime must belong to the same tested patch. Both
        // use the existing Widgets binary, never the Quick/private ABI.
        wchar_t cls[256]{};
        if (mingw || !GetClassNameW(window, cls, ARRAYSIZE(cls)))
            return nullptr;
        if (std::wstring_view(cls).starts_with(Qt5ExtraClass))
            return std::string(Qt5ExtraVersion.begin(), Qt5ExtraVersion.end()) == version ? &file : nullptr;
        if (!std::wstring_view(cls).starts_with(classPrefix))
            return nullptr;
    }
    if (std::string(qtVersion.begin(), qtVersion.end()) == version) {
        if (!mingw)
            return &file;
        return qtMinGWFile.empty() ? nullptr : &qtMinGWFile;
    }
    if (!mingw)
        for (const auto &kit : qtMsvcKits)
            if (kit.version == version)
                return &kit.file;
    return nullptr;
}

bool AdapterRegistration::Matches(HWND window) const {
    wchar_t cls[256]{};
    GetClassNameW(window, cls, 256);
    if (!className.empty() && className != cls)
        return false;
    if (!classPrefix.empty() && !std::wstring_view(cls).starts_with(classPrefix) &&
        !(qt5ExtraPatch && std::wstring_view(cls).starts_with(Qt5ExtraClass)))
        return false;
    // A Qt process may have both Widgets and Quick. Do not offer a
    // transparent Quick tool to the QWidget adapter or to a generic profile.
    if (id != 257 && std::wstring_view(cls).ends_with(L"QWindowToolSaveBitsOwnDC") &&
        IsQtQuickTitleTool(window, GetWindowLongPtrW(window, GWL_STYLE), GetWindowLongPtrW(window, GWL_EXSTYLE)))
        return false;
    if (!requiredProperty.empty() && !GetPropW(window, requiredProperty.c_str()))
        return false;
    if (!packageFullName.empty()) {
        DWORD pid{};
        if (!GetWindowThreadProcessId(window, &pid))
            return false;
        wchar_t identity[PACKAGE_FULL_NAME_MAX_LENGTH + 1]{};
        UINT32 length = ARRAYSIZE(identity);
        LONG result{};
        if (pid == GetCurrentProcessId()) {
            result = GetCurrentPackageFullName(&length, identity);
        } else {
            const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!process)
                return false;
            result = GetPackageFullName(process, &length, identity);
            CloseHandle(process);
        }
        if (result != ERROR_SUCCESS || packageFullName != identity)
            return false;
    }
    if (id == 266 && framework == L"winui3" && childClass == L"Microsoft.UI.Content.DesktopChildSiteBridge") {
        // XAML Window can register before its first island exists. Native
        // hosts use their own class and must already have a direct bridge.
        if (!wcscmp(cls, L"WinUIDesktopWin32WindowClass"))
            return true;
        const auto style = GetWindowLongW(window, GWL_STYLE);
        if ((style & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) != (WS_CAPTION | WS_SYSMENU))
            return false;
        // An HWND can host several DesktopWindowXamlSource instances.
        // The adapter verifies the AppWindowId and presenter on the UI thread.
        const auto thread = GetWindowThreadProcessId(window, nullptr);
        auto bridge = FindWindowExW(window, nullptr, childClass.c_str(), nullptr);
        if (!thread || !bridge)
            return false;
        do {
            if (GetWindowThreadProcessId(bridge, nullptr) != thread)
                return false;
            bridge = FindWindowExW(window, bridge, childClass.c_str(), nullptr);
        } while (bridge);
        return true;
    }
    if (framework == L"winui" && childClass == L"Windows.UI.Composition.DesktopWindowContentBridge") {
        // Inspect only direct children. A composed system frame may use
        // the island's TabView instead of a separate caption input surface.
        auto bridge = FindWindowExW(window, nullptr, childClass.c_str(), nullptr);
        if (!bridge)
            return false;
        constexpr DWORD mask = WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP;
        for (auto h = GetWindow(window, GW_CHILD); h; h = GetWindow(h, GW_HWNDNEXT))
            if (h != bridge && (GetWindowLongW(h, GWL_EXSTYLE) & mask) == mask)
                return true;
        const DWORD style = GetWindowLongW(window, GWL_STYLE);
        HWND panes[3]{};
        if (id == 296 && FindWindowExW(window, bridge, childClass.c_str(), nullptr) && IslandSearchBand(window, panes))
            return true;
        return id == 296 && (GetWindowLongW(window, GWL_EXSTYLE) & mask) == WS_EX_NOREDIRECTIONBITMAP &&
               ((style & (WS_OVERLAPPEDWINDOW | WS_CHILD | WS_POPUP)) == WS_OVERLAPPEDWINDOW ||
                IsOwnedIslandDialog(window, style) || IsIslandContentStyle(style)) &&
               HasSingleIslandBridge(window, bridge) && !GetMenu(window);
    }
    if (framework == L"netui" && !wcscmp(cls, L"MsoCommandBar"))
        return NetUIFloatingBar(window);
    if (framework == L"netui" && childClass == L"NetUIHWND" &&
        !FindWindowExW(window, nullptr, L"MsoCommandBarDock", nullptr) &&
        !FindWindowExW(window, nullptr, childClass.c_str(), nullptr)) {
        // A document can own its own dock class. Follow the framework's
        // command bar chain, without enumerating unrelated subtrees.
        constexpr DWORD mask = WS_CHILD | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
        if ((GetWindowLongW(window, GWL_STYLE) & mask) != (mask & ~WS_CHILD))
            return false;
        DWORD pid{};
        const auto tid = GetWindowThreadProcessId(window, &pid);
        if (!tid || (pid == GetCurrentProcessId() && !RequiredModulesAvailable()))
            return false;
        const auto hasPane = [tid](HWND parent) {
            for (HWND work{}; (work = FindWindowExW(parent, work, L"MsoWorkPane", nullptr));) {
                if (GetWindowThreadProcessId(work, nullptr) != tid)
                    continue;
                auto pane = FindWindowExW(work, nullptr, L"NUIPane", nullptr);
                if (!pane || GetWindowThreadProcessId(pane, nullptr) != tid)
                    continue;
                auto content = FindWindowExW(pane, nullptr, L"NetUIHWND", nullptr);
                if (content && GetWindowThreadProcessId(content, nullptr) == tid)
                    return true;
            }
            return false;
        };
        // An additional view can stage its already arranged title under the
        // frame, then move the same pane to a command bar after first show.
        // The adapter still verifies a unique, complete native command row.
        if (!IsWindowVisible(window) && hasPane(window))
            return true;
        for (auto dock = GetWindow(window, GW_CHILD); dock; dock = GetWindow(dock, GW_HWNDNEXT)) {
            for (HWND bar{}; (bar = FindWindowExW(dock, bar, L"MsoCommandBar", nullptr));) {
                if (GetWindowThreadProcessId(bar, nullptr) == tid && GetWindowThreadProcessId(dock, nullptr) == tid &&
                    hasPane(bar))
                    return true;
            }
        }
        return false;
    }
    if (framework == L"duilib" && anyWindow) {
        // Class names come from the host. Exclude standard frames and
        // unrelated child controls before querying the process modules.
        const auto style = GetWindowLongW(window, GWL_STYLE);
        if (!(style & WS_POPUP) || (style & (WS_CHILD | WS_CAPTION | WS_MAXIMIZEBOX | WS_MINIMIZEBOX)) ||
            GetMenu(window))
            return false;
        DWORD pid{};
        return GetWindowThreadProcessId(window, &pid) &&
               (pid == GetCurrentProcessId() ? RequiredModulesAvailable() : RuntimeAvailable(window));
    }
    if (framework == L"mfc" && classPrefix == L"Afx:" && childClass == mfc::RibbonClass)
        return mfc::FrameRibbon(window) != nullptr;
    if (framework == L"win32menu" && anyWindow) {
        const auto role = native_frame::Classify(cls, window);
        if (role == native_frame::Role::Console)
            return native_frame::ConsoleFrame(window);
        if (role == native_frame::Role::Dialog && native_frame::MenuReportDialog(window, true))
            return true;
        if ((role == native_frame::Role::None || role == native_frame::Role::Dialog) &&
            (native_frame::ClassicMenuCandidate(window, role == native_frame::Role::Dialog) ||
             native_frame::DynamicBodyDialog(window, role, true)))
            return true;
        if (role == native_frame::Role::None)
            return native_frame::DirectPanel(window) || native_frame::DirectUIOperation(window, cls) ||
                   native_frame::DirectUINavigation(window) ||
                   windows_ribbon::SystemSlot(window) || native_frame::DirectUIForm(window, cls, true) ||
                   native_frame::PairedFormFrame(window, true) || native_frame::MfcOwnedPage(window, cls, true) ||
                   native_frame::PtyOptions(window, true) || native_frame::RegisteredDataDialog(window, true) ||
                   native_frame::ScriptForm(window, cls, true) || native_frame::HtmlHelpFrame(window, cls, true) ||
                   native_frame::WxNotebookFrame(window, cls, true) || native_frame::ReportFrame(window, cls, true) ||
                   native_frame::CommandBarFrame(window, true) || native_frame::AtlAxFrame(window, cls, true) ||
                   native_frame::VclCandidate(window, cls) || native_frame::XuiCandidate(window) ||
                   native_frame::ThemeCandidate(window) || native_frame::PtyCandidate(window) ||
                   native_frame::GlfwFrame(window, cls, true) || native_frame::WinitCandidate(window, cls) ||
                   native_frame::StaticQtDialog(window, cls) || native_frame::QtSystemFrame(window, cls) ||
                   native_frame::TauriCandidate(window, cls) ||
                   native_frame::FlutterCandidate(window, cls) || native_frame::SurfaceCandidate(window, true) ||
                   native_frame::ElectronSystemFrame(window, cls) || native_frame::CefViewsFrame(window, cls) ||
                   native_frame::ViewsDialogFrame(window, cls) || native_frame::WebViewFrame(window, true) ||
                   native_frame::IslandFrame(window, true) || native_frame::ReservedFrameCandidate(window) ||
                   native_frame::PendingSystemFrame(window);
        if (native_frame::Fixed(role)) {
            const DWORD style = GetWindowLongW(window, GWL_STYLE);
            return (native_frame::FixedStyle(window, style, role) ||
                    (role == native_frame::Role::Dialog &&
                     (native_frame::ResizableDialogStyle(window, style) || native_frame::DataForm(window, true) ||
                      native_frame::KeyMapDialog(window, true) || native_frame::PlainCommandDialog(window, true)))) &&
                   !GetMenu(window);
        }
        if (native_frame::Awt(role)) {
            const DWORD style = GetWindowLongW(window, GWL_STYLE);
            if ((style & WS_CAPTION) != WS_CAPTION || !native_frame::AwtStyle(style, role) ||
                (role == native_frame::Role::AwtDialog && GetMenu(window)))
                return false;
        }
        // A framework may assign its native menu between creation and Show.
        DWORD pid{};
        if (!GetWindowThreadProcessId(window, &pid))
            return false;
        if (pid != GetCurrentProcessId())
            return true; // module gate runs on the window thread
        if (native_frame::Awt(role))
            return GetModuleHandleW(L"awt.dll") && GetModuleHandleW(L"jvm.dll");
        if (role == native_frame::Role::Tk)
            return GetModuleHandleW(L"tk86t.dll") != nullptr;
        return GetModuleHandleW(L"clr.dll") || GetModuleHandleW(L"coreclr.dll");
    }
    if (framework == L"win32mdi" && childClass == L"MDIClient") {
        const auto client = FindWindowExW(window, nullptr, childClass.c_str(), nullptr);
        return client && (GetMenu(window) || native_frame::MdiRebar(window, client));
    }
    if (!childClass.empty()) {
        struct Search {
            const std::wstring *name;
            bool found{};
        } search{&childClass};
        EnumChildWindows(
            window,
            [](HWND w, LPARAM p) -> BOOL {
                auto &s = *reinterpret_cast<Search *>(p);
                wchar_t name[256]{};
                GetClassNameW(w, name, 256);
                if (*s.name == name) {
                    s.found = true;
                    return FALSE;
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&search));
        if (!search.found)
            return false;
    }
    return anyWindow || !className.empty() || !classPrefix.empty() || !childClass.empty() || !requiredProperty.empty();
}
namespace {
HANDLE SnapshotAdapterModules(DWORD flags, DWORD pid) {
    // The loader's module list can change as a window is starting. Limit
    // immediate retries to this call so a GUI hook never waits indefinitely.
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
        const auto snapshot = CreateToolhelp32Snapshot(flags, pid);
        if (snapshot != INVALID_HANDLE_VALUE || GetLastError() != ERROR_BAD_LENGTH)
            return snapshot;
    }
    return INVALID_HANDLE_VALUE;
}

std::string ExportName(const std::wstring &name) {
    std::string symbol;
    symbol.reserve(name.size());
    for (wchar_t character : name) {
        if (character > 0x7f)
            return {};
        symbol.push_back(static_cast<char>(character));
    }
    return symbol;
}

template <class F> bool Every(const std::wstring &list, F check) {
    size_t start{};
    while (start < list.size()) {
        auto end = list.find(L',', start);
        if (end == std::wstring::npos)
            end = list.size();
        if (!check(list.substr(start, end - start)))
            return false;
        start = end + 1;
    }
    return true;
}
} // namespace
bool AdapterRegistration::RequiredModulesAvailable() const {
    return Every(requiredModules, [](const auto &name) { return GetModuleHandleW(name.c_str()) != nullptr; });
}
bool AdapterRegistration::RuntimeAvailable() const {
    DWORD snapshotError{};
    return RuntimeAvailable(snapshotError);
}
bool AdapterRegistration::RuntimeAvailable(DWORD &snapshotError) const {
    snapshotError = ERROR_SUCCESS;
    if (!RequiredModulesAvailable())
        return false;
    if (!modulesAny.empty()) {
        bool found = false;
        Every(modulesAny, [&](const auto &name) {
            found |= GetModuleHandleW(name.c_str()) != nullptr;
            return true;
        });
        if (!found)
            return false;
    }
    if (!moduleExports.empty() || !moduleCodeView.empty()) {
        bool found = false;
        const auto snapshot = SnapshotAdapterModules(TH32CS_SNAPMODULE, GetCurrentProcessId());
        if (snapshot != INVALID_HANDLE_VALUE) {
            MODULEENTRY32W entry{sizeof(entry)};
            if (Module32FirstW(snapshot, &entry))
                do {
                    if (framework == L"duilib" && _wcsicmp(entry.szModule, L"DuiLib.dll"))
                        continue;
                    if ((moduleCodeView.empty() || RemoteCodeView(GetCurrentProcess(), entry, moduleCodeView)) &&
                        Every(moduleExports, [&](const auto &name) {
                            auto symbol = ExportName(name);
                            return !symbol.empty() && GetProcAddress(entry.hModule, symbol.c_str()) != nullptr;
                        })) {
                        found = true;
                        break;
                    }
                } while (Module32NextW(snapshot, &entry));
            if (!found && GetLastError() != ERROR_NO_MORE_FILES)
                snapshotError = GetLastError();
            CloseHandle(snapshot);
        } else {
            snapshotError = GetLastError();
        }
        if (!found)
            return false;
    }
    return true;
}
bool AdapterRegistration::RuntimeAvailable(HWND window) const {
    if (requiredModules.empty() && modulesAny.empty() && moduleExports.empty() && moduleCodeView.empty())
        return true;
    DWORD pid{};
    GetWindowThreadProcessId(window, &pid);
    if (pid == GetCurrentProcessId())
        return RuntimeAvailable();
    const auto snapshot = SnapshotAdapterModules(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE)
        return false;
    std::vector<MODULEENTRY32W> modules;
    MODULEENTRY32W entry{sizeof(entry)};
    if (Module32FirstW(snapshot, &entry))
        do {
            modules.push_back(entry);
        } while (Module32NextW(snapshot, &entry));
    CloseHandle(snapshot);
    auto has = [&](auto const &name) {
        return std::any_of(modules.begin(), modules.end(),
                           [&](auto const &m) { return _wcsicmp(m.szModule, name.c_str()) == 0; });
    };
    if (!Every(requiredModules, has))
        return false;
    if (!modulesAny.empty()) {
        bool found = false;
        Every(modulesAny, [&](auto const &name) {
            found |= has(name);
            return true;
        });
        if (!found)
            return false;
    }
    if (!moduleExports.empty() || !moduleCodeView.empty()) {
        HANDLE process = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process)
            return false;
        bool found = std::any_of(modules.begin(), modules.end(), [&](auto const &m) {
            if (framework == L"duilib" && _wcsicmp(m.szModule, L"DuiLib.dll"))
                return false;
            return (moduleCodeView.empty() || RemoteCodeView(process, m, moduleCodeView)) &&
                   Every(moduleExports, [&](auto const &name) {
                       auto symbol = ExportName(name);
                       return !symbol.empty() && RemoteExport(process, m, symbol.c_str());
                   });
        });
        CloseHandle(process);
        if (!found)
            return false;
    }
    return true;
}
std::vector<AdapterRegistration> ReadAdapterRegistry(const std::wstring &directory) {
    auto path = directory + L"\\adapters.ini";
    auto read = [&](const wchar_t *section, const wchar_t *key) {
        wchar_t text[2048]{};
        GetPrivateProfileStringW(section, key, L"", text, 2048, path.c_str());
        return std::wstring(text);
    };
    auto ids = read(L"Adapters", L"Ids");
    std::vector<AdapterRegistration> result;
    size_t start{};
    while (start < ids.size()) {
        auto end = ids.find(L',', start);
        if (end == std::wstring::npos)
            end = ids.size();
        auto token = ids.substr(start, end - start);
        wchar_t *tail{};
        auto id = wcstoull(token.c_str(), &tail, 10);
        start = end + 1;
        if (!tail || *tail || id < PluginAdapterBase || id > 65535)
            continue;
        auto section = L"Adapter" + std::to_wstring(id);
        AdapterRegistration r;
        r.id = static_cast<UINT_PTR>(id);
        r.name = read(section.c_str(), L"Name");
        r.className = read(section.c_str(), L"Class");
        r.classPrefix = read(section.c_str(), L"ClassPrefix");
        r.file = read(section.c_str(), L"File");
        r.requiredModules = read(section.c_str(), L"RequiredModules");
        r.qtVersion = read(section.c_str(), L"QtVersion");
        r.qtMinGWFile = read(section.c_str(), L"QtMinGWFile");
        r.framework = read(section.c_str(), L"Framework");
        const auto patch = read(section.c_str(), L"QtCompatiblePatch");
        if (!patch.empty()) {
            if (r.id != Qt5WidgetsAdapter || r.framework != L"qt" || patch != Qt5ExtraVersion ||
                r.qtVersion != L"5.15.2" || r.classPrefix != L"Qt5152QWindow" ||
                r.requiredModules != L"Qt5Core.dll,Qt5Gui.dll,Qt5Widgets.dll" || !r.qtMinGWFile.empty())
                continue;
            r.qt5ExtraPatch = true;
        }
        r.childClass = read(section.c_str(), L"ChildClass");
        r.requiredProperty = read(section.c_str(), L"RequiredProperty");
        r.modulesAny = read(section.c_str(), L"ModulesAny");
        r.moduleExports = read(section.c_str(), L"ModuleExports");
        r.anyWindow = read(section.c_str(), L"AnyWindow") == L"1";
        r.moduleCodeView = read(section.c_str(), L"ModuleCodeView");
        r.packageFullName = read(section.c_str(), L"PackageFullName");
        r.existingTitle = read(section.c_str(), L"ExistingTitle") == L"1";
        r.asynchronousAttach = read(section.c_str(), L"AsynchronousAttach") == L"1";
        r.retryBeforeShow = read(section.c_str(), L"RetryBeforeShow") == L"1";
        // Registrations point to a sibling DLL, never an arbitrary relative path.
        const bool scoped = !r.className.empty() || !r.classPrefix.empty() || !r.childClass.empty() ||
                            !r.requiredProperty.empty() ||
                            (r.anyWindow && (!r.requiredModules.empty() || !r.modulesAny.empty() ||
                                             !r.moduleExports.empty() || !r.moduleCodeView.empty()));
        auto sibling = [](const std::wstring &file) {
            return !file.empty() && file.find_first_of(L"/\\:") == std::wstring::npos && file.ends_with(L".dll");
        };
        if (!sibling(r.file) || !ReadQtKits(r, read(section.c_str(), L"QtMsvcVersions")) ||
            (!r.qtMinGWFile.empty() && (!sibling(r.qtMinGWFile) || r.qtVersion.empty() || r.qtMinGWFile == r.file)) ||
            !scoped || std::any_of(result.begin(), result.end(), [&](auto &v) { return v.id == r.id; }))
            continue;
        result.push_back(std::move(r));
    }
    return result;
}
} // namespace styler
