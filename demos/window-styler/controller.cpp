#include "folder-registration.h"
#include "session.h"
#include "adapter-registry.h"
#include "host-client.h"
#include "files-alert.h"
#include "startup-hook.h"
#include "inline.h"
#include "outer-title.h"
#include "controller-settings.h"
#include "auto-manage.h"
#include "deferred-window-events.h"
#include "dwm-presentation.h"
#include <dwmapi.h>
#include "adapter-window-role.h"
#include "window-rules.h"
#include "frontend-protocol.h"
#include <set>
#include <string_view>
#include <map>
#include <commctrl.h>
#include <uxtheme.h>
#include <shellapi.h>
#include <windowsx.h>
#include <memory>
#include <new>
#include <array>
#include <filesystem>
#include <cmath>
#include <objbase.h>

namespace {
constexpr int IdList = 100, IdRefresh = 102, IdApply = 103, IdRestore = 104, IdRestoreAll = 105, IdAuto = 108,
              IdStartup = 109;
constexpr int IdNav = 200, IdRuleSelect = 210, IdRuleEnabled = 211, IdTheme = 212, IdBackdrop = 213, IdCorner = 214,
              IdRuleKind = 215, IdRulePattern = 216, IdAddRule = 217, IdDeleteRule = 218;
constexpr UINT WindowEventMessage = WM_APP + 23;
constexpr int IdShow = 120, IdExit = 123;
constexpr UINT TrayMessage = WM_APP + 21;
constexpr UINT DiscoverMessage = WM_APP + 22;
constexpr UINT FolderMessage = WM_APP + 25;
constexpr UINT_PTR FolderTimer = 6;
#ifdef STYLER_QT_FRONTEND
constexpr UINT FrontendExitedMessage = WM_APP + 24;
enum class FrontendChild {
    None,
    Interface,
    StartupAlert
};
#endif
constexpr wchar_t PrimaryProperty[] = L"Macdows.WindowChanger.Primary.v3";
struct AttemptTrace {
    unsigned sequence{};
    HWND window{}, owner{}, ownerParent{};
    DWORD pid{}, style{}, exStyle{};
    unsigned source{};
    DWORD preflightUs{};
    bool ownedBefore{}, knownBefore{}, accepted{}, ownedAtApply{}, sessionApplyCalled{};
    wchar_t className[96]{};
};
struct App {
    styler::outer::Frames frames;
    HWND window{}, list{}, automatic{}, startup{}, frontend{};
    std::map<HWND, DWORD> createdWhileWatching;
    // One pass at startup/resume. A pre-existing frame can bypass both
    // WM_SHOWWINDOW and WM_WINDOWPOSCHANGING with SWP_NOSENDCHANGING.
    std::map<HWND, DWORD> hiddenAtEnable;
    bool collectHidden{};
#ifdef STYLER_QT_FRONTEND
    HANDLE frontendProcess{}, frontendWait{};
    FrontendChild frontendChild{FrontendChild::None};
    bool frontendLinked{}, nativeStartupAlert{}, startupAlertDisabledOwner{};
#endif
    DWORD frontendPid{};
    std::array<HWND, 4> buttons{}, navigation{};
    HWND ruleSelector{}, ruleEnabled{}, theme{}, backdrop{}, corner{}, ruleKind{}, rulePattern{}, addRule{},
        deleteRule{};
    HWINEVENTHOOK lifecycle{};
    // Exact notifications only. Neither focus nor pointer activity triggers discovery.
    std::array<HWINEVENTHOOK, 3> reveals{};
    WORD discoveryGeneration{};
    styler::DeferredWindowEvents waits;
    std::vector<styler::settings::WindowRule> rules;
    std::map<HWND, styler::Candidate> known;
    std::set<HWND> pending;
    styler::FolderRegistration folders;
    unsigned folderRequests{}, folderPass{};
    struct DesktopHint {
        DWORD pid, thread;
        ULONGLONG folderBirth{};
        bool systemReveal{};
    };
    std::map<HWND, DesktopHint> desktopHints;
    size_t currentRule{};
    int page{};
    enum class Discovery {
        Idle,
        Timer,
        Posted
    };
    Discovery discovery{};
    bool fullDiscovery{true}, rulesDirty{};
    size_t managedCount{}, nextPrune{64};
    HFONT body{}, heading{}, detailFont{};
    HICON icon{};
    UINT dpi{96};
    std::unique_ptr<styler::GuardedSession> session;
    styler::settings::Scope scope;
    styler::AutoManageQueue queue;
    std::vector<styler::Candidate> candidates;
    styler::settings::StartupStatus startupStatus;
    std::wstring executable, instanceProperty, status{L"准备就绪"};
    DWORD scopePid{}, lastSettingsError{}, startupWatchError{};
    bool scopeNewTestTitle{};
    bool verifyStartup{}, desktopStartup{}, startupWatchReady{}, dwmOnly{};
    unsigned trayAdds{}, autoAttempts{}, autoAccepted{}, eventCallbacks{}, eventMessages{};
    unsigned hiddenAttempts{}, hiddenAccepted{};
    unsigned desktopTransitions{}, desktopCreations{};
    std::unique_ptr<std::array<AttemptTrace, 32>> attemptTrace;
    bool manageAll{true}, tray{}, background{}, paused{}, exiting{}, scanning{}, explorerMessages{};
    int selected{-1};
    ULONGLONG lastRefresh{};
    int Scale(int n) const {
        return MulDiv(n, static_cast<int>(dpi), 96);
    }
} app;
bool Managed(HWND w) {
    return app.session->Owns(w) || app.frames.owns(w);
}
std::wstring RestoreWindow(HWND w) {
    if (app.frames.remove(w) && !app.session->Owns(w))
        return L"已撤销外围标题框。";
    return app.session->Restore(w).message;
}
AttemptTrace *FindAttemptTrace(unsigned sequence) {
    if (!sequence || !app.attemptTrace)
        return nullptr;
    auto &record = (*app.attemptTrace)[(sequence - 1) % app.attemptTrace->size()];
    return record.sequence == sequence ? &record : nullptr;
}
unsigned TraceAttempt(HWND window, DWORD pid, unsigned source, bool owned, bool known) {
    if (app.scope.testId.empty())
        return 0;
    const auto error = GetLastError();
    if (!app.attemptTrace)
        app.attemptTrace.reset(new (std::nothrow) std::array<AttemptTrace, 32>{});
    if (!app.attemptTrace) {
        SetLastError(error);
        return 0;
    }
    auto &record = (*app.attemptTrace)[(app.autoAttempts - 1) % app.attemptTrace->size()];
    record = {};
    record.sequence = app.autoAttempts;
    record.window = window;
    record.pid = pid;
    record.source = source;
    record.ownedBefore = owned;
    record.knownBefore = known;
    record.owner = static_cast<HWND>(GetPropW(window, styler::OwnerProperty));
    if (record.owner)
        record.ownerParent = static_cast<HWND>(GetPropW(record.owner, styler::HostParentProperty));
    record.style = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_STYLE));
    record.exStyle = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_EXSTYLE));
    GetClassNameW(window, record.className, static_cast<int>(std::size(record.className)));
    SetLastError(error);
    return record.sequence;
}
void CompleteAttemptTrace(unsigned sequence, bool accepted) {
    if (auto record = FindAttemptTrace(sequence))
        record->accepted = accepted;
}
UINT ShowMessage() {
    return RegisterWindowMessageW(L"Macdows.WindowChanger.Show.v3");
}
UINT TaskbarMessage() {
    return RegisterWindowMessageW(L"TaskbarCreated");
}
UINT TestMessage() {
    return RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
}

