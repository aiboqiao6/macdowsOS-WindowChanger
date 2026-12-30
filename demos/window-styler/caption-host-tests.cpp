#include <windows.h>
#include <cstdio>
#include <dwmapi.h>
#include <oleacc.h>
#include <initializer_list>
#include <wrl/client.h>
#pragma comment(lib, "oleacc.lib")

namespace {
using Microsoft::WRL::ComPtr;
ComPtr<IAccessible> Title(HWND window) {
    ComPtr<IAccessible> title;
    if (FAILED(AccessibleObjectFromWindow(window, DWORD(OBJID_TITLEBAR), IID_PPV_ARGS(title.GetAddressOf()))))
        return {};
    return title;
}
bool RetiredTitle(IAccessible *title) {
    VARIANT self{}, state{};
    self.vt = VT_I4;
    self.lVal = CHILDID_SELF;
    long count = -1;
    constexpr LONG hidden = STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE;
    const bool inert = title && title->get_accChildCount(&count) == S_OK && count == 0 &&
                       title->get_accState(self, &state) == S_OK && state.vt == VT_I4 &&
                       (state.lVal & hidden) == hidden;
    VariantClear(&state);
    return inert;
}
bool probing{};
unsigned delivered{};
LRESULT CALLBACK HostProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (probing && msg == WM_GETTITLEBARINFOEX && l) {
        auto &info = *reinterpret_cast<TITLEBARINFOEX *>(l);
        info.rcTitleBar = {4, 5, 470, 32};
        info.rgrect[4] = {280, 5, 310, 32};
        info.rgstate[4] = STATE_SYSTEM_FOCUSED;
        info.rgrect[5] = {440, 5, 470, 32};
        return 41;
    }
    if (probing) {
        if (msg == WM_NCHITTEST)
            return HTCLOSE;
        if ((msg >= WM_NCMOUSEMOVE && msg <= WM_NCXBUTTONDBLCLK) || msg == WM_NCMOUSEHOVER || msg == WM_NCPOINTERDOWN ||
            msg == WM_NCPOINTERUP || msg == WM_NCPOINTERUPDATE) {
            ++delivered;
            return 17;
        }
    }
    return DefWindowProcW(h, msg, w, l);
}
} // namespace

extern "C" {
__declspec(dllimport) HRESULT WINAPI CaptionGetWindowAttribute(HWND, DWORD, PVOID, DWORD) noexcept;
__declspec(dllimport) HRESULT WINAPI CaptionSetWindowAttribute(HWND, DWORD, LPCVOID, DWORD) noexcept;
__declspec(dllimport) BOOL CaptionMount(HWND, HWND, HWND) noexcept;
__declspec(dllimport) DWORD CaptionRead(HWND, HWND, int *, int *) noexcept;
__declspec(dllimport) BOOL CaptionAction(HWND, HWND, HWND, DWORD, DWORD) noexcept;
__declspec(dllimport) void CaptionReturn(HWND, HWND, HWND) noexcept;
}

