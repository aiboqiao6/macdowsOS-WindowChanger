#include "embedded-frame.h"
#include "session.h"
#include <optional>
#include "adapter-registry.h"
#include "architecture.h"
#include <filesystem>
#include "adapter-window-role.h"
#include "win32-frame-role.h"
#include "startup-hook.h"
#include "adapter-api.h"
#include "startup-bridge/api.h"
#include "startup-bridge/cache.h"
#include "remote-call-lifetime.h"
#include "module-snapshot.h"
#include <shlobj.h>
#include <algorithm>
#include <cwchar>
#include <dwmapi.h>
#include <tlhelp32.h>
#include <array>
#include <cstring>

namespace styler {
const wchar_t *OriginalTitlePendingReason(HWND window, Adapter adapter) {
    if (IsOriginalTitlePending(window) && GetPropW(window, AdapterProperty) == reinterpret_cast<HANDLE>(283))
        return L"主窗保留系统标题。仅处理最大化文档合并到菜单栏的控制键。";
    if (IsOriginalTitlePending(window) &&
        IsQtWidgetsAdapter(reinterpret_cast<UINT_PTR>(GetPropW(window, AdapterProperty))))
        return L"主窗口保留系统标题。仅处理可识别的文档和停靠面板标题。";
    return HasNativeCompositionTitle(window, adapter) ? L"原生合成标题尚无法安全容纳左侧按钮，已保留原标题栏。"
                                                      : L"原标题区尚未就绪或左侧空间不足，已保留原布局。";
}
namespace {
std::wstring ErrorText(DWORD error) {
    wchar_t buffer[512]{};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0, buffer, 512, nullptr);
    return std::wstring(buffer) + L" (" + std::to_wstring(error) + L")";
}
bool SameBitness(HANDLE process) {
    USHORT own{}, ownNative{}, other{}, otherNative{};
    return IsWow64Process2(GetCurrentProcess(), &own, &ownNative) && IsWow64Process2(process, &other, &otherNative) &&
           own == other && ownNative == otherNative;
}
bool CompatibleToken(HANDLE process) {
    HANDLE ownToken{}, otherToken{};
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &ownToken))
        return false;
    if (!OpenProcessToken(process, TOKEN_QUERY, &otherToken)) {
        CloseHandle(ownToken);
        return false;
    }
    alignas(TOKEN_USER) BYTE ownUser[1024]{}, otherUser[1024]{};
    alignas(TOKEN_MANDATORY_LABEL) BYTE ownLevel[1024]{}, otherLevel[1024]{};
    DWORD bytes{};
    bool result = GetTokenInformation(ownToken, TokenUser, ownUser, sizeof(ownUser), &bytes) &&
                  GetTokenInformation(otherToken, TokenUser, otherUser, sizeof(otherUser), &bytes) &&
                  EqualSid(reinterpret_cast<TOKEN_USER *>(ownUser)->User.Sid,
                           reinterpret_cast<TOKEN_USER *>(otherUser)->User.Sid) &&
                  GetTokenInformation(ownToken, TokenIntegrityLevel, ownLevel, sizeof(ownLevel), &bytes) &&
                  GetTokenInformation(otherToken, TokenIntegrityLevel, otherLevel, sizeof(otherLevel), &bytes);
    if (result) {
        auto a = reinterpret_cast<TOKEN_MANDATORY_LABEL *>(ownLevel)->Label.Sid;
        auto b = reinterpret_cast<TOKEN_MANDATORY_LABEL *>(otherLevel)->Label.Sid;
        result = *GetSidSubAuthority(a, *GetSidSubAuthorityCount(a) - 1) >=
                 *GetSidSubAuthority(b, *GetSidSubAuthorityCount(b) - 1);
    }
    CloseHandle(ownToken);
    CloseHandle(otherToken);
    return result;
}
bool Send(HWND window, UINT message, WPARAM wParam, LPARAM lParam, DWORD_PTR *result) {
    return SendMessageTimeoutW(window, message, wParam, lParam, SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, result) != 0;
}
bool SameFileBytes(const std::wstring &a, const std::wstring &b) {
    HANDLE first = CreateFileW(a.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    HANDLE second = CreateFileW(b.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    LARGE_INTEGER firstSize{}, secondSize{};
    bool same = first != INVALID_HANDLE_VALUE && second != INVALID_HANDLE_VALUE && GetFileSizeEx(first, &firstSize) &&
                GetFileSizeEx(second, &secondSize) && firstSize.QuadPart == secondSize.QuadPart;
    std::array<BYTE, 16384> left{}, right{};
    while (same) {
        DWORD n{}, m{};
        same = ReadFile(first, left.data(), static_cast<DWORD>(left.size()), &n, nullptr) &&
               ReadFile(second, right.data(), static_cast<DWORD>(right.size()), &m, nullptr) && n == m &&
               !memcmp(left.data(), right.data(), n);
        if (!same || !n)
            break;
    }
    if (first != INVALID_HANDLE_VALUE)
        CloseHandle(first);
    if (second != INVALID_HANDLE_VALUE)
        CloseHandle(second);
    return same;
}
BYTE *RemoteImage(DWORD pid, const std::wstring &path, ULONGLONG deadline, DWORD &error) {
    HANDLE snapshot = CaptureModuleSnapshot(pid, deadline);
    error = ERROR_MOD_NOT_FOUND;
    if (snapshot == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        return nullptr;
    }
    MODULEENTRY32W entry{sizeof(entry)};
    BYTE *base{};
    if (Module32FirstW(snapshot, &entry)) {
        do {
            if (!_wcsicmp(entry.szExePath, path.c_str())) {
                base = entry.modBaseAddr;
                error = ERROR_SUCCESS;
                break;
            }
        } while (Module32NextW(snapshot, &entry));
    }
    if (!base) {
        const auto lookupError = GetLastError();
        if (lookupError != ERROR_NO_MORE_FILES)
            error = lookupError;
    }
    CloseHandle(snapshot);
    return base;
}
DWORD RemoteCall(HANDLE process, BYTE *entry, const void *argument, size_t size, ULONGLONG deadline, DWORD &result) {
    if (GetTickCount64() >= deadline)
        return ERROR_TIMEOUT;
    void *buffer = VirtualAllocEx(process, nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buffer)
        return GetLastError();
    SIZE_T written{};
    if (!WriteProcessMemory(process, buffer, argument, size, &written) || written != size) {
        DWORD e = GetLastError();
        VirtualFreeEx(process, buffer, 0, MEM_RELEASE);
        return e ? e : ERROR_WRITE_FAULT;
    }
    HANDLE thread =
        CreateRemoteThread(process, nullptr, 0, reinterpret_cast<LPTHREAD_START_ROUTINE>(entry), buffer, 0, nullptr);
    if (!thread) {
        DWORD e = GetLastError();
        VirtualFreeEx(process, buffer, 0, MEM_RELEASE);
        return e;
    }
    auto now = GetTickCount64();
    DWORD wait = WaitForSingleObject(thread, now < deadline ? static_cast<DWORD>(deadline - now) : 0);
    DWORD error = ERROR_SUCCESS;
    if (wait == WAIT_OBJECT_0) {
        if (!GetExitCodeThread(thread, &result))
            error = GetLastError();
        VirtualFreeEx(process, buffer, 0, MEM_RELEASE);
    } else {
        error = wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : GetLastError();
        if (ReleaseRemoteArgumentAfterThread(process, thread, buffer))
            thread = nullptr;
        // If cleanup allocation fails, retain the live argument until target exit.
    }
    if (thread)
        CloseHandle(thread);
    return error;
}
DWORD Bootstrap(HWND window, HWND owner, HMODULE module, DWORD timeout) {
    DWORD pid{};
    WindowThreadProcessId(window, &pid);
    HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
                                     PROCESS_VM_WRITE | PROCESS_VM_READ,
                                 FALSE, pid);
    if (!process)
        return GetLastError();
    struct Handle {
        HANDLE value;
        ~Handle() {
            CloseHandle(value);
        }
    } handle{process};
    wchar_t path[32768]{};
    if (!GetModuleFileNameW(module, path, 32768))
        return GetLastError();
    auto entry = GetProcAddress(module, "MacdowsThreadBootstrapV1");
    if (!entry)
        entry = GetProcAddress(module, "_MacdowsThreadBootstrapV1@4");
    if (!entry)
        return ERROR_PROC_NOT_FOUND;
    const auto deadline = GetTickCount64() + timeout;
    DWORD code{};
    DWORD lookupError{};
    BYTE *remote = RemoteImage(pid, path, deadline, lookupError);
    if (!remote) {
        if (lookupError != ERROR_MOD_NOT_FOUND)
            return lookupError;
        auto load = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
        HMODULE system{};
        if (!load ||
            !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<LPCWSTR>(load), &system))
            return ERROR_PROC_NOT_FOUND;
        wchar_t systemPath[32768]{};
        if (!GetModuleFileNameW(system, systemPath, 32768))
            return GetLastError();
        auto remoteSystem = RemoteImage(pid, systemPath, deadline, lookupError);
        if (!remoteSystem)
            return lookupError;
        auto remoteLoad = remoteSystem + (reinterpret_cast<BYTE *>(load) - reinterpret_cast<BYTE *>(system));
        if (auto error = RemoteCall(process, remoteLoad, path, (wcslen(path) + 1) * sizeof(wchar_t), deadline, code))
            return error;
        remote = RemoteImage(pid, path, deadline, lookupError);
        if (!remote)
            return lookupError;
    }
    styler::ThreadBootstrapV1 request;
    request.window = window;
    request.owner = owner;
    request.deadline = deadline;
    if (GetTickCount64() >= deadline)
        return ERROR_TIMEOUT;
    auto remoteEntry = remote + (reinterpret_cast<BYTE *>(entry) - reinterpret_cast<BYTE *>(module));
    if (auto error = RemoteCall(process, remoteEntry, &request, sizeof(request), deadline, code))
        return error;
    return code;
}
} // namespace