bool WatchDesktopStartup();
void Refresh();
void Layout();
void ManageWindows();
void PublishFrontend();
#ifdef STYLER_QT_FRONTEND
void LaunchFrontend();
#endif
void LoadRuleEditor();
void RulesChanged();
void ScheduleDiscovery(bool presenting = false) {
    if (!app.window || (!app.manageAll && !app.rulesDirty) || app.discovery == App::Discovery::Posted)
        return;
    // A foreground notification can arm the debounce just before the
    // restore/show notification. Promote that timer without posting twice.
    if (presenting && PostMessageW(app.window, DiscoverMessage, 0, 0)) {
        if (app.discovery == App::Discovery::Timer)
            KillTimer(app.window, 4);
        app.discovery = App::Discovery::Posted;
        return;
    }
    if (app.discovery == App::Discovery::Idle && SetTimer(app.window, 4, 120, nullptr))
        app.discovery = App::Discovery::Timer;
}
void CALLBACK WindowEvent(HWINEVENTHOOK hook, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (!app.manageAll || !app.window || !window || object != OBJID_WINDOW || child != CHILDID_SELF)
        return;
    ++app.eventCallbacks;
    if (hook != app.lifecycle) {
        if (!app.waits.Waiting(window, event, hook))
            return;
    } else if (!app.known.contains(window) && !app.waits.Waiting(window, EVENT_OBJECT_NAMECHANGE) &&
               !app.createdWhileWatching.contains(window) && !styler::IsDesktopTopLevelWindow(window))
        return;
    PostMessageW(app.window, WindowEventMessage, MAKEWPARAM(event, app.discoveryGeneration),
                 reinterpret_cast<LPARAM>(window));
}
// Window messages cannot authenticate a sender. Treat the hint only as a
// reason to re-check a registered, visible, same-user desktop frame. In
// particular, this route cannot name an elevated or UIAccess target.
bool StandardDesktopToken(HANDLE token) {
    DWORD size{}, appContainer{}, uiAccess{};
    TOKEN_ELEVATION elevation{};
    alignas(TOKEN_MANDATORY_LABEL) BYTE label[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE]{};
    alignas(TOKEN_USER) BYTE own[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]{}, other[sizeof(own)]{};
    if (!GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size) ||
        elevation.TokenIsElevated ||
        !GetTokenInformation(token, TokenIsAppContainer, &appContainer, sizeof(appContainer), &size) || appContainer ||
        !GetTokenInformation(token, TokenUIAccess, &uiAccess, sizeof(uiAccess), &size) || uiAccess ||
        !GetTokenInformation(token, TokenIntegrityLevel, label, sizeof(label), &size) ||
        !GetTokenInformation(token, TokenUser, other, sizeof(other), &size) ||
        !GetTokenInformation(GetCurrentProcessToken(), TokenUser, own, sizeof(own), &size))
        return false;
    const auto sid = reinterpret_cast<TOKEN_MANDATORY_LABEL *>(label)->Label.Sid;
    if (!IsValidSid(sid) || !*GetSidSubAuthorityCount(sid))
        return false;
    const auto level = *GetSidSubAuthority(sid, *GetSidSubAuthorityCount(sid) - 1);
    return level >= SECURITY_MANDATORY_MEDIUM_RID && level < SECURITY_MANDATORY_HIGH_RID &&
           EqualSid(reinterpret_cast<TOKEN_USER *>(own)->User.Sid, reinterpret_cast<TOKEN_USER *>(other)->User.Sid);
}
// Only the Explorer process in the Windows directory can supply a folder
// registration. This does not change ordinary selection for other hosts.
ULONGLONG FolderBirth(HANDLE process) {
    FILETIME created{}, end{}, kernel{}, user{};
    wchar_t path[MAX_PATH]{}, system[MAX_PATH]{};
    DWORD length = ARRAYSIZE(path);
    const auto size = GetWindowsDirectoryW(system, ARRAYSIZE(system));
    if (!size || size >= ARRAYSIZE(system) || wcscat_s(system, L"\\explorer.exe") ||
        !QueryFullProcessImageNameW(process, 0, path, &length) || _wcsicmp(system, path) ||
        !GetProcessTimes(process, &created, &end, &kernel, &user))
        return 0;
    return (ULONGLONG(created.dwHighDateTime) << 32) | created.dwLowDateTime;
}
unsigned CollectFolders() {
    // A registration can precede publication of its dispatch object.
    // Match the actual folder frames only, without querying unrelated apps,
    // folder paths or the contents of any tab.
    if (!app.manageAll || !app.folders.Active() || !app.session || app.exiting) return 0;
    unsigned added{};
    for (auto cls : {L"CabinetWClass", L"ExploreWClass"}) {
        for (HWND window{}; (window = FindWindowExW(nullptr, window, cls, nullptr));) {
            DWORD pid{};
            const DWORD thread = GetWindowThreadProcessId(window, &pid);
            if (!thread || !pid || app.pending.contains(window) || !IsWindowVisible(window) ||
                IsIconic(window) || app.session->Owns(window) || app.frames.owns(window) ||
                !FindWindowExW(window, nullptr, L"ShellTabWindowClass", nullptr))
                continue;
            const auto known = app.known.find(window);
            if (known != app.known.end() && known->second.pid == pid) continue;
            const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!process) continue;
            const auto birth = FolderBirth(process);
            CloseHandle(process);
            if (!birth) continue;
            app.desktopHints.insert_or_assign(window, App::DesktopHint{pid, thread, birth});
            app.pending.insert(window);
            ++added;
        }
    }
    if (added) ScheduleDiscovery(true);
    return added;
}
// Registration can precede both visibility and creation of the tab host.
// Coalesce a burst, consume one request per new frame, then stop. Tabs in
// existing windows and abandoned registrations expire after the last pass.
void ScheduleFolders() {
    constexpr UINT delays[]{250, 500, 1000, 2000};
    if (app.folderRequests && app.folderPass < ARRAYSIZE(delays) &&
        SetTimer(app.window, FolderTimer, delays[app.folderPass], nullptr)) {
        ++app.folderPass;
        return;
    }
    app.folderPass = app.folderRequests = 0;
}
void StopFolders() {
    KillTimer(app.window, FolderTimer);
    app.folderPass = app.folderRequests = 0;
    app.folders.Stop();
}
bool DesktopFrameMatches(HWND frame, const App::DesktopHint &hint) {
    DWORD pid{};
    return hint.thread && hint.pid && hint.pid != GetCurrentProcessId() && hint.pid != app.frontendPid &&
           GetWindowThreadProcessId(frame, &pid) == hint.thread && pid == hint.pid &&
           (hint.folderBirth ? FindWindowExW(frame, nullptr, L"ShellTabWindowClass", nullptr) != nullptr :
                               hint.systemReveal || GetPropW(frame, styler::presentation::sentKey) == app.window) &&
           styler::IsDesktopTopLevelWindow(frame) && IsWindowVisible(frame) && !IsIconic(frame);
}
bool StandardDesktopFrame(HWND frame, const App::DesktopHint &hint) {
    DWORD session{}, ownSession{};
    if (!DesktopFrameMatches(frame, hint) ||
        !ProcessIdToSessionId(hint.pid, &session) || !ProcessIdToSessionId(GetCurrentProcessId(), &ownSession) ||
        session != ownSession)
        return false;
    const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, hint.pid);
    if (!process)
        return false;
    HANDLE token{};
    const bool valid = (!hint.folderBirth || FolderBirth(process) == hint.folderBirth) &&
                       OpenProcessToken(process, TOKEN_QUERY, &token) && StandardDesktopToken(token) &&
                       DesktopFrameMatches(frame, hint);
    if (token)
        CloseHandle(token);
    CloseHandle(process);
    return valid;
}
// A process that does not link the DWM client has no way to publish its
// first frame. Listen outside the process and feed the same guarded queue.
// Do not run inspection or a synchronous layout handshake in the callback.
constexpr DWORD RevealEvents[]{EVENT_OBJECT_SHOW, EVENT_OBJECT_UNCLOAKED, EVENT_SYSTEM_MINIMIZEEND};
void CALLBACK DesktopReveal(HWINEVENTHOOK hook, DWORD event, HWND frame, LONG object, LONG child, DWORD, DWORD) {
    if (!app.manageAll || app.exiting || !app.window || !app.session || !frame ||
        object != OBJID_WINDOW || child != CHILDID_SELF || !styler::IsDesktopTopLevelWindow(frame))
        return;
    if (event == EVENT_OBJECT_LOCATIONCHANGE || event == EVENT_OBJECT_NAMECHANGE) {
        if (!app.waits.Waiting(frame, event, hook)) return;
        RECT bounds{};
        if (event == EVENT_OBJECT_LOCATIONCHANGE && GetWindowRect(frame, &bounds) && IsRectEmpty(&bounds)) return;
        if (event == EVENT_OBJECT_NAMECHANGE && !GetWindowTextLengthW(frame)) return;
        app.waits.Forget(frame);
    } else if (std::find(app.reveals.begin(), app.reveals.end(), hook) == app.reveals.end())
        return;
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(frame, &pid);
    if (!thread || !pid || pid == GetCurrentProcessId() || pid == app.frontendPid ||
        (app.scopePid && app.scopePid != pid) || !IsWindowVisible(frame) || IsIconic(frame) ||
        app.pending.contains(frame) || app.desktopHints.size() >= 128 || Managed(frame))
        return;
    const auto style = GetWindowLongW(frame, GWL_STYLE), ex = GetWindowLongW(frame, GWL_EXSTYLE);
    if ((style & WS_CHILD) || ((ex & WS_EX_NOACTIVATE) && !(ex & WS_EX_APPWINDOW) &&
        !(style & (WS_CAPTION | WS_SYSMENU | WS_THICKFRAME)) &&
        (!(ex & WS_EX_LAYERED) || (ex & WS_EX_TRANSPARENT))))
        return;
    // Only this callback can set systemReveal. Window messages still require
    // the publishing host's property. Both routes revalidate user and HWND.
    app.desktopHints.insert_or_assign(frame, App::DesktopHint{pid, thread, 0, true});
    app.pending.insert(frame);
    ScheduleDiscovery(true);
}
void WatchReveals(bool enable) {
    static_assert(ARRAYSIZE(RevealEvents) == std::tuple_size_v<decltype(app.reveals)>);
    for (size_t i = 0; i < app.reveals.size(); ++i) {
        auto &hook = app.reveals[i];
        if (enable && !hook) {
            hook = SetWinEventHook(RevealEvents[i], RevealEvents[i], nullptr, DesktopReveal,
                                   app.scopePid, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
            if (!hook) app.status = L"部分窗口显示通知不可用，可从托盘检查未接管窗口";
        } else if (!enable && hook) {
            UnhookWinEvent(hook);
            hook = nullptr;
        }
    }
}
// A zero-sized proxy may acquire its first layout after SHOW. A layered
// frame may also receive its title after the original layout was declined.
// Wait only for the missing fact, never for mouse input or a focus event.
void AwaitDesktopLayout(HWND frame, DWORD pid) {
    if (!app.dwmOnly || !app.manageAll || app.exiting || !IsWindowVisible(frame) ||
        IsIconic(frame) || Managed(frame) || IsHungAppWindow(frame)) return;
    RECT bounds{};
    if (!GetWindowRect(frame, &bounds)) return;
    const auto event = IsRectEmpty(&bounds) ? EVENT_OBJECT_LOCATIONCHANGE : EVENT_OBJECT_NAMECHANGE;
    if (event == EVENT_OBJECT_NAMECHANGE &&
        (!styler::HasOuterTitleStyle(GetWindowLongW(frame, GWL_STYLE), GetWindowLongW(frame, GWL_EXSTYLE)) ||
         GetWindowTextLengthW(frame))) return;
    const App::DesktopHint hint{pid, GetWindowThreadProcessId(frame, nullptr), 0, true};
    if (!StandardDesktopFrame(frame, hint) || app.waits.Count() >= 128 ||
        !app.waits.Await(frame, pid, event, DesktopReveal)) return;
    // Re-read after subscribing in case the transition raced registration.
    if ((event == EVENT_OBJECT_LOCATIONCHANGE && GetWindowRect(frame, &bounds) && !IsRectEmpty(&bounds)) ||
        (event == EVENT_OBJECT_NAMECHANGE && GetWindowTextLengthW(frame))) {
        app.waits.Forget(frame);
        app.desktopHints.insert_or_assign(frame, hint);
        app.pending.insert(frame);
    }
}
void UpdateDiscoveryEvents(bool enable) {
    if (app.dwmOnly) {
        using namespace styler::presentation;
        WatchReveals(enable);
        const auto hint = DesktopMessage();
        if (enable) {
            if (hint && ChangeWindowMessageFilterEx(app.window, hint, MSGFLT_ALLOW, nullptr) &&
                !SetPropW(app.window, desktopKey, app.window))
                ChangeWindowMessageFilterEx(app.window, hint, MSGFLT_RESET, nullptr);
            SetPropW(app.window, readyKey, app.window);
            if (app.scope.testId.empty() && GetShellWindow())
                app.folders.Start(app.window, FolderMessage, app.discoveryGeneration);
        } else {
            StopFolders();
            RemovePropW(app.window, readyKey);
            RemovePropW(app.window, desktopKey);
            if (hint)
                ChangeWindowMessageFilterEx(app.window, hint, MSGFLT_RESET, nullptr);
            app.desktopHints.clear();
        }
    }
    app.collectHidden = enable && WatchDesktopStartup();
    app.hiddenAtEnable.clear();
    if (enable) {
        // The desktop bridge handles presentation synchronously. Only creation
        // needs a fallback for windows where Windows cannot deliver in context.
        // Keep the lifecycle range confined to an explicitly scoped fixture.
        if (!app.dwmOnly && !app.lifecycle && (WatchDesktopStartup() || app.scopePid)) {
            const DWORD last = app.scopePid ? EVENT_OBJECT_HIDE : EVENT_OBJECT_CREATE;
            app.lifecycle = SetWinEventHook(EVENT_OBJECT_CREATE, last, nullptr, WindowEvent, app.scopePid, 0,
                                            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        }
        return;
    }
    if (app.lifecycle) {
        UnhookWinEvent(app.lifecycle);
        app.lifecycle = nullptr;
    }
    app.waits.Clear();
    app.createdWhileWatching.clear();
    app.queue.Reset();
    app.pending.clear();
    KillTimer(app.window, 4);
    KillTimer(app.window, 5);
    app.discovery = App::Discovery::Idle;
    // Ignore queued events across pause/resume without pumping unrelated
    // synchronous messages while the controller is changing state.
    ++app.discoveryGeneration;
}
void UpdateState() {
    if (!app.window || !app.session)
        return;
    SetPropW(app.window, L"Macdows.WindowStyler.ManagedCount.v2", reinterpret_cast<HANDLE>(app.managedCount));
    SetPropW(app.window, L"Macdows.WindowStyler.AutoManage.v2",
             reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(app.manageAll)));
    Button_SetCheck(app.automatic, app.manageAll ? BST_CHECKED : BST_UNCHECKED);
    Button_SetCheck(app.startup, app.startupStatus.enabled ? BST_CHECKED : BST_UNCHECKED);
    InvalidateRect(app.window, nullptr, FALSE);
    PublishFrontend();
}
HICON MakeIcon(int size) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void *bits{};
    auto bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    std::vector<BYTE> maskBits(static_cast<size_t>((size + 15) / 16 * 2) * size, 0);
    auto mask = CreateBitmap(size, size, 1, 1, maskBits.data());
    if (!bitmap || !mask) {
        if (bitmap)
            DeleteObject(bitmap);
        if (mask)
            DeleteObject(mask);
        return nullptr;
    }
    auto pixels = static_cast<DWORD *>(bits);
    constexpr DWORD colors[]{0xff5f57, 0xffbd2e, 0x28c840};
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            DWORD pixel{};
            for (int i = 0; i < 3; ++i) {
                auto cx = size * (0.2 + i * 0.3), cy = size * 0.5, r = size * 0.13;
                auto distance = std::sqrt((x + 0.5 - cx) * (x + 0.5 - cx) + (y + 0.5 - cy) * (y + 0.5 - cy));
                auto alpha = static_cast<DWORD>(255 * std::clamp(r + 0.5 - distance, 0.0, 1.0));
                if (alpha) {
                    auto c = colors[i];
                    pixel = (alpha << 24) | ((((c >> 16) & 255) * alpha / 255) << 16) |
                            ((((c >> 8) & 255) * alpha / 255) << 8) | ((c & 255) * alpha / 255);
                }
            }
            pixels[y * size + x] = pixel;
        }
    ICONINFO icon{TRUE, 0, 0, mask, bitmap};
    auto result = CreateIconIndirect(&icon);
    DeleteObject(mask);
    DeleteObject(bitmap);
    return result;
}
bool AddTray() {
    NOTIFYICONDATAW data{sizeof(data)};
    data.hWnd = app.window;
    data.uID = 1;
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    data.uCallbackMessage = TrayMessage;
    data.hIcon = app.icon;
    wcscpy_s(data.szTip, L"macdowsOS WindowChanger");
    app.tray = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;
    if (!app.tray)
        app.tray = Shell_NotifyIconW(NIM_MODIFY, &data) != FALSE;
    if (app.tray) {
        data.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &data);
        ++app.trayAdds;
    }
    return app.tray;
}
void RemoveTray() {
    if (app.tray) {
        NOTIFYICONDATAW data{sizeof(data)};
        data.hWnd = app.window;
        data.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &data);
        app.tray = false;
    }
}
// Refresh the existing records on demand. There is no desktop destroy
// subscription, and a recycled HWND may belong to another process.
void ReconcileKnown() {
    if ((!app.dwmOnly && !WatchDesktopStartup()) || !app.session || app.scanning)
        return;
    app.waits.ForgetRetired();
    std::erase_if(app.known, [](const auto &item) {
        DWORD pid{};
        GetWindowThreadProcessId(item.first, &pid);
        if (pid && pid == item.second.pid)
            return false;
        app.queue.Forget(reinterpret_cast<uintptr_t>(item.first));
        return true;
    });
    app.nextPrune = app.known.size() + 64;
    app.managedCount = app.session->Count() + app.frames.count();
    SetPropW(app.window, L"Macdows.WindowStyler.ManagedCount.v2", reinterpret_cast<HANDLE>(app.managedCount));
}
void ShowMain() {
    ReconcileKnown();
#ifdef STYLER_QT_FRONTEND
    LaunchFrontend();
#else
    ShowWindow(app.window, IsIconic(app.window) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(app.window);
    Refresh();
#endif
}
void HideMain() {
    if (!app.tray && !AddTray()) {
        app.status = L"托盘不可用，窗口保持显示";
        ShowMain();
        return;
    }
    ShowWindow(app.window, SW_HIDE);
}
bool WatchDesktopStartup() {
    return !app.dwmOnly && (app.desktopStartup || app.scope.testId.empty());
}
void UpdateStartupWatch() {
#if defined(STYLER_ULTRA_TOOLBARS)
    const auto hadAutomaticTools = GetPropW(app.window, styler::AutomaticDialogsProperty);
#endif
    RemovePropW(app.window, styler::AutomaticDialogsProperty);
    const bool desktopWatch = WatchDesktopStartup();
    if (!app.verifyStartup && !desktopWatch)
        return;
    if (app.manageAll) {
        const auto target = desktopWatch ? styler::StartupDesktopTarget : app.scopePid;
        if (SetPropW(app.window, styler::StartupTargetProperty,
                     reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(target))))
            app.startupWatchError = app.session->StartStartupWatch(target, styler::settings::EncodeRules(app.rules));
        else {
            const auto error = GetLastError();
            app.startupWatchError = error ? error : ERROR_GEN_FAILURE;
        }
        app.startupWatchReady = app.startupWatchError == ERROR_SUCCESS;
        // Only authorize local owned layouts when no rule requires a separate
        // window decision. Otherwise keep the normal per-window rule path.
        if (desktopWatch && !app.rules.empty() && std::all_of(app.rules.begin(), app.rules.end(), [](const auto &rule) {
                return rule.inject && !rule.appearance.Packed();
            }))
            SetPropW(app.window, styler::AutomaticDialogsProperty, app.window);
    } else {
        RemovePropW(app.window, styler::StartupTargetProperty);
        app.session->StopStartup();
        app.startupWatchReady = false;
        app.startupWatchError = ERROR_SUCCESS;
    }
#if defined(STYLER_ULTRA_TOOLBARS)
    // Only on revocation. Dormant managers can have no floating HWND to
    // restore, and a hidden dock owner need not be in the visible list.
    if (hadAutomaticTools && !GetPropW(app.window, styler::AutomaticDialogsProperty))
        EnumWindows(
            [](HWND window, LPARAM value) -> BOOL {
                const auto controller = reinterpret_cast<HWND>(value);
                if (GetPropW(window, L"Macdows.WindowStyler.Forms.Tools.v1") == controller) {
                    const auto cancel = RegisterWindowMessageW(L"Macdows.WindowStyler.Forms.StopTools.v1");
                    if (cancel)
                        PostMessageW(window, cancel, static_cast<WPARAM>(value), 0);
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(app.window));
#endif
}
void SetAutomatic(bool enabled, bool save = true) {
    app.manageAll = enabled;
    UpdateDiscoveryEvents(enabled);
    UpdateStartupWatch();
    if (enabled) {
        app.queue.Reset();
        for (const auto &[window, candidate] : app.known)
            if (!app.session->Owns(window))
                app.pending.insert(window);
        app.fullDiscovery = true;
    }
    if (save) {
        app.lastSettingsError = styler::settings::SaveAutoManage(app.scope, enabled);
        app.status = app.lastSettingsError ? L"设置保存失败"
                     : enabled             ? L"自动接管已开启"
                                           : L"自动接管已暂停，现有外观保留";
    }
    UpdateState();
    if (enabled)
        PostMessageW(app.window, DiscoverMessage, 0, 0);
}
void ToggleStartup() {
    auto current = styler::settings::QueryStartup(app.scope, app.executable);
    auto result = FAILED(current.result) ? current.result
                                         : styler::settings::SetStartup(app.scope, app.executable, !current.enabled);
    app.lastSettingsError = static_cast<DWORD>(result);
    app.startupStatus = styler::settings::QueryStartup(app.scope, app.executable);
    app.status = FAILED(result)              ? L"开机自启设置失败，请检查管理员权限或计划任务冲突"
                 : app.startupStatus.enabled ? L"已启用登录后后台启动"
                                             : L"已关闭开机自启";
    UpdateState();
}
void Text(HDC dc, const std::wstring &value, RECT rect, HFONT font, COLORREF color,
          UINT flags = DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS) {
    auto previous = SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, value.c_str(), -1, &rect, flags | DT_NOPREFIX);
    SelectObject(dc, previous);
}
void Fonts() {
    for (auto font : {app.body, app.heading, app.detailFont})
        if (font)
            DeleteObject(font);
    auto make = [](int size, int weight) {
        return CreateFontW(-app.Scale(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
    };
    app.body = make(13, FW_NORMAL);
    app.heading = make(23, FW_SEMIBOLD);
    app.detailFont = make(11, FW_NORMAL);
    for (auto control : app.buttons)
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(app.body), TRUE);
    for (auto control : app.navigation)
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(app.body), TRUE);
    for (auto control : {app.list, app.automatic, app.startup, app.ruleSelector, app.ruleEnabled, app.theme,
                         app.backdrop, app.corner, app.ruleKind, app.rulePattern, app.addRule, app.deleteRule})
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(app.body), TRUE);
}
void Selection() {
    app.selected = ListView_GetNextItem(app.list, -1, LVNI_SELECTED);
    auto candidate = app.selected >= 0 && app.selected < static_cast<int>(app.candidates.size())
                         ? &app.candidates[app.selected]
                         : nullptr;
    EnableWindow(app.buttons[1], candidate && (candidate->supported || candidate->outerAllowed) && !Managed(candidate->window));
    EnableWindow(app.buttons[2], candidate && Managed(candidate->window));
    InvalidateRect(app.window, nullptr, FALSE);
}
// Shared-process tests only. Do not inspect titles of windows that
// predate the watcher, or accept a partial match on a longer title.
bool MatchesTestScope(HWND window, DWORD pid) {
    if (!app.scopeNewTestTitle)
        return true;
    if (pid != app.scopePid)
        return false;
    if (Managed(window))
        return true;
    const auto created = app.createdWhileWatching.find(window);
    if (created == app.createdWhileWatching.end() || created->second != pid)
        return false;
    wchar_t title[66]{}; // ValidTestId permits at most 64 characters.
    return GetWindowTextW(window, title, 66) > 0 && app.scope.testId == title;
}
bool InScope(const styler::Candidate &candidate) {
    const auto window = candidate.window;
    if (candidate.pid == GetCurrentProcessId() || candidate.pid == app.frontendPid ||
        (app.scopePid && candidate.pid != app.scopePid) || !IsWindowVisible(window) ||
        !MatchesTestScope(window, candidate.pid))
        return false;
    // Keep Restore available even when the lease changes the original title style.
    if (Managed(window))
        return true;
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    const auto extended = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (candidate.outerAllowed && styler::outer::Eligible(window))
        return true;
    constexpr auto managedToolCaption = WS_CAPTION | WS_SYSMENU;
    if ((extended & WS_EX_TOOLWINDOW) &&
        (!candidate.supported ||
         ((style & managedToolCaption) != managedToolCaption && !styler::IsLayoutTitleTool(window, style, extended))))
        return false;
    return (candidate.supported || (style & WS_CAPTION)) && styler::HasAdapterStartupIdentity(window, style, extended);
}
void Refresh() {
    HWND previous = app.selected >= 0 && app.selected < static_cast<int>(app.candidates.size())
                        ? app.candidates[app.selected].window
                        : nullptr;
    app.candidates.clear();
    for (const auto &[window, candidate] : app.known)
        if (IsWindow(window) && InScope(candidate)) {
            app.candidates.push_back(candidate);
            app.candidates.back().title = styler::WindowTitle(window);
        }
    SendMessageW(app.list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(app.list);
    int selected = -1;
    for (int i = 0; i < static_cast<int>(app.candidates.size()); ++i) {
        auto &candidate = app.candidates[i];
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = i;
        item.pszText = (candidate.title.empty() ? candidate.className : candidate.title).data();
        ListView_InsertItem(app.list, &item);
        auto kind = candidate.framework;
        ListView_SetItemText(app.list, i, 1, kind.data());
        std::wstring state = styler::IsOriginalTitlePending(candidate.window) ? L"保留原标题"
                             : app.frames.owns(candidate.window)              ? L"外围标题框"
                             : app.session->Owns(candidate.window)            ? L"已接管"
                             : candidate.supported                            ? L"可接管"
                             : candidate.outerAllowed                         ? L"可加外框"
                                                                              : L"不支持";
        ListView_SetItemText(app.list, i, 2, state.data());
        if (candidate.window == previous)
            selected = i;
    }
    if (selected < 0 && !app.candidates.empty())
        selected = 0;
    if (selected >= 0)
        ListView_SetItemState(app.list, selected, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    SendMessageW(app.list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(app.list, nullptr, TRUE);
    app.lastRefresh = GetTickCount64();
    Selection();
    UpdateState();
}
void Layout() {
    RECT client{};
    GetClientRect(app.window, &client);
    int width = MulDiv(client.right, 96, app.dpi), height = MulDiv(client.bottom, 96, app.dpi);
    auto move = [](HWND w, int x, int y, int dx, int dy) {
        MoveWindow(w, app.Scale(x), app.Scale(y), app.Scale(dx), app.Scale(dy), TRUE);
    };
    for (int i = 0; i < 4; ++i) {
        move(app.navigation[i], 16, 104 + i * 48, 186, 38);
        SendMessageW(app.navigation[i], BM_SETSTYLE, app.page == i ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON, TRUE);
    }
    bool editor = app.page < 2, windows = app.page == 2, settings = app.page == 3;
    for (auto control : {app.ruleEnabled, app.theme, app.backdrop, app.corner})
        ShowWindow(control, editor ? SW_SHOW : SW_HIDE);
    for (auto control : {app.ruleSelector, app.ruleKind, app.rulePattern, app.addRule, app.deleteRule})
        ShowWindow(control, app.page == 1 ? SW_SHOW : SW_HIDE);
    ShowWindow(app.list, windows ? SW_SHOW : SW_HIDE);
    for (auto control : app.buttons)
        ShowWindow(control, windows ? SW_SHOW : SW_HIDE);
    ShowWindow(app.automatic, settings ? SW_SHOW : SW_HIDE);
    ShowWindow(app.startup, settings ? SW_SHOW : SW_HIDE);
    int left = 244, content = width - left - 28;
    move(app.ruleSelector, left, 104, content - 118, 240);
    move(app.deleteRule, width - 132, 104, 104, 30);
    move(app.ruleEnabled, left + 16, 166, content - 32, 26);
    move(app.theme, width - 270, 228, 226, 220);
    move(app.backdrop, width - 270, 294, 226, 240);
    move(app.corner, width - 270, 360, 226, 220);
    move(app.ruleKind, left, 466, 136, 180);
    move(app.rulePattern, left + 148, 466, content - 268, 30);
    move(app.addRule, width - 132, 466, 104, 30);
    move(app.automatic, left + 16, 146, content - 32, 28);
    move(app.startup, left + 16, 214, content - 32, 28);
    move(app.buttons[0], width - 132, 30, 104, 32);
    move(app.list, left, 110, content, std::max(60, height - 258));
    move(app.buttons[1], left, height - 104, 128, 34);
    move(app.buttons[2], left + 140, height - 104, 128, 34);
    move(app.buttons[3], width - 168, height - 104, 140, 34);
    RECT listClient{};
    GetClientRect(app.list, &listClient);
    ListView_SetColumnWidth(app.list, 0, std::max<LONG>(app.Scale(180), listClient.right - app.Scale(280)));
    ListView_SetColumnWidth(app.list, 1, app.Scale(170));
    ListView_SetColumnWidth(app.list, 2, app.Scale(108));
    InvalidateRect(app.window, nullptr, FALSE);
}
styler::settings::WindowRule RuleFor(const styler::Candidate &candidate) {
    bool needsProcess = std::any_of(app.rules.begin(), app.rules.end(), [](const auto &r) { return r.kind == 1; });
    return styler::settings::ResolveRule(
        app.rules, needsProcess ? styler::settings::ProcessBasename(candidate.pid) : L"", candidate.className);
}
bool UpdateAppearance(HWND window, const styler::settings::Appearance &settings) {
    // The matching host outlives the controller and can undo DWM changes
    // even if the controller terminates without sending RestoreAll.
    auto owner = static_cast<HWND>(GetPropW(window, styler::OwnerProperty));
    DWORD_PTR reply{};
    return owner && app.session->Owns(window) &&
           SendMessageTimeoutW(owner, styler::AppearanceMessage(), reinterpret_cast<WPARAM>(window), settings.Packed(),
                               SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &reply) &&
           reply == styler::Acknowledged;
}
void ApplyAppearance(const styler::Candidate &candidate, const styler::settings::WindowRule &rule) {
    if (!UpdateAppearance(candidate.window, rule.appearance))
        app.status = L"已接管，当前系统或窗口不支持部分外观设置";
}
bool ApplyOuter(const styler::Candidate &c, const styler::settings::WindowRule &rule) {
    if (!c.outerAllowed || !rule.inject || app.exiting || c.pid == app.frontendPid ||
        (app.scopePid && c.pid != app.scopePid) || !MatchesTestScope(c.window, c.pid) ||
        app.session->Owns(c.window) || styler::IsOriginalTitlePending(c.window) ||
        !app.frames.add(app.window, c.window, c.pid)) return false;
    app.status = L"已加外围标题框，原窗口控件保留。";
    return true;
}
styler::Result ApplyConfigured(const styler::Candidate &candidate, const styler::settings::WindowRule &rule,
                               styler::AttachTiming timing = styler::AttachTiming::Visible,
                               unsigned traceSequence = 0) {
    const bool alreadyOwned = app.session->Owns(candidate.window);
    if (auto record = FindAttemptTrace(traceSequence)) {
        record->ownedAtApply = alreadyOwned;
        record->sessionApplyCalled = !alreadyOwned;
    }
    if (alreadyOwned) {
        app.frames.remove(candidate.window);
        app.createdWhileWatching.erase(candidate.window);
        if (styler::IsOriginalTitlePending(candidate.window)) {
            app.status = styler::OriginalTitlePendingReason(candidate.window, candidate.adapterMode);
            return {false, app.status, true, false, true};
        }
        app.status = L"该窗口已应用 macOS 标题栏。";
        ApplyAppearance(candidate, rule);
        return {true, app.status};
    }
    if (!MatchesTestScope(candidate.window, candidate.pid))
        return {false, L"Window left the test scope"};
    auto result = app.session->Apply(candidate.window, rule.appearance.Packed(), timing);
    if (result.ok) {
        app.createdWhileWatching.erase(candidate.window);
        app.waits.Forget(candidate.window);
    }
    if (result.ok || app.session->Owns(candidate.window))
        app.frames.remove(candidate.window);
    else if (timing == styler::AttachTiming::Visible && !result.waitingForShow &&
             (!app.scanning || app.dwmOnly || result.layoutDeclined) && ApplyOuter(candidate, rule))
        return result; // Keep the original adapter result separate from the frame.
    app.status = result.appearanceAccepted ? result.message : L"已接管；部分 DWM 外观属性未被当前系统接受";
    return result;
}
void LoadRuleEditor() {
    app.currentRule = std::min(app.currentRule, app.rules.size() - 1);
    SendMessageW(app.ruleSelector, CB_RESETCONTENT, 0, 0);
    for (const auto &rule : app.rules) {
        auto name =
            !rule.kind ? std::wstring(L"全局规则") : (rule.kind == 1 ? L"进程 · " : L"窗口类 · ") + rule.pattern;
        SendMessageW(app.ruleSelector, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
    }
    SendMessageW(app.ruleSelector, CB_SETCURSEL, app.currentRule, 0);
    const auto &r = app.rules[app.currentRule];
    Button_SetCheck(app.ruleEnabled, r.inject ? BST_CHECKED : BST_UNCHECKED);
    SendMessageW(app.theme, CB_SETCURSEL, r.appearance.theme, 0);
    SendMessageW(app.backdrop, CB_SETCURSEL, r.appearance.backdrop, 0);
    SendMessageW(app.corner, CB_SETCURSEL, r.appearance.corner, 0);
    EnableWindow(app.deleteRule, app.currentRule != 0);
}
void RulesChanged() {
    app.lastSettingsError = styler::settings::SaveRules(app.scope, app.rules);
    UpdateStartupWatch();
    app.status = app.lastSettingsError ? L"规则保存失败，当前会话继续使用新设置" : L"规则已保存并应用";
    app.rulesDirty = true;
    app.collectHidden = app.manageAll && WatchDesktopStartup();
    app.fullDiscovery = true;
    app.queue.Reset();
    ScheduleDiscovery();
    UpdateState();
}
bool ExistingHiddenCaption(HWND window) {
    constexpr DWORD caption = WS_CAPTION | WS_SYSMENU;
    constexpr DWORD exclude = WS_CHILD | WS_VISIBLE | WS_MINIMIZE;
    constexpr DWORD auxiliary = WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED | WS_EX_TOOLWINDOW;
    return (GetWindowLongW(window, GWL_STYLE) & (caption | exclude)) == caption &&
           !(GetWindowLongW(window, GWL_EXSTYLE) & auxiliary) && styler::IsDesktopTopLevelWindow(window) &&
           !GetPropW(window, styler::OwnerProperty) && !GetPropW(window, styler::RequestProperty);
}
constexpr unsigned ExistingHiddenSource = 4;
bool PrepareHiddenTitle(HWND target, DWORD pid, unsigned source) {
    const auto key = reinterpret_cast<uintptr_t>(target);
    const auto style = GetWindowLongPtrW(target, GWL_STYLE);
    const auto extended = GetWindowLongPtrW(target, GWL_EXSTYLE);
    const bool hiddenMinimized = app.dwmOnly && source == ExistingHiddenSource &&
                                 styler::HiddenMinimizedFrame(target);
    // A tray document can be stuck in a synchronous shell call. Avoid
    // waiting on its UI thread. A later explicit snapshot can retry.
    if (IsWindowVisible(target) || app.session->Owns(target) ||
        (hiddenMinimized && IsHungAppWindow(target)) ||
        (!hiddenMinimized && !styler::CanPrepareAdapterWindow(target, style, extended))) {
        app.waits.Forget(target);
        return false;
    }
    if (source != ExistingHiddenSource && app.startupWatchReady && app.session->CoversStartup(target)) {
        app.waits.Forget(target);
        return false;
    }
    if (!MatchesTestScope(target, pid) ||
        (!hiddenMinimized && !styler::HasAdapterStartupIdentity(target, style, extended))) {
        if (app.dwmOnly || WatchDesktopStartup())
            return false;
        if (!app.waits.Await(target, pid, EVENT_OBJECT_NAMECHANGE, WindowEvent))
            return false;
        // The title or native caption may have arrived while registering the hook.
        if (!MatchesTestScope(target, pid) ||
            !styler::HasAdapterStartupIdentity(target, GetWindowLongPtrW(target, GWL_STYLE),
                                               GetWindowLongPtrW(target, GWL_EXSTYLE)))
            return false;
    }
    app.waits.Forget(target);
    constexpr auto timing = styler::AttachTiming::BeforeShow;
    LARGE_INTEGER started{};
    if (!app.scope.testId.empty())
        QueryPerformanceCounter(&started);
    auto candidate = styler::InspectInline(target, timing);
    if (!candidate.supported)
        return false;
    auto rule = RuleFor(candidate);
    if (!rule.inject)
        return false;
    ++app.autoAttempts;
    const auto trace = TraceAttempt(target, pid, source, app.session->Owns(target), app.known.contains(target));
    if (auto record = FindAttemptTrace(trace)) {
        LARGE_INTEGER finished{}, frequency{};
        QueryPerformanceCounter(&finished);
        QueryPerformanceFrequency(&frequency);
        record->preflightUs = static_cast<DWORD>((finished.QuadPart - started.QuadPart) * 1000000 / frequency.QuadPart);
    }
    ++app.hiddenAttempts;
    const auto prepared = ApplyConfigured(candidate, rule, timing, trace);
    CompleteAttemptTrace(trace, prepared.ok);
    if (prepared.ok) {
        ++app.autoAccepted;
        ++app.hiddenAccepted;
        styler::DescribeInline(candidate);
        app.known.insert_or_assign(target, std::move(candidate));
        app.queue.Allow(key);
        app.managedCount = app.session->Count() + app.frames.count();
        UpdateState();
    }
    return prepared.ok;
}
void ManageWindows() {
    KillTimer(app.window, 4);
    KillTimer(app.window, 5);
    app.discovery = App::Discovery::Idle;
    if (app.scanning || (!app.manageAll && !app.rulesDirty && !app.fullDiscovery) ||
        (!app.scope.testId.empty() && !app.scopePid && !app.desktopStartup))
        return;
    app.scanning = true;
    auto now = GetTickCount64();
    bool changed = false;
    [[maybe_unused]] const bool initialInventory = app.fullDiscovery;
    if (app.fullDiscovery) {
        std::map<HWND, DWORD> alive;
        EnumWindows(
            [](HWND window, LPARAM data) -> BOOL {
                DWORD pid{};
                GetWindowThreadProcessId(window, &pid);
                if (!pid || pid == GetCurrentProcessId() || pid == app.frontendPid ||
                    (app.scopePid && pid != app.scopePid))
                    return TRUE;
                if (IsWindowVisible(window) || (app.known.contains(window) && app.session->Owns(window)))
                    reinterpret_cast<std::map<HWND, DWORD> *>(data)->emplace(window, pid);
                else if ((app.collectHidden && !app.waits.Waiting(window, EVENT_OBJECT_SHOW) &&
                          ExistingHiddenCaption(window)) ||
                         (app.dwmOnly && app.manageAll && IsIconic(window) && styler::HiddenMinimizedFrame(window))) {
                    app.hiddenAtEnable.insert_or_assign(window, pid);
                    app.pending.insert(window);
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&alive));
        std::vector<std::pair<uintptr_t, uint32_t>> identities;
        identities.reserve(alive.size());
        for (const auto &[window, pid] : alive) {
            auto known = app.known.find(window);
            // A snapshot also covers missed reveal notifications. A previously cloaked
            // or incomplete window may now have its first usable title. This
            // branch runs on a requested snapshot, never on individual hints.
            if (app.rulesDirty || known == app.known.end() || known->second.pid != pid ||
                (app.dwmOnly && app.manageAll && !app.session->Owns(window)))
                app.pending.insert(window);
            identities.emplace_back(reinterpret_cast<uintptr_t>(window), pid);
        }
        changed = std::erase_if(app.known, [&](const auto &entry) { return !alive.contains(entry.first); }) != 0 ||
                  IsWindowVisible(app.window) || app.frontend != nullptr;
        app.queue.Prune(identities);
        app.waits.Prune(alive);
        app.collectHidden = false;
        app.fullDiscovery = false;
    }
    if (app.dwmOnly && app.waits.Count())
        app.waits.ForgetRetired();
    for (auto key : app.queue.TakeDue(now))
        app.pending.insert(reinterpret_cast<HWND>(key));
    unsigned operations{};
    while (!app.pending.empty() && operations < 2) {
        auto window = *app.pending.begin();
        app.pending.erase(app.pending.begin());
        if (auto hint = app.desktopHints.extract(window);
            !hint.empty() && (!StandardDesktopFrame(window, hint.mapped()) || IsHungAppWindow(window) ||
                              (hint.mapped().systemReveal && Managed(window))))
            continue;
        auto key = reinterpret_cast<uintptr_t>(window);
        DWORD pid{};
        GetWindowThreadProcessId(window, &pid);
        const auto hidden = app.hiddenAtEnable.extract(window);
        if (!hidden.empty() && hidden.mapped() == pid && app.manageAll &&
            (app.dwmOnly ? styler::HiddenMinimizedFrame(window) : ExistingHiddenCaption(window))) {
            const auto previous = app.hiddenAttempts;
            const bool attached = PrepareHiddenTitle(window, pid, ExistingHiddenSource);
            operations += app.hiddenAttempts != previous;
            if (attached)
                continue;
            // A partially initialized template still gets its ordinary
            // one-shot show fallback. Close the show/registration race.
            if (!IsWindowVisible(window)) {
                if (!app.dwmOnly && app.hiddenAttempts != previous && !app.session->Owns(window))
                    app.waits.Await(window, pid, EVENT_OBJECT_SHOW, WindowEvent);
                if (!IsWindowVisible(window))
                    continue;
                app.waits.Forget(window);
            }
        }
        bool owned = pid && app.session->Owns(window);
        if (owned || !pid) app.frames.remove(window);
        if (owned || !pid || !IsWindowVisible(window))
            app.waits.Forget(window);
        if (owned) {
            app.createdWhileWatching.erase(window);
            app.queue.Allow(key);
        }
        if (!pid || (!IsWindowVisible(window) && !owned)) {
            app.known.erase(window);
            app.queue.Forget(key);
            changed = true;
            continue;
        }
        if (pid == GetCurrentProcessId() || pid == app.frontendPid || (app.scopePid && pid != app.scopePid) ||
            !styler::IsDesktopTopLevelWindow(window) || !MatchesTestScope(window, pid)) {
            app.queue.Forget(key);
            continue;
        }
        auto found = app.known.find(window);
        const bool knownBefore = found != app.known.end() && found->second.pid == pid;
        if (owned && found != app.known.end() && found->second.pid == pid && !app.rulesDirty)
            continue;
        const bool iconic = IsIconic(window) != FALSE;
        // An existing minimized desktop frame already has its layout tree.
        // Let the normal adapter validate it once, without bringing it forward.
        // A declined layout is deferred to the first restore, never polled.
        const bool prepareIconic =
            iconic && (app.dwmOnly || WatchDesktopStartup()) &&
            (app.rulesDirty || !app.waits.Waiting(window, EVENT_SYSTEM_MINIMIZEEND));
        const bool ready = !owned && app.manageAll && app.queue.Ready(key, pid, now, !iconic || prepareIconic);
        if (!owned && app.manageAll && !ready && !iconic && knownBefore && !app.rulesDirty)
            continue;
        if (!owned || found == app.known.end() || found->second.pid != pid)
            found = app.known.insert_or_assign(window, styler::InspectInline(window)).first;
        const auto &candidate = found->second;
        changed = true;
        auto rule = RuleFor(candidate);
        if (!rule.inject) app.frames.remove(window);
        if (owned) {
            if (!rule.inject) {
                app.session->Restore(window);
            } else
                ApplyAppearance(candidate, rule);
            continue;
        }
        // A visible window may be revealed without a SHOW. Register first,
        // then read the state again to close the discovery/registration race.
        const auto deferPresentation = [&, cloaked = candidate.cloaked] {
            const auto event = cloaked ? EVENT_OBJECT_UNCLOAKED : EVENT_SYSTEM_MINIMIZEEND;
            if (!app.dwmOnly && app.waits.Await(window, pid, event, WindowEvent)) {
                DWORD cloak{};
                const bool revealed =
                    cloaked ? SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak, sizeof(cloak))) && !cloak
                            : !IsIconic(window);
                if (revealed) {
                    app.waits.Forget(window);
                    app.pending.insert(window);
                }
            }
            app.queue.Forget(key);
        };
        if (app.manageAll && rule.inject && (candidate.cloaked || (candidate.supported && iconic && !prepareIconic))) {
            deferPresentation();
            continue;
        }
        app.waits.Forget(window);
        // A missed startup event still permits a normal visible attach.
        if (!app.manageAll || !rule.inject || !candidate.supported) {
            if (app.manageAll && rule.inject && !candidate.supported) {
                if (ApplyOuter(candidate, rule))
                    ++operations;
                else
                    AwaitDesktopLayout(window, pid);
            }
            app.queue.Forget(key);
            continue;
        }
        if (!ready)
            continue;
#if defined(STYLER_ULTRA_TOOLBARS)
        // A hidden HWND can acquire its owner after CREATE, before SHOW.
        // Existing visible tools still receive their normal initial discovery.
        if (!initialInventory && styler::FormsDockController(window, GetWindowLongPtrW(window, GWL_STYLE),
                                                             GetWindowLongPtrW(window, GWL_EXSTYLE)) == app.window) {
            app.queue.Forget(key);
            continue;
        }
#endif
        // CREATE can arrive out of context while the GUI thread is still
        // committing its first frame. A visible Apply would first cancel the
        // pending request, even if the new row has already been installed.
        // Leave it alone. A bounded queue entry covers a declined handoff.
        const auto pendingShow = GetPropW(window, styler::PendingShowProperty);
        if (pendingShow && pendingShow == GetPropW(window, styler::RequestProperty)) {
            if (!app.dwmOnly)
                app.queue.Failed(key, GetTickCount64());
            continue;
        }
        ++operations;
        ++app.autoAttempts;
        const auto trace = TraceAttempt(window, pid, 0, owned, knownBefore);
        auto result = ApplyConfigured(candidate, rule, styler::AttachTiming::Visible, trace);
        CompleteAttemptTrace(trace, result.ok);
        if (result.ok) {
            ++app.autoAccepted;
            app.queue.Allow(key);
        } else if (app.frames.owns(window) && (app.dwmOnly || result.layoutDeclined)) {
            app.queue.Forget(key);
        } else if (result.waitingForShow && app.session->Owns(window)) {
            // The framework owns completion and cancellation. Do not retry
            // an asynchronous title load on a discovery deadline.
            app.queue.Allow(key);
        } else if (app.dwmOnly) {
            // A later presentation can retry without waiting for activation.
            if (!result.waitingForShow && candidate.title.empty())
                AwaitDesktopLayout(window, pid);
            app.queue.Forget(key);
        } else if (prepareIconic && app.manageAll && !app.session->Owns(window)) {
            deferPresentation();
        } else if (result.layoutDeclined) {
            app.queue.WaitForWindowEvent(key);
            if (app.manageAll && app.queue.CanAwaitActivation(key, pid))
                app.waits.Await(window, pid, EVENT_SYSTEM_FOREGROUND, WindowEvent);
        } else {
            const bool retry = app.queue.Failed(key, GetTickCount64());
            // A transient failure can defer the next in-place attempt for
            // several seconds. Keep the existing bounded retry schedule but
            // show a single outer frame meanwhile. ApplyConfigured removes
            // it as soon as the original row takes ownership.
            if (app.manageAll && !result.waitingForShow && !iconic && ApplyOuter(candidate, rule))
                continue;
            if (!retry && app.manageAll && app.known.contains(window) && app.queue.CanAwaitActivation(key, pid))
                app.waits.Await(window, pid, EVENT_SYSTEM_FOREGROUND, WindowEvent);
            app.status =
                retry ? L"部分窗口注入尚未成功，稍后自动重试" : L"部分窗口注入尚未成功，等待窗口状态变化或手动重试";
        }
    }
    app.scanning = false;
    if (app.pending.empty())
        app.rulesDirty = false;
    // Presentation hints can arrive for short-lived windows with no
    // matching destroy event. Prune only known handles, in batches.
    if (app.dwmOnly && app.known.size() >= app.nextPrune)
        ReconcileKnown();
    else if (changed)
        app.managedCount = app.session->Count() + app.frames.count();
    if (changed && IsWindowVisible(app.window) && app.page == 2)
        Refresh();
    else if (changed)
        UpdateState();
    if (!app.pending.empty())
        ScheduleDiscovery();
    else if (app.manageAll) {
        auto deadline = app.queue.NextDeadline();
        if (deadline != UINT64_MAX) {
            auto tick = GetTickCount64();
            SetTimer(app.window, 5,
                     static_cast<UINT>(std::clamp<ULONGLONG>(deadline > tick ? deadline - tick : 1, 1, 60000)),
                     nullptr);
        }
    }
}
void Paint() {
    PAINTSTRUCT paint{};
    auto dc = BeginPaint(app.window, &paint);
    RECT client{};
    GetClientRect(app.window, &client);
    FillRect(dc, &client, GetSysColorBrush(COLOR_WINDOW));
    auto r = [](int x, int y, int dx, int dy) -> RECT {
        return {app.Scale(x), app.Scale(y), app.Scale(x + dx), app.Scale(y + dy)};
    };
    int width = MulDiv(client.right, 96, app.dpi), height = MulDiv(client.bottom, 96, app.dpi);
    auto side = r(0, 0, 218, height);
    FillRect(dc, &side, GetSysColorBrush(COLOR_BTNFACE));
    Text(dc, L"WindowChanger", r(20, 22, 185, 28), app.body, GetSysColor(COLOR_WINDOWTEXT));
    Text(dc, L"macdowsOS · Beta", r(20, 52, 185, 22), app.detailFont, RGB(100, 105, 113));
    Text(dc, L"By 雾蓝回针MistBlueSt", r(20, height - 82, 185, 22), app.detailFont, RGB(100, 105, 113));
    Text(dc, std::to_wstring(app.managedCount) + L" 个窗口已接管", r(20, height - 52, 185, 22), app.detailFont,
         RGB(76, 104, 86));
    const wchar_t *titles[]{L"全局规则", L"应用规则", L"窗口", L"设置"};
    Text(dc, titles[app.page], r(244, 24, width - 400, 38), app.heading, GetSysColor(COLOR_WINDOWTEXT));
    const wchar_t *descriptions[]{L"自动应用于所有窗口；无需软件适配名单", L"窗口类优先于进程；默认选项继承全局规则",
                                  L"匹配并验证应用的原标题栏布局", L"后台运行与应用信息"};
    Text(dc, descriptions[app.page], r(244, 70, width - 272, 24), app.detailFont, RGB(100, 105, 113));
    if (app.page < 2) {
        auto card = r(244, 150, width - 272, 252);
        FillRect(dc, &card, GetSysColorBrush(COLOR_BTNFACE));
        Text(dc, L"标题栏主题", r(260, 228, 210, 28), app.body, GetSysColor(COLOR_WINDOWTEXT));
        Text(dc, L"背景材质", r(260, 294, 210, 28), app.body, GetSysColor(COLOR_WINDOWTEXT));
        Text(dc, L"窗口圆角", r(260, 360, 210, 28), app.body, GetSysColor(COLOR_WINDOWTEXT));
        if (app.page == 1)
            Text(dc, L"添加规则（精确匹配进程文件名或窗口类）", r(244, 422, width - 272, 28), app.body,
                 GetSysColor(COLOR_WINDOWTEXT));
        else
            Text(dc, L"系统材质效果取决于 Windows 版本及目标窗口的绘制方式。", r(244, 426, width - 272, 26),
                 app.detailFont, RGB(100, 105, 113));
    } else if (app.page == 3) {
        Text(dc, L"关闭主界面后驻留托盘；退出时还原所有窗口。", r(260, 266, width - 300, 28), app.detailFont,
             RGB(100, 105, 113));
        Text(dc, L"事件驱动发现 · 合并窗口事件 · 失败退避重试", r(260, 328, width - 300, 28), app.body,
             GetSysColor(COLOR_WINDOWTEXT));
        Text(dc, L"使用已登记的原标题栏布局适配器。", r(260, 366, width - 300, 28), app.detailFont, RGB(100, 105, 113));
    } else if (app.selected >= 0 && app.selected < static_cast<int>(app.candidates.size())) {
        const auto &candidate = app.candidates[app.selected];
        Text(dc, candidate.supported ? candidate.adapter : candidate.reason, r(244, height - 142, width - 272, 28),
             app.detailFont, RGB(100, 105, 113));
    }
    Text(dc, app.status, r(244, height - 48, width - 272, 26), app.detailFont,
         app.lastSettingsError ? RGB(178, 62, 55) : RGB(76, 104, 86));
    EndPaint(app.window, &paint);
}
std::wstring JsonText(const std::wstring &value) {
    std::wstring result = L"\"";
    constexpr wchar_t hex[] = L"0123456789abcdef";
    for (wchar_t c : value) {
        if (c == L'"' || c == L'\\') {
            result += L'\\';
            result += c;
        } else if (c < 32) {
            result += L"\\u00";
            result += hex[(c >> 4) & 15];
            result += hex[c & 15];
        } else
            result += c;
    }
    return result + L"\"";
}
void PublishFrontend() {
    if (!app.frontend || !IsWindow(app.frontend) || !app.session)
        return;
    auto json = L"{\"automatic\":" + std::wstring(app.manageAll ? L"true" : L"false") + L",\"startup\":" +
                (app.startupStatus.enabled ? L"true" : L"false") + L",\"count\":" + std::to_wstring(app.managedCount) +
                L",\"startupWatchError\":" + std::to_wstring(app.startupWatchError) + L",\"status\":" +
                JsonText(app.status) + L",\"scope\":" + JsonText(app.scope.testId) + L",\"rules\":[";
    bool first = true;
    for (const auto &r : app.rules) {
        if (!first)
            json += L",";
        first = false;
        json += L"{\"kind\":" + std::to_wstring(r.kind) + L",\"pattern\":" + JsonText(r.pattern) + L",\"inject\":" +
                (r.inject ? L"true" : L"false") + L",\"theme\":" + std::to_wstring(r.appearance.theme) +
                L",\"backdrop\":" + std::to_wstring(r.appearance.backdrop) + L",\"corner\":" +
                std::to_wstring(r.appearance.corner) + L"}";
    }
    json += L"],\"adapters\":[";
    first = true;
    for (bool peer : {false, true}) {
        for (const auto &profile : styler::InlineProfiles(peer)) {
            if (!profile.existingTitle)
                continue;
            if (!first)
                json += L",";
            first = false;
            json += L"{\"name\":" + JsonText(profile.name) + L",\"framework\":" + JsonText(profile.framework) +
                    L",\"id\":" + std::to_wstring(profile.id) + L",\"arch\":" +
                    JsonText((sizeof(void *) == 8) != peer ? L"x64" : L"x86") + L"}";
        }
    }
    json += L"],\"windows\":[";
    first = true;
    std::map<DWORD, std::wstring> processNames;
    const auto foreground = GetForegroundWindow();
    for (const auto &[window, candidate] : app.known) {
        DWORD pid{};
        GetWindowThreadProcessId(window, &pid);
        if (!pid || pid != candidate.pid || !InScope(candidate))
            continue;
        if (!first)
            json += L",";
        first = false;
        auto [process, inserted] = processNames.try_emplace(pid);
        if (inserted)
            process->second = styler::settings::ProcessBasename(pid);
        const bool outer = app.frames.owns(window);
        const bool pendingTitle = styler::IsOriginalTitlePending(window);
        json += L"{\"handle\":" + JsonText(std::to_wstring(reinterpret_cast<UINT_PTR>(window))) + L",\"title\":" +
                JsonText(styler::WindowTitle(window)) + L",\"className\":" + JsonText(candidate.className) +
                L",\"processName\":" + JsonText(process->second) + L",\"recentForeground\":" +
                (window == foreground ? L"true" : L"false") + L",\"framework\":" + JsonText(candidate.framework) +
                L",\"outerFrame\":" + (outer ? L"true" : L"false") +
                L",\"supported\":" + ((candidate.supported || candidate.outerAllowed) ? L"true" : L"false") + L",\"owned\":" +
                (Managed(window) ? L"true" : L"false") + L",\"pendingTitle\":" +
                (pendingTitle ? L"true" : L"false") + L",\"reason\":" +
                JsonText(pendingTitle ? styler::OriginalTitlePendingReason(window, candidate.adapterMode)
                                      : candidate.reason) +
                L"}";
    }
    json += L"]}";
    COPYDATASTRUCT data{styler::frontend::SnapshotTag, static_cast<DWORD>((json.size() + 1) * sizeof(wchar_t)),
                        json.data()};
    DWORD_PTR ignored{};
    SendMessageTimeoutW(app.frontend, WM_COPYDATA, reinterpret_cast<WPARAM>(app.window),
                        reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG | SMTO_BLOCK, 300, &ignored);
}
std::wstring FrontendExecutable() {
    auto file = std::filesystem::path(styler::ExecutableDirectory()) / L"WindowChangerUI.exe";
    if (!std::filesystem::exists(file))
        file = file.parent_path().parent_path() / L"WindowChangerUI.exe";
    return file.wstring();
}
#ifdef STYLER_QT_FRONTEND
void CALLBACK FrontendExited(void *context, BOOLEAN) {
    PostMessageW(static_cast<HWND>(context), FrontendExitedMessage, 0, 0);
}
void ReleaseFrontendProcess() {
    if (!app.frontendProcess)
        return;
    if (app.frontendWait) {
        UnregisterWaitEx(app.frontendWait, INVALID_HANDLE_VALUE);
        app.frontendWait = nullptr;
    }
    if (GetProcessId(app.frontendProcess) == app.frontendPid) {
        app.frontendPid = 0;
        app.frontend = nullptr;
    }
    RemovePropW(app.window, styler::StartupExcludedPidProperty);
    CloseHandle(app.frontendProcess);
    app.frontendProcess = nullptr;
    app.frontendChild = FrontendChild::None;
    app.frontendLinked = false;
    if (app.startupAlertDisabledOwner && !app.exiting && IsWindow(app.window))
        EnableWindow(app.window, TRUE);
    app.startupAlertDisabledOwner = false;
}

bool StartFrontendChild(const std::wstring &exe, std::wstring command, FrontendChild child,
                        const wchar_t *directory = nullptr) {
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    const bool desktopWatch = WatchDesktopStartup();
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, desktopWatch ? CREATE_SUSPENDED : 0,
                        nullptr, directory, &startup, &process))
        return false;
    if (desktopWatch && (!SetPropW(app.window, styler::StartupExcludedPidProperty,
                                   reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(process.dwProcessId))) ||
                         ResumeThread(process.hThread) == static_cast<DWORD>(-1))) {
        TerminateProcess(process.hProcess, ERROR_CANCELLED);
        RemovePropW(app.window, styler::StartupExcludedPidProperty);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return false;
    }
    CloseHandle(process.hThread);
    app.frontendProcess = process.hProcess;
    app.frontendPid = process.dwProcessId;
    app.frontendChild = child;
    if (child == FrontendChild::StartupAlert && IsWindowEnabled(app.window)) {
        app.startupAlertDisabledOwner = true;
        EnableWindow(app.window, FALSE);
    }
    if (!RegisterWaitForSingleObject(&app.frontendWait, app.frontendProcess, FrontendExited, app.window, INFINITE,
                                     WT_EXECUTEONLYONCE)) {
        TerminateProcess(app.frontendProcess, ERROR_CANCELLED);
        ReleaseFrontendProcess();
        return false;
    }
    return true;
}

void ShowNativeStartupAlert() {
    app.nativeStartupAlert = true;
    MessageBoxW(app.window, app.status.c_str(), L"WindowChanger", MB_OK | MB_ICONERROR);
    app.nativeStartupAlert = false;
}

void ShowFrontendStartupError() {
    constexpr wchar_t text[] = L"Qt 界面启动失败，请保留 WindowChangerUI.exe 及 Qt 运行库";
    app.status = text;
    // WindowStyler can run elevated. Resolve the helper only inside its deployed application directory.
    const auto exe = styler::FilesAlertExecutable(styler::ExecutableDirectory());
    const auto directory = exe.parent_path();
    const auto command = styler::FilesAlertCommand(exe, app.window, L"WindowChanger", text);
    if (exe.empty() || !StartFrontendChild(exe.native(), command, FrontendChild::StartupAlert, directory.c_str()))
        ShowNativeStartupAlert();
    else
        AllowSetForegroundWindow(app.frontendPid);
}

void ReapFrontendProcess() {
    if (!app.frontendProcess || WaitForSingleObject(app.frontendProcess, 0) != WAIT_OBJECT_0)
        return;
    DWORD result = ERROR_GEN_FAILURE;
    GetExitCodeProcess(app.frontendProcess, &result);
    const auto child = app.frontendChild;
    const bool linked = app.frontendLinked;
    ReleaseFrontendProcess();
    if (app.exiting)
        return;
    if (child == FrontendChild::StartupAlert && !styler::FilesAlertDismissed(result))
        ShowNativeStartupAlert();
    else if (child == FrontendChild::Interface && !linked)
        ShowFrontendStartupError();
}

