// Supplemental one-shot checks for signatures whose child sets lose multiplicity.
// No title strings, process access, window mutation, geometry or message loop.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <cstdio>
#include "../adapter-registry.h"
#include "../win32-frame-role.h"

namespace frame = styler::native_frame;

static BOOL CALLBACK inspect(HWND root, LPARAM) {
    if (!IsWindowVisible(root) || (GetWindowLongW(root, GWL_STYLE) & WS_CAPTION) != WS_CAPTION ||
        (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_NOACTIVATE)) return TRUE;
    DWORD cloaked{};
    if (FAILED(DwmGetWindowAttribute(root, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) || cloaked) return TRUE;
    wchar_t cls[256]{};
    if (!GetClassNameW(root, cls, ARRAYSIZE(cls))) return TRUE;
    const auto thread = GetWindowThreadProcessId(root, nullptr);
    unsigned bridges{}, drag{}, views{}, ribbon{};
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[256]{};
        if (!GetClassNameW(child, name, ARRAYSIZE(name))) continue;
        if (!wcscmp(name, L"Windows.UI.Composition.DesktopWindowContentBridge")) ++bridges;
        if (!wcscmp(name, L"WRY_WEBVIEW")) ++views;
        if (!wcscmp(name, L"UIRibbonCommandBarDock") && IsWindowVisible(child)) ++ribbon;
        constexpr DWORD mask = WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP;
        if ((GetWindowLongW(child, GWL_EXSTYLE) & mask) == mask &&
            GetWindowThreadProcessId(child, nullptr) == thread) ++drag;
    }
    const auto page = FindWindowExW(root, nullptr, L"ShellTabWindowClass", nullptr);
    const auto client = FindWindowExW(root, nullptr, L"MDIClient", nullptr);
    const bool sheet = !wcscmp(cls, L"#32770") && FindWindowExW(root, nullptr, WC_TABCONTROLW, nullptr) &&
        FindWindowExW(root, nullptr, L"#32770", nullptr) && FindWindowExW(root, nullptr, L"Button", nullptr);
    const bool console = !wcscmp(cls, L"ConsoleWindowClass");
    const bool pages = cls[0] == L'T' && FindWindowExW(root, nullptr, L"TPageControl", nullptr);
    if (console || pages) {
        const bool ready = pages && frame::VclCandidate(root, cls);
        const bool frameReady = console && frame::ConsoleFrame(root);
        if (thread == GetWindowThreadProcessId(root, nullptr))
            std::printf(R"({"console":%d,"consoleFrame":%d,"pages":%d,"vclReady":%d})" "\n",
                        console, frameReady, pages, ready);
    }
    if (!views && !bridges && !page && !client && !sheet) return TRUE;
    const bool rebar = client && frame::MdiRebar(root, client);
    const bool modal = sheet && !GetMenu(root) &&
        frame::FixedStyle(root, GetWindowLongW(root, GWL_STYLE), frame::Role::Dialog);
    HWND panes[3]{};
    const auto search = bridges > 1 && styler::IslandSearchBand(root, panes);
    const auto tao = views && frame::TauriCandidate(root, cls) && frame::TauriView(root);
    const auto navigation = frame::DirectUINavigation(root);
    if (thread != GetWindowThreadProcessId(root, nullptr)) return TRUE;
    // Emit only predefined role labels and counts, never application-defined class text.
    std::printf("{\"views\":%u,\"tao\":%d,\"bridges\":%u,\"drag\":%u,\"search\":%d,"
                "\"mdi\":%d,\"rebar\":%d,\"sheet\":%d,\"modal\":%d,"
                "\"ribbon\":%u,\"navigation\":%d,\"clipChildren\":%d,\"clipSiblings\":%d}\n",
                views, tao, bridges, drag, search, !!client, rebar, sheet, modal, ribbon, navigation,
                !!(GetWindowLongW(root,GWL_STYLE) & WS_CLIPCHILDREN),
                !!(GetWindowLongW(root,GWL_STYLE) & WS_CLIPSIBLINGS));
    return TRUE;
}

int main() {
    return EnumWindows(inspect, 0) ? 0 : 1;
}