std::wstring ExecutableDirectory() {
    wchar_t path[32768]{};
    DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    std::wstring result(path, length);
    return result.substr(0, result.find_last_of(L"\\/"));
}
const std::vector<AdapterRegistration> &InlineProfiles(bool otherArchitecture) {
    static const auto local = ReadAdapterRegistry(ExecutableDirectory());
    static const auto peer = [] {
        const auto path = SiblingX86OrX64Executable(L"WindowStyleHost.exe");
        return path.empty() ? std::vector<AdapterRegistration>{}
                            : ReadAdapterRegistry(std::filesystem::path(path).parent_path().wstring());
    }();
    return otherArchitecture ? peer : local;
}

// A controller starting after the first paint has no binding to consult.
// Reuse the immutable registry and require the exact shared kit. The UI
// thread still verifies the live manager, row and original command.
static bool ExistingDuiTitle(const Candidate &candidate) {
    const auto &profiles = InlineProfiles(candidate.differentArchitecture);
    return std::any_of(profiles.begin(), profiles.end(), [&](const auto &profile) {
        return profile.id == 299 && profile.existingTitle && profile.framework == L"duilib" && profile.anyWindow &&
               !profile.moduleCodeView.empty() && profile.Matches(candidate.window);
    });
}

std::wstring WindowTitle(HWND window) {
    wchar_t title[1024]{};
    GetWindowTextW(window, title, 1024);
    return title;
}

// Some tray applications minimize an existing document and then hide it.
// The minimized rectangle is a placeholder. Require a real restore placement,
// framework event target and complete client tree before preparing its row.
bool HiddenMinimizedFrame(HWND window) {
    constexpr DWORD required = WS_OVERLAPPEDWINDOW | WS_MINIMIZE | WS_CLIPSIBLINGS;
    constexpr DWORD mask = required | WS_VISIBLE | WS_CHILD | WS_POPUP;
    if ((DWORD(GetWindowLongW(window, GWL_STYLE)) & mask) != required ||
        GetWindow(window, GW_OWNER) || GetMenu(window) || !IsDesktopTopLevelWindow(window) ||
        GetPropW(window, OwnerProperty) || GetPropW(window, RequestProperty))
        return false;
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
    wchar_t name[64]{};
    if (!GetWindowPlacement(window, &placement) || IsRectEmpty(&placement.rcNormalPosition) ||
        !GetClassNameW(window, name, ARRAYSIZE(name)) || !GetWindowTextLengthW(window))
        return false;
    return (native_frame::TauriCandidate(window, name) && native_frame::TauriView(window) &&
            !FindWindowExW(window, nullptr, L"TAURI_DRAG_RESIZE_BORDERS", nullptr)) ||
           (native_frame::WinitCandidate(window, name) && !GetWindow(window, GW_CHILD));
}