int Run() {
    WNDCLASSW c{};
    c.hInstance = GetModuleHandleW(nullptr);
    c.lpszClassName = L"CaptionHostTest";
    c.lpfnWndProc = HostProc;
    if (!RegisterClassW(&c))
        return 2;
    int failures{};
    for (bool initial : {false, true}) {
        auto frame = CreateWindowW(c.lpszClassName, L"Caption host", WS_OVERLAPPEDWINDOW, 20, 20, 500, 300, nullptr,
                                   nullptr, c.hInstance, nullptr);
        auto child =
            CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 450, 240, frame, nullptr, c.hInstance, nullptr);
        auto row =
            CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 450, 35, child, nullptr, c.hInstance, nullptr);
        ShowWindow(frame, initial ? SW_MAXIMIZE : SW_SHOWNORMAL);
        auto menu = GetSystemMenu(frame, FALSE);
        // Simulate a system popup that was dismissed before the adapter mounted.
        const UINT stale = initial ? SC_MAXIMIZE : SC_RESTORE;
        EnableMenuItem(menu, stale, MF_BYCOMMAND | MFS_DISABLED);
        COLORREF original{}, current{};
        auto border = [&](COLORREF &color) {
            return SUCCEEDED(DwmGetWindowAttribute(frame, DWMWA_BORDER_COLOR, &color, sizeof(color)));
        };
        const bool supported = border(original);
        if (!menu || !CaptionMount(frame, child, row))
            return 3;
        auto read = [&]() { return CaptionRead(frame, child, nullptr, nullptr); };
        auto check = [&](bool good, const char *what) {
            std::printf("%s %s initial=%d zoom=%d state=%lx\n", good ? "PASS" : "FAIL", what, initial, IsZoomed(frame),
                        read());
            if (!good)
                ++failures;
        };
        const auto cached = Title(frame);
        check(RetiredTitle(cached.Get()), "old title has no commands");
        HIGHCONTRASTW contrast{sizeof(contrast)};
        if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
            !(contrast.dwFlags & HCF_HIGHCONTRASTON)) {
            if (supported)
                check(border(current) && current == original, "DWM border preserved");
            else
                check(SUCCEEDED(CaptionGetWindowAttribute(frame, DWMWA_BORDER_COLOR, &current, sizeof(current))) &&
                          current == DWMWA_COLOR_DEFAULT,
                      "DWM write-only border acquired");
            if (!initial) {
                for (COLORREF value : {RGB(145, 72, 36), RGB(24, 48, 96)}) {
                    check(SUCCEEDED(CaptionSetWindowAttribute(frame, DWMWA_BORDER_COLOR, &value, sizeof(value))) &&
                              (!supported || (border(current) && current == value)),
                          "DWM border write reaches compositor");
                    check(SUCCEEDED(CaptionGetWindowAttribute(frame, DWMWA_BORDER_COLOR, &current, sizeof(current))) &&
                              current == value,
                          "latest DWM border request retained");
                    original = value;
                }
                SendMessageW(frame, WM_THEMECHANGED, 0, 0);
            }
        }
        const DWORD ignored{};
        check(FAILED(CaptionSetWindowAttribute(frame, 0xffff, &ignored, sizeof(ignored))),
              "unknown attribute forwarded");
        probing = true;
        delivered = 0;
        for (int hit : {HTCLOSE, HTMAXBUTTON, HTMINBUTTON}) {
            for (UINT msg : {WM_NCLBUTTONDOWN, WM_NCLBUTTONUP, WM_NCLBUTTONDBLCLK, WM_NCRBUTTONUP, WM_NCMOUSEHOVER})
                SendMessageW(frame, msg, hit, 0);
            for (UINT msg : {WM_NCPOINTERDOWN, WM_NCPOINTERUPDATE, WM_NCPOINTERUP})
                SendMessageW(frame, msg, MAKEWPARAM(2, hit), 0);
            check(SendMessageW(frame, WM_NCXBUTTONUP, MAKEWPARAM(hit, XBUTTON1), 0) == TRUE, "X button consumed");
        }
        check(!delivered && SendMessageW(frame, WM_NCHITTEST, 0, 0) == HTCAPTION, "original controls retired");
        for (int hit : {HTSYSMENU, HTCAPTION, HTHELP, HTLEFT})
            check(SendMessageW(frame, WM_NCLBUTTONDOWN, hit, 0) == 17, "preserve host nonclient input");
        TITLEBARINFOEX info{sizeof(info)};
        auto reply = SendMessageW(frame, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&info));
        probing = false;
        check(reply == 41 && info.rcTitleBar.left == 4 && info.rgrect[4].left == 280 &&
                  info.rgstate[4] == STATE_SYSTEM_FOCUSED && IsRectEmpty(&info.rgrect[5]),
              "preserve title and help metadata");
        for (int i : {2, 3, 5})
            check((info.rgstate[i] & (STATE_SYSTEM_UNAVAILABLE | STATE_SYSTEM_INVISIBLE)) ==
                      (STATE_SYSTEM_UNAVAILABLE | STATE_SYSTEM_INVISIBLE),
                  "original button inaccessible");
        for (int i = 0; i < 4; ++i) {
            const bool was = IsZoomed(frame) != FALSE;
            const auto snapshot = read();
            bool ok = (snapshot & 0x707) == 0x707 && CaptionAction(frame, child, row, 4, snapshot) &&
                      !!IsZoomed(frame) != was;
            check(ok, "green toggles");
            if (!ok)
                break;
            check(!CaptionAction(frame, child, row, 4, snapshot), "old snapshot rejected");
        }
        check((GetMenuState(menu, stale, MF_BYCOMMAND) & MFS_DISABLED) == MFS_DISABLED, "host menu retained");
        EnableMenuItem(menu, stale, MF_BYCOMMAND | MF_ENABLED);
        const auto state = read();
        check(CaptionAction(frame, child, row, 4, state) && !!IsZoomed(frame) != initial, "reverse again");
        for (UINT command : {SC_MINIMIZE, SC_CLOSE, IsZoomed(frame) ? SC_RESTORE : SC_MAXIMIZE}) {
            EnableMenuItem(menu, command, MF_BYCOMMAND | MFS_DISABLED);
            const DWORD role = command == SC_MINIMIZE ? 2 : command == SC_CLOSE ? 1 : 4;
            const DWORD disabled = read();
            check((disabled & 0x700) == (0x700 ^ (role << 8)) && !CaptionAction(frame, child, row, role, disabled),
                  "one disabled command");
            EnableMenuItem(menu, command, MF_BYCOMMAND | MF_ENABLED);
            check((read() & 0x700) == 0x700, "re-enabled");
        }
        const COLORREF overrideColor = RGB(17, 34, 51);
        if (initial && supported &&
            SUCCEEDED(DwmSetWindowAttribute(frame, DWMWA_BORDER_COLOR, &overrideColor, sizeof(overrideColor))))
            original = overrideColor;
        CaptionReturn(frame, child, row);
        const auto restored = Title(frame);
        long count{};
        check(restored && restored->get_accChildCount(&count) == S_OK && count > 0,
              "new title request reaches native provider after release");
        check(RetiredTitle(cached.Get()), "cached retired title stays inert after release");
        if (supported)
            check(border(current) && current == original, "restore border or preserve newer host write");
        else
            check(FAILED(CaptionGetWindowAttribute(frame, DWMWA_BORDER_COLOR, &current, sizeof(current))),
                  "DWM write-only border released");
        probing = true;
        check(SendMessageW(frame, WM_NCLBUTTONUP, HTCLOSE, 0) == 17 &&
                  SendMessageW(frame, WM_NCHITTEST, 0, 0) == HTCLOSE,
              "restore native input");
        probing = false;
        DestroyWindow(frame);
        if (!RetiredTitle(cached.Get())) {
            std::puts("FAIL cached title outlives window");
            ++failures;
        }
    }
    return failures ? 1 : 0;
}

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return 4;
    const int result = Run();
    CoUninitialize();
    return result;
}
