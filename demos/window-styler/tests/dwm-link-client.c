// Compiled as a separate C static library with the unmodified Windows SDK.
#include <windows.h>
#include <dwmapi.h>
#ifdef WINDOWCHANGER_ROUTE_DWM
#error Unexpected source routing
#endif

#ifdef WINDOWCHANGER_TOOLKIT_TEST
#define CLIENT_API __declspec(dllexport)
CLIENT_API HRESULT ToolkitExtend(HWND window) {
    MARGINS margins = {0};
    return DwmExtendFrameIntoClientArea(window, &margins);
}
#define ReadOriginalBounds ToolkitBounds
#define ProcessOriginalPress ToolkitPress
#else
#define CLIENT_API
#endif

CLIENT_API HRESULT ReadOriginalBounds(HWND window, RECT *bounds) {
    return DwmGetWindowAttribute(window, DWMWA_CAPTION_BUTTON_BOUNDS, bounds, sizeof(*bounds));
}

CLIENT_API BOOL ProcessOriginalPress(HWND window, LRESULT *reply) {
    return DwmDefWindowProc(window, WM_NCLBUTTONDOWN, HTCLOSE, 0, reply);
}
