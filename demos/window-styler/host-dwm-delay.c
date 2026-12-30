// Target-owned MSVC delay-load notification, linked only on request.
// CaptionHost imports dwmapi normally, so its fallback never re-enters us.
#include <windows.h>
#include <dwmapi.h>
#include <commctrl.h>
#pragma warning(push)
#pragma warning(disable : 4201) // delayimp.h uses an anonymous union in C.
#include <delayimp.h>
#pragma warning(pop)
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif
__declspec(dllimport) HRESULT WINAPI CaptionGetWindowAttribute(HWND, DWORD, PVOID, DWORD);
__declspec(dllimport) HRESULT WINAPI CaptionSetWindowAttribute(HWND, DWORD, LPCVOID, DWORD);
__declspec(dllimport) HRESULT WINAPI CaptionExtendFrame(HWND, const MARGINS *);
__declspec(dllimport) BOOL WINAPI CaptionDefWindowProc(HWND, UINT, WPARAM, LPARAM, LRESULT *);

static void WindowChangerPresentLayout(HWND frame) {
    RECT bounds;
    // Query the real visual frame through the linked host. This does not
    // spend the independent caption-button measurement.
    CaptionGetWindowAttribute(frame, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds));
}
#include "host-dwm-show.h"

static HRESULT WINAPI WindowChangerRead(HWND frame, DWORD attribute, PVOID value, DWORD size) {
    const HRESULT result = CaptionGetWindowAttribute(frame, attribute, value, size);
    if (SUCCEEDED(result))
        WindowChangerAwaitGeometry(frame, attribute, value, size);
    return result;
}

static HRESULT WINAPI WindowChangerSetStyle(HWND frame, DWORD attribute, LPCVOID value, DWORD size) {
    const HRESULT result = CaptionSetWindowAttribute(frame, attribute, value, size);
    if (SUCCEEDED(result) && value && size >= sizeof(DWORD)) {
        BOOL cloak = TRUE;
        if (attribute == DWMWA_CLOAK)
            memcpy(&cloak, value, sizeof(cloak));
        if (!cloak || WindowChangerTitleStyle(attribute))
            WindowChangerAwaitLayout(frame);
    }
    return result;
}

static HRESULT WINAPI WindowChangerExtend(HWND frame, const MARGINS *margins) {
    const HRESULT result = CaptionExtendFrame(frame, margins);
    if (SUCCEEDED(result))
        WindowChangerAwaitLayout(frame);
    return result;
}

static BOOL WINAPI WindowChangerDispatch(HWND frame, UINT msg, WPARAM w, LPARAM l, LRESULT *result) {
    if (msg == WM_CREATE) WindowChangerAwaitLayout(frame);
    return CaptionDefWindowProc(frame, msg, w, l, result);
}

static FARPROC WINAPI WindowChangerDwmImport(unsigned event, PDelayLoadInfo info) {
    if (event != dliNotePreGetProcAddress || !info || !info->dlp.fImportByName ||
        _stricmp(info->szDll, "dwmapi.dll") != 0)
        return NULL;
    // The delay-load ABI erases the signature. Keep the WINAPI declarations
    // above in sync with the original imports, also on Win32.
#pragma warning(push)
#pragma warning(disable : 4191)
    if (!strcmp(info->dlp.szProcName, "DwmGetWindowAttribute"))
        return (FARPROC)WindowChangerRead;
    if (!strcmp(info->dlp.szProcName, "DwmSetWindowAttribute"))
        return (FARPROC)WindowChangerSetStyle;
    if (!strcmp(info->dlp.szProcName, "DwmExtendFrameIntoClientArea"))
        return (FARPROC)WindowChangerExtend;
    if (!strcmp(info->dlp.szProcName, "DwmDefWindowProc"))
        return (FARPROC)WindowChangerDispatch;
#pragma warning(pop)
    return NULL;
}

const PfnDliHook __pfnDliNotifyHook2 = WindowChangerDwmImport;
#ifdef __cplusplus
}
#endif