static Candidate InspectWindow(HWND window, bool forInjection, bool allowOtherArchitecture, AttachTiming timing,
                               HWND frame) {
    WindowGeometryScope geometry(window);
    Candidate c;
    c.window = window;
    c.title = WindowTitle(window);
    WindowThreadProcessId(window, &c.pid);
    wchar_t className[256]{};
    GetClassNameW(window, className, 256);
    c.className = className;
    c.adapter = L"Win32 标题栏 / 实验性";
    DWORD cloaked{};
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    const auto exStyle = GetWindowLongPtrW(window, GWL_EXSTYLE);
    const bool iconic = IsIconic(window) != FALSE;
    const bool visible = IsWindowVisible(window) != FALSE;
    const bool beforeShow = timing == AttachTiming::BeforeShow;
    COLORREF layeredKey{};
    BYTE layeredAlpha{};
    DWORD layeredFlags{};
    const bool perPixelLayered = forInjection && (exStyle & WS_EX_LAYERED) &&
                                 !GetLayeredWindowAttributes(window, &layeredKey, &layeredAlpha, &layeredFlags);
    const bool unclaimedLayer = perPixelLayered && !HasLayeredAdapterTitle(window, style, exStyle);
    if (visible)
        DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    RECT bounds{};
    const bool hasBounds = GetWindowRect(window, &bounds) != FALSE;
    if (!IsWindow(window) || (!visible && !beforeShow) ||
        (frame ? !SettingsPair(window, frame) : (style & WS_CHILD) || !IsDesktopTopLevelWindow(window)))
        c.reason = L"需要可见的顶层窗口";
    else if (beforeShow && (visible || (iconic ? !HiddenMinimizedFrame(window)
                                               : !CanPrepareAdapterWindow(window, style, exStyle)) ||
                            (c.title.empty() && !HasUntitledAdapterIdentity(window, style, exStyle))))
        c.reason = L"不满足首次显示前接管条件";
    else if (c.pid == GetCurrentProcessId())
        c.reason = L"控制器自身";
    else if (IsShellWindow(window, className, exStyle))
        c.reason = L"桌面、任务栏及其按钮不属于应用窗口";
    else if (cloaked) {
        c.cloaked = true;
        c.reason = L"DWM 隐藏窗口（其他桌面或系统后台），当前没有可见画面可检查";
    } else if (!iconic && (!hasBounds || IsRectEmpty(&bounds)))
        c.reason = L"零面积辅助窗口，当前没有可见画面可适配";
    else if ((exStyle & WS_EX_TOOLWINDOW) && !(style & (WS_CAPTION | WS_SYSMENU)) &&
             !(forInjection && IsLayoutTitleTool(window, style, exStyle)))
        c.reason = L"工具 / 托盘辅助窗口，不作为主应用窗口替换标题栏";
    // Nonactivating surfaces without window-management controls are auxiliary
    // when they have no independent layered content, or are transparent.
    // Preserve opaque layered UI, explicit app windows and managed captions.
    // Otherwise repeated auxiliary show events become futile injection work.
    else if (forInjection && (exStyle & WS_EX_NOACTIVATE) &&
             (!(exStyle & WS_EX_LAYERED) || (exStyle & WS_EX_TRANSPARENT)) && !(exStyle & WS_EX_APPWINDOW) &&
             !(style & (WS_CAPTION | WS_SYSMENU | WS_THICKFRAME)))
        c.reason = L"不激活的辅助表面，没有应用窗口管理控件";
    else if (unclaimedLayer && beforeShow)
        c.reason = L"逐像素透明窗口缺少可验证的原标题布局入口";
    else {
        if (forInjection) {
            const auto active = static_cast<Adapter>(reinterpret_cast<UINT_PTR>(GetPropW(window, AdapterProperty)));
            c.adapterMode = GetPropW(window, OwnerProperty) && FrameworkAdapter(active) ? active : Adapter::Automatic;
            c.adapter = L"原标题栏布局适配";
        } else {
            c.adapterMode = Adapter::Dwm;
            const DWORD attributes[]{33, 34, 35, 36};
            for (UINT i = 0; i < 4; ++i) {
                DWORD value{};
                if (SUCCEEDED(DwmGetWindowAttribute(window, attributes[i], &value, sizeof(value))))
                    c.visualMask |= 1u << i;
            }
            c.adapter = c.visualMask == 1 ? L"DWM 原位 · 仅圆角可回读" : L"DWM 原位 · 保留原有布局";
        }
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, c.pid);
        if (!process)
            c.reason = L"无法查询目标进程：" + ErrorText(GetLastError());
        else {
            c.differentArchitecture = forInjection && !SameBitness(process);
            if (c.differentArchitecture && !allowOtherArchitecture)
                c.reason = L"目标与控制器架构不同；请使用完整的 x64 + x86 包或对应架构构建";
            else if (!CompatibleToken(process))
                c.reason = L"需要同一用户且控制器完整性级别不低于目标；请使用管理员入口";
            else {
                // The separate frame has the same user, integrity and shell
                // checks, even when the layout registry declines a surface.
                c.outerAllowed = forInjection && !beforeShow && !frame && !c.title.empty() &&
                                 HasOuterTitleStyle(style, exStyle);
                if (unclaimedLayer && (!SharedDuiPopupShape(window, style, exStyle) || !ExistingDuiTitle(c)))
                    c.reason = L"逐像素透明窗口缺少可验证的原标题布局入口";
                else {
                    if (unclaimedLayer)
                        c.adapterMode = static_cast<Adapter>(299);
                    c.supported = forInjection || c.visualMask != 0;
                    if (!c.supported)
                        c.reason = L"系统没有提供可回读、可安全还原的外观属性";
                }
            }
            CloseHandle(process);
        }
    }
    return c;
}

Candidate Inspect(HWND window, bool forInjection, bool allowOtherArchitecture, AttachTiming timing) {
    return InspectWindow(window, forInjection, allowOtherArchitecture, timing, nullptr);
}

