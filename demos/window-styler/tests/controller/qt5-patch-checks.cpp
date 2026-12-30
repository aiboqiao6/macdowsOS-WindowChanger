#include "../../adapter-registry.h"
#include <iostream>
#include <string_view>

// Use hidden test windows. No toolkit or application needs to be loaded.
int wmain(int argc, wchar_t **argv) {
    if (argc != 2) return 2;
    const auto profiles = styler::ReadAdapterRegistry(argv[1]);
    for (const auto &profile : profiles) {
        if (profile.id != styler::Qt5WidgetsAdapter) continue;
        const auto check = [&](const wchar_t *name, const char *expected) {
            WNDCLASSW wc{};
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpszClassName = name;
            wc.lpfnWndProc = DefWindowProcW;
            if (!RegisterClassW(&wc)) return false;
            HWND hwnd = CreateWindowW(name, L"", WS_POPUP, CW_USEDEFAULT, CW_USEDEFAULT,
                                      CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, wc.hInstance, nullptr);
            bool ok = hwnd && profile.Matches(hwnd) == (expected != nullptr);
            for (const char *version : {"5.15.2", "5.15.19", "5.15.20", "6.4.1"}) {
                const bool compatible = expected && std::string_view(expected) == version;
                ok = ok && profile.QtTitleLibrary(hwnd, version, false) == (compatible ? &profile.file : nullptr)
                        && !profile.QtTitleLibrary(hwnd, version, true);
            }
            ok = ok && !profile.QtTitleLibrary(hwnd, nullptr, false);
            if (hwnd) DestroyWindow(hwnd);
            UnregisterClassW(name, wc.hInstance);
            std::wcout << (ok ? L"PASS " : L"FAIL ") << name << std::endl;
            return ok;
        };
        return check(L"Qt5152QWindowIcon", "5.15.2") &&
               check(L"Qt51519QWindowToolSaveBits", "5.15.19") &&
               check(L"Qt51520QWindowIcon", nullptr) &&
               check(L"Qt641QWindowIcon", nullptr) ? 0 : 1;
    }
    return 3;
}
