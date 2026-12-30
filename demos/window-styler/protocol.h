#pragma once
#include <windows.h>
#include <tlhelp32.h>
#include <vector>

namespace styler {
inline bool IsClassicConsoleWindow(HWND window) {
    wchar_t name[64]{};
    return GetClassNameW(window, name, ARRAYSIZE(name)) && wcscmp(name, L"ConsoleWindowClass") == 0;
}
inline bool IsWindowOnThread(HWND window, DWORD thread) {
    struct Search {
        HWND target;
        bool found{};
    } search{window};
    EnumThreadWindows(
        thread,
        [](HWND candidate, LPARAM parameter) -> BOOL {
            auto &search = *reinterpret_cast<Search *>(parameter);
            search.found = candidate == search.target;
            return !search.found;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.found;
}
// ConsoleWindowClass virtualizes both the process and thread returned by
// GetWindowThreadProcessId. Enumerate the actual host's GUI threads instead.
inline DWORD WindowThreadProcessId(HWND window, DWORD *processId) {
    DWORD reported{};
    DWORD thread = GetWindowThreadProcessId(window, &reported);
    if (IsClassicConsoleWindow(window)) {
        std::vector<DWORD> hosts;
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W e{sizeof(e)};
            if (Process32FirstW(snapshot, &e))
                do {
                    if (_wcsicmp(e.szExeFile, L"conhost.exe") == 0 || _wcsicmp(e.szExeFile, L"OpenConsole.exe") == 0)
                        hosts.push_back(e.th32ProcessID);
                } while (Process32NextW(snapshot, &e));
            CloseHandle(snapshot);
        }
        reported = 0;
        thread = 0;
        snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snapshot != INVALID_HANDLE_VALUE) {
            THREADENTRY32 e{sizeof(e)};
            if (Thread32First(snapshot, &e))
                do {
                    bool host = false;
                    for (DWORD pid : hosts)
                        if (pid == e.th32OwnerProcessID) {
                            host = true;
                            break;
                        }
                    if (!host)
                        continue;
                    if (IsWindowOnThread(window, e.th32ThreadID)) {
                        reported = e.th32OwnerProcessID;
                        thread = e.th32ThreadID;
                        break;
                    }
                } while (Thread32Next(snapshot, &e));
            CloseHandle(snapshot);
        }
    }
    if (processId)
        *processId = reported;
    return thread;
}
inline constexpr UINT_PTR Qt6WidgetsAdapter = 256;
inline constexpr UINT_PTR Qt5WidgetsAdapter = 284;
inline constexpr bool IsQtWidgetsAdapter(UINT_PTR id) {
    return id == Qt6WidgetsAdapter || id == Qt5WidgetsAdapter;
}
inline constexpr UINT_PTR HostedWinUIAdapter = 291;
inline constexpr UINT_PTR NotepadTabCaptionAdapter = 293;
enum class Adapter : UINT_PTR {
    Native = 1,
    Extended = 2,
    Dwm = 3,
    Automatic = 255
};
inline bool FrameworkAdapter(Adapter a) {
    return a == Adapter::Automatic || static_cast<UINT_PTR>(a) >= 256;
}
inline constexpr wchar_t InlineProperty[] = L"Macdows.WindowStyler.Inline.v4";
inline constexpr wchar_t InlineControlProperty[] = L"Macdows.WindowStyler.Inline.Control.v4";
inline constexpr wchar_t HostClass[] = L"Macdows.WindowStyler.VisualHost.v2";
inline constexpr wchar_t HostParentProperty[] = L"Macdows.WindowStyler.Host.Parent.v2";
inline constexpr wchar_t ControllerClass[] = L"Macdows.WindowStyler.Controller.v1";
inline constexpr wchar_t TargetClass[] = L"Macdows.WindowStyler.Sample.v1";
inline constexpr wchar_t OwnerProperty[] = L"Macdows.WindowStyler.Owner.v1";
inline constexpr wchar_t RegionWaitProperty[] = L"Macdows.WindowStyler.RegionWait.v1";
inline UINT RegionWaitMessage() {
    static const UINT message = RegisterWindowMessageW(RegionWaitProperty);
    return message;
}
inline constexpr wchar_t OwnerLeaseProperty[] = L"Macdows.WindowStyler.OwnerLease.v1";
enum class AttachTiming {
    Visible,
    BeforeShow
};
inline constexpr UINT_PTR DefaultAppearance = 0x1000;
// Kept outside the appearance value range in both the host request and the HWND property.
inline constexpr UINT_PTR BeforeShowFlag = 0x2000;
inline constexpr DWORD AppearanceIncomplete = 0x20000001;
inline constexpr DWORD TitlePreparationPending = 0x20000002;
inline bool ValidAppearance(UINT_PTR value) {
    return value <= 0xfff && (value & 15) <= 3 && ((value >> 4) & 15) <= 4 && ((value >> 8) & 15) <= 3;
}
inline constexpr wchar_t InitialAppearanceProperty[] = L"Macdows.WindowStyler.InitialAppearance.v1";
inline constexpr wchar_t ResultProperty[] = L"Macdows.WindowStyler.Result.v1";
inline constexpr wchar_t RequestProperty[] = L"Macdows.WindowStyler.Request.v1";
inline constexpr wchar_t PendingShowProperty[] = L"Macdows.WindowStyler.PendingShow.v1";
// Shared authorization for same-thread owned titles. Keep the original
// property string for the managed WPF client.
inline constexpr wchar_t AutomaticDialogsProperty[] = L"Macdows.WindowStyler.Wpf.AutomaticDialogs.v1";
inline constexpr wchar_t QtOwnedPendingProperty[] = L"Macdows.WindowStyler.Qt.OwnedPending.v1";
inline constexpr wchar_t AwaitingDialogProperty[] = L"Macdows.WindowStyler.Wpf.AwaitingDialog.v1";
inline constexpr wchar_t OwnedDialogProperty[] = L"Macdows.WindowStyler.Wpf.OwnedDialog.v1";
inline constexpr wchar_t AdapterProperty[] = L"Macdows.WindowStyler.Adapter.v1";
namespace chrome {
inline constexpr wchar_t OriginalTitleProperty[] = L"Macdows.WindowStyler.OriginalTitle.v1";
}
inline bool IsOriginalTitlePending(HWND window) {
    return GetPropW(window, chrome::OriginalTitleProperty) == reinterpret_cast<HANDLE>(2);
}
namespace style_view {
inline constexpr wchar_t StyleProperty[] = L"Macdows.WindowStyler.NetUI.SystemMenu.v1";
}
inline bool HasNativeCloseOnlyCaption(HWND window) {
    constexpr LONG_PTR excluded = WS_EX_NOREDIRECTIONBITMAP | WS_EX_CONTEXTHELP | WS_EX_LAYOUTRTL | WS_EX_RTLREADING;
    if ((GetWindowLongPtrW(window, GWL_EXSTYLE) & excluded) || GetMenu(window))
        return false;
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    // The real WS_SYSMENU bit is temporarily cleared by the caption lease.
    const auto requested = GetPropW(window, style_view::StyleProperty);
    const bool hasSystemMenu = requested ? requested == reinterpret_cast<HANDLE>(1) : style & WS_SYSMENU;
    return hasSystemMenu && (style & WS_CAPTION) == WS_CAPTION && !(style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX));
}
inline bool HasRedirectedCloseOnlyCaption(HWND window) {
    const auto awareness = GetAwarenessFromDpiAwarenessContext(GetWindowDpiAwarenessContext(window));
    return (awareness == DPI_AWARENESS_UNAWARE || awareness == DPI_AWARENESS_SYSTEM_AWARE) &&
           !(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) && HasNativeCloseOnlyCaption(window);
}
inline bool HasNativeCompositionTitle(HWND window, Adapter adapter) {
    return adapter == Adapter::Native && ((GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP) ||
                                          HasRedirectedCloseOnlyCaption(window));
}
// Attachment timing is captured in the target thread, independently of delayed SHOW notifications.
// 1 = hidden, 2 = ordinary visible attach, 3 = visible but toolkit has not painted.
inline constexpr UINT_PTR PreparedBeforeFirstPaint = 3;
inline constexpr wchar_t AttachTimingProperty[] = L"Macdows.WindowStyler.AttachTiming.v1";
inline constexpr wchar_t SynchronousStartupProperty[] = L"Macdows.WindowStyler.Startup.Synchronous.v1";
inline constexpr wchar_t SampleProperty[] = L"Macdows.WindowStyler.Sample";
inline constexpr wchar_t SamplePaintProperty[] = L"Macdows.WindowStyler.Sample.PaintCount";
inline constexpr UINT SampleCreateStartupWindow = WM_APP + 44;
inline constexpr UINT SampleShowStartupWindow = WM_APP + 45;
inline constexpr UINT SampleNameStartupWindow = WM_APP + 46;
enum class SampleStartupMode : LPARAM {
    Hidden,
    ShowImmediately,
    VisibleAtCreation,
    TitleLater,
    TitleBeforeImmediateShow,
    SwitchFrameBeforeShow
};
inline constexpr wchar_t SampleShowStateProperty[] = L"Macdows.WindowStyler.Sample.FirstShow";
inline constexpr wchar_t SamplePaintStateProperty[] = L"Macdows.WindowStyler.Sample.FirstVisiblePaint";
inline constexpr wchar_t VisualMaskProperty[] = L"Macdows.WindowStyler.Visual.Accepted.v2";
inline constexpr wchar_t VisualChangedProperty[] = L"Macdows.WindowStyler.Visual.Changed.v2";
inline constexpr WPARAM Version = 0x10001;
struct ThreadBootstrapV1 {
    DWORD size = sizeof(ThreadBootstrapV1);
    DWORD version = static_cast<DWORD>(Version);
    HWND window{}, owner{};
    ULONGLONG deadline{}; // Same boot clock in host and target; late workers must not apply.
};
inline constexpr LRESULT Acknowledged = 0x4D414357;
inline constexpr LRESULT TransitionBusy = Acknowledged + 1;
inline UINT ApplyMessage() {
    static UINT id = RegisterWindowMessageW(L"Macdows.WindowStyler.Apply.v1");
    return id;
}
inline UINT DetachMessage() {
    static UINT id = RegisterWindowMessageW(L"Macdows.WindowStyler.Detach.v1");
    return id;
}
inline UINT QueuedDetachMessage() {
    static UINT id = RegisterWindowMessageW(L"Macdows.WindowStyler.QueuedDetach.v1");
    return id;
}
inline UINT QueryMessage() {
    static UINT id = RegisterWindowMessageW(L"Macdows.WindowStyler.Query.v1");
    return id;
}
// Scalar-only appearance request: low nibbles are theme, backdrop and corner.
inline UINT AppearanceMessage() {
    static UINT id = RegisterWindowMessageW(L"Macdows.WindowStyler.Appearance.v1");
    return id;
}
inline UINT RefreshMessage() {
    static UINT id = RegisterWindowMessageW(L"Macdows.WindowStyler.Refresh.v1");
    return id;
}
// Scalar-only diagnostics keep pointers out of cross-process messages.
enum class Metric : WPARAM {
    CaptionPaints = 1,
    ClientPaints,
    Refreshes,
    CaptionTop,
    CaptionBottom,
    AdapterMode,
    InlineLeft,
    InlineTop,
    InlineWidth,
    InlineHeight,
    InlineTabsLeft,
    InlineOriginalButtonsVisible,
    InlineKind,
    InlineTabIndex,
    InlineOriginalButtonsEnabled,
    // Screen-physical center coordinates; lParam is the button index (0..2).
    ButtonCenterX,
    ButtonCenterY,
    // Read-only startup/layout flags; upper 16 bits count pending title callbacks.
    PreparationState,
    NativeFrameRestoreError,
    ApplicationCaptionProbeStage,
    StartupApplicationCaptionProbeStage,
    StartupCloak,
    // Physical centers of the caption buttons replaced by the active adapter.
    OriginalButtonCenterX,
    OriginalButtonCenterY,
    ViewsLayoutPaintsDeferred,
    HostedThemeLayoutChecks,
    HostedXamlThemeLayoutChecks,
    WpfEnabledLights = 28,
    WpfGroupedDialog
};
inline UINT DiagnosticMessage() {
    static UINT id = RegisterWindowMessageW(L"Macdows.WindowStyler.Diagnostics.v1");
    return id;
}
} // namespace styler