Session::Session(HWND controller, bool bootstrapOnly) : controller_(controller), bootstrapOnly_(bootstrapOnly) {}
DWORD Session::HookSource(DWORD pid, HMODULE &module, HOOKPROC &procedure) {
    auto local = ExecutableDirectory() + L"\\" + STYLER_HOOK_NAME, path = local;
    if (pid) {
        // Pinned hook modules can outlive the controller. Register the same image
        // origin when another installation takes over; do not assume a copied DLL
        // with the same basename is an independent bootstrap module.
        HANDLE snapshot = CaptureModuleSnapshot(pid, GetTickCount64() + 50);
        if (snapshot == INVALID_HANDLE_VALUE)
            return GetLastError();
        MODULEENTRY32W entry{sizeof(entry)};
        DWORD error{};
        if (Module32FirstW(snapshot, &entry))
            do {
                if (_wcsicmp(entry.szModule, STYLER_HOOK_NAME))
                    continue;
                if (_wcsicmp(entry.szExePath, local.c_str())) {
                    if (!SameFileBytes(local, entry.szExePath)) {
                        error = ERROR_REVISION_MISMATCH;
                        break;
                    }
                    path = entry.szExePath;
                }
                break;
            } while (Module32NextW(snapshot, &entry));
        else
            error = GetLastError();
        CloseHandle(snapshot);
        if (error)
            return error;
    }
    auto found = modules_.find(path);
    if (found == modules_.end()) {
        module =
            LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module)
            return GetLastError();
        modules_.emplace(path, module);
    } else
        module = found->second;
    procedure = reinterpret_cast<HOOKPROC>(GetProcAddress(module, "MacdowsStyleHook"));
    if (!procedure)
        procedure = reinterpret_cast<HOOKPROC>(GetProcAddress(module, "_MacdowsStyleHook@12"));
    return procedure ? ERROR_SUCCESS : ERROR_PROC_NOT_FOUND;
}
bool Session::WatchStartup(DWORD pid, const std::wstring &rules) {
    return WatchStartup(pid, rules, {});
}
bool Session::WatchStartup(DWORD pid, const std::wstring &rules, const std::wstring &verifiedOrigin,
                           StartupTransport transport) {
    StopStartup();
    auto fail = [&](DWORD error) {
        StopStartup();
        SetLastError(error ? error : ERROR_GEN_FAILURE);
        return false;
    };
    if (!pid || pid == GetCurrentProcessId() || rules.empty() || rules.size() >= StartupRuleCapacity)
        return fail(ERROR_INVALID_PARAMETER);
    const bool desktop = pid == StartupDesktopTarget;
    StartupIdentity identity{};
    if (desktop) {
        identity = CurrentStartupIdentity();
        if (!IsValidSid(identity.user))
            return fail(ERROR_INVALID_SID);
    } else {
        auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process)
            return fail(GetLastError());
        const bool eligible = SameBitness(process) && CompatibleToken(process);
        CloseHandle(process);
        if (!eligible)
            return fail(ERROR_ACCESS_DENIED);
    }
    const auto expectedBridge = std::filesystem::path(ExecutableDirectory()) / STYLER_STARTUP_BRIDGE_NAME;
    std::filesystem::path bridgePath;
    if (!verifiedOrigin.empty()) {
        bridgePath = verifiedOrigin;
        if (const auto error = startup_bridge::OpenVerifiedOrigin(expectedBridge, bridgePath, startupBridgeLock_))
            return fail(error);
    } else {
        // Default remains the canonical per-user origin independent of package location.
        PWSTR localData{};
        const auto folder = SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &localData);
        if (FAILED(folder))
            return fail(HRESULT_CODE(folder));
        const auto cache =
            std::filesystem::path(localData) / L"macdowsOS" / L"WindowChanger" / L"StartupBridge" / L"v1";
        CoTaskMemFree(localData);
        if (const auto error = startup_bridge::CacheFile(expectedBridge, cache, bridgePath, startupBridgeLock_))
            return fail(error);
    }
    const auto implementation = std::filesystem::path(ExecutableDirectory()) / STYLER_HOOK_NAME;
    startupImplementationLock_ =
        CreateFileW(implementation.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (startupImplementationLock_ == INVALID_HANDLE_VALUE)
        return fail(GetLastError());
    HMODULE module{};
    auto found = modules_.find(bridgePath.wstring());
    if (found == modules_.end()) {
        module = LoadLibraryExW(bridgePath.c_str(), nullptr,
                                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module)
            return fail(GetLastError());
        modules_.emplace(bridgePath.wstring(), module);
    } else
        module = found->second;
    // The callback runs at the target integrity level. Allow only its
    // pointer-free adoption notice back into this host; ownership is checked
    // again in AdoptStartup. Privileged host commands remain filtered.
    if (!ChangeWindowMessageFilterEx(controller_, StartupAdoptMessage(), MSGFLT_ALLOW, nullptr))
        return fail(GetLastError());
    startupMessageFilterAllowed_ = true;
    auto callback = reinterpret_cast<WINEVENTPROC>(GetProcAddress(module, "MacdowsStartupBridge"));
    if (!callback)
        callback = reinterpret_cast<WINEVENTPROC>(GetProcAddress(module, "_MacdowsStartupBridge@28"));
    if (!callback)
        return fail(ERROR_PROC_NOT_FOUND);
    for (size_t i = 0; i < startupWatches_.size(); ++i) {
        const auto event = StartupEvents[i];
        // Desktop presentation already has a before-show boundary. Do not
        // subscribe to every title edit just to catch a late initial title.
        // WinEvent-only callers still need the second event.
        if (desktop && transport == StartupTransport::BeforeShowMessages && event == EVENT_OBJECT_NAMECHANGE)
            continue;
        auto &watch = startupWatches_[i];
        watch.hook = SetWinEventHook(event, event, module, callback, desktop ? 0 : pid, 0,
                                     WINEVENT_INCONTEXT | WINEVENT_SKIPOWNPROCESS);
        if (!watch.hook) {
            return fail(GetLastError());
        }
        const auto name = StartupPolicyName(watch.hook);
        watch.policy =
            CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(StartupPolicy), name.c_str());
        if (!watch.policy || GetLastError() == ERROR_ALREADY_EXISTS) {
            return fail(GetLastError());
        }
        auto view =
            static_cast<StartupPolicy *>(MapViewOfFile(watch.policy, FILE_MAP_WRITE, 0, 0, sizeof(StartupPolicy)));
        if (!view) {
            return fail(GetLastError());
        }
        view->owner = controller_;
        view->targetPid = pid;
        view->identity = identity;
        view->ruleLength = static_cast<DWORD>(rules.size());
        std::copy_n(rules.c_str(), rules.size() + 1, view->rules);
        UnmapViewOfFile(view);
        const auto bridgeName = startup_bridge::PolicyName(watch.hook);
        watch.bridgePolicy = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                                sizeof(startup_bridge::Policy), bridgeName.c_str());
        if (!watch.bridgePolicy || GetLastError() == ERROR_ALREADY_EXISTS)
            return fail(GetLastError());
        auto bridgeView = static_cast<startup_bridge::Policy *>(
            MapViewOfFile(watch.bridgePolicy, FILE_MAP_WRITE, 0, 0, sizeof(startup_bridge::Policy)));
        if (!bridgeView)
            return fail(GetLastError());
        new (bridgeView) startup_bridge::Policy;
        bridgeView->owner = controller_;
        bridgeView->targetPid = pid;
        std::copy(std::begin(identity.user), std::end(identity.user), bridgeView->identity.user);
        bridgeView->identity.integrity = identity.integrity;
        const auto implementationPath = implementation.wstring();
        if (implementationPath.size() >= std::size(bridgeView->implementation)) {
            UnmapViewOfFile(bridgeView);
            return fail(ERROR_FILENAME_EXCED_RANGE);
        }
        std::copy_n(implementationPath.c_str(), implementationPath.size() + 1, bridgeView->implementation);
        UnmapViewOfFile(bridgeView);
        if (!SetPropW(controller_, StartupHookProperty(event), watch.hook)) {
            return fail(GetLastError());
        }
    }
    if (transport == StartupTransport::BeforeShowMessages) {
        constexpr const char *names[]{"MacdowsStartupBefore", "MacdowsStartupAfter"};
        constexpr const char *decorated[]{"_MacdowsStartupBefore@12", "_MacdowsStartupAfter@12"};
        constexpr int kinds[]{WH_CALLWNDPROC, WH_CALLWNDPROCRET};
        // Publish the selected policies first. Every current and future GUI thread uses
        // the same before-show path, including WM_CREATE self-show and queued APIs.
        for (size_t i = 0; i < startupMessageHooks_.size(); ++i) {
            auto entry = reinterpret_cast<HOOKPROC>(GetProcAddress(module, names[i]));
            if (!entry)
                entry = reinterpret_cast<HOOKPROC>(GetProcAddress(module, decorated[i]));
            if (!entry)
                return fail(ERROR_PROC_NOT_FOUND);
            startupMessageHooks_[i] = SetWindowsHookExW(kinds[i], entry, module, 0);
            if (!startupMessageHooks_[i])
                return fail(GetLastError());
        }
    }
    startupPid_ = pid;
    SetLastError(ERROR_SUCCESS);
    return true;
}
void Session::StopStartup() {
    bool revokedOwnPolicy{};
    // Revoke every published policy before removing either transport. An
    // in-flight callback must not discover a partially torn-down watch set.
    for (size_t i = 0; i < startupWatches_.size(); ++i) {
        const auto property = StartupHookProperty(StartupEvents[i]);
        const auto hook = startupWatches_[i].hook;
        if (hook && GetPropW(controller_, property) == hook) {
            RemovePropW(controller_, property);
            revokedOwnPolicy = true;
        }
    }
    for (auto &hook : startupMessageHooks_) {
        if (hook)
            UnhookWindowsHookEx(hook);
        hook = nullptr;
    }
    // A normal/stale Session sharing this controller must not reset another
    // live watch's adoption filter. Failed unpublished setup still resets its own.
    if (startupMessageFilterAllowed_ && !GetPropW(controller_, StartupHookProperty(EVENT_OBJECT_CREATE)) &&
        !GetPropW(controller_, StartupHookProperty(EVENT_OBJECT_NAMECHANGE)))
        ChangeWindowMessageFilterEx(controller_, StartupAdoptMessage(), MSGFLT_RESET, nullptr);
    startupMessageFilterAllowed_ = false;
    for (size_t i = 0; i < startupWatches_.size(); ++i) {
        auto &watch = startupWatches_[i];
        if (watch.hook) {
            UnhookWinEvent(watch.hook);
        }
        if (watch.policy)
            CloseHandle(watch.policy);
        if (watch.bridgePolicy)
            CloseHandle(watch.bridgePolicy);
        watch = {};
    }
    if (startupBridgeLock_ != INVALID_HANDLE_VALUE)
        CloseHandle(startupBridgeLock_);
    if (startupImplementationLock_ != INVALID_HANDLE_VALUE)
        CloseHandle(startupImplementationLock_);
    startupBridgeLock_ = startupImplementationLock_ = INVALID_HANDLE_VALUE;
    // A startup lease can be visible before its asynchronous adoption notice.
    // Keep the old watch scope until all reachable leases have been recorded.
    if (startupPid_ && revokedOwnPolicy)
        EnumWindows(
            [](HWND window, LPARAM data) -> BOOL {
                reinterpret_cast<Session *>(data)->AdoptStartup(window);
                return TRUE;
            },
            reinterpret_cast<LPARAM>(this));
    startupPid_ = 0;
    // Include before-show requests discovered by the final enumeration.
    std::vector<HWND> pending;
    for (const auto &[window, attachment] : attachments_)
        if (attachment.Matches(window) && GetPropW(window, PendingShowProperty) == controller_)
            pending.push_back(window);
    for (const auto window : pending)
        Restore(window);
}
#if defined(STYLER_ULTRA_TOOLBARS)
// Only the same managed toolbar can hand off its lease to a new floating
// form. The parent may have paused automatic capture between close and show.
bool Session::AdoptReopenedToolbar(HWND window) {
    const auto parent = static_cast<HWND>(GetPropW(controller_, HostParentProperty));
    if (!parent || GetPropW(parent, AutomaticDialogsProperty) != parent || !Owns(window) ||
        !GetPropW(window, OwnerLeaseProperty) || GetPropW(window, RequestProperty) ||
        GetPropW(window, AdapterProperty) != reinterpret_cast<HANDLE>(283) ||
        GetPropW(window, InlineProperty) != reinterpret_cast<HANDLE>(22) ||
        !IsFormsFloatingTool(window, GetWindowLongPtrW(window, GWL_STYLE), GetWindowLongPtrW(window, GWL_EXSTYLE)))
        return false;
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(window, &pid);
    if (!thread || !pid || pid == GetCurrentProcessId())
        return false;
    const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return false;
    const bool eligible = SameBitness(process) && CompatibleToken(process);
    CloseHandle(process);
    if (!eligible)
        return false;
    const auto entry = attachments_.try_emplace(window, Attachment{nullptr, pid, thread}).first;
    return entry->second.pid == pid && entry->second.thread == thread;
}
#endif
void Session::AdoptStartup(HWND window) {
    const bool preparing =
        GetPropW(window, PendingShowProperty) == controller_ && GetPropW(window, RequestProperty) == controller_;
    if (!startupPid_ || (!Owns(window) && !preparing) || attachments_.contains(window))
        return;
    DWORD pid{};
    const auto thread = WindowThreadProcessId(window, &pid);
    if (thread && (pid == startupPid_ || startupPid_ == StartupDesktopTarget))
        attachments_.try_emplace(window, Attachment{nullptr, pid, thread});
}
Session::~Session() {
    RestoreForExit();
    for (const auto &[window, attachment] : attachments_) {
        (void)window;
        UnhookWindowsHookEx(attachment.hook);
    }
    for (const auto &[path, module] : modules_) {
        (void)path;
        FreeLibrary(module);
    }
}
bool Session::Owns(HWND window) const {
    return GetPropW(window, OwnerProperty) == controller_;
}
bool Session::Attachment::Matches(HWND window) const {
    DWORD reportedPid{};
    const auto reportedThread = GetWindowThreadProcessId(window, &reportedPid);
    if (reportedThread && reportedThread == thread && reportedPid == pid)
        return true;
    if (!IsClassicConsoleWindow(window))
        return false;
    // A console can report its current client here. Check the known renderer
    // thread directly so counting attachments doesn't need a system snapshot.
    const auto renderer = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, thread);
    if (!renderer) {
        const auto actualThread = WindowThreadProcessId(window, &reportedPid);
        return actualThread && actualThread == thread && reportedPid == pid;
    }
    const bool matches = GetProcessIdOfThread(renderer) == pid && IsWindowOnThread(window, thread);
    CloseHandle(renderer);
    return matches;
}
void Session::TrackOwnedDialogs() const {
    // One Qt parent can show multiple siblings before the next controller
    // event. Collect its GUI thread once per batch, including nested dialogs.
    for (const auto &[root, record] : attachments_) {
        const auto adapter = GetPropW(root, AdapterProperty);
        if (IsQtWidgetsAdapter(reinterpret_cast<UINT_PTR>(adapter))) {
            if (GetPropW(root, QtOwnedPendingProperty) != controller_ || !Owns(root) || !record.Matches(root) ||
                RemovePropW(root, QtOwnedPendingProperty) != controller_)
                continue;
            struct Batch {
                const Session *session;
                Attachment source;
                HANDLE adapter;
            } batch{this, record, adapter};
            EnumThreadWindows(
                record.thread,
                [](HWND window, LPARAM data) -> BOOL {
                    const auto &batch = *reinterpret_cast<Batch *>(data);
                    auto parent = GetWindow(window, GW_OWNER);
                    if (parent && batch.session->Owns(window) && batch.session->Owns(parent) &&
                        GetPropW(parent, AdapterProperty) == batch.adapter &&
                        GetPropW(window, AdapterProperty) == batch.adapter && batch.source.Matches(window) &&
                        batch.source.Matches(parent))
                        batch.session->attachments_.try_emplace(
                            window, Attachment{nullptr, batch.source.pid, batch.source.thread});
                    return TRUE;
                },
                reinterpret_cast<LPARAM>(&batch));
        }
        // WPF publishes its own modal chain, independent of the Qt batch flag.
        if (adapter != reinterpret_cast<HANDLE>(258))
            continue;
        HWND parent = root;
        while (auto child = static_cast<HWND>(GetPropW(parent, OwnedDialogProperty))) {
            if (attachments_.contains(child) || !Owns(parent) || !Owns(child) || GetWindow(child, GW_OWNER) != parent ||
                !record.Matches(parent) || !record.Matches(child) ||
                GetPropW(parent, AdapterProperty) != reinterpret_cast<HANDLE>(258) ||
                GetPropW(child, AdapterProperty) != reinterpret_cast<HANDLE>(258))
                break;
            attachments_.try_emplace(child, Attachment{nullptr, record.pid, record.thread});
            parent = child;
        }
    }
}
size_t Session::Count() const {
    TrackOwnedDialogs();
    // A destroyed window cannot send a detach acknowledgement. Release stale
    // bookkeeping while servicing event-driven count requests, without a timer.
    std::erase_if(attachments_, [this](const auto &item) {
        const bool stale = (!Owns(item.first) && GetPropW(item.first, RequestProperty) != controller_) ||
                           !item.second.Matches(item.first);
        if (stale && item.second.hook)
            UnhookWindowsHookEx(item.second.hook);
        return stale;
    });
    return std::count_if(attachments_.begin(), attachments_.end(),
                         [this](const auto &item) { return Owns(item.first); });
}

