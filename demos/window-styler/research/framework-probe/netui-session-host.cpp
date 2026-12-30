#include "../../session.h"
#include <iostream>
#include <string_view>

namespace {
LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_CLOSE) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(hwnd,msg,w,l);
}
}
int wmain(int argc, wchar_t** argv) {
    wchar_t name[128]{};
    DWORD needed{};
    if (argc != 2 || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME,
                 name, sizeof(name), &needed) || !std::wstring_view(name).starts_with(L"WindowChanger-Capture-"))
        return ERROR_NOT_SUPPORTED;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto h = reinterpret_cast<HWND>(wcstoull(argv[1], nullptr, 0));
    WNDCLASSW wc{};
    wc.lpfnWndProc = Proc;
    wc.lpszClassName = styler::ControllerClass;
    wc.hInstance = GetModuleHandleW(nullptr);
    if (!RegisterClassW(&wc)) return GetLastError();
    auto controller = CreateWindowW(wc.lpszClassName, L"NetUI session", 0, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);
    if (!controller) return GetLastError();
    int code{};
    {
        styler::Session session(controller);
        auto result = session.Apply(h,static_cast<styler::Adapter>(297));
        if (!result.ok || !session.Owns(h)) {
            std::cout << "declined" << std::endl;
            code = ERROR_NOT_SUPPORTED;
        } else {
            std::cout << "ready " << reinterpret_cast<uintptr_t>(controller) << std::endl;
            MSG msg{};
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            auto released = session.Restore(h);
            std::cout << "released " << released.ok << " owned " << session.Owns(h) << std::endl;
            if (!released.ok || session.Owns(h)) code = ERROR_INVALID_STATE;
        }
    }
    DestroyWindow(controller);
    return code;
}