void LaunchFrontend() {
    if (app.nativeStartupAlert)
        return;
    ReapFrontendProcess();
    if (app.frontend && IsWindow(app.frontend)) {
        ShowWindow(app.frontend, IsIconic(app.frontend) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(app.frontend);
        PublishFrontend();
        return;
    }
    if (app.frontendProcess)
        return;
    const auto exe = FrontendExecutable();
    const auto command = L"\"" + exe + L"\" --controller " + std::to_wstring(reinterpret_cast<UINT_PTR>(app.window));
    if (!StartFrontendChild(exe, command, FrontendChild::Interface))
        ShowFrontendStartupError();
}
#endif
void TrayMenu() {
    auto menu = CreatePopupMenu();
    if (!menu)
        return;
    AppendMenuW(menu, MF_STRING, IdShow, L"打开主界面");
    if (app.dwmOnly)
        AppendMenuW(menu, MF_STRING | (app.manageAll ? MF_ENABLED : MF_GRAYED), IdRefresh, L"检查未接管窗口");
    AppendMenuW(menu, MF_STRING | (app.manageAll ? MF_CHECKED : 0), IdAuto, L"自动接管");
    AppendMenuW(menu, MF_STRING | (app.startupStatus.enabled ? MF_CHECKED : 0), IdStartup, L"开机自启");
    AppendMenuW(menu, MF_STRING, IdRestoreAll, L"暂停并全部还原");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IdExit, L"还原并退出");
    POINT point{};
    GetCursorPos(&point);
    SetForegroundWindow(app.window);
    auto command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, app.window, nullptr);
    DestroyMenu(menu);
    if (command)
        SendMessageW(app.window, WM_COMMAND, command, 0);
    if (IsWindow(app.window))
        PostMessageW(app.window, WM_NULL, 0, 0);
}
LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == styler::outer::Retire) {
        if (wp && lp && app.frames.remove(reinterpret_cast<HWND>(lp), reinterpret_cast<HWND>(wp))) {
            app.managedCount = app.session->Count() + app.frames.count();
            UpdateState();
        }
        return 0;
    }
    if (message == styler::frontend::Message()) {
        namespace front = styler::frontend;
        auto target = reinterpret_cast<HWND>(lp);
        if (wp == front::Link) {
#ifdef STYLER_QT_FRONTEND
            if (app.frontendChild == FrontendChild::StartupAlert)
                return 0;
#endif
            DWORD pid{};
            GetWindowThreadProcessId(target, &pid);
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            wchar_t file[32768]{};
            DWORD length = static_cast<DWORD>(std::size(file));
            bool trusted = process && QueryFullProcessImageNameW(process, 0, file, &length) &&
                           !_wcsicmp(file, FrontendExecutable().c_str());
            if (process)
                CloseHandle(process);
            if (!trusted)
                return 0;
            app.frontend = target;
            app.frontendPid = pid;
            ReconcileKnown();
#ifdef STYLER_QT_FRONTEND
            if (app.frontendProcess && GetProcessId(app.frontendProcess) == pid)
                app.frontendLinked = true;
#endif
            PublishFrontend();
            return 1;
        }
        if (wp == front::Unlink) {
            if (target == app.frontend)
                app.frontend = nullptr;
            return 1;
        }
        if (wp == front::Snapshot) {
            ReconcileKnown();
            PublishFrontend();
            return 1;
        }
        if (wp == front::Automatic)
            SetAutomatic(lp != 0);
        else if (wp == front::Startup)
            ToggleStartup();
        else if (wp == front::Refresh) {
            app.fullDiscovery = true;
            ManageWindows();
        } else if (wp == front::Apply || wp == front::Restore) {
            if (!IsWindow(target))
                return 0;
            if (wp == front::Apply) {
                auto candidate = styler::InspectInline(target);
                if (candidate.supported)
                    ApplyConfigured(candidate, RuleFor(candidate));
                else if (!ApplyOuter(candidate, RuleFor(candidate)))
                    app.status = candidate.reason;
            } else {
                SetAutomatic(false);
                app.status = RestoreWindow(target);
            }
            app.managedCount = app.session->Count() + app.frames.count();
        } else if (wp == front::RestoreAll) {
            SetAutomatic(false);
            app.frames.clear();
            app.status = app.session->RestoreAll().message;
            app.managedCount = app.session->Count() + app.frames.count();
        } else if (wp == front::Exit) {
            SendMessageW(window, WM_COMMAND, IdExit, 0);
            return 1;
        }
        PublishFrontend();
        return 1;
    }
    if (message == WM_COPYDATA) {
        auto *data = reinterpret_cast<const COPYDATASTRUCT *>(lp);
        if (reinterpret_cast<HWND>(wp) != app.frontend || !data || data->dwData != styler::frontend::RulesTag ||
            !data->lpData || data->cbData < sizeof(wchar_t) || data->cbData > 512 * 1024 ||
            data->cbData % sizeof(wchar_t))
            return 0;
        auto text = static_cast<const wchar_t *>(data->lpData);
        if (text[data->cbData / sizeof(wchar_t) - 1] != 0)
            return 0;
        auto rules = styler::settings::DecodeRules(std::wstring(text, data->cbData / sizeof(wchar_t) - 1));
        if (rules.empty())
            return 0;
        app.rules = std::move(rules);
        LoadRuleEditor();
        RulesChanged();
        return 1;
    }
    if (app.dwmOnly && message >= 0xc000 && message == styler::presentation::DesktopMessage()) {
        // Never dispatch a command from this message. The ordinary discovery
        // pass applies the same opt-in, identity and layout policy as startup.
        const auto target = reinterpret_cast<HWND>(lp);
        if (!app.manageAll || !app.session || app.exiting || !wp || !target ||
            GetPropW(window, styler::presentation::desktopKey) != window ||
            app.pending.contains(target) || app.desktopHints.size() >= 128)
            return 0;
        DWORD pid{};
        const auto thread = GetWindowThreadProcessId(target, &pid);
        const App::DesktopHint hint{pid, thread};
        if (wp == pid && DesktopFrameMatches(target, hint) && !app.session->Owns(target)) {
            app.desktopHints.emplace(target, hint);
            app.pending.insert(target);
            ScheduleDiscovery(true);
        }
        return 0;
    }
    if (app.dwmOnly && message >= 0xc000 && message == styler::presentation::Message()) {
        const auto target = reinterpret_cast<HWND>(lp);
        DWORD pid{};
        if (app.manageAll && app.session && wp && GetWindowThreadProcessId(target, &pid) && pid == wp &&
            GetPropW(target, styler::presentation::sentKey) == window && IsWindowVisible(target) &&
            styler::IsDesktopTopLevelWindow(target) && !app.session->Owns(target)) {
            app.pending.insert(target);
            ScheduleDiscovery(true);
        }
        return 0;
    }
    if (message == ShowMessage()) {
        ShowMain();
        return 0;
    }
    if (message == TaskbarMessage()) {
        if (app.dwmOnly && app.manageAll && app.scope.testId.empty() && !app.exiting) {
            StopFolders();
            if (GetShellWindow()) app.folders.Start(window, FolderMessage, app.discoveryGeneration);
        }
        app.tray = false;
        if (!AddTray())
            ShowMain();
        return 0;
    }
    if (message == TestMessage() && !app.scope.testId.empty()) {
        if (wp == 1) {
            ManageWindows();
            return 1;
        }
        if (wp == 2) {
            ShowMain();
            return 1;
        }
        if (wp == 3) {
            HideMain();
            return 1;
        }
        if (wp == 4) {
            RemoveTray();
            SendMessageW(window, TaskbarMessage(), 0, 0);
            return app.tray;
        }
        if (wp == 5)
            return app.tray;
        if (wp == 6)
            return app.manageAll;
        if (wp == 7)
            return app.startupStatus.enabled;
        if (wp == 8)
            return app.session->Count();
        if (wp == 9) {
            SendMessageW(window, WM_COMMAND, IdExit, 0);
            return 1;
        }
        if (wp == 10)
            return app.trayAdds;
        if (wp == 11)
            return app.autoAttempts;
        if (wp == 12)
            return app.lastSettingsError;
        if (wp == 13)
            return app.autoAccepted;
        if (wp == 14)
            return app.scopePid;
        if (wp == 15)
            return app.explorerMessages;
        if (wp == 16)
            return app.eventCallbacks;
        if (wp == 17)
            return app.eventMessages;
        if (wp == 18)
            return (app.lifecycle ? 1 : 0) + app.waits.Count() +
                   std::count_if(app.reveals.begin(), app.reveals.end(), [](auto hook) { return hook != nullptr; });
        if (wp == 19)
            return app.frontendPid;
        if (wp == 20)
            return reinterpret_cast<LRESULT>(app.frontend);
        if (wp == 21)
            return app.waits.Waiting(reinterpret_cast<HWND>(lp), EVENT_OBJECT_NAMECHANGE);
        if (wp == 22)
            return app.startupWatchReady;
        if (wp == 23)
            return app.hiddenAttempts;
        if (wp == 24)
            return app.hiddenAccepted;
        if (wp == 25)
            return app.startupWatchError;
        if (wp == 26)
            return app.waits.Waiting(reinterpret_cast<HWND>(lp), EVENT_OBJECT_SHOW);
        if (wp == 27)
            return app.managedCount;
        if (wp == 28)
            return app.desktopTransitions;
        if (wp == 29)
            return app.desktopCreations;
#ifdef STYLER_SNAPSHOT_FIXTURE
        if (wp == 30)
            return static_cast<LRESULT>(app.known.size());
#endif
        if (wp >= 40 && wp <= 53) {
            const auto encoded = static_cast<UINT_PTR>(lp);
            const auto sequence = static_cast<unsigned>(wp == 51 ? encoded >> 8 : encoded);
            const auto record = FindAttemptTrace(sequence);
            if (!record)
                return -1;
            switch (wp) {
            case 40:
                return reinterpret_cast<LRESULT>(record->window);
            case 41:
                return record->pid;
            case 42:
                return record->source;
            case 43:
                return reinterpret_cast<LRESULT>(record->owner);
            case 44:
                return reinterpret_cast<LRESULT>(record->ownerParent);
            case 45:
                return record->ownedBefore;
            case 46:
                return record->knownBefore;
            case 47:
                return record->accepted;
            case 48:
                return record->style;
            case 49:
                return record->ownedAtApply;
            case 50:
                return record->sessionApplyCalled;
            case 52:
                return record->exStyle;
            case 53:
                return record->preflightUs;
            case 51:
                return (encoded & 255) < std::size(record->className) ? record->className[encoded & 255] : -1;
            }
        }
    }
    switch (message) {
    case WM_CREATE: {
        app.window = window;
        app.dpi = GetDpiForWindow(window);
        // Explorer normally runs at medium integrity while this controller is
        // elevated. Tray and taskbar callbacks are independent of the
        // presentation hint. Never admit command, test or frontend messages.
        app.explorerMessages = ChangeWindowMessageFilterEx(window, TaskbarMessage(), MSGFLT_ALLOW, nullptr) &&
                               ChangeWindowMessageFilterEx(window, TrayMessage, MSGFLT_ALLOW, nullptr);
        app.session = std::make_unique<styler::GuardedSession>(window);
#ifndef STYLER_QT_FRONTEND
        app.list =
            CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, 0, 0,
                            0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IdList)), nullptr, nullptr);
        ListView_SetExtendedListViewStyle(app.list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        SetWindowTheme(app.list, L"Explorer", nullptr);
        const wchar_t *headers[]{L"窗口", L"类型", L"状态"};
        for (int i = 0; i < 3; ++i) {
            LVCOLUMNW column{LVCF_TEXT | LVCF_WIDTH};
            column.pszText = const_cast<LPWSTR>(headers[i]);
            column.cx = 120;
            ListView_InsertColumn(app.list, i, &column);
        }
        const wchar_t *labels[]{L"刷新", L"接管选中", L"还原选中", L"全部还原"};
        constexpr int ids[]{IdRefresh, IdApply, IdRestore, IdRestoreAll};
        for (int i = 0; i < 4; ++i)
            app.buttons[i] =
                CreateWindowExW(0, L"BUTTON", labels[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0, 0,
                                window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ids[i])), nullptr, nullptr);
        app.automatic = CreateWindowExW(0, L"BUTTON", L"自动接管所有支持窗口",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 0, 0, window,
                                        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IdAuto)), nullptr, nullptr);
        app.startup =
            CreateWindowExW(0, L"BUTTON", L"开机自启", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 0, 0,
                            window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IdStartup)), nullptr, nullptr);
        const wchar_t *nav[]{L"全局规则", L"应用规则", L"窗口", L"设置"};
        for (int i = 0; i < 4; ++i)
            app.navigation[i] =
                CreateWindowExW(0, L"BUTTON", nav[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, window,
                                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IdNav + i)), nullptr, nullptr);
        auto control = [&](const wchar_t *cls, const wchar_t *label, int id, DWORD style) {
            return CreateWindowExW(0, cls, label, WS_CHILD | WS_TABSTOP | style, 0, 0, 0, 0, window,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
        };
        auto combo = [&](int id, std::initializer_list<const wchar_t *> items) {
            auto w = control(WC_COMBOBOXW, L"", id, CBS_DROPDOWNLIST | WS_VSCROLL);
            for (auto item : items)
                SendMessageW(w, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item));
            SendMessageW(w, CB_SETCURSEL, 0, 0);
            return w;
        };
        app.ruleSelector = combo(IdRuleSelect, {});
        app.ruleEnabled = control(L"BUTTON", L"启用原标题栏按钮适配", IdRuleEnabled, BS_AUTOCHECKBOX);
        app.theme = combo(IdTheme, {L"默认 / 继承", L"跟随系统", L"浅色", L"深色"});
        app.backdrop = combo(IdBackdrop, {L"默认 / 继承", L"无", L"Mica", L"Acrylic", L"Tabbed"});
        app.corner = combo(IdCorner, {L"默认 / 继承", L"直角", L"圆角", L"小圆角"});
        app.ruleKind = combo(IdRuleKind, {L"进程文件名", L"窗口类"});
        app.rulePattern = control(L"EDIT", L"", IdRulePattern, ES_AUTOHSCROLL | WS_BORDER);
        SendMessageW(app.rulePattern, EM_SETLIMITTEXT, 256, 0);
        SendMessageW(app.rulePattern, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"example.exe 或窗口类名"));
        app.addRule = control(L"BUTTON", L"添加规则", IdAddRule, BS_PUSHBUTTON);
        app.deleteRule = control(L"BUTTON", L"删除规则", IdDeleteRule, BS_PUSHBUTTON);
#endif
        if (app.dwmOnly)
            app.status = L"DWM 模式，自动检查新显示、解除遮蔽和还原的窗口";
        app.rules = styler::settings::LoadRules(app.scope);
        styler::PrepareInlineProfiles();
        UpdateStartupWatch();
        LoadRuleEditor();
        app.icon = MakeIcon(GetSystemMetricsForDpi(SM_CXSMICON, app.dpi));
        if (!app.icon)
            app.icon = CopyIcon(LoadIconW(nullptr, IDI_APPLICATION));
        SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(app.icon));
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(app.icon));
        app.startupStatus = styler::settings::QueryStartup(app.scope, app.executable);
        if (FAILED(app.startupStatus.result))
            app.status = L"开机启动状态读取失败";
        else if (app.startupStatus.enabled && !app.startupStatus.currentPath)
            app.status = L"开机启动指向其他位置，可重新启用以更新路径";
#ifndef STYLER_QT_FRONTEND
        Fonts();
        Layout();
#endif
        AddTray();
        SetPropW(window, PrimaryProperty, reinterpret_cast<HANDLE>(1));
        SetPropW(window, app.instanceProperty.c_str(), reinterpret_cast<HANDLE>(1));
        UpdateDiscoveryEvents(app.manageAll);
        // Reconcile missed events without a one-second desktop/process scan.
        PostMessageW(window, DiscoverMessage, 0, 0);
        return 0;
    }
    case WM_COMMAND: {
        auto command = LOWORD(wp);
        if (command >= IdNav && command < IdNav + 4) {
            app.page = command - IdNav;
            if (app.page == 0)
                app.currentRule = 0;
            LoadRuleEditor();
            if (app.page == 2)
                Refresh();
            Layout();
            return 0;
        }
        if (command == IdRuleSelect && HIWORD(wp) == CBN_SELCHANGE) {
            app.currentRule = static_cast<size_t>(SendMessageW(app.ruleSelector, CB_GETCURSEL, 0, 0));
            LoadRuleEditor();
            return 0;
        }
        if (command == IdRuleEnabled ||
            ((command == IdTheme || command == IdBackdrop || command == IdCorner) && HIWORD(wp) == CBN_SELCHANGE)) {
            auto &r = app.rules[app.currentRule];
            r.inject = Button_GetCheck(app.ruleEnabled) == BST_CHECKED;
            r.appearance.theme = static_cast<unsigned>(SendMessageW(app.theme, CB_GETCURSEL, 0, 0));
            r.appearance.backdrop = static_cast<unsigned>(SendMessageW(app.backdrop, CB_GETCURSEL, 0, 0));
            r.appearance.corner = static_cast<unsigned>(SendMessageW(app.corner, CB_GETCURSEL, 0, 0));
            RulesChanged();
            return 0;
        }
        if (command == IdAddRule) {
            wchar_t pattern[257]{};
            GetWindowTextW(app.rulePattern, pattern, 257);
            styler::settings::WindowRule rule;
            rule.kind = static_cast<unsigned>(SendMessageW(app.ruleKind, CB_GETCURSEL, 0, 0)) + 1;
            rule.pattern = pattern;
            rule.appearance = {0, 0, 0};
            auto rules = app.rules;
            rules.push_back(rule);
            bool duplicate = std::any_of(app.rules.begin(), app.rules.end(), [&](const auto &r) {
                return r.kind == rule.kind && !_wcsicmp(r.pattern.c_str(), rule.pattern.c_str());
            });
            if (!styler::settings::ValidRules(rules) || duplicate) {
                app.status = L"请输入有效且不重复的规则，最多 255 条";
                UpdateState();
                return 0;
            }
            app.rules = std::move(rules);
            app.currentRule = app.rules.size() - 1;
            SetWindowTextW(app.rulePattern, L"");
            LoadRuleEditor();
            RulesChanged();
            return 0;
        }
        if (command == IdDeleteRule && app.currentRule) {
            app.rules.erase(app.rules.begin() + app.currentRule);
            app.currentRule = 0;
            LoadRuleEditor();
            RulesChanged();
            return 0;
        }
        if (command == IdShow) {
            ShowMain();
            return 0;
        }
        if (command == IdExit) {
            app.exiting = true;
            DestroyWindow(window);
            return 0;
        }
        if (command == IdRefresh) {
            app.fullDiscovery = true;
            ManageWindows();
#ifndef STYLER_QT_FRONTEND
            if (IsWindowVisible(window))
                Refresh();
#endif
            return 0;
        }
        if (command == IdAuto) {
            SetAutomatic(!app.manageAll);
            return 0;
        }
        if (command == IdStartup) {
            ToggleStartup();
            return 0;
        }
        if (command == IdRestoreAll) {
            SetAutomatic(false);
            app.frames.clear();
            auto result = app.session->RestoreAll();
            app.status = result.message;
            app.managedCount = app.session->Count() + app.frames.count();
            Refresh();
            return 0;
        }
        if (app.selected >= 0 && app.selected < static_cast<int>(app.candidates.size())) {
            auto &candidate = app.candidates[app.selected];
            auto key = reinterpret_cast<uintptr_t>(candidate.window);
            if (command == IdApply) {
                app.queue.Allow(key);
                const auto current = styler::InspectInline(candidate.window);
                if (current.supported) ApplyConfigured(current, RuleFor(current));
                else if (!ApplyOuter(current, RuleFor(current))) app.status = current.reason;
                app.managedCount = app.session->Count() + app.frames.count();
                Refresh();
            }
            if (command == IdRestore) {
                SetAutomatic(false);
                app.status = L"已暂停自动接管；" + RestoreWindow(candidate.window);
                app.managedCount = app.session->Count() + app.frames.count();
                Refresh();
            }
        }
        return 0;
    }
    case TrayMessage:
        if (LOWORD(lp) == NIN_SELECT || LOWORD(lp) == NIN_KEYSELECT || LOWORD(lp) == WM_LBUTTONDBLCLK)
            ShowMain();
        else if (LOWORD(lp) == WM_CONTEXTMENU || LOWORD(lp) == WM_RBUTTONUP)
            TrayMenu();
        return 0;
    case WM_CLOSE:
        if (!app.exiting && app.tray) {
            HideMain();
            return 0;
        }
        DestroyWindow(window);
        return 0;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_ENDSESSION:
        if (wp) {
            app.exiting = true;
            DestroyWindow(window);
        }
        return 0;
    case WM_NOTIFY:
        if (reinterpret_cast<NMHDR *>(lp)->idFrom == IdList && reinterpret_cast<NMHDR *>(lp)->code == LVN_ITEMCHANGED)
            Selection();
        return 0;
    case WM_PAINT:
        Paint();
        return 0;
    case WM_ERASEBKGND:
        return TRUE;
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED && app.tray) {
            HideMain();
            return 0;
        }
        if (app.list)
            Layout();
        return 0;
    case WM_DPICHANGED: {
        app.dpi = HIWORD(wp);
        auto rect = reinterpret_cast<RECT *>(lp);
        SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        Fonts();
        Layout();
        return 0;
    }
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO *>(lp)->ptMinTrackSize = {app.Scale(980), app.Scale(620)};
        return 0;
    case WindowEventMessage: {
        if (app.dwmOnly || !app.manageAll || HIWORD(wp) != app.discoveryGeneration)
            return 0;
        wp = LOWORD(wp);
        auto target = reinterpret_cast<HWND>(lp);
        if ((WatchDesktopStartup() && wp != EVENT_OBJECT_CREATE) || wp < EVENT_OBJECT_CREATE ||
            wp > EVENT_OBJECT_HIDE) {
            if (!app.waits.Waiting(target, static_cast<DWORD>(wp)))
                return 0;
            if (wp != EVENT_OBJECT_NAMECHANGE)
                app.waits.Forget(target);
        }
        ++app.eventMessages;
        if (app.desktopStartup) {
            if (wp == EVENT_OBJECT_CREATE)
                ++app.desktopCreations;
            else
                ++app.desktopTransitions;
        }
        DWORD pid{};
        GetWindowThreadProcessId(target, &pid);
        const auto key = reinterpret_cast<uintptr_t>(target);
        if (wp == EVENT_OBJECT_DESTROY || wp == EVENT_OBJECT_HIDE) {
            if (wp == EVENT_OBJECT_DESTROY)
                app.createdWhileWatching.erase(target);
            app.waits.Forget(target);
            const bool keep = wp == EVENT_OBJECT_HIDE && app.session->Owns(target);
            const auto known = app.known.find(target);
            const bool wasKnown = known != app.known.end();
            const bool knownInstance = wasKnown && known->second.pid == pid;
            app.pending.erase(target);
            app.queue.Forget(key);
            // On a real hide, a discovered window can become eligible without
            // having delivered a create event to this controller.
            const auto created = app.createdWhileWatching.find(target);
            const bool watchedCreation = created != app.createdWhileWatching.end() && created->second == pid;
            if (wp == EVENT_OBJECT_HIDE && app.manageAll && !keep && pid && (knownInstance || watchedCreation) &&
                styler::IsDesktopTopLevelWindow(target) && PrepareHiddenTitle(target, pid, 3))
                return 0;
            if (wasKnown) {
                if (!keep) {
                    app.known.erase(target);
                    app.managedCount = app.session->Count() + app.frames.count();
                }
                if (IsWindowVisible(window) && app.page == 2)
                    Refresh();
                else
                    UpdateState();
            }
            return 0;
        }
        if (!app.manageAll || !pid || pid == GetCurrentProcessId() || pid == app.frontendPid ||
            (app.scopePid && pid != app.scopePid) || !styler::IsDesktopTopLevelWindow(target))
            return 0;
        if (wp == EVENT_OBJECT_CREATE && WatchDesktopStartup()) {
            // Bound stale background records without a timer or desktop scan.
            if (app.known.size() >= app.nextPrune)
                ReconcileKnown();
            else
                app.waits.ForgetRetired();
            // A creation supersedes a previous generation even on the same GUI thread.
            app.hiddenAtEnable.erase(target);
            app.waits.Forget(target);
            if (!app.session->Owns(target)) {
                app.known.erase(target);
                app.queue.Forget(key);
            }
#if defined(STYLER_ULTRA_TOOLBARS)
            // A dock manager on this GUI thread is already building the
            // floating caption. A second CREATE request would reserve the
            // child while the manager is publishing its first layout.
            if (styler::FormsDockController(target, GetWindowLongPtrW(target, GWL_STYLE),
                                            GetWindowLongPtrW(target, GWL_EXSTYLE)) == app.window)
                return 0;
#endif
            if (!IsWindowVisible(target)) {
                PrepareHiddenTitle(target, pid, 1);
                if (!app.session->Owns(target) && !IsWindowVisible(target)) {
                    // One first-show fallback, restricted to this HWND and its creating
                    // thread. Do not follow renames or later hide/show cycles.
                    if (!styler::CanPrepareAdapterWindow(target, GetWindowLongPtrW(target, GWL_STYLE),
                                                         GetWindowLongPtrW(target, GWL_EXSTYLE)))
                        return 0;
                    app.waits.Await(target, pid, EVENT_OBJECT_SHOW, WindowEvent);
                    if (!IsWindowVisible(target))
                        return 0;
                    app.waits.Forget(target);
                }
            }
            // An out-of-context CREATE may arrive after ShowWindow returned.
            // Never require a second event to discover an already visible caption.
            if (!app.known.contains(target)) {
                app.pending.insert(target);
                ScheduleDiscovery(true);
            }
            return 0;
        }
        if (wp == EVENT_OBJECT_CREATE || wp == EVENT_OBJECT_NAMECHANGE) {
            const bool owned = app.session->Owns(target);
            if (wp == EVENT_OBJECT_CREATE && !owned)
                app.createdWhileWatching.insert_or_assign(target, pid);
            PrepareHiddenTitle(target, pid, wp == EVENT_OBJECT_CREATE ? 1 : 2);
            return 0;
        }
        if (IsWindowVisible(target)) {
            app.waits.Forget(target);
            const bool owned = app.session->Owns(target);
            if (owned)
                app.createdWhileWatching.erase(target);
            // Releasing a startup cloak must not enqueue another discovery for its own lease.
            if (owned && wp == EVENT_OBJECT_UNCLOAKED)
                return 0;
            if (owned && app.known.contains(target)) {
                if (wp == EVENT_OBJECT_SHOW) {
                    if (IsWindowVisible(window) && app.page == 2)
                        Refresh();
                    else
                        UpdateState();
                }
            } else {
                if (wp == EVENT_SYSTEM_FOREGROUND) {
                    if (!app.queue.ActivateOnce(key, pid))
                        return 0;
                } else if (wp == EVENT_OBJECT_SHOW || wp == EVENT_OBJECT_UNCLOAKED || wp == EVENT_SYSTEM_MINIMIZEEND)
                    app.queue.RearmDeferred(key);
                app.pending.insert(target);
                ScheduleDiscovery(wp == EVENT_OBJECT_SHOW || wp == EVENT_OBJECT_UNCLOAKED ||
                                  wp == EVENT_SYSTEM_MINIMIZEEND);
            }
        }
        return 0;
    }
    case DiscoverMessage:
        ManageWindows();
        return 0;