Result Session::Apply(HWND window, Adapter requested, UINT_PTR appearance, AttachTiming timing) {
#if defined(_M_X64)
    if (timing == AttachTiming::Visible && !Owns(window) &&
        (requested == Adapter{} || requested == Adapter::Automatic) && WindowClass(window, L"ApplicationFrameWindow")) {
        auto core = FrameContent(window);
        if (SettingsPair(core, window)) {
            auto outer = Inspect(window, true, false, timing);
            if (!outer.supported)
                return {false, outer.reason};
            if (GetPropW(window, OwnerProperty) || GetPropW(window, RequestProperty) ||
                GetPropW(core, OwnerProperty) || GetPropW(core, RequestProperty) || GetPropW(core, EmbeddedFrameProperty))
                return {false, L"设置标题正在由另一项请求处理。"};
            if (!SetPropW(core, EmbeddedFrameProperty, window))
                return {false, L"无法准备设置导航栏。"};
            auto result = ApplySingle(core, Adapter(UwpInsetAdapter), DefaultAppearance, timing, window);
            if (result.ok)
                result = ApplySingle(window, Adapter(ApplicationFrameAdapter), appearance, timing);
            if (!result.ok) {
                if (Owns(window))
                    Restore(window);
                Restore(core);
                if (!GetPropW(core, OwnerProperty) && GetPropW(core, EmbeddedFrameProperty) == window)
                    RemovePropW(core, EmbeddedFrameProperty);
            }
            return result;
        }
    }
#endif
    return ApplySingle(window, requested, appearance, timing);
}

