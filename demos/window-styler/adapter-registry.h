#pragma once
#include "adapter-api.h"
#include <string>
#include <vector>
namespace styler {
// A composed search band routes caption dragging through three transparent
// input siblings. The XAML adapter must also find the unique filter template.
inline bool IslandSearchBand(HWND frame, HWND (&panes)[3], bool *awaitingInputs = nullptr) noexcept {
    if (awaitingInputs)
        *awaitingInputs = false;
    const auto thread = GetWindowThreadProcessId(frame, nullptr);
    const DWORD style = GetWindowLongW(frame, GWL_STYLE);
    const auto owner = GetWindow(frame, GW_OWNER);
    // An owned search palette can have only close or one optional command.
    // Require the same dispatcher and a top-level owner for these smaller sets.
    const bool palette = owner && GetAncestor(owner, GA_ROOT) == owner &&
                         GetWindowThreadProcessId(owner, nullptr) == thread &&
                         (style & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) == (WS_CAPTION | WS_SYSMENU);
    constexpr DWORD frameMask = WS_POPUP | WS_CHILD | WS_OVERLAPPEDWINDOW;
    if (!thread || (!palette && (style & frameMask) != WS_OVERLAPPEDWINDOW) || GetMenu(frame) ||
        (GetWindowLongW(frame, GWL_EXSTYLE) &
         (WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW)))
        return false;
    unsigned count = 0;
    for (auto h = GetWindow(frame, GW_CHILD); h; h = GetWindow(h, GW_HWNDNEXT)) {
        if (!(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_LAYERED) || (GetWindowLongW(h, GWL_STYLE) & WS_CLIPCHILDREN) ||
            GetWindow(h, GW_CHILD))
            continue;
        if (count == 3 || GetWindowThreadProcessId(h, nullptr) != thread ||
            (GetWindowLongW(h, GWL_STYLE) & (WS_CHILD | WS_CAPTION | WS_TABSTOP)) != WS_CHILD)
            return false;
        panes[count++] = h;
    }
    // Showing the islands reorders the three panes. The two drag
    // surfaces share an atom, the search input proxy has its own.
    if (count != 3) {
        // A previously validated band may recreate the bridge before its
        // input windows. Invalid styles and extra panes still reject above.
        if (awaitingInputs)
            *awaitingInputs = true;
        return false;
    }
    const auto a = GetClassWord(panes[0], GCW_ATOM), b = GetClassWord(panes[1], GCW_ATOM),
               c = GetClassWord(panes[2], GCW_ATOM);
    return a && b && c && (a == b ? a != c : a == c || b == c);
}
// The first island on a dispatcher can have a hidden runtime CoreWindow
// beside the content bridge. It is not an additional visible presenter.
inline bool HasSingleIslandBridge(HWND frame, HWND bridge) noexcept {
    auto child = GetWindow(frame, GW_CHILD);
    if (child == bridge && !GetWindow(bridge, GW_HWNDNEXT))
        return true;
    auto core = FindWindowExW(frame, nullptr, L"Windows.UI.Core.CoreWindow", nullptr);
    if (!core || (GetWindowLongW(core, GWL_STYLE) & (WS_VISIBLE | WS_CHILD)) != WS_CHILD ||
        (GetWindowLongW(core, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP)) !=
            (WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP) ||
        GetWindowThreadProcessId(core, nullptr) != GetWindowThreadProcessId(frame, nullptr))
        return false;
    DWORD pid{};
    GetWindowThreadProcessId(frame, &pid);
    if (pid == GetCurrentProcessId()) {
        auto runtime = GetModuleHandleW(L"Windows.UI.dll");
        if (!runtime || GetClassLongPtrW(core, GCLP_HMODULE) != ULONG_PTR(runtime))
            return false;
    }
    for (; child; child = GetWindow(child, GW_HWNDNEXT))
        if (child != core && child != bridge)
            return false;
    return true;
}
// A close-only island may be a dialog owned by another frame on this dispatcher.
inline bool IsOwnedIslandDialog(HWND h, DWORD style) noexcept {
    if ((style & (WS_OVERLAPPEDWINDOW | WS_CHILD)) != (WS_CAPTION | WS_SYSMENU))
        return false;
    const auto owner = GetWindow(h, GW_OWNER);
    return owner && GetAncestor(owner, GA_ROOT) == owner &&
           GetWindowThreadProcessId(owner, nullptr) == GetWindowThreadProcessId(h, nullptr);
}
// Content-only states of a composed desktop island. This only admits a
// candidate for inspection. Require the retained collapsed TabView in 296.
inline bool IsIslandContentStyle(DWORD style) noexcept {
    constexpr DWORD mask = WS_OVERLAPPEDWINDOW | WS_CHILD | WS_POPUP;
    const auto frame = style & mask;
    return (style & (WS_VISIBLE | WS_CLIPSIBLINGS)) == (WS_VISIBLE | WS_CLIPSIBLINGS) &&
           (frame == WS_POPUP || frame == (WS_BORDER | WS_THICKFRAME));
}
struct AdapterRegistration {
    UINT_PTR id{};
    std::wstring name, className, classPrefix, childClass, requiredProperty, file, requiredModules, modulesAny,
        moduleExports, moduleCodeView, qtVersion, qtMinGWFile, framework, packageFullName;
    struct QtKit {
        std::string version;
        std::wstring file;
    };
    std::vector<QtKit> qtMsvcKits;
    const std::wstring *QtTitleLibrary(HWND window, const char *version, bool mingw) const;
    bool qt5ExtraPatch{};
    bool anyWindow{}, existingTitle{}, asynchronousAttach{}, retryBeforeShow{};
    bool Matches(HWND window) const;
    bool RequiredModulesAvailable() const;
    bool RuntimeAvailable() const;
    bool RuntimeAvailable(DWORD &snapshotError) const;
    bool RuntimeAvailable(HWND window) const;
};
std::vector<AdapterRegistration> ReadAdapterRegistry(const std::wstring &directory);
} // namespace styler
