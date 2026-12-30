#pragma once
#include "caption-geometry.h"
#include "protocol.h"

// Optional framework roles belong to the adapter and its controller. Keep the
// shared startup bridge independent of which managed assemblies shipped.
// The dock manager announces untitled toolbars before their first draw. The
// controller also handles existing tools and any unclaimed hidden windows.
namespace styler {
// WPF owned tools can retain a resizable frame without a system menu
// or native text. The managed adapter still has to find a real title row
// and its commands. A tooltip or an unrelated floating HWND is insufficient.
inline bool IsWpfOwnedTitleTool(HWND window, LONG_PTR style, LONG_PTR extended) {
    constexpr DWORD mask = WS_CHILD | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
    constexpr DWORD excluded = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_APPWINDOW;
    if ((style & mask) != (WS_CAPTION | WS_THICKFRAME) ||
        (extended & (excluded | WS_EX_TOOLWINDOW)) != WS_EX_TOOLWINDOW)
        return false;
    const auto owner = GetWindow(window, GW_OWNER);
    const auto thread = GetWindowThreadProcessId(window, nullptr);
    if (!thread || !IsDesktopTopLevelWindow(window) || !IsDesktopTopLevelWindow(owner) ||
        GetWindowThreadProcessId(owner, nullptr) != thread)
        return false;
    const auto wpf = [](HWND handle) {
        wchar_t name[256]{};
        const int length = GetClassNameW(handle, name, ARRAYSIZE(name));
        return length > 0 && std::wstring_view(name, length).starts_with(L"HwndWrapper[");
    };
    return wpf(window) && wpf(owner);
}

// WinForms floating toolbars can be untitled managed tool windows. This
// only admits a same-thread owned frame to the managed probe. The probe
// must identify the actual toolbar, its caption, and its close policy.
inline bool IsFormsFloatingTool(HWND window, LONG_PTR style, LONG_PTR extended) {
#if defined(STYLER_ULTRA_TOOLBARS)
    constexpr DWORD required = WS_EX_TOOLWINDOW | WS_EX_CONTROLPARENT;
    constexpr DWORD excluded = WS_EX_APPWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED;
    if ((extended & required) != required || (extended & excluded) ||
        (style & (WS_CHILD | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME)) || !(style & WS_CLIPCHILDREN) ||
        !IsDesktopTopLevelWindow(window))
        return false;
    const auto owner = GetWindow(window, GW_OWNER);
    if (!owner || !IsDesktopTopLevelWindow(owner) ||
        GetWindowThreadProcessId(owner, nullptr) != GetWindowThreadProcessId(window, nullptr) ||
        (GetWindowLongPtrW(owner, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)))
        return false;
    wchar_t childClass[256]{}, parentClass[256]{};
    constexpr std::wstring_view prefix = L"WindowsForms10.Window.";
    return GetClassNameW(window, childClass, ARRAYSIZE(childClass)) > 0 &&
           std::wstring_view(childClass).starts_with(prefix) &&
           GetClassNameW(owner, parentClass, ARRAYSIZE(parentClass)) > 0 &&
           std::wstring_view(parentClass).starts_with(prefix);
#else
    (void)window;
    (void)style;
    (void)extended;
    return false;
#endif
}

// A registered dock manager resolves the new tool on the GUI thread.
// Do not prepare a second automatic request during its layout callback.
inline HWND FormsDockController(HWND window, LONG_PTR style, LONG_PTR extended) {
    if (!IsFormsFloatingTool(window, style, extended))
        return nullptr;
    const auto manager = GetWindow(window, GW_OWNER);
    const auto controller = static_cast<HWND>(GetPropW(manager, L"Macdows.WindowStyler.Forms.Tools.v1"));
    return controller && GetPropW(controller, AutomaticDialogsProperty) == controller ? controller : nullptr;
}

// Shared DuiLib can turn its original main window into a layered
// surface after show. Exclude shadows and unrelated helper windows first.
inline bool SharedDuiPopupShape(HWND window, LONG_PTR style, LONG_PTR extended) {
    if (!(style & WS_POPUP) || (style & (WS_CHILD | WS_CAPTION | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) ||
        !(extended & WS_EX_LAYERED) || (extended & (WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)))
        return false;
    const auto owner = GetWindow(window, GW_OWNER);
    const auto thread = GetWindowThreadProcessId(window, nullptr);
    return thread && (!owner || GetWindowThreadProcessId(owner, nullptr) == thread);
}

inline bool IsSharedDuiPopup(HWND window, LONG_PTR style, LONG_PTR extended) {
    if (!SharedDuiPopupShape(window, style, extended))
        return false;
    DWORD pid{};
    GetWindowThreadProcessId(window, &pid);
    const auto owner = GetWindow(window, GW_OWNER);
    if (pid == GetCurrentProcessId())
        return GetModuleHandleW(L"DuiLib.dll") != nullptr;
    auto confirmed = [](HWND h) {
        return h && UINT_PTR(GetPropW(h, AdapterProperty)) == 299 && GetPropW(h, OwnerProperty);
    };
    return confirmed(window) || confirmed(owner);
}

// A custom title can live entirely in an owned popup's client layout.
// The owning adapter must opt in for this exact lease. This is only a
// pre-show candidate, never proof of a particular toolkit or command.
inline constexpr wchar_t PopupTitleLeaseProperty[] = L"Macdows.WindowStyler.PopupTitleLease.v1";
inline bool NetUIFloatingBar(HWND window) {
    wchar_t name[32]{};
    if (!GetClassNameW(window, name, ARRAYSIZE(name)) || wcscmp(name, L"MsoCommandBar"))
        return false;
    auto frame = GetWindow(window, GW_OWNER);
    return frame && UINT_PTR(GetPropW(frame, AdapterProperty)) == 297 && GetPropW(frame, OwnerProperty) &&
           GetPropW(frame, OwnerLeaseProperty) &&
           GetWindowThreadProcessId(frame, nullptr) == GetWindowThreadProcessId(window, nullptr);
}
inline bool HasPopupTitleOwner(HWND window, LONG_PTR style, LONG_PTR exStyle) {
    if (!(style & WS_POPUP) || (style & (WS_CHILD | WS_CAPTION | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) ||
        (exStyle & (WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)))
        return false;
    const auto owner = GetWindow(window, GW_OWNER);
    if (owner && UINT_PTR(GetPropW(owner, AdapterProperty)) == 297)
        return NetUIFloatingBar(window);
    const auto lease = owner ? GetPropW(owner, PopupTitleLeaseProperty) : nullptr;
    return lease && lease == GetPropW(owner, OwnerLeaseProperty) && GetPropW(owner, OwnerProperty) &&
           IsDesktopTopLevelWindow(owner) &&
           GetWindowThreadProcessId(window, nullptr) == GetWindowThreadProcessId(owner, nullptr);
}
inline bool HasLayeredAdapterTitle(HWND window, LONG_PTR style, LONG_PTR extended) {
    return HasLayeredTitleCandidate(window, style, extended) || IsSharedDuiPopup(window, style, extended);
}

// A native Qt main frame gives up WS_DLGFRAME when its title is placed
// in the system menu row. Keep its same-thread floating docks eligible.
// The Widgets adapter still verifies the dock, titleBarWidget and actions.
inline bool IsManagedQtDockTool(HWND window, LONG_PTR style, LONG_PTR extended) {
    if (!(extended & WS_EX_TOOLWINDOW) || !(style & WS_POPUP) || (style & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) ||
        (extended & (WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED | WS_EX_APPWINDOW)))
        return false;
    const auto owner = GetWindow(window, GW_OWNER);
    if (!IsDesktopTopLevelWindow(owner) ||
        GetWindowThreadProcessId(owner, nullptr) != GetWindowThreadProcessId(window, nullptr) ||
        (GetWindowLongPtrW(owner, GWL_STYLE) & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) != (WS_BORDER | WS_SYSMENU) ||
        (GetWindowLongPtrW(owner, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) ||
        !GetPropW(owner, OwnerProperty) || !GetPropW(owner, OwnerLeaseProperty) ||
        !IsQtWidgetsAdapter(UINT_PTR(GetPropW(owner, AdapterProperty))) ||
        UINT_PTR(GetPropW(owner, InlineProperty)) != 301)
        return false;
    wchar_t tool[64]{}, frame[64]{};
    if (!GetClassNameW(window, tool, ARRAYSIZE(tool)) || !GetClassNameW(owner, frame, ARRAYSIZE(frame)))
        return false;
    constexpr std::wstring_view suffix = L"QWindowIcon";
    std::wstring_view parent(frame), child(tool);
    if (!parent.ends_with(suffix))
        return false;
    parent.remove_suffix(suffix.size());
    return parent.starts_with(L"Qt") && child.starts_with(parent) &&
           child.substr(parent.size()) == L"QWindowToolSaveBits";
}

inline bool IsLayoutTitleTool(HWND window, LONG_PTR style, LONG_PTR extended) {
    return IsQtTitleTool(window, style, extended) || IsManagedQtDockTool(window, style, extended) ||
           IsFormsFloatingTool(window, style, extended) || IsWpfOwnedTitleTool(window, style, extended);
}

inline bool CanPrepareAdapterWindow(HWND window, LONG_PTR style, LONG_PTR extended) {
    if (IsFormsFloatingTool(window, style, extended))
        return !FormsDockController(window, style, extended);
    return CanPrepareHiddenWindow(window, style, extended) || IsManagedQtDockTool(window, style, extended) ||
           IsSharedDuiPopup(window, style, extended) ||
           HasPopupTitleOwner(window, style, extended);
}
inline bool HasUntitledAdapterIdentity(HWND window, LONG_PTR style, LONG_PTR extended) {
    return HasUntitledWindowIdentity(window, style, extended) || IsManagedQtDockTool(window, style, extended) ||
           IsFormsFloatingTool(window, style, extended) || IsWpfOwnedTitleTool(window, style, extended) ||
           HasPopupTitleOwner(window, style, extended);
}
inline bool HasAdapterStartupIdentity(HWND window, LONG_PTR style, LONG_PTR extended) {
    return HasStartupWindowIdentity(window, style, extended) || IsManagedQtDockTool(window, style, extended) ||
           IsFormsFloatingTool(window, style, extended) || IsWpfOwnedTitleTool(window, style, extended) ||
           HasPopupTitleOwner(window, style, extended);
}
} // namespace styler