#ifdef STYLER_QT_FRONTEND
    case FrontendExitedMessage:
        ReapFrontendProcess();
        return 0;
#endif
    case FolderMessage:
        if (wp == app.discoveryGeneration && app.manageAll && !app.exiting && app.folders.Active()) {
            ++app.folderRequests;
            if (app.folderPass != 1) {
                app.folderPass = 0;
                ScheduleFolders();
            }
        }
        return 0;
    case WM_TIMER:
        if (wp == FolderTimer) {
            KillTimer(window, FolderTimer);
            if (!app.folderPass) return 0;
            const auto found = CollectFolders();
            app.folderRequests -= std::min(found, app.folderRequests);
            ScheduleFolders();
            return 0;
        }
        if ((wp == 4 && app.discovery == App::Discovery::Timer) || wp == 5)
            ManageWindows();
        return 0;
    case WM_DESTROY:
        RemovePropW(window, styler::AutomaticDialogsProperty);
        app.manageAll = false;
        UpdateDiscoveryEvents(false);
        RemoveTray();
        RemovePropW(window, PrimaryProperty);
        RemovePropW(window, app.instanceProperty.c_str());
        if (app.frontend && IsWindow(app.frontend))
            PostMessageW(app.frontend, WM_CLOSE, 0, 0);
        app.frames.clear();
        app.session.reset();
