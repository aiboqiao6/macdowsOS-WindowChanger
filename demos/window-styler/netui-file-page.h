#pragma once
#include "netui-document.h"

namespace {
// Full-page view has a separate horizontal title. The caption branch
// precedes the end group, which also owns an extra, non-system action.
bool FileTitle(const CaptionSelection &match, DocumentRow &row) {
    const auto root = reinterpret_cast<Item>(GetWindowLongPtrW(match.root, 0));
    if (!Kind(root, "FullpageUIWindow"))
        return false;
    const auto group = ChildrenOf(match.parent);
    if (group.size() != 5 || !Kind(group.front(), "AppFrameHelper") || !FirstIn(group.front()))
        return false;
    for (auto b : match.buttons)
        if (std::find(group.begin() + 1, group.end(), b) == group.end())
            return false;
    row.trailing = match.parent;
    row.toolbar = ParentOf(match.parent);
    row.line = row.leading = ParentOf(row.toolbar);
    row.inset = FirstIn(row.leading);
    row.caption = FirstIn(row.inset);
    return Kind(row.line, "AppFrameHelper") && Kind(row.caption, "OfficeCaption") && NextOf(row.inset) == row.toolbar &&
           !NextOf(row.toolbar) && !NextOf(row.caption) && FirstIn(row.toolbar) == match.parent &&
           !NextOf(match.parent);
}

// Retain the title in its native top-to-bottom stack. Make that stack
// contain both columns so the sidebar no longer precedes the title.
// Every move replaces the last child of a two-child native layout.
struct FilePageOrder {
    NetUI &api;
    Item surface{}, columns{}, stack{}, body{}, rail{}, heading{}, background{};
    bool touched{};
    bool Identify(const DocumentRow &row) {
        for (auto parent = ParentOf(row.line); parent; parent = ParentOf(parent)) {
            auto next = NextOf(parent);
            if (!next)
                continue;
            if (!Kind(next, "ScrollViewer"))
                return false;
            heading = parent;
            body = next;
            break;
        }
        stack = ParentOf(heading);
        columns = ParentOf(stack);
        surface = ParentOf(columns);
        rail = FirstIn(columns);
        background = FirstIn(surface);
        return Alive(surface) && Kind(background, "Viewer") && Kind(FirstIn(FirstIn(rail)), "ScrollViewer") &&
               Pair(surface, background, columns) && Pair(columns, rail, stack) && Pair(stack, heading, body);
    }
    static bool Pair(Item p, Item a, Item b) {
        return p && a && b && FirstIn(p) == a && NextOf(a) == b && !NextOf(b);
    }
    bool Append(Item parent, Item node) {
        if (!Alive(node) || !Alive(parent))
            return false;
        if (ParentOf(node))
            return ParentOf(node) == parent;
        constexpr unsigned append = 4;
        return SUCCEEDED(api.Export<HRESULT (*)(Item, Item *, unsigned, Item, unsigned)>(3171)(parent, &node, 1,
                                                                                               nullptr, append)) &&
               ParentOf(node) == parent;
    }
    bool Expand() {
        touched = true;
        return api.Remove(stack, body) && api.Remove(columns, stack) && api.Remove(surface, columns) &&
               Append(columns, body) && Append(stack, columns) && Append(surface, stack) &&
               Pair(surface, background, stack) && Pair(stack, heading, columns) && Pair(columns, rail, body);
    }
    bool Restore() {
        if (!touched)
            return true;
        touched = false;
        // Detached or destroyed branches belong to the host after a replacement.
        if (!Alive(stack) || !Alive(body) || !Alive(columns) || !Alive(surface) || !Alive(background) ||
            !Alive(heading) || !Alive(rail))
            return false;
        bool ok = true;
        if (ParentOf(body) == columns)
            ok &= api.Remove(columns, body);
        if (ParentOf(columns) == stack)
            ok &= api.Remove(stack, columns);
        if (ParentOf(stack) == surface)
            ok &= api.Remove(surface, stack);
        ok &= Append(stack, body);
        ok &= Append(columns, stack);
        ok &= Append(surface, columns);
        return ok && Pair(surface, background, columns) && Pair(columns, rail, stack) && Pair(stack, heading, body);
    }
    bool Attached() const {
        return Pair(surface, background, stack) && Pair(stack, heading, columns) && Pair(columns, rail, body);
    }
    bool Arranged() const {
        if (!Attached())
            return false;
        const auto top = Measured(heading), page = Measured(surface), base = Measured(columns);
        const auto nav = Measured(rail), doc = Measured(body);
        return top.x == 0 && top.y == 0 && top.w == page.w && top.h > 0 && base.y >= top.h && base.h > 0 &&
               base.y + base.h <= page.h && nav.x == 0 && nav.w > 0 && nav.h > 0 && doc.w > 0 && doc.x >= nav.w &&
               doc.x + doc.w <= base.w && doc.h > 0 && doc.y + doc.h <= base.h;
    }
};
} // namespace