Result Session::ApplySingle(HWND window, Adapter requested, UINT_PTR appearance, AttachTiming timing, HWND frame) {
    // An adapter may hold a cancellable subscription while its framework
    // creates the title. Ownership alone is not proof of a mounted layout.
    const auto waitingTitle = [window]() -> Result {
        if (GetPropW(window, AdapterProperty) == reinterpret_cast<HANDLE>(283) ||
            IsQtWidgetsAdapter(reinterpret_cast<UINT_PTR>(GetPropW(window, AdapterProperty))))
            return {false, OriginalTitlePendingReason(window, Adapter::Automatic), true, false, true};
        return {false, L"正在等待框架加载原标题布局，原按钮保持可用。", true, false, true};
    };
    if (Owns(window)) {
        if (IsOriginalTitlePending(window))
            return waitingTitle();
        return {true, L"该窗口已应用 macOS 标题栏。"};
    }
    // A startup callback reserves the HWND before probing any framework.
    // During that probe neither PendingShow nor Owner is necessarily set.
    // Never overwrite its selector or remove its result from the fallback.
    const auto preparingTitle = [this, window]() -> std::optional<Result> {
        const auto request = static_cast<HWND>(GetPropW(window, RequestProperty));
        if (!request || !IsWindow(request))
            return std::nullopt;
        if (request == controller_) {
            AdoptStartup(window);
            return Result{false, L"等待窗口显示前再次检查原标题布局。", true, false, true};
        }
        return Result{false, L"另一个控制器正在等待该窗口显示。"};
    };
    if (timing == AttachTiming::BeforeShow) {
        if (auto pending = preparingTitle())
            return *pending;
        // A disabled WPF owner has already subscribed to its modal's
        // SourceInitialized event on this dispatcher.
        const auto parent = GetWindow(window, GW_OWNER);
        if (parent && GetPropW(parent, AwaitingDialogProperty) == controller_ && Owns(parent) &&
            GetWindowThreadProcessId(window, nullptr) == GetWindowThreadProcessId(parent, nullptr))
            return {false, L"对话框正在准备原标题布局。", true, false, true};
    }
    if (appearance != DefaultAppearance && !ValidAppearance(appearance))
        return {false, L"初始外观参数无效。"};
    if (auto pending = GetPropW(window, PendingShowProperty);
        pending && pending == GetPropW(window, RequestProperty) && IsWindow(static_cast<HWND>(pending))) {
        if (pending != controller_)
            return {false, L"另一个控制器正在等待该窗口显示。"};
        if (timing == AttachTiming::BeforeShow)
            return {false, L"等待窗口显示前再次检查原标题布局。", true, false, true};
        const auto discarded = Restore(window);
        if (!discarded.ok)
            return discarded;
    }
    auto candidate = InspectWindow(window, true, false, timing, frame);
    if (!candidate.supported)
        return {false, candidate.reason};
    if (requested != static_cast<Adapter>(0))
        candidate.adapterMode = requested;
    if (GetPropW(window, OwnerProperty))
        return {false, L"该窗口由另一个控制器管理，请先在原控制器还原。"};
    if (auto stale = attachments_.find(window); stale != attachments_.end()) {
        UnhookWindowsHookEx(stale->second.hook);
        attachments_.erase(stale);
    }
    DWORD pid{};
    DWORD thread = WindowThreadProcessId(window, &pid);
    HMODULE module{};
    HOOKPROC procedure{};
    if (auto error = HookSource(pid, module, procedure))
        return {false, L"无法核验或加载同架构的线程 Hook DLL：" + ErrorText(error)};
    // Framework discovery may have run while the synchronous GUI callback
    // completed or reserved this window. Do not overwrite its request.
    if (timing == AttachTiming::BeforeShow) {
        if (Owns(window)) {
            AdoptStartup(window);
            if (IsOriginalTitlePending(window))
                return waitingTitle();
            return {true, L"窗口已在首次显示前完成接管。"};
        }
        if (auto pending = preparingTitle())
            return *pending;
        if (GetPropW(window, OwnerProperty))
            return {false, L"该窗口由另一个控制器管理，请先在原控制器还原。"};
    }
    RemovePropW(window, ResultProperty);
    if (!SetPropW(window, RequestProperty, controller_))
        return {false, L"无法创建窗口附加请求：" + ErrorText(GetLastError())};
    if (!SetPropW(window, AdapterProperty, reinterpret_cast<HANDLE>(candidate.adapterMode))) {
        DWORD error = GetLastError();
        RemovePropW(window, RequestProperty);
        return {false, L"无法设置窗口适配方式：" + ErrorText(error)};
    }
    const bool beforeShow = timing == AttachTiming::BeforeShow;
    const auto initial = (appearance + 1) | (beforeShow ? BeforeShowFlag : 0);
    if (!SetPropW(window, InitialAppearanceProperty, reinterpret_cast<HANDLE>(initial))) {
        const auto error = GetLastError();
        RemovePropW(window, RequestProperty);
        RemovePropW(window, AdapterProperty);
        return {false, L"无法设置初始外观：" + ErrorText(error)};
    }
    HHOOK hook = bootstrapOnly_ ? nullptr : SetWindowsHookExW(WH_CALLWNDPROC, procedure, module, thread);
    if (!hook) {
        DWORD error = bootstrapOnly_ ? ERROR_MOD_NOT_FOUND : GetLastError();
        if (error != ERROR_MOD_NOT_FOUND) {
            RemovePropW(window, InitialAppearanceProperty);
            RemovePropW(window, RequestProperty);
            RemovePropW(window, AdapterProperty);
            return {false, L"安装线程 Hook 失败：" + ErrorText(error)};
        }
    }
    attachments_[window] = {hook, pid, thread};
    DWORD_PTR ignored{};
    DWORD bootstrapError{};
    auto sendApply = [&]() {
        if (hook)
            return SendMessageTimeoutW(window, ApplyMessage(), reinterpret_cast<WPARAM>(controller_), Version,
                                       SMTO_ABORTIFHUNG | SMTO_BLOCK, beforeShow ? 250 : 2000, &ignored) != 0;
        bootstrapError = Bootstrap(window, controller_, module, beforeShow ? 250 : 2000);
        return bootstrapError == ERROR_SUCCESS;
    };
    const bool delivered = sendApply();
    const auto confirmation = reinterpret_cast<ULONG_PTR>(GetPropW(window, ResultProperty));
    const bool shownPrepared =
        beforeShow && Owns(window) && (confirmation == ERROR_SUCCESS + 1 || confirmation == AppearanceIncomplete + 1);
    if (!delivered && !shownPrepared) {
        if (bootstrapError && bootstrapError != ERROR_TIMEOUT) {
            RemovePropW(window, InitialAppearanceProperty);
            RemovePropW(window, RequestProperty);
            if (!Owns(window)) {
                RemovePropW(window, AdapterProperty);
                attachments_.erase(window);
            }
            return {false, L"进程内线程引导失败：" + ErrorText(bootstrapError)};
        }
        if (beforeShow) {
            // Withdraw our request before a late callback can commit it. Count()
            // can drop an unowned entry immediately, so release its selector here.
            if (GetPropW(window, RequestProperty) == controller_) {
                RemovePropW(window, RequestProperty);
                if (!GetPropW(window, RequestProperty)) {
                    RemovePropW(window, InitialAppearanceProperty);
                    RemovePropW(window, ResultProperty);
                    if (!GetPropW(window, OwnerProperty) &&
                        GetPropW(window, AdapterProperty) == reinterpret_cast<HANDLE>(candidate.adapterMode))
                        RemovePropW(window, AdapterProperty);
                }
            }
            if (hook && UnhookWindowsHookEx(hook))
                attachments_.at(window).hook = nullptr;
            return {false, L"窗口未在显示前确认接管。"};
        }
        // A timed-out sent message may still execute later. Keep its hook and
        // ownership record until restore/shutdown; the target also watches us.
        return {false, L"目标未在 2 秒内响应；可能稍后生效，可点击还原或关闭控制器恢复。"};
    }
    const auto result = reinterpret_cast<ULONG_PTR>(RemovePropW(window, ResultProperty));
    const bool pending = result == TitlePreparationPending + 1;
    if (pending) {
        if (hook && UnhookWindowsHookEx(hook))
            attachments_.at(window).hook = nullptr;
        // The target now owns cleanup of the request, including when the
        // show message arrived before this acknowledgement was read.
        if (GetPropW(window, PendingShowProperty) == controller_)
            return {false, L"等待窗口显示前再次检查原标题布局。", true, false, true};
        hook = attachments_.at(window).hook;
    } else {
        RemovePropW(window, RequestProperty);
        RemovePropW(window, InitialAppearanceProperty);
    }
    DWORD_PTR acknowledgement{};
    const bool appearanceAccepted = result != AppearanceIncomplete + 1 && (!pending || appearance == DefaultAppearance);
    if ((result == ERROR_SUCCESS + 1 || result == AppearanceIncomplete + 1 || pending) && Owns(window) &&
        (IsOriginalTitlePending(window) ||
         (Send(window, QueryMessage(), 0, 0, &acknowledgement) && acknowledgement == Acknowledged))) {
        // The window now owns the lease. Release the bootstrap hook so it
        // cannot intercept unrelated target-thread messages.
        if (hook && UnhookWindowsHookEx(hook))
            attachments_.at(window).hook = nullptr;
        if (acknowledgement != Acknowledged || IsOriginalTitlePending(window))
            return waitingTitle();
        return {true, L"已在原标题栏布局中应用窗口按钮。", appearanceAccepted};
    }
    if (Owns(window))
        return {false, L"已附加，但目标未确认状态。可点击还原或关闭控制器恢复。"};
    UnhookWindowsHookEx(hook);
    RemovePropW(window, AdapterProperty);
    attachments_.erase(window);
    if (result == ERROR_NOT_SUPPORTED + 1 || pending)
        return {false, L"当前窗口没有受支持的原标题栏布局，已保留原按钮。", true, true};
    return {false, result > 1 ? L"目标适配失败：" + ErrorText(static_cast<DWORD>(result - 1))
                              : L"目标未确认附加。可能是自绘标题栏、进程保护或系统 Hook 限制。"};
}

