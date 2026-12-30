#pragma once
#include <windows.h>
#include <string_view>

// MFC puts module and style identifiers after this prefix. Only the direct
// child of a real frame can own its caption. Embedded designers are content.
namespace styler::mfc {
inline constexpr std::wstring_view RibbonClass = L"Afx:RibbonBar:";
inline bool RibbonWindow(HWND hwnd) {
    wchar_t name[128]{};
    return GetClassNameW(hwnd, name, ARRAYSIZE(name)) && std::wstring_view(name).starts_with(RibbonClass);
}
inline HWND FrameRibbon(HWND frame) {
    const auto style = GetWindowLongW(frame, GWL_STYLE);
    if ((style & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) != (WS_CAPTION | WS_SYSMENU) ||
        (GetWindowLongW(frame, GWL_EXSTYLE) & WS_EX_CONTEXTHELP))
        return nullptr;
    HWND found{};
    const auto thread = GetWindowThreadProcessId(frame, nullptr);
    for (auto child = GetWindow(frame, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (!RibbonWindow(child) || !(GetWindowLongW(child, GWL_STYLE) & WS_VISIBLE))
            continue;
        if (found || GetWindowThreadProcessId(child, nullptr) != thread)
            return nullptr;
        found = child;
    }
    return found;
}
} // namespace styler::mfc
