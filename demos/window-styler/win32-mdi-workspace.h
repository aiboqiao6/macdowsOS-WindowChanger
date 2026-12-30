#pragma once

namespace styler::mdi_workspace {
// Native grid workspaces have three ID-less peers: a design surface,
// a standalone grid and a result pane containing the same grid class
// above a footer. The two grids own the same kind of in-place editor.
// Match the relationships, never the application or private class names.
struct Pages {
    HWND result{}, grid{}, design{};
    static HWND Next(HWND h) {
        return h ? GetWindow(h, GW_HWNDNEXT) : nullptr;
    }
    static bool Same(HWND a, HWND b) {
        return a && b && GetClassLongPtrW(a, GCW_ATOM) == GetClassLongPtrW(b, GCW_ATOM) &&
               GetClassLongPtrW(a, GCLP_HMODULE) == GetClassLongPtrW(b, GCLP_HMODULE);
    }
    // A populated designer contains resizable table cards. Each card
    // owns a single field list. The list and card keep their own input.
    static bool Designer(HWND pane) {
        auto first = GetWindow(pane, GW_CHILD);
        for (auto card = first; card; card = Next(card)) {
            constexpr DWORD required = WS_CHILD | WS_CAPTION | WS_THICKFRAME;
            auto fields = GetWindow(card, GW_CHILD);
            if (!Same(first, card) || GetDlgCtrlID(card) || (GetWindowLongW(card, GWL_STYLE) & required) != required ||
                GetWindowThreadProcessId(card, nullptr) != GetCurrentThreadId() || !fields || Next(fields) ||
                FindWindowExW(card, nullptr, L"ListBox", nullptr) != fields)
                return false;
        }
        return true;
    }
    bool Match(HWND doc) {
        HWND peers[3]{};
        unsigned count = 0;
        for (auto h = GetWindow(doc, GW_CHILD); h; h = Next(h)) {
            if (count == 3 || GetDlgCtrlID(h) || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId())
                return false;
            peers[count++] = h;
        }
        if (count != 3)
            return false;
        for (auto parent : peers) {
            auto inner = GetWindow(parent, GW_CHILD);
            auto footer = Next(inner);
            if (!footer || Next(footer) || GetDlgCtrlID(inner) || GetDlgCtrlID(footer))
                continue;
            for (auto peer : peers) {
                if (peer == parent || !Same(peer, inner))
                    continue;
                auto edit = GetWindow(peer, GW_CHILD);
                auto nested = GetWindow(inner, GW_CHILD);
                if (!Same(edit, nested) || Next(edit) || Next(nested))
                    continue;
                for (auto other : peers) {
                    if (other == parent || other == peer || !Designer(other))
                        continue;
                    result = parent;
                    grid = peer;
                    design = other;
                    return true;
                }
            }
        }
        return false;
    }
    HWND Content(HWND doc, HWND bar, bool *betweenPages = nullptr, bool *split = nullptr) const {
        if (!result || GetParent(result) != doc || GetParent(grid) != doc || GetParent(design) != doc)
            return nullptr;
        bool tables = false, criteria = false, rows = false;
        for (auto h = GetWindow(doc, GW_CHILD); h; h = Next(h)) {
            if (h == bar || !(GetWindowLongW(h, GWL_STYLE) & WS_VISIBLE))
                continue;
            if (h == design)
                tables = true;
            else if (h == grid)
                criteria = true;
            else if (h == result)
                rows = true;
            else
                return nullptr;
        }
        if (betweenPages)
            *betweenPages = !tables && !criteria && !rows;
        // Removing the last card leaves the bordered clipping surface and
        // its divider in place. An unassigned placeholder has no client area.
        if (tables && !rows) {
            if (GetWindow(design, GW_CHILD)) {
                if (!Designer(design))
                    return nullptr;
            } else {
                constexpr DWORD surface = WS_BORDER | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
                RECT area{};
                if ((GetWindowLongW(design, GWL_STYLE) & surface) != surface || !GetClientRect(design, &area) ||
                    IsRectEmpty(&area))
                    return nullptr;
            }
        }
        if (split)
            *split = tables || (rows && criteria);
        if (tables)
            return design;
        return criteria ? grid : rows ? result : nullptr;
    }
};
} // namespace styler::mdi_workspace