#ifdef STYLER_QT_FRONTEND
        ReleaseFrontendProcess();
#endif
        if (app.icon) {
            DestroyIcon(app.icon);
            app.icon = nullptr;
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wp, lp);
}
} // namespace
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
#ifdef STYLER_QT_FRONTEND
    (void)show;
#endif
    int count{};
    auto arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!arguments)
        return ERROR_INVALID_PARAMETER;
    bool valid = true;
    for (int i = 1; i < count; ++i) {
        if (!wcscmp(arguments[i], L"--background"))
            app.background = true;
        else if (!wcscmp(arguments[i], L"--dwm-only"))
            app.dwmOnly = true;
        else if (!wcscmp(arguments[i], L"--paused"))
            app.paused = true;
        else if (!wcscmp(arguments[i], L"--scope-new-test-title"))
            app.scopeNewTestTitle = true;
        else if (!wcscmp(arguments[i], L"--verify-startup"))
            app.verifyStartup = true;
        else if (!wcscmp(arguments[i], L"--desktop-startup"))
            app.desktopStartup = true;
        else if (!wcscmp(arguments[i], L"--test-mode") && i + 1 < count) {
            app.scope.testId = arguments[++i];
            valid = styler::settings::ValidTestId(app.scope.testId);
        } else if (!wcscmp(arguments[i], L"--scope-pid") && i + 1 < count) {
            wchar_t *end{};
            app.scopePid = wcstoul(arguments[++i], &end, 10);
            valid = app.scopePid && end && !*end;
        } else
            valid = false;
        if (!valid)
            break;
    }
    LocalFree(arguments);
    // The production executable and its ordinary startup shortcut both
    // use one enumeration plus presentation events. Keep test modes explicit.
    if (app.scope.testId.empty() && !app.desktopStartup && !app.verifyStartup)
        app.dwmOnly = true;
    // PID scoping is permitted only in isolated tests, not production selection.
    if ((app.dwmOnly && (app.desktopStartup || !app.scope.testId.empty() || app.verifyStartup)) ||
        (app.scopePid && app.scope.testId.empty()) || (app.verifyStartup && !app.scopePid) ||
        (app.scopeNewTestTitle && (!app.scopePid || app.verifyStartup)) || (app.desktopStartup && app.scopePid))
        valid = false;
    if (app.desktopStartup && !app.scope.testId.empty()) {
        wchar_t desktop[128]{};
        valid = valid &&
                GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof(desktop),
                                          nullptr) &&
                std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix);
    }
