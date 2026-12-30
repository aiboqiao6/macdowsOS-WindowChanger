// Test-only host: acknowledges startup registration without delivering events,
// while Apply/Restore use the real generic Session on explicitly owned fixtures.
#include "host-client.h"
#include <memory>
namespace {
HWND parent{}, host{};
HANDLE parentProcess{}, parentWait{};
std::unique_ptr<styler::Session> session;
constexpr UINT ParentExited = WM_APP + 81;
void CALLBACK Exited(void *value, BOOLEAN) {
    PostMessageW(static_cast<HWND>(value), ParentExited, 0, 0);
}
LRESULT CALLBACK Proc(HWND w, UINT m, WPARAM p, LPARAM l) {
    if (m == WM_COPYDATA && reinterpret_cast<HWND>(p) == parent)
        return 1;
    if (m == styler::HostMessage() && IsWindow(parent)) {
        const auto command = static_cast<styler::HostCommand>(p & 255);
        if (command == styler::HostCommand::Apply) {
            const auto options = static_cast<UINT_PTR>(p >> 8);
            auto result = session->Apply(
                reinterpret_cast<HWND>(l), static_cast<styler::Adapter>(0), options & ~styler::BeforeShowFlag,
                options & styler::BeforeShowFlag ? styler::AttachTiming::BeforeShow : styler::AttachTiming::Visible);
            SetWindowTextW(w, result.message.c_str());
            return result.ok ? (result.appearanceAccepted ? 1 : 2) : 0;
        }
        if (command == styler::HostCommand::Restore)
            return session->Restore(reinterpret_cast<HWND>(l)).ok;
        if (command == styler::HostCommand::RestoreAll)
            return session->RestoreAll().ok;
        if (command == styler::HostCommand::Count)
            return static_cast<LRESULT>(session->Count());
        if (command == styler::HostCommand::Query)
            return styler::Acknowledged;
        if (command == styler::HostCommand::StopStartup)
            return 1;
        if (command == styler::HostCommand::Stop) {
            session->RestoreAll();
            PostMessageW(w, WM_CLOSE, 0, 0);
            return 1;
        }
    }
    if (m == ParentExited) {
        session->RestoreAll();
        DestroyWindow(w);
        return 0;
    }
    if (m == WM_CLOSE) {
        session->RestoreAll();
        DestroyWindow(w);
        return 0;
    }
    if (m == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, m, p, l);
}
} // namespace
int wmain(int argc, wchar_t **argv) {
    if (argc != 3 || wcscmp(argv[1], L"--owner"))
        return 2;
    parent = reinterpret_cast<HWND>(static_cast<UINT_PTR>(_wcstoui64(argv[2], nullptr, 10)));
    DWORD pid{};
    if (!GetWindowThreadProcessId(parent, &pid))
        return 2;
    // The controller constructs its helper during WM_CREATE, before publishing
    // Primary.v3. Validate the already registered class at this lifecycle point.
    wchar_t parentClass[128]{};
    if (!GetClassNameW(parent, parentClass, ARRAYSIZE(parentClass)) || wcscmp(parentClass, styler::ControllerClass))
        return 2;
    parentProcess = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!parentProcess)
        return 2;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = Proc;
    cls.lpszClassName = styler::HostClass;
    RegisterClassW(&cls);
    host = CreateWindowW(cls.lpszClassName, L"Owned no-delivery fixture host", 0, 0, 0, 0, 0, nullptr, nullptr,
                         cls.hInstance, nullptr);
    if (!host)
        return 2;
    session = std::make_unique<styler::Session>(host);
    if (!RegisterWaitForSingleObject(&parentWait, parentProcess, Exited, host, INFINITE, WT_EXECUTEONLYONCE))
        return 2;
    SetPropW(host, styler::HostParentProperty, parent);
    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (parentWait)
        UnregisterWaitEx(parentWait, INVALID_HANDLE_VALUE);
    session.reset();
    CloseHandle(parentProcess);
    return 0;
}
