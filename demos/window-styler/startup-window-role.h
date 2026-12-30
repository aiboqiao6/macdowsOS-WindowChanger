#pragma once
#include <windows.h>
#include <string_view>

namespace styler {
inline constexpr wchar_t DirectUIHostWindowClass[] = L"NativeHWNDHost";
inline constexpr wchar_t DirectUIContentWindowClass[] = L"DirectUIHWND";

inline bool IsDesktopTopLevelWindow(HWND window) {
    // GA_ROOT can return the window itself even for an HWND_MESSAGE child.
    // GA_PARENT separates that case without excluding owned top-level windows.
    return window && GetAncestor(window, GA_PARENT) == GetDesktopWindow();
}

// A floating tool with a real caption and system commands is a window
// in its own right. Uncaptioned tool surfaces and passive layers are not.
inline bool HasOuterTitleStyle(LONG_PTR style, LONG_PTR extended) {
    return (style & (WS_CHILD | WS_SYSMENU)) == WS_SYSMENU &&
           !(extended & (WS_EX_TRANSPARENT | WS_EX_NOACTIVATE)) &&
           (!(extended & WS_EX_TOOLWINDOW) || (style & WS_CAPTION) == WS_CAPTION);
}

// A per-pixel WPF Window can still have a real, editable XAML title row.
// This is only a candidate. The WPF adapter must prove the original row
// and button roles. Never treat a layered bitmap as a caption surface.
inline bool IsLayeredWpfLayout(HWND window, LONG_PTR style, LONG_PTR extended) {
    if (!(extended & WS_EX_LAYERED) || (style & WS_CHILD) ||
        (extended & (WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW)))
        return false;
    wchar_t name[256]{};
    const auto length = GetClassNameW(window, name, ARRAYSIZE(name));
    return length > 0 && std::wstring_view(name, length).starts_with(L"HwndWrapper[");
}

// Qt 5 Widgets uses public APIs. Admit only the two tested MSVC builds.
inline constexpr std::wstring_view Qt5ExtraClass = L"Qt51519QWindow";
inline constexpr std::wstring_view Qt5ExtraVersion = L"5.15.19";

inline std::wstring_view QtClassPrefix(std::wstring_view name, std::wstring_view suffix) {
    if ((!name.starts_with(L"Qt5") && !name.starts_with(L"Qt6")) || !name.ends_with(suffix))
        return {};
    name.remove_suffix(suffix.size());
    return name.size() >= 5 && name.find_first_not_of(L"0123456789", 2) == name.npos ? name : std::wstring_view{};
}

inline std::wstring_view Qt6ClassPrefix(std::wstring_view name, std::wstring_view suffix) {
    return name.starts_with(L"Qt6") ? QtClassPrefix(name, suffix) : std::wstring_view{};
}

// Qt Quick can create an independent transparent tool surface for a real
// QML dialog. The layered bit may arrive after the window class is published.
// Restrict the exception to this class and the dedicated Quick popup template.
inline constexpr DWORD QuickToolStyleMask = WS_POPUP | WS_CHILD | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
inline constexpr DWORD QuickToolExMask = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_APPWINDOW;
inline bool HasQuickToolStyles(LONG_PTR style, LONG_PTR extended) {
    return (style & QuickToolStyleMask) == WS_POPUP && (extended & QuickToolExMask) == WS_EX_TOOLWINDOW;
}

inline bool IsQtQuickTitleTool(HWND window, LONG_PTR style, LONG_PTR extended) {
    if (!HasQuickToolStyles(style, extended))
        return false;
    wchar_t name[64]{};
    if (!GetClassNameW(window, name, ARRAYSIZE(name)) || Qt6ClassPrefix(name, L"QWindowToolSaveBitsOwnDC").empty())
        return false;
    const auto owner = GetWindow(window, GW_OWNER);
    return !owner || (IsDesktopTopLevelWindow(owner) &&
                      GetWindowThreadProcessId(owner, nullptr) == GetWindowThreadProcessId(window, nullptr));
}

// A floating QDockWidget is a frameless tool even when the QMainWindow
// retains a system caption. This only admits a candidate. The Qt layout
// adapter must still find the dock's own titleBarWidget and original actions.
inline bool IsQtOwnedTitleTool(HWND window, LONG_PTR style, LONG_PTR extended) {
    if (!(extended & WS_EX_TOOLWINDOW) || !(style & WS_POPUP) || (style & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) ||
        (extended & (WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED | WS_EX_APPWINDOW)))
        return false;
    const auto owner = GetWindow(window, GW_OWNER);
    if (!owner || !IsDesktopTopLevelWindow(owner) ||
        GetWindowThreadProcessId(owner, nullptr) != GetWindowThreadProcessId(window, nullptr))
        return false;
    constexpr auto commands = WS_CAPTION | WS_SYSMENU;
    if ((GetWindowLongPtrW(owner, GWL_STYLE) & (WS_CHILD | commands)) != commands ||
        (GetWindowLongPtrW(owner, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)))
        return false;
    wchar_t childClass[64]{}, parentClass[64]{};
    if (!GetClassNameW(window, childClass, ARRAYSIZE(childClass)) ||
        !GetClassNameW(owner, parentClass, ARRAYSIZE(parentClass)))
        return false;
    const std::wstring_view child(childClass);
    auto prefix = Qt6ClassPrefix(child, L"QWindowToolSaveBits");
    if (child == L"Qt5152QWindowToolSaveBits")
        prefix = L"Qt5152";
    if (child.starts_with(Qt5ExtraClass) && child.substr(Qt5ExtraClass.size()) == L"ToolSaveBits")
        prefix = L"Qt51519";
    if (prefix.empty())
        return false;
    const std::wstring_view parent(parentClass);
    return parent.starts_with(prefix) && parent.substr(prefix.size()) == L"QWindowIcon";
}

inline bool IsQtTitleTool(HWND window, LONG_PTR style, LONG_PTR extended) {
    return IsQtOwnedTitleTool(window, style, extended) || IsQtQuickTitleTool(window, style, extended);
}

inline bool HasLayeredTitleCandidate(HWND window, LONG_PTR style, LONG_PTR extended) {
    return IsLayeredWpfLayout(window, style, extended) ||
           ((extended & WS_EX_LAYERED) && IsQtQuickTitleTool(window, style, extended));
}

// An explicit application role is available before the caption text.
inline bool DeclaresApplicationWindow(LONG_PTR extended) {
    return (extended & WS_EX_APPWINDOW) != 0;
}
} // namespace styler