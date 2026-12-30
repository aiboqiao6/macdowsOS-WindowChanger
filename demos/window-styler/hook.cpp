#include "measured-caption.h"
#include "embedded-frame.h"
#include "protocol.h"
#include "adapter-window-role.h"
#include "startup-hook.h"
#include "window-rules.h"
#include <oleacc.h>
#include <commctrl.h>
#include <new>
#include "adapter-registry.h"
#include "native-frame-link.h"
#include <cstring>

extern "C" __declspec(dllexport) void CALLBACK MacdowsStartupHook(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);

static void PrepareStartupTitle(HWINEVENTHOOK, DWORD, HWND, DWORD, bool);
static LRESULT CALLBACK WatchFormsModal(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

namespace {
std::wstring ReadAdapterDirectory() {
    HMODULE self{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&ReadAdapterDirectory), &self);
    wchar_t path[32768]{};
    GetModuleFileNameW(self, path, 32768);
    std::wstring directory(path);
    auto slash = directory.find_last_of(L"\\");
    if (slash == std::wstring::npos)
        return {};
    directory.resize(slash);
    return directory;
}
const std::wstring &AdapterDirectory() {
    static const auto directory = ReadAdapterDirectory();
    return directory;
}
const std::vector<styler::AdapterRegistration> &StartupAdapters() {
    static const auto registrations = AdapterDirectory().empty() ? std::vector<styler::AdapterRegistration>{}
                                                                 : styler::ReadAdapterRegistry(AdapterDirectory());
    return registrations;
}

// Resolve the native layout after toolkit validation. Qt retains its
// document session. For a loaded default WPF frame USER32 owns the lease.
DWORD WINAPI OpenNativeFrame(const styler::AdapterContextV1 *ctx, styler::NativeFrameLinkV1 *link) {
    using namespace styler;
    for (const auto &r : StartupAdapters()) {
        if (r.id != 301 || !r.existingTitle || r.framework != L"win32menu")
            continue;
        auto path = AdapterDirectory() + L"\\" + r.file;
        auto module =
            LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module)
            return GetLastError();
        auto open = reinterpret_cast<OpenNativeFrameV1>(GetProcAddress(module, "MacdowsNativeFrameV1"));
        if (!open)
            open = reinterpret_cast<OpenNativeFrameV1>(GetProcAddress(module, "_MacdowsNativeFrameV1@8"));
        HMODULE pinned{};
        const auto result =
            open && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                       reinterpret_cast<LPCWSTR>(open), &pinned)
                ? open(ctx, link)
                : ERROR_NOT_SUPPORTED;
        FreeLibrary(module);
        return result;
    }
    return ERROR_NOT_SUPPORTED;
}

// Only the validated child show on this GUI thread can advance its owner's
// pending show. No externally supplied pointer or new authorization is used.
thread_local HWND readyDockOwner{};
UINT DockOwnerReadyMessage() {
    static const auto message = RegisterWindowMessageW(L"Macdows.WindowStyler.Qt.DockOwnerReady.v1");
    return message;
}
void PrepareDockOwner(HMODULE plugin, const styler::AdapterContextV1 &context) {
    using namespace styler;
    const auto tool = context.window;
    const auto host = GetWindow(tool, GW_OWNER);
    if (!host || readyDockOwner || GetWindowThreadProcessId(host, nullptr) != GetCurrentThreadId() ||
        IsWindowVisible(host) || IsWindowVisible(tool) || GetPropW(host, OwnerProperty) ||
        GetPropW(host, PendingShowProperty) != context.owner || GetPropW(host, RequestProperty) != context.owner ||
        GetPropW(tool, PendingShowProperty) != context.owner || GetPropW(tool, RequestProperty) != context.owner)
        return;
    const auto check = reinterpret_cast<AdapterProbeV1>(GetProcAddress(plugin, "MacdowsTitleLayoutPendingDockV1"));
    if (!check || check(&context) != ERROR_SUCCESS || !DockOwnerReadyMessage())
        return;
    readyDockOwner = host;
    SendMessageW(host, DockOwnerReadyMessage(), reinterpret_cast<WPARAM>(context.owner),
                 reinterpret_cast<LPARAM>(tool));
    readyDockOwner = nullptr;
}

DWORD AttachTitle(HWND window, HWND owner, styler::Adapter adapter, UINT_PTR appearance, styler::AttachTiming timing,
                  UINT_PTR *retry = nullptr) {
    using namespace styler;
    const auto id = static_cast<UINT_PTR>(adapter);
    const bool automatic = id < PluginAdapterBase;
    const bool beforeShow = timing == AttachTiming::BeforeShow;
    for (const auto &r : StartupAdapters()) {
        if ((!automatic && r.id != id) || !r.existingTitle)
            continue;
        const auto modulesReady = r.RequiredModulesAvailable();
        // A desktop island frame can publish its title before it builds
        // its input layers. Resolve the finished tree in the show transaction,
        // never in a hidden teardown notification. No child hooks or timer.
        if (modulesReady && automatic && beforeShow && retry && r.retryBeforeShow && r.id == 296 &&
            r.framework == L"winui" && !(GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP) &&
            (GetWindowLongW(window, GWL_STYLE) & (WS_OVERLAPPEDWINDOW | WS_POPUP | WS_CHILD)) == WS_OVERLAPPEDWINDOW &&
            !GetMenu(window)) {
            *retry = static_cast<UINT_PTR>(Adapter::Automatic);
            continue;
        }
        const auto windowMatches = modulesReady && r.Matches(window);
        if (!windowMatches) {
            // The command dock can be built after other document children.
            // Keep automatic selection for the one pre-show retry so that
            // an early system-frame candidate cannot mask the native row.
            constexpr DWORD document = WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
            if (modulesReady && automatic && beforeShow && retry && r.retryBeforeShow && r.framework == L"netui" &&
                (GetWindowLongW(window, GWL_STYLE) & (WS_CHILD | document)) == document)
                *retry = static_cast<UINT_PTR>(Adapter::Automatic);
            continue;
        }
        // A full-window Flutter surface has no separate nonclient row.
        // Reserving a deferred system frame here would block the painted
        // title probe and leave a permanent pending lease.
        if (automatic && !beforeShow && r.id == 301 && FindWindowExW(window, nullptr, L"FLUTTERVIEW", nullptr) &&
            measured::Candidate(window) == measured::Family::FlutterPanel)
            continue;
        DWORD snapshotError{};
        if (!r.RuntimeAvailable(snapshotError))
            continue;
        const auto *library = &r.file;
        // Optional runtime guard happens before loading a toolkit plugin.
        if (!r.qtVersion.empty()) {
            using Version = const char *(*)();
            // Use the exact core named by the registration, including its
            // debug suffix. Never load another Qt runtime into the host.
            HMODULE core{};
            size_t start{};
            while (start < r.requiredModules.size()) {
                auto end = r.requiredModules.find(L',', start);
                if (end == std::wstring::npos)
                    end = r.requiredModules.size();
                auto name = r.requiredModules.substr(start, end - start);
                if (_wcsicmp(name.c_str(), L"Qt6Core.dll") == 0 || _wcsicmp(name.c_str(), L"Qt6Cored.dll") == 0 ||
                    _wcsicmp(name.c_str(), L"Qt5Core.dll") == 0 || _wcsicmp(name.c_str(), L"Qt5Cored.dll") == 0) {
                    core = GetModuleHandleW(name.c_str());
                    break;
                }
                start = end + 1;
            }
            if (!core) {
                if (automatic)
                    continue;
                return ERROR_MOD_NOT_FOUND;
            }
            // Both kits export the same C qVersion. Match the C++ ABI before
            // loading either module, including when no MinGW variant is shipped.
            const bool msvc = GetProcAddress(core, "?staticMetaObject@QObject@@2UQMetaObject@@B") != nullptr;
            const bool mingw = GetProcAddress(core, "_ZN7QObject16staticMetaObjectE") != nullptr;
            if (msvc == mingw || (mingw && (r.qtMinGWFile.empty() || !GetModuleHandleW(L"libstdc++-6.dll") ||
                                            !GetModuleHandleW(L"libgcc_s_seh-1.dll")))) {
                if (automatic)
                    continue;
                return ERROR_REVISION_MISMATCH;
            }
            auto version = reinterpret_cast<Version>(GetProcAddress(core, "qVersion"));
            if (!version)
                version = reinterpret_cast<Version>(GetProcAddress(core, "?qVersion@@YAPEBDXZ"));
            library = r.QtTitleLibrary(window, version ? version() : nullptr, mingw);
            if (!library) {
                if (automatic)
                    continue;
                return ERROR_REVISION_MISMATCH;
            }
        }
        auto file = AdapterDirectory() + L"\\" + *library;
        HMODULE plugin =
            LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!plugin)
            continue;
        auto probe = reinterpret_cast<AdapterProbeV1>(GetProcAddress(plugin, "MacdowsTitleLayoutProbeV1"));
        auto attach = reinterpret_cast<AdapterAttachV1>(GetProcAddress(plugin, "MacdowsTitleLayoutAttachV1"));
        if (!probe)
            probe = reinterpret_cast<AdapterProbeV1>(GetProcAddress(plugin, "_MacdowsTitleLayoutProbeV1@4"));
        if (!attach)
            attach = reinterpret_cast<AdapterAttachV1>(GetProcAddress(plugin, "_MacdowsTitleLayoutAttachV1@4"));
        if (!probe || !attach) {
            FreeLibrary(plugin);
            continue;
        }
        AdapterContextV1 context;
        context.window = window;
        context.owner = owner;
        context.adapterId = r.id;
        WithNativeFrameV1 withFrame = nullptr;
        if (IsQtWidgetsAdapter(r.id) || r.id == 257 || r.id == 258 || r.id == 266 || r.id == 283 || r.id == 297) {
            withFrame = reinterpret_cast<WithNativeFrameV1>(GetProcAddress(plugin, "MacdowsTitleLayoutWithFrameV1"));
            if (!withFrame)
                withFrame =
                    reinterpret_cast<WithNativeFrameV1>(GetProcAddress(plugin, "_MacdowsTitleLayoutWithFrameV1@8"));
        }
        // Built-in attach functions resolve the live controls themselves. Only
        // external SDK profiles and explicit diagnostics need a separate probe.
        const auto parent = static_cast<HWND>(GetPropW(owner, HostParentProperty));
        const bool direct = GetPropW(parent ? parent : owner, L"Macdows.WindowStyler.AutoManage.v2") &&
                            (r.id == 256 || r.id == 257 || r.id == 258 || r.id == 266 || r.id == 280 || r.id == 282 ||
                             r.id == 283 || r.id == 284 || (r.id >= 295 && r.id <= 301));
        const auto previousAdapter = GetPropW(window, AdapterProperty);
        DWORD result = direct ? ERROR_SUCCESS : withFrame ? withFrame(&context, nullptr) : probe(&context);
        HMODULE pinned{};
        if (result == ERROR_SUCCESS) {
            const bool visibleAtStartup = beforeShow && IsWindowVisible(window);
            if (visibleAtStartup) {
                const auto unpainted =
                    reinterpret_cast<AdapterProbeV1>(GetProcAddress(plugin, "MacdowsTitleLayoutBeforeFirstPaintV1"));
                if (!unpainted || unpainted(&context) != ERROR_SUCCESS)
                    result = ERROR_CANCELLED;
            }
            if (result != ERROR_SUCCESS || GetPropW(window, RequestProperty) != owner ||
                GetPropW(window, OwnerProperty))
                result = ERROR_CANCELLED;
            else if ((!direct &&
                      !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                          reinterpret_cast<LPCWSTR>(attach), &pinned)) ||
                     !SetPropW(window, AdapterProperty, reinterpret_cast<HANDLE>(r.id)))
                result = GetLastError();
            else {
                const auto withOwned =
                    r.id == 299
                        ? reinterpret_cast<AdapterWithOwnedV1>(GetProcAddress(plugin, "MacdowsTitleLayoutWithOwnedV1"))
                        : nullptr;
                result = withOwned   ? withOwned(&context, MacdowsStartupHook)
                         : withFrame ? withFrame(&context, OpenNativeFrame)
                                     : attach(&context);
                // Do not pin a DLL for every declined candidate. Keep the
                // original load reference if pinning an active binding fails.
                if (direct && (result == ERROR_SUCCESS || GetPropW(window, OwnerProperty) == owner) &&
                    !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                        reinterpret_cast<LPCWSTR>(attach), &pinned))
                    plugin = nullptr;
                if (r.id == 283 && result == ERROR_SUCCESS && GetPropW(window, OwnerProperty) == owner &&
                    GetPropW(owner, StartupHookProperty(EVENT_OBJECT_CREATE)))
                    SetWindowSubclass(window, WatchFormsModal, 283, reinterpret_cast<DWORD_PTR>(owner));
                const UINT_PTR phase = visibleAtStartup ? PreparedBeforeFirstPaint : beforeShow ? 1 : 2;
                if (result == ERROR_SUCCESS && GetPropW(window, OwnerProperty) == owner &&
                    !SetPropW(window, AttachTimingProperty, reinterpret_cast<HANDLE>(phase))) {
                    const auto error = GetLastError();
                    SendMessageW(window, DetachMessage(), reinterpret_cast<WPARAM>(owner), 0);
                    result = error ? error : ERROR_NOT_ENOUGH_MEMORY;
                }
            }
        }
        if (direct && result == ERROR_NOT_SUPPORTED) {
            // A declined adapter must leave the request available to the next
            // registered layout, including the original USER32 fallback.
            if (GetPropW(window, RequestProperty) != owner || GetPropW(window, OwnerProperty)) {
                if (plugin)
                    FreeLibrary(plugin);
                return ERROR_CANCELLED;
            }
            if (previousAdapter)
                SetPropW(window, AdapterProperty, previousAdapter);
            else
                RemovePropW(window, AdapterProperty);
        }
        if (result == ERROR_NOT_SUPPORTED) {
#if defined(STYLER_ULTRA_TOOLBARS)
            // A WinForms dock owner can have a system frame and create fully
            // managed floating titles later. Only a default automatic request
            // may subscribe to that manager. Never claim the owner's frame.
            if (r.id == 283 && GetPropW(window, RequestProperty) == owner &&
                !GetPropW(window, L"Macdows.WindowStyler.Forms.Tools.v1") &&
                !(GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
                if (parent && GetPropW(parent, AutomaticDialogsProperty) == parent) {
                    auto watch =
                        reinterpret_cast<AdapterAttachV1>(GetProcAddress(plugin, "MacdowsWatchFloatingToolsV1"));
                    if (!watch)
                        watch =
                            reinterpret_cast<AdapterAttachV1>(GetProcAddress(plugin, "_MacdowsWatchFloatingToolsV1@4"));
                    if (watch)
                        watch(&context);
                }
            }
#endif
            // A restored stock dock can be the first HWND shown. It belongs
            // to the main window's layout session, never to a second host.
            if (beforeShow && !retry && IsQtWidgetsAdapter(r.id) &&
                (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
                PrepareDockOwner(plugin, context);
            if (retry && beforeShow && r.retryBeforeShow) {
                // A redraw frame may look like a preview at CREATE. Both
                // the MDIClient and its menu can arrive later without a
                // title change. Resolve the automatic request once at show.
                const bool resolveAtShow =
                    automatic &&
                    (*retry || r.framework == L"winforms" ||
                     (r.framework == L"win32menu" &&
                      (GetMenu(window) ||
                       ((GetWindowLongW(window, GWL_STYLE) & (WS_OVERLAPPEDWINDOW | WS_POPUP)) == WS_OVERLAPPEDWINDOW &&
                        !GetWindow(window, GW_CHILD)))));
                *retry = resolveAtShow ? static_cast<UINT_PTR>(Adapter::Automatic) : r.id;
            }
            FreeLibrary(plugin);
            continue;
        }
        if (plugin)
            FreeLibrary(plugin);
        if (result == ERROR_SUCCESS && appearance && appearance != DefaultAppearance)
            return AppearanceIncomplete;
        return result;
    }
    if (automatic && !beforeShow && measured::Attach(window, owner))
        return appearance && appearance != DefaultAppearance ? AppearanceIncomplete : ERROR_SUCCESS;
    return ERROR_NOT_SUPPORTED;
}
struct PendingShow {
    HWND owner;
    styler::Adapter adapter;
    UINT_PTR appearance;
    HWINEVENTHOOK startupHook;
    DWORD startupEvent;

    bool Authorized() const {
        return IsWindow(owner) &&
               (!startupHook || GetPropW(owner, styler::StartupHookProperty(startupEvent)) == startupHook);
    }
};
constexpr UINT_PTR PendingShowSubclass = 0x4D435053;

bool IsShowingPosition(UINT message, LPARAM data) {
    return message == WM_WINDOWPOSCHANGING && data &&
           (reinterpret_cast<const WINDOWPOS *>(data)->flags & SWP_SHOWWINDOW);
}

// WinUI can drop all frame bits before publishing its first page title.
// Only admit this unowned XAML shell to the probe. The adapter still
// requires a FullScreen presenter and a matching extended command page.
static bool FullscreenPageShell(HWND window, LONG_PTR style, LONG_PTR extended) {
    if (extended || (style & ~LONG_PTR(WS_VISIBLE | WS_CLIPSIBLINGS)) || !(style & WS_CLIPSIBLINGS) ||
        GetWindow(window, GW_OWNER) || GetMenu(window) || !GetModuleHandleW(L"Microsoft.UI.Xaml.dll"))
        return false;
    wchar_t cls[64]{};
    return GetClassNameW(window, cls, ARRAYSIZE(cls)) && !wcscmp(cls, L"WinUIDesktopWin32WindowClass");
}

// An empty WinUI startup window can first receive its page after Show.
// Consume the first document title only and recheck current startup policy.
// This keeps no request or layout lease on the empty shell.
static LRESULT CALLBACK AwaitPageTitle(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR event, DWORD_PTR hook) {
    const bool title = msg == WM_SETTEXT && IsWindowVisible(window);
    if (title || msg == WM_NCDESTROY || msg == styler::DetachMessage() || (msg == WM_SHOWWINDOW && !wp))
        RemoveWindowSubclass(window, AwaitPageTitle, event);
    const auto result = DefSubclassProc(window, msg, wp, lp);
    if (title && IsWindow(window) && IsWindowVisible(window) && !GetPropW(window, styler::OwnerProperty) &&
        !GetPropW(window, styler::RequestProperty))
        PrepareStartupTitle(reinterpret_cast<HWINEVENTHOOK>(hook), static_cast<DWORD>(event), window,
                            GetCurrentThreadId(), true);
    return result;
}

// USER32 may synchronously ask the application to repaint again while
// installing the first menu. Defer only these nested paints, on this HWND,
// for the duration of the first-paint handoff. Do not change WS_VISIBLE.
class FirstPaintCommit {
    HWND window{};
    UINT redraw{};
    static constexpr UINT_PTR id = 0x4D435046;
    static LRESULT CALLBACK DuringCommit(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto &self = *reinterpret_cast<FirstPaintCommit *>(data);
        if (msg == WM_PAINT) {
            self.redraw |= RDW_INVALIDATE;
            ValidateRect(h, nullptr);
            return 0;
        }
        if (msg == WM_ERASEBKGND) {
            self.redraw |= RDW_INVALIDATE | RDW_ERASE;
            return 1;
        }
        if (msg == WM_NCPAINT) {
            self.redraw |= RDW_INVALIDATE | RDW_FRAME;
            return 0;
        }
        if (msg == WM_NCDESTROY) {
            self.window = nullptr;
            RemoveWindowSubclass(h, DuringCommit, id);
        }
        return DefSubclassProc(h, msg, w, l);
    }

  public:
    explicit FirstPaintCommit(HWND h) {
        if (h && SetWindowSubclass(h, DuringCommit, id, reinterpret_cast<DWORD_PTR>(this)))
            window = h;
    }
    FirstPaintCommit(const FirstPaintCommit &) = delete;
    FirstPaintCommit &operator=(const FirstPaintCommit &) = delete;
    ~FirstPaintCommit() {
        if (!window)
            return;
        RemoveWindowSubclass(window, DuringCommit, id);
        if (redraw)
            RedrawWindow(window, nullptr, nullptr, redraw | RDW_NOCHILDREN);
    }
};

LRESULT CALLBACK AttachAtShow(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR subclass,
                              DWORD_PTR data) {
    using namespace styler;
    const auto request = *reinterpret_cast<const PendingShow *>(data);
    const bool pending = request.Authorized() && GetPropW(window, RequestProperty) == request.owner &&
                         GetPropW(window, PendingShowProperty) == request.owner;
    const bool cancel = message == DetachMessage() && reinterpret_cast<HWND>(wParam) == request.owner;
    // A toolkit can render its first hidden frame before the native show.
    // Only the already-authorized pending request can be consumed here.
    static const UINT wpfLayout = RegisterWindowMessageW(L"Macdows.WindowStyler.Wpf.LayoutReady.v1");
    const bool dockReady = readyDockOwner == window && message == DockOwnerReadyMessage() &&
                           GetWindow(reinterpret_cast<HWND>(lParam), GW_OWNER) == window;
    const bool layoutReady = (wpfLayout && message == wpfLayout) || dockReady;
    if (layoutReady && (!pending || reinterpret_cast<HWND>(wParam) != request.owner ||
                        GetPropW(window, OwnerProperty) || IsWindowVisible(window)))
        return 0;
    const bool positioning = IsShowingPosition(message, lParam);
    const bool visible = IsWindowVisible(window) != FALSE;
    // SWP_NOSENDCHANGING can expose the frame directly to WM_NCPAINT.
    // Consume only this one pending presentation, before forwarding paint.
    // Visible adapters still have to validate the live layout themselves.
    const bool firstPaint = visible && (message == WM_NCPAINT || message == WM_ERASEBKGND || message == WM_PAINT ||
                                        (message == WM_WINDOWPOSCHANGED && lParam &&
                                         (reinterpret_cast<const WINDOWPOS *>(lParam)->flags & SWP_SHOWWINDOW)));
    const bool showing = layoutReady || positioning || firstPaint;
    if (pending && !cancel && message != WM_NCDESTROY && !showing && !visible)
        return DefSubclassProc(window, message, wParam, lParam);

    RemoveWindowSubclass(window, AttachAtShow, subclass);
    delete reinterpret_cast<PendingShow *>(data);
    if (pending && !cancel && showing && (!visible || firstPaint) && !GetPropW(window, OwnerProperty)) {
        FirstPaintCommit commit(firstPaint ? window : nullptr);
        const auto result = AttachTitle(window, request.owner, request.adapter, request.appearance,
                                        firstPaint ? AttachTiming::Visible : AttachTiming::BeforeShow);
        if (result == ERROR_NOT_SUPPORTED && request.startupHook && !layoutReady && request.Authorized() &&
            GetModuleHandleW(L"Microsoft.UI.Xaml.dll") &&
            (request.adapter == Adapter::Automatic || static_cast<UINT_PTR>(request.adapter) == 266)) {
            wchar_t cls[64]{};
            if (GetClassNameW(window, cls, ARRAYSIZE(cls)) && !wcscmp(cls, L"WinUIDesktopWin32WindowClass"))
                SetWindowSubclass(window, AwaitPageTitle, request.startupEvent,
                                  reinterpret_cast<DWORD_PTR>(request.startupHook));
        }
        if (result == ERROR_SUCCESS || result == AppearanceIncomplete) {
            if (!request.Authorized() || GetPropW(window, RequestProperty) != request.owner)
                SendMessageW(window, DetachMessage(), reinterpret_cast<WPARAM>(request.owner), 0);
            else if (request.startupHook && GetPropW(window, OwnerProperty) == request.owner) {
                SetPropW(window, SynchronousStartupProperty, request.owner);
                PostMessageW(request.owner, StartupAdoptMessage(), 0, reinterpret_cast<LPARAM>(window));
            }
        }
    }
    if (GetPropW(window, RequestProperty) == request.owner) {
        RemovePropW(window, RequestProperty);
        RemovePropW(window, InitialAppearanceProperty);
        if (!GetPropW(window, OwnerProperty))
            RemovePropW(window, AdapterProperty);
    }
    if (GetPropW(window, PendingShowProperty) == request.owner)
        RemovePropW(window, PendingShowProperty);
    if (cancel || layoutReady)
        return Acknowledged;
    const auto result = DefSubclassProc(window, message, wParam, lParam);
    // The new subclass cannot see the show message already in flight.
    // MDI publishes its own adapter id, without the general menu marker.
    if (pending && positioning && GetPropW(window, OwnerProperty) == request.owner &&
        (GetPropW(window, InlineProperty) == reinterpret_cast<HANDLE>(301) ||
         GetPropW(window, AdapterProperty) == reinterpret_cast<HANDLE>(295)))
        LimitNativeMaximize(window, *reinterpret_cast<WINDOWPOS *>(lParam));
    return result;
}

bool PrepareAtShow(HWND window, HWND owner, UINT_PTR adapter, UINT_PTR appearance, HWINEVENTHOOK startupHook = nullptr,
                   DWORD startupEvent = 0) {
    using namespace styler;
    if (IsWindowVisible(window) || GetPropW(window, OwnerProperty) || GetPropW(window, RequestProperty) != owner ||
        GetPropW(window, PendingShowProperty))
        return false;

    auto *pending =
        new (std::nothrow) PendingShow{owner, static_cast<Adapter>(adapter), appearance, startupHook, startupEvent};
    if (!pending)
        return false;
    if (SetPropW(window, PendingShowProperty, owner) &&
        SetWindowSubclass(window, AttachAtShow, PendingShowSubclass, reinterpret_cast<DWORD_PTR>(pending)))
        return true;

    RemovePropW(window, PendingShowProperty);
    delete pending;
    return false;
}
// The native show can reach this thread hook before the controller's apply
// message. Both paths consume the same published request on the window thread.
void ApplyTitleRequest(const CWPSTRUCT &event, bool explicitApply) {
    using namespace styler;
    const auto window = event.hwnd;
    const auto owner = static_cast<HWND>(GetPropW(window, RequestProperty));
    if (!owner || (explicitApply && reinterpret_cast<HWND>(event.wParam) != owner))
        return;

    const auto options = reinterpret_cast<UINT_PTR>(GetPropW(window, InitialAppearanceProperty));
    const auto initial = options & ~BeforeShowFlag;
    const bool beforeShow = (options & BeforeShowFlag) != 0;
    if (!initial ||
        (!explicitApply && (!beforeShow || IsWindowVisible(window) || GetPropW(window, PendingShowProperty))))
        return;
    const auto existingOwner = GetPropW(window, OwnerProperty);
    if (existingOwner == owner || (!explicitApply && existingOwner))
        return; // Keep the result of an attach completed by the native show.

    wchar_t className[128]{};
    GetClassNameW(owner, className, ARRAYSIZE(className));
    DWORD pid{};
    if (WindowThreadProcessId(window, &pid) != GetCurrentThreadId() || pid != GetCurrentProcessId() ||
        (wcscmp(className, ControllerClass) && wcscmp(className, HostClass)) ||
        GetPropW(window, RequestProperty) != owner)
        return;

    const auto adapter = static_cast<Adapter>(reinterpret_cast<UINT_PTR>(GetPropW(window, AdapterProperty)));
    if (GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD) {
        const auto frame = static_cast<HWND>(GetPropW(window, EmbeddedFrameProperty));
        if (!explicitApply || beforeShow || UINT_PTR(adapter) != UwpInsetAdapter || !EmbeddedCore(window, frame) ||
            !SettingsImage(window, L"\\ImmersiveControlPanel\\SystemSettings.exe"))
            return;
    }
    if (adapter != Adapter::Native && adapter != Adapter::Extended && !FrameworkAdapter(adapter))
        return;
    const auto timing = beforeShow ? AttachTiming::BeforeShow : AttachTiming::Visible;
    // A successful adapter can outlive the temporary hook or its controller.
    HMODULE pinned{};
    DWORD result = ERROR_DLL_INIT_FAILED;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&ApplyTitleRequest), &pinned)) {
        UINT_PTR retry{};
        result = AttachTitle(window, owner, adapter, initial - 1, timing, explicitApply ? &retry : nullptr);
        if (result == ERROR_NOT_SUPPORTED && retry && PrepareAtShow(window, owner, retry, initial - 1))
            result = TitlePreparationPending;
    }
    if ((result == ERROR_SUCCESS || result == AppearanceIncomplete) && GetPropW(window, RequestProperty) != owner) {
        SendMessageW(window, DetachMessage(), reinterpret_cast<WPARAM>(owner), 0);
        result = ERROR_CANCELLED;
    }
    // The pre-show caller may have timed out while the framework built its title.
    // It no longer consumes a reply, and the next request owns its own result.
    if (beforeShow && GetPropW(window, RequestProperty) != owner)
        return;
    if (explicitApply || result == ERROR_SUCCESS || result == AppearanceIncomplete)
        SetPropW(window, ResultProperty, reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(result) + 1));
}
} // namespace

extern "C" __declspec(dllexport) LRESULT CALLBACK MacdowsStyleHook(int code, WPARAM wParam, LPARAM lParam) {
    if (code >= 0 && lParam) {
        const auto lastError = GetLastError();
        const auto &event = *reinterpret_cast<const CWPSTRUCT *>(lParam);
        const bool explicitApply = event.message == styler::ApplyMessage() && event.lParam == styler::Version;
        if (explicitApply || IsShowingPosition(event.message, event.lParam)) {
            try {
                ApplyTitleRequest(event, explicitApply);
            } catch (...) {
                // The app still receives its normal window message.
            }
        }
        SetLastError(lastError);
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

// A bordered Forms dialog can acquire its control box after its first show.
// Re-read the startup policy once on that transition, before frame repaint.
// Remove first so the adapter's own style writes cannot start a second attach.
static LRESULT CALLBACK AwaitFormsCommands(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR event,
                                           DWORD_PTR data) {
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(window, AwaitFormsCommands, event);
    if ((msg == WM_STYLECHANGED && wp == WPARAM(GWL_STYLE)) || IsShowingPosition(msg, lp)) {
        constexpr DWORD commands = WS_CAPTION | WS_SYSMENU;
        if ((GetWindowLongW(window, GWL_STYLE) & commands) == commands) {
            RemoveWindowSubclass(window, AwaitFormsCommands, event);
            // The normal pending-show request owns changes during construction.
            if (!GetPropW(window, styler::PendingShowProperty))
                PrepareStartupTitle(reinterpret_cast<HWINEVENTHOOK>(data), DWORD(event), window, GetCurrentThreadId(),
                                    IsWindowVisible(window) != FALSE);
        }
    }
    return DefSubclassProc(window, msg, wp, lp);
}

// A blank, resizable modal editor with ControlBox off has no caption
// identity at creation. ShowDialog disables its owner after creating the
// dialog. Inspect just this thread on that transition, never on idle.
static LRESULT CALLBACK WatchFormsModal(HWND parent, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    using namespace styler;
    const auto owner = reinterpret_cast<HWND>(data);
    if (msg == WM_NCDESTROY || (msg == DetachMessage() && wp == data)) {
        RemoveWindowSubclass(parent, WatchFormsModal, id);
    } else if (msg == WM_ENABLE && !wp) {
        if (GetPropW(parent, OwnerProperty) != owner || GetPropW(parent, AdapterProperty) != HANDLE(283))
            RemoveWindowSubclass(parent, WatchFormsModal, id);
        else
            EnumThreadWindows(
                GetCurrentThreadId(),
                [](HWND h, LPARAM param) -> BOOL {
                    const auto parent = reinterpret_cast<HWND>(param);
                    constexpr DWORD mask = WS_CHILD | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
                    constexpr DWORD edges = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
                    if (GetWindow(h, GW_OWNER) != parent || GetPropW(h, OwnerProperty) ||
                        (GetWindowLongW(h, GWL_STYLE) & mask) != (WS_BORDER | WS_THICKFRAME) ||
                        (GetWindowLongW(h, GWL_EXSTYLE) & edges) != edges)
                        return TRUE;
                    wchar_t name[256]{};
                    const auto host = static_cast<HWND>(GetPropW(parent, OwnerProperty));
                    const auto hook = host ? GetPropW(host, StartupHookProperty(EVENT_OBJECT_CREATE)) : nullptr;
                    if (hook && GetClassNameW(h, name, ARRAYSIZE(name)) &&
                        std::wstring_view(name).starts_with(L"WindowsForms10.Window."))
                        SetWindowSubclass(h, AwaitFormsCommands, EVENT_OBJECT_CREATE,
                                          reinterpret_cast<DWORD_PTR>(hook));
                    return TRUE;
                },
                reinterpret_cast<LPARAM>(parent));
    }
    return DefSubclassProc(parent, msg, wp, lp);
}

extern "C" __declspec(dllexport) void CALLBACK MacdowsStartupHook(HWINEVENTHOOK hook, DWORD event, HWND window,
                                                                  LONG object, LONG child, DWORD eventThread, DWORD) {
    if ((event != EVENT_OBJECT_CREATE && event != EVENT_OBJECT_NAMECHANGE) || object != OBJID_WINDOW ||
        child != CHILDID_SELF || !window || eventThread != GetCurrentThreadId())
        return;
    if (IsWindowVisible(window))
        return;
    PrepareStartupTitle(hook, event, window, eventThread, false);
}

static void PrepareStartupTitle(HWINEVENTHOOK hook, DWORD event, HWND window, DWORD eventThread, bool commandsAdded) {
    DWORD windowPid{};
    const auto pid = GetCurrentProcessId();
    if ((GetWindowThreadProcessId(window, &windowPid) != eventThread || windowPid != pid) &&
        !(styler::IsClassicConsoleWindow(window) && styler::IsWindowOnThread(window, eventThread)))
        return;
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    const auto exStyle = GetWindowLongPtrW(window, GWL_EXSTYLE);
    // A newly created dialog or native menu frame can be minimized before
    // its first show. Resolve the finished layout in the normal transaction.
    // Do not wake or change a visible minimized window.
    if (style & WS_MINIMIZE) {
        constexpr DWORD caption = WS_CAPTION | WS_SYSMENU;
        if (commandsAdded || (style & (WS_VISIBLE | WS_CHILD | caption)) != caption)
            return;
        if (GetClassLongPtrW(window, GCW_ATOM) != 32770 &&
            ((style & (WS_OVERLAPPEDWINDOW | WS_POPUP)) != WS_OVERLAPPEDWINDOW || GetWindow(window, GW_OWNER) ||
             !GetMenu(window)))
            return;
    }
    if ((style & WS_CHILD) || !styler::IsDesktopTopLevelWindow(window) || GetPropW(window, styler::OwnerProperty) ||
        GetPropW(window, styler::RequestProperty) ||
        (!styler::CanPrepareAdapterWindow(window, style, exStyle) && !FullscreenPageShell(window, style, exStyle)) ||
        (!commandsAdded && !styler::HasAdapterStartupIdentity(window, style, exStyle)))
        return;
    DWORD layeredFlags{};
    if ((exStyle & WS_EX_LAYERED) && !GetLayeredWindowAttributes(window, nullptr, nullptr, &layeredFlags) &&
        !styler::HasLayeredAdapterTitle(window, style, exStyle))
        return;
    const auto name = styler::StartupPolicyName(hook);
    auto section = OpenFileMappingW(FILE_MAP_READ, FALSE, name.c_str());
    if (!section)
        return;
    const auto policy = static_cast<const styler::StartupPolicy *>(
        MapViewOfFile(section, FILE_MAP_READ, 0, 0, sizeof(styler::StartupPolicy)));
    CloseHandle(section);
    if (!policy)
        return;
    HWND owner = policy->owner;
    const auto ruleLength = policy->ruleLength;
    const auto property = styler::StartupHookProperty(event);
    wchar_t ownerClass[64]{};
    std::vector<styler::settings::WindowRule> rules;
    const bool desktop = policy->targetPid == styler::StartupDesktopTarget;
    if ((desktop || policy->targetPid == pid) && ruleLength < styler::StartupRuleCapacity &&
        GetClassNameW(owner, ownerClass, ARRAYSIZE(ownerClass)) && wcscmp(ownerClass, styler::HostClass) == 0 &&
        GetPropW(owner, property) == hook) {
        bool eligible = true;
        if (desktop) {
            const auto parent = static_cast<HWND>(GetPropW(owner, styler::HostParentProperty));
            DWORD parentPid{};
            GetWindowThreadProcessId(parent, &parentPid);
            static auto identity = styler::CurrentStartupIdentity();
            eligible = parentPid && pid != parentPid &&
                       reinterpret_cast<UINT_PTR>(GetPropW(parent, styler::StartupExcludedPidProperty)) != pid &&
                       IsValidSid(identity.user) && IsValidSid(const_cast<BYTE *>(policy->identity.user)) &&
                       EqualSid(identity.user, const_cast<BYTE *>(policy->identity.user)) &&
                       identity.integrity <= policy->identity.integrity;
        }
        if (eligible)
            rules = styler::settings::DecodeRules(std::wstring(policy->rules, ruleLength));
    }
    UnmapViewOfFile(policy);
    if (rules.empty())
        return;
    wchar_t className[256]{};
    if (!GetClassNameW(window, className, ARRAYSIZE(className)) || styler::IsShellWindow(window, className, exStyle))
        return;
    const bool needsProcess = std::any_of(rules.begin(), rules.end(), [](const auto &rule) { return rule.kind == 1; });
    const auto rule =
        styler::settings::ResolveRule(rules, needsProcess ? styler::settings::ProcessBasename(pid) : L"", className);
    if (!rule.inject)
        return;
    if ((!commandsAdded && IsWindowVisible(window)) || GetPropW(window, styler::OwnerProperty) ||
        GetPropW(window, styler::RequestProperty) || GetPropW(owner, property) != hook ||
        !SetPropW(window, styler::RequestProperty, owner))
        return;
    HMODULE pinned{};
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&MacdowsStartupHook), &pinned)) {
        UINT_PTR retry{};
        const auto result =
            AttachTitle(window, owner, styler::Adapter::Automatic, rule.appearance.Packed(),
                        commandsAdded ? styler::AttachTiming::Visible : styler::AttachTiming::BeforeShow,
                        commandsAdded ? nullptr : &retry);
        if (!commandsAdded && result == ERROR_NOT_SUPPORTED && (style & (WS_CAPTION | WS_SYSMENU)) == WS_CAPTION &&
            std::wstring_view(className).starts_with(L"WindowsForms10.Window."))
            SetWindowSubclass(window, AwaitFormsCommands, event, reinterpret_cast<DWORD_PTR>(hook));
        // Creation can precede QWidget registration or WPF SourceInitialized.
        // Keep the validated policy for one show only. An attached parent
        // already handles its own dialogs on the framework thread.
        const auto parent = GetWindow(window, GW_OWNER);
        const bool localDialog = parent && GetPropW(parent, styler::OwnerProperty) == owner &&
                                 GetPropW(parent, styler::AwaitingDialogProperty) == owner;
        if (result == ERROR_NOT_SUPPORTED && retry && !localDialog && GetPropW(owner, property) == hook &&
            PrepareAtShow(window, owner, retry, rule.appearance.Packed(), hook, event)) {
            if (GetPropW(owner, property) == hook &&
                PostMessageW(owner, styler::StartupAdoptMessage(), 0, reinterpret_cast<LPARAM>(window)))
                return;
            SendMessageW(window, styler::DetachMessage(), reinterpret_cast<WPARAM>(owner), 0);
        }
        if (result == ERROR_SUCCESS || result == styler::AppearanceIncomplete) {
            if (GetPropW(owner, property) != hook || GetPropW(window, styler::RequestProperty) != owner)
                SendMessageW(window, styler::DetachMessage(), reinterpret_cast<WPARAM>(owner),
                             reinterpret_cast<LPARAM>(GetPropW(window, styler::OwnerLeaseProperty)));
            else {
                SetPropW(window, styler::SynchronousStartupProperty, owner);
                PostMessageW(owner, styler::StartupAdoptMessage(), 0, reinterpret_cast<LPARAM>(window));
            }
        }
    }
    if (GetPropW(window, styler::RequestProperty) == owner) {
        RemovePropW(window, styler::RequestProperty);
        if (!GetPropW(window, styler::OwnerProperty))
            RemovePropW(window, styler::AdapterProperty);
    }
}

// A bounded bootstrap for ERROR_MOD_NOT_FOUND from external hook registration.
// This worker never edits the UI: the sent message runs Attach on its original
// GUI thread. The temporary in-process hook is removed before this call exits.
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsThreadBootstrapV1(void *argument) {
    if (!argument)
        return ERROR_INVALID_PARAMETER;
    auto request = *static_cast<const styler::ThreadBootstrapV1 *>(argument);
    if (request.size != sizeof(request) || request.version != styler::Version ||
        GetPropW(request.window, styler::RequestProperty) != request.owner)
        return ERROR_INVALID_PARAMETER;
    DWORD pid{};
    DWORD thread = styler::WindowThreadProcessId(request.window, &pid);
    wchar_t name[128]{};
    GetClassNameW(request.owner, name, 128);
    if (pid != GetCurrentProcessId() || !thread || thread == GetCurrentThreadId() ||
        (wcscmp(name, styler::ControllerClass) && wcscmp(name, styler::HostClass)))
        return ERROR_ACCESS_DENIED;
    const auto now = GetTickCount64();
    if (request.deadline <= now || request.deadline - now > 2000)
        return ERROR_TIMEOUT;
    HHOOK hook = SetWindowsHookExW(WH_CALLWNDPROC, MacdowsStyleHook, nullptr, thread);
    if (!hook)
        return GetLastError();
    const auto ready = GetTickCount64();
    if (ready >= request.deadline) {
        UnhookWindowsHookEx(hook);
        return ERROR_TIMEOUT;
    }
    DWORD_PTR result{};
    bool sent = SendMessageTimeoutW(request.window, styler::ApplyMessage(), reinterpret_cast<WPARAM>(request.owner),
                                    styler::Version, SMTO_ABORTIFHUNG | SMTO_BLOCK,
                                    static_cast<UINT>(request.deadline - ready), &result) != 0;
    DWORD error = sent ? ERROR_SUCCESS : GetLastError();
    UnhookWindowsHookEx(hook);
    return sent ? ERROR_SUCCESS : error ? error : ERROR_TIMEOUT;
}
