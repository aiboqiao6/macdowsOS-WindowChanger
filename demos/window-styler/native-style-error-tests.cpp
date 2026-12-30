#include "native-style-view.h"
#include <iostream>
#include <string>
using namespace styler;
int wmain() {
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *label) {
        ++checks;
        failures += !ok;
        if (!ok)
            std::cout << "FAIL " << label << std::endl;
    };
    const auto original = GetThreadDesktop(GetCurrentThreadId());
    const auto name = L"WindowChanger.NativeReadContract." + std::to_wstring(GetCurrentProcessId());
    const auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop))
        return 1;
    const auto root = CreateWindowW(L"STATIC", L"Owned API contract root", WS_OVERLAPPEDWINDOW, 0, 0, 640, 360, nullptr,
                                    nullptr, GetModuleHandleW(nullptr), nullptr);
    const auto child = CreateWindowW(L"STATIC", L"Owned API contract child", WS_CHILD, 0, 0, 20, 20, root, nullptr,
                                     GetModuleHandleW(nullptr), nullptr);
    check(root && child, "create owned hidden fixtures");
    // Zero is a valid parent/user-data/style result. Preserve the real API's
    // last-error result so USER32/UxTheme can distinguish it from failure.
    for (HWND window : {root, child, reinterpret_cast<HWND>(UINT_PTR(1))})
        for (int index : {GWL_STYLE, GWL_EXSTYLE, GWLP_USERDATA, GWLP_HWNDPARENT, GWLP_ID, -111})
            for (DWORD seed : {DWORD(0), DWORD(0xCAFE1234)}) {
                SetLastError(seed);
                const auto pw = GetWindowLongPtrW(window, index);
                const auto pwe = GetLastError();
                SetLastError(seed);
                const auto vpw = style_view::LongPtrW(window, index);
                const auto vpwe = GetLastError();
                check(pw == vpw && pwe == vpwe, "GetWindowLongPtrW preserves result and last error");
                SetLastError(seed);
                const auto pa = GetWindowLongPtrA(window, index);
                const auto pae = GetLastError();
                SetLastError(seed);
                const auto vpa = style_view::LongPtrA(window, index);
                const auto vpae = GetLastError();
                check(pa == vpa && pae == vpae, "GetWindowLongPtrA preserves result and last error");
                SetLastError(seed);
                const auto lw = GetWindowLongW(window, index);
                const auto lwe = GetLastError();
                SetLastError(seed);
                const auto vlw = style_view::LongW(window, index);
                const auto vlwe = GetLastError();
                check(lw == vlw && lwe == vlwe, "GetWindowLongW preserves result and last error");
                SetLastError(seed);
                const auto la = GetWindowLongA(window, index);
                const auto lae = GetLastError();
                SetLastError(seed);
                const auto vla = style_view::LongA(window, index);
                const auto vlae = GetLastError();
                check(la == vla && lae == vlae, "GetWindowLongA preserves result and last error");
            }
    for (HWND window : {root, child, reinterpret_cast<HWND>(UINT_PTR(1))})
        for (DWORD bytes : {DWORD(sizeof(WINDOWINFO)), DWORD(0)}) {
            WINDOWINFO actual{}, forwarded{};
            actual.cbSize = forwarded.cbSize = bytes;
            SetLastError(0xCAFE1234);
            const auto raw = GetWindowInfo(window, &actual);
            const auto error = GetLastError();
            SetLastError(0xCAFE1234);
            const auto wrapped = style_view::Info(window, &forwarded);
            const auto forwardedError = GetLastError();
            check(raw == wrapped && error == forwardedError && !memcmp(&actual, &forwarded, sizeof(actual)),
                  "GetWindowInfo preserves output, success and last error");
        }
    for (HWND window : {root, child, reinterpret_cast<HWND>(UINT_PTR(1))})
        for (DWORD attribute : {DWORD(DWMWA_NCRENDERING_ENABLED), DWORD(DWMWA_CAPTION_BUTTON_BOUNDS),
                                DWORD(DWMWA_USE_IMMERSIVE_DARK_MODE), DWORD(DWMWA_CAPTION_COLOR)})
            for (DWORD seed : {DWORD(0), DWORD(0xCAFE1234)}) {
                alignas(RECT) unsigned char actual[sizeof(RECT)]{}, forwarded[sizeof(RECT)]{};
                SetLastError(seed);
                const auto raw = DwmGetWindowAttribute(window, attribute, actual, sizeof(actual));
                const auto error = GetLastError();
                SetLastError(seed);
                const auto wrapped = style_view::Dwm(window, attribute, forwarded, sizeof(forwarded));
                const auto forwardedError = GetLastError();
                check(raw == wrapped && error == forwardedError && !memcmp(actual, forwarded, sizeof(actual)),
                      "unowned DWM attribute reads preserve output, status and last error");
            }
    for (HWND window : {root, child, reinterpret_cast<HWND>(UINT_PTR(1))})
        for (DWORD attribute : {DWORD(DWMWA_USE_IMMERSIVE_DARK_MODE), DWORD(0xFFFF)})
            for (DWORD seed : {DWORD(0), DWORD(0xCAFE1234)}) {
                const DWORD value = 0;
                SetLastError(seed);
                const auto raw = DwmSetWindowAttribute(window, attribute, &value, sizeof(value));
                const auto error = GetLastError();
                SetLastError(seed);
                const auto wrapped = style_view::SetDwm(window, attribute, &value, sizeof(value));
                const auto forwardedError = GetLastError();
                check(raw == wrapped && error == forwardedError,
                      "unowned DWM attribute writes preserve status and last error");
            }
    auto realStyle = GetWindowLongPtrW(root, GWL_STYLE) & ~(WS_SYSMENU | style_view::CaptionBoxMask);
    SetWindowLongPtrW(root, GWL_STYLE, realStyle);
    SetPropW(root, style_view::StyleProperty, reinterpret_cast<HANDLE>(UINT_PTR(1)));
    SetPropW(root, style_view::CaptionBoxesProperty,
             reinterpret_cast<HANDLE>(UINT_PTR(style_view::CaptionBoxMask + 1)));
    for (DWORD seed : {DWORD(0), DWORD(0xCAFE1234)}) {
        SetLastError(seed);
        const auto raw = GetWindowLongPtrW(root, GWL_STYLE);
        const auto rawError = GetLastError();
        SetLastError(seed);
        const auto forwarded = style_view::LongPtrW(root, GWL_STYLE);
        const auto forwardedError = GetLastError();
        check(forwarded == (raw | WS_SYSMENU | style_view::CaptionBoxMask) && forwardedError == rawError,
              "virtual caption bits preserve the underlying API last error");
    }
    RemovePropW(root, style_view::StyleProperty);
    RemovePropW(root, style_view::CaptionBoxesProperty);
    DestroyWindow(child);
    DestroyWindow(root);
    check(SetThreadDesktop(original) && CloseDesktop(desktop), "release only owned API fixtures");
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
