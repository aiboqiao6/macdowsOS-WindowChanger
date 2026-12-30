#pragma once
#include <windows.h>

namespace styler {
// A system menu opened before attachment may still contain USER32's
// grayed redundant command. Remember only that exact pair on that menu.
// Never mutate the host menu or exempt a later disable of an active command.
class InitialZoomMenu {
    HMENU menu{};
    UINT redundant{}, flags{};

  public:
    void Capture(HWND h) noexcept {
        menu = nullptr;
        if (IsIconic(h) || !(GetWindowLongW(h, GWL_STYLE) & WS_MAXIMIZEBOX))
            return;
        auto m = GetSystemMenu(h, FALSE);
        if (!m)
            return;
        redundant = IsZoomed(h) ? SC_MAXIMIZE : SC_RESTORE;
        flags = GetMenuState(m, redundant, MF_BYCOMMAND);
        const auto other = redundant == SC_MAXIMIZE ? SC_RESTORE : SC_MAXIMIZE;
        if (flags != UINT(-1) && (flags & MFS_DISABLED) == MFS_DISABLED &&
            !(GetMenuState(m, other, MF_BYCOMMAND) & MFS_DISABLED))
            menu = m;
    }
    bool Enabled(HWND h, UINT cmd, bool allowMissing = false) noexcept {
        auto m = GetSystemMenu(h, FALSE);
        if (!m) {
            menu = nullptr;
            return allowMissing;
        }
        const auto state = GetMenuState(m, cmd, MF_BYCOMMAND);
        if (menu &&
            (menu != m || GetMenuState(m, redundant, MF_BYCOMMAND) != flags ||
             (GetMenuState(m, redundant == SC_MAXIMIZE ? SC_RESTORE : SC_MAXIMIZE, MF_BYCOMMAND) & MFS_DISABLED)))
            menu = nullptr;
        // Some document hosts own their commands without an HMENU entry.
        if (state == UINT(-1))
            return allowMissing;
        if (!(state & MFS_DISABLED))
            return true;
        return menu && cmd == redundant && !IsIconic(h) && (cmd == SC_RESTORE ? !!IsZoomed(h) : !IsZoomed(h));
    }
};

class SystemZoomMenu {
    // USER32 disables the redundant zoom command just before WM_INITMENU.
    // That snapshot can outlive the menu and block the next reverse action.
    HMENU systemPopup{};
    UINT inactiveCommand{}, beforePopup{};
    bool initialized{}, shown{};

  public:
    void Observe(HWND hwnd, UINT msg, WPARAM w, InitialZoomMenu *barState = nullptr) noexcept {
        if (msg == WM_ENTERMENULOOP) {
            initialized = shown = false;
            systemPopup = GetSystemMenu(hwnd, FALSE);
            inactiveCommand = IsZoomed(hwnd) ? SC_MAXIMIZE : SC_RESTORE;
            if (systemPopup) {
                beforePopup = GetMenuState(systemPopup, inactiveCommand, MF_BYCOMMAND);
                if (beforePopup & MFS_DISABLED)
                    systemPopup = nullptr;
            }
        } else if (systemPopup) {
            if (msg == WM_INITMENU) {
                initialized = GetMenuState(systemPopup, inactiveCommand, MF_BYCOMMAND) == (beforePopup | MFS_DISABLED);
                // USER32 also prepares the system commands for an ordinary
                // menu bar. Remember its exact change before the host edits
                // the menu. These bars must never rewrite the host popup.
                if (barState) {
                    if (initialized && systemPopup == GetSystemMenu(hwnd, FALSE) &&
                        inactiveCommand == UINT(IsZoomed(hwnd) ? SC_MAXIMIZE : SC_RESTORE))
                        barState->Capture(hwnd);
                    systemPopup = nullptr;
                }
            } else if (msg == WM_INITMENUPOPUP && reinterpret_cast<HMENU>(w) == systemPopup)
                shown = initialized;
            else if (msg == WM_EXITMENULOOP) {
                auto original = systemPopup;
                systemPopup = nullptr;
                if (shown && original == GetSystemMenu(hwnd, FALSE) &&
                    GetMenuState(original, inactiveCommand, MF_BYCOMMAND) == (beforePopup | MFS_DISABLED))
                    EnableMenuItem(original, inactiveCommand, MF_BYCOMMAND | MF_ENABLED);
            }
        }
    }
};
} // namespace styler