#ifdef STYLER_SNAPSHOT_FIXTURE
    // Only the unshipped fixture can select this mode in a PID-scoped
    // test namespace. Production command-line validation stays unchanged.
    if (app.scopePid && app.scope.testId.starts_with(L"snapshot-")) {
        wchar_t name[128]{};
        valid = valid && !app.verifyStartup && !app.scopeNewTestTitle &&
                GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, name, sizeof(name), nullptr) &&
                std::wstring_view(name).starts_with(styler::StartupTestDesktopPrefix);
        app.dwmOnly = true;
    }
#endif
    if (!valid)
        return ERROR_INVALID_PARAMETER;
    auto mutexName = L"Local\\" + app.scope.TaskName() + L"-Controller";
    app.instanceProperty = L"Macdows.WindowChanger.Instance." + app.scope.TaskName();
    auto mutex = CreateMutexW(nullptr, FALSE, mutexName.c_str());
    if (!mutex)
        return static_cast<int>(GetLastError());
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        struct Search {
            HWND found{};
            const wchar_t *property{};
        } search{nullptr, app.instanceProperty.c_str()};
        EnumWindows(
            [](HWND window, LPARAM data) -> BOOL {
                if (GetPropW(window, reinterpret_cast<Search *>(data)->property)) {
                    reinterpret_cast<Search *>(data)->found = window;
                    return FALSE;
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&search));
        if (search.found) {
            DWORD pid{};
            GetWindowThreadProcessId(search.found, &pid);
            AllowSetForegroundWindow(pid);
            PostMessageW(search.found, ShowMessage(), 0, 0);
        }
        CloseHandle(mutex);
        return 0;
    }
    auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    wchar_t path[32768]{};
    GetModuleFileNameW(nullptr, path, 32768);
    app.executable = path;
    app.manageAll = !app.paused && styler::settings::LoadAutoManage(app.scope);
    InitCommonControls();
    WNDCLASSEXW cls{sizeof(cls)};
    cls.lpfnWndProc = Procedure;
    cls.hInstance = instance;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.lpszClassName = styler::ControllerClass;
    RegisterClassExW(&cls);
    app.dpi = GetDpiForSystem();
    auto window = CreateWindowExW(0, cls.lpszClassName, L"macdowsOS WindowChanger Beta  By 雾蓝回针MistBlueSt",
                                  WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, app.Scale(1000),
                                  app.Scale(680), nullptr, nullptr, instance, nullptr);
    int result = 1;
    if (window) {
        // Explicit background startup stays headless while Explorer/tray is
        // unavailable. Opening the app again still reaches ShowMessage().
        if (!app.background) {
#ifdef STYLER_QT_FRONTEND
            ShowMain();
#else
            ShowWindow(window, show);
#endif
        }
        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0)
            if (!IsDialogMessageW(window, &message)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        result = static_cast<int>(message.wParam);
    }
    for (auto font : {app.body, app.heading, app.detailFont})
        if (font)
            DeleteObject(font);
    app.folders.Stop();
    if (SUCCEEDED(com))
        CoUninitialize();
    CloseHandle(mutex);
    return result;
}