Result Session::Restore(HWND window) {
    if (GetPropW(window, OwnedDialogProperty) || GetPropW(window, QtOwnedPendingProperty))
        TrackOwnedDialogs();
    auto item = attachments_.find(window);
    if (item != attachments_.end() && !item->second.Matches(window)) {
        if (item->second.hook)
            UnhookWindowsHookEx(item->second.hook);
        attachments_.erase(item);
        return {true, L"原窗口已销毁，已释放其会话记录。"};
    }
    if (GetPropW(window, RequestProperty) == controller_) {
        RemovePropW(window, RequestProperty);
        RemovePropW(window, InitialAppearanceProperty);
    }
    if (GetPropW(window, PendingShowProperty) == controller_) {
        DWORD_PTR ignored{};
        Send(window, DetachMessage(), reinterpret_cast<WPARAM>(controller_), 0, &ignored);
    }
    if (item == attachments_.end() && !Owns(window))
        return {true, L"该窗口无需还原。"};
    if (Owns(window)) {
        const auto lease = GetPropW(window, OwnerLeaseProperty);
        const auto owner = reinterpret_cast<WPARAM>(controller_);
        const auto identity = reinterpret_cast<LPARAM>(lease);
        DWORD_PTR result{};
        // A nested command cannot finish while this thread repeatedly calls
        // it. Give a busy target one request tied to this attachment instead.
        const bool sent = Send(window, DetachMessage(), owner, identity, &result);
        if (Owns(window)) {
            // Keep the request with the target when it cannot be handled synchronously.
            // A delayed request applies only to the lease that issued it.
            if ((!sent || result == TransitionBusy) && lease && GetPropW(window, OwnerLeaseProperty) == lease &&
                PostMessageW(window, QueuedDetachMessage(), owner, identity)) {
                if (item != attachments_.end())
                    item->second.queuedLease = lease;
                return {false, L"还原请求已排队，目标窗口结束当前操作后将继续。"};
            }
            return {false, L"目标暂时未响应还原，恢复响应后可重试。"};
        }
    }
    if (item != attachments_.end()) {
        UnhookWindowsHookEx(item->second.hook);
        attachments_.erase(item);
    }
    if (!GetPropW(window, OwnerProperty))
        RemovePropW(window, AdapterProperty);
    return {true, L"已恢复原生标题栏。"};
}
bool Session::RestoreBatch(bool exiting) {
    StopStartup();
    TrackOwnedDialogs();
    std::vector<HWND> windows;
    for (const auto &[window, attachment] : attachments_) {
        (void)attachment;
        windows.push_back(window);
    }
    // Only the exact registration that accepted the post can finish on
    // its own. The adapter also observes the owner HWND and process exit.
    auto handedOff = [this, exiting](HWND window) {
        if (!exiting)
            return false;
        auto item = attachments_.find(window);
        return item != attachments_.end() && item->second.queuedLease && item->second.Matches(window) && Owns(window) &&
               GetPropW(window, OwnerLeaseProperty) == item->second.queuedLease;
    };
    bool success = true;
    for (HWND window : windows) {
        if (handedOff(window))
            continue;
        if (!Restore(window).ok && !handedOff(window))
            success = false;
    }
    return success;
}
bool Session::RestoreForExit() {
    return RestoreBatch(true);
}
Result Session::RestoreAll() {
    const bool success = RestoreBatch(false);
    return {success, success ? L"所有窗口已还原。" : L"部分窗口的还原尚未确认。"};
}
} // namespace styler
