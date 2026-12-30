#include "host-client.h"
#include "visual.h"
#include "session.h"
#include "startup-hook.h"
#include <memory>
#include <algorithm>
#include <dwmapi.h>
#include "window-rules.h"

namespace {
HWND parentWindow{};
std::unique_ptr<styler::VisualSession> session;
std::unique_ptr<styler::Session> direct;
// DWM attributes belong to the HWND. Do not undo a later application write,
// or mistake a recycled handle for a window in this controller's session.
struct AppearanceState {
    DWORD pid{};
    HANDLE owner{}, lease{};
    struct Value {
        DWORD original{}, applied{};
        bool changed{};
    };
    std::array<Value, 3> values{};
};
std::map<HWND, AppearanceState> appearances;

bool UpdateAppearance(HWND window, DWORD pid, styler::settings::Appearance settings) {
    const auto owner = GetPropW(window, styler::OwnerProperty);
    const auto lease = GetPropW(window, styler::OwnerLeaseProperty);
    DWORD actual{};
    GetWindowThreadProcessId(window, &actual);
    if (!owner || !actual || actual != pid || !direct || !direct->Owns(window)) {
        appearances.erase(window);
        return false;
    }
    if (!settings.Packed() && !appearances.contains(window))
        return true;
    auto &state = appearances[window];
    if (state.pid != pid || state.owner != owner || state.lease != lease)
        state = {pid, owner, lease};
    DWORD light = 1, size = sizeof(light);
    if (settings.theme == 1)
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    const DWORD dark = settings.theme == 3 || (settings.theme == 1 && !light);
    constexpr DWORD attributes[]{DWMWA_USE_IMMERSIVE_DARK_MODE, DWMWA_SYSTEMBACKDROP_TYPE,
                                 DWMWA_WINDOW_CORNER_PREFERENCE};
    const DWORD choices[]{settings.theme, settings.backdrop, settings.corner};
    const DWORD desired[]{dark, settings.backdrop, settings.corner};
    bool ok = true, changed = false;
    for (size_t i = 0; i < state.values.size(); ++i) {
        auto &v = state.values[i];
        if (!choices[i] && !v.changed)
            continue;
        DWORD current{};
        if (FAILED(DwmGetWindowAttribute(window, attributes[i], &current, sizeof(current)))) {
            ok = false;
            continue;
        }
        if (v.changed && current != v.applied)
            v.changed = false;
        if (!choices[i] && !v.changed)
            continue;
        if (!v.changed)
            v.original = current;
        const DWORD next = choices[i] ? desired[i] : v.original;
        if (current != next) {
            if (FAILED(DwmSetWindowAttribute(window, attributes[i], &next, sizeof(next)))) {
                ok = false;
                continue;
            }
            changed = true;
        }
        v.applied = next;
        v.changed = next != v.original;
    }
    if (std::none_of(state.values.begin(), state.values.end(), [](const auto &v) { return v.changed; }))
        appearances.erase(window);
    if (changed)
        PostMessageW(window, WM_THEMECHANGED, 0, 0);
    return ok;
}
void RestoreAppearance(HWND window) {
    if (auto it = appearances.find(window); it != appearances.end()) {
        UpdateAppearance(window, it->second.pid, {});
        appearances.erase(window);
    }
}
void RestoreAppearances() {
    while (!appearances.empty())
        RestoreAppearance(appearances.begin()->first);
}
bool ApplyPackedAppearance(HWND target, UINT_PTR value) {
    if (!direct || !styler::ValidAppearance(value) || !direct->Owns(target))
        return false;
    DWORD pid{};
    GetWindowThreadProcessId(target, &pid);
    return UpdateAppearance(target, pid,
                            {unsigned(value & 15), unsigned((value >> 4) & 15), unsigned((value >> 8) & 15)});
}
styler::Result RestoreAll() {
    RestoreAppearances();
    return direct ? direct->RestoreAll() : session->RestoreAll();
}
bool stopping{};
bool RestoreForExit() {
    RestoreAppearances();
    return direct ? direct->RestoreForExit() : session->RestoreAll().ok;
}
bool BeginStop() {
    if (stopping) return false;
    stopping = true;
    // The lease-specific queued detach and owner-exit watch cover busy owners.
    RestoreForExit();
    return true;
}
LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM param, LPARAM data) {
    if (message == styler::AppearanceMessage() && !stopping)
        return ApplyPackedAppearance(reinterpret_cast<HWND>(param), data) ? styler::Acknowledged : 0;
    if (message == WM_COPYDATA && direct && !stopping && reinterpret_cast<HWND>(param) == parentWindow) {
        const auto *request = reinterpret_cast<const COPYDATASTRUCT *>(data);
        if (!request || !request->dwData || request->dwData > MAXDWORD || !request->lpData || !request->cbData ||
            request->cbData % sizeof(wchar_t) || request->cbData / sizeof(wchar_t) >= styler::StartupRuleCapacity)
            return FALSE;
        auto pid = static_cast<DWORD>(request->dwData);
        if (reinterpret_cast<UINT_PTR>(GetPropW(parentWindow, styler::StartupTargetProperty)) != pid)
            return FALSE;
        auto rules = std::wstring(static_cast<const wchar_t *>(request->lpData), request->cbData / sizeof(wchar_t));
        const bool ready = direct->WatchStartup(pid, rules);
        const auto error = GetLastError();
        SetWindowTextW(window,
                       ready ? L"Startup hook ready" : (L"Startup hook failed: " + std::to_wstring(error)).c_str());
        // Acknowledgement is 1. An error is returned as Win32 error + 1,
        // using the same reply representation across 32-bit and 64-bit hosts.
        return ready ? 1 : static_cast<LRESULT>((error ? error : ERROR_GEN_FAILURE) + 1);
    }
    if (message == styler::StartupAdoptMessage() && direct) {
#if defined(STYLER_ULTRA_TOOLBARS)
        if (param == 283)
            return !stopping && direct->AdoptReopenedToolbar(reinterpret_cast<HWND>(data));
#endif
        direct->AdoptStartup(reinterpret_cast<HWND>(data));
        return 0;
    }
    if (message == styler::HostMessage()) {
        switch (static_cast<styler::HostCommand>(param & 0xff)) {
        case styler::HostCommand::Apply: {
            if (stopping)
                return 0;
            auto target = reinterpret_cast<HWND>(data);
            const auto options = static_cast<UINT_PTR>(param >> 8);
            const auto timing =
                options & styler::BeforeShowFlag ? styler::AttachTiming::BeforeShow : styler::AttachTiming::Visible;
            auto result = direct ? direct->Apply(target, static_cast<styler::Adapter>(0),
                                                 options & ~styler::BeforeShowFlag, timing)
                                 : session->Apply(target);
            const auto appearance = options & ~styler::BeforeShowFlag;
            if (direct && result.ok && appearance != styler::DefaultAppearance)
                result.appearanceAccepted = ApplyPackedAppearance(target, appearance);
            SetWindowTextW(window, result.message.c_str());
            using Reply = styler::HostApplyReply;
            if (result.waitingForShow)
                return static_cast<LRESULT>(Reply::WaitingForShow);
            if (result.layoutDeclined)
                return static_cast<LRESULT>(Reply::LayoutDeclined);
            if (!result.ok)
                return static_cast<LRESULT>(Reply::Failed);
            return static_cast<LRESULT>(result.appearanceAccepted ? Reply::Attached : Reply::AppearanceIncomplete);
        }
        case styler::HostCommand::Restore:
            RestoreAppearance(reinterpret_cast<HWND>(data));
            return (direct ? direct->Restore(reinterpret_cast<HWND>(data))
                           : session->Restore(reinterpret_cast<HWND>(data)))
                .ok;
        case styler::HostCommand::RestoreAll:
            return RestoreAll().ok;
        case styler::HostCommand::Count:
            std::erase_if(appearances, [](const auto &entry) {
                return !direct || !direct->Owns(entry.first) ||
                       GetPropW(entry.first, styler::OwnerLeaseProperty) != entry.second.lease;
            });
            return static_cast<LRESULT>(direct ? direct->Count() : session->Count());
        case styler::HostCommand::Query:
            return styler::Acknowledged;
        case styler::HostCommand::StopStartup:
            if (direct)
                direct->StopStartup();
            return 1;
        case styler::HostCommand::Stop:
            if (BeginStop())
                PostMessageW(window, WM_CLOSE, 0, 0);
            return 1;
        }
    }
    if (message == WM_DESTROY) {
        direct.reset();
        session.reset();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, param, data);
}
} // namespace
int wmain(int argc, wchar_t **argv) {
    const wchar_t *readyName = nullptr;
    if (argc >= 5 && !wcscmp(argv[argc - 2], L"--ready")) {
        readyName = argv[argc - 1];
        argc -= 2;
    }
    if ((argc != 3 && argc != 4) || wcscmp(argv[1], L"--owner") != 0)
        return 2;
    parentWindow = reinterpret_cast<HWND>(static_cast<UINT_PTR>(_wcstoui64(argv[2], nullptr, 10)));
    if (!IsWindow(parentWindow))
        return 2;
    DWORD parentPid{};
    GetWindowThreadProcessId(parentWindow, &parentPid);
    const HANDLE parentProcess = OpenProcess(SYNCHRONIZE, FALSE, parentPid);
    if (!parentProcess)
        return 3;
    WNDCLASSW cls{};
    cls.lpfnWndProc = Procedure;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = styler::HostClass;
    RegisterClassW(&cls);
    HWND window = CreateWindowExW(0, cls.lpszClassName, L"Window appearance host", 0, 0, 0, 0, 0, nullptr, nullptr,
                                  cls.hInstance, nullptr);
    if (!window) {
        CloseHandle(parentProcess);
        return 4;
    }
    if (argc == 4 && wcscmp(argv[3], L"--visual-only") == 0)
        session = std::make_unique<styler::VisualSession>(window);
    else
        direct = std::make_unique<styler::Session>(window);
    if (!SetPropW(window, styler::HostParentProperty, parentWindow)) {
        DestroyWindow(window);
        CloseHandle(parentProcess);
        return 4;
    }
    if (readyName) {
        HANDLE ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, readyName);
        const bool published = ready && SetEvent(ready);
        if (ready) CloseHandle(ready);
        if (!published) {
            DestroyWindow(window);
            CloseHandle(parentProcess);
            return 4;
        }
    }
    int exitCode = 0;
    for (;;) {
        MSG message{};
        if (stopping) {
            if (GetMessageW(&message, nullptr, 0, 0) <= 0)
                break;
        } else {
            // Wait for owner exit and window messages without periodic checks.
            const DWORD wake =
                MsgWaitForMultipleObjectsEx(1, &parentProcess, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (wake != WAIT_OBJECT_0 + 1) {
                if (wake == WAIT_FAILED)
                    exitCode = 5;
                if (BeginStop())
                    DestroyWindow(window);
                continue;
            }
            if (!PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
                continue;
            if (message.message == WM_QUIT)
                break;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    CloseHandle(parentProcess);
    return exitCode;
}
