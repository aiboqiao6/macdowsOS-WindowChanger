#include "../../host-client.h"
#include <iostream>
namespace {
HWND found{};
DWORD targetPid{};
bool Find() {
    EnumWindows(
        [](HWND w, LPARAM) -> BOOL {
            DWORD pid{};
            GetWindowThreadProcessId(w, &pid);
            if (pid == targetPid && GetPropW(w, styler::SampleProperty)) {
                found = w;
                return FALSE;
            }
            return TRUE;
        },
        0);
    return found != nullptr;
}
} // namespace
int wmain(int argc, wchar_t **argv) {
    if (argc != 2)
        return 2;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = styler::ControllerClass;
    RegisterClassW(&cls);
    HWND owner =
        CreateWindowExW(0, cls.lpszClassName, L"ABI test", 0, 0, 0, 0, 0, nullptr, nullptr, cls.hInstance, nullptr);
    std::wstring line = L"\"" + std::wstring(argv[1]) + L"\" --startup-fixture";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(argv[1], line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup,
                        &child))
        return 3;
    CloseHandle(child.hThread);
    targetPid = child.dwProcessId;
    for (int i = 0; i < 200 && !Find(); ++i)
        Sleep(20);
    if (found) {
        for (int i = 0; i < 100 && !GetPropW(found, styler::SamplePaintProperty); ++i)
            Sleep(10);
        Sleep(150);
    }
    bool ok = found != nullptr;
    if (found) {
        RECT before{}, after{};
        GetClientRect(found, &before);
        const auto style = GetWindowLongPtrW(found, GWL_STYLE);
        const auto extended = GetWindowLongPtrW(found, GWL_EXSTYLE);
        styler::GuardedSession session(owner);
        const auto result = session.Apply(found);
        GetClientRect(found, &after);
        const bool rejected = !result.ok && result.layoutDeclined;
        const bool preserved = EqualRect(&before, &after) && GetWindowLongPtrW(found, GWL_STYLE) == style &&
            GetWindowLongPtrW(found, GWL_EXSTYLE) == extended && !GetPropW(found, styler::OwnerProperty) &&
            !GetPropW(found, styler::AdapterProperty) && !GetPropW(found, styler::RequestProperty);
        std::cout << "host-reported-layout-decline=" << rejected
                  << "; original-window-preserved=" << preserved << std::endl;
        ok = rejected && preserved;
    }
    if (found)
        PostMessageW(found, WM_CLOSE, 0, 0);
    if (WaitForSingleObject(child.hProcess, 4000) != WAIT_OBJECT_0)
        TerminateProcess(child.hProcess, 99);
    CloseHandle(child.hProcess);
    DestroyWindow(owner);
    std::cout << (ok ? "PASS " : "FAIL ")
              << "declined original layouts keep their existing window controls"
              << std::endl;
    return ok ? 0 : 1;
}
