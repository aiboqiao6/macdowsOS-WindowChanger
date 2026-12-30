#pragma once
#include "netui-tree.h"
#include <algorithm>
#include <array>

// This reader and the element factory share the current x64 NetUI profile.
// The document owns all placement, including the existing toolbar and inset.
namespace {
using Item = BYTE *;
Item ParentOf(Item item) {
    return item ? Value<Item>(item + 8) : nullptr;
}
Item FirstIn(Item item) {
    return item ? Value<Item>(item + 0x10) : nullptr;
}
Item NextOf(Item item) {
    return item ? Value<Item>(item + 0x18) : nullptr;
}
bool Kind(Item item, const char *type) {
    std::string name;
    return item && ClassName(item, name) && name == type;
}
std::vector<Item> ChildrenOf(Item parent) {
    std::vector<Item> result;
    for (auto item = FirstIn(parent); item; item = NextOf(item)) {
        if (result.size() >= 128 || ParentOf(item) != parent)
            return {};
        result.push_back(item);
    }
    return result;
}
struct DocumentRow {
    Item line{}, leading{}, inset{}, toolbar{}, trailing{}, caption{};
    bool reading{};
    // A reading surface keeps navigation, the caption and the action group
    // as three siblings. The sticky action is not a window command.
    bool MatchReading(const CaptionSelection &match) {
        trailing = ParentOf(match.parent);
        leading = line = ParentOf(trailing);
        if (!Kind(line, "AppFrameHelper") || !Kind(ParentOf(line), "netpane"))
            return false;
        inset = FirstIn(line);
        toolbar = NextOf(inset);
        caption = FirstIn(toolbar);
        auto actions = ChildrenOf(match.parent);
        auto nav = ChildrenOf(inset);
        if (!trailing || NextOf(toolbar) != trailing || NextOf(trailing) || !Kind(toolbar, "AppFrameHelper") ||
            !Kind(caption, "OfficeCaption") || NextOf(caption) || nav.size() != 3 || !Kind(nav[0], "Anchor") ||
            !Kind(nav[1], "SimpleButton") || !Kind(nav[2], "SimpleButton") || actions.size() != 4 ||
            !Kind(actions[0], "StickyButton") || NextOf(FirstIn(trailing)) != match.parent || NextOf(match.parent))
            return false;
        for (auto b : match.buttons)
            if (std::find(actions.begin() + 1, actions.end(), b) == actions.end())
                return false;
        reading = true;
        return true;
    }
    bool Match(const CaptionSelection &match) {
        trailing = ParentOf(ParentOf(match.parent));
        line = ParentOf(trailing);
        auto content = ChildrenOf(line);
        if (!Kind(line, "AppFrameHelper") || !Kind(trailing, "AppFrameHelper") || content.size() != 2 ||
            content.back() != trailing || !Kind(ParentOf(line), "AppFrameHelper"))
            return false;
        auto parts = ChildrenOf(trailing);
        if (parts.size() != 3 || parts.back() != ParentOf(match.parent) || !Kind(parts[0], "DismissBehavior"))
            return false;
        caption = FirstIn(FirstIn(parts[0]));
        if (!Kind(caption, "OfficeCaption"))
            return false;
        leading = FirstIn(content[0]);
        if (!leading || NextOf(leading))
            return false;
        inset = FirstIn(leading);
        toolbar = NextOf(inset);
        return Kind(inset, "AppFrameHelper") && Kind(toolbar, "AppFrameHelper") && !NextOf(toolbar) &&
               !FirstIn(inset) && FirstIn(toolbar);
    }
};

struct NetUI {
    Item base;
    template <class T> T Export(WORD ordinal) const {
        return reinterpret_cast<T>(GetProcAddress(reinterpret_cast<HMODULE>(base), MAKEINTRESOURCEA(ordinal)));
    }
    bool Known() const {
        constexpr WORD required[]{365, 1013, 1709, 7681, 1807, 1447, 1381, 3487, 3171, 2070, 4538, 2985};
        for (WORD ordinal : required)
            if (!Export<FARPROC>(ordinal))
                return false;
        const struct {
            size_t offset;
            const char *name;
        } properties[] = {{0x837128, "FramePart"}, {0x8371a0, "SysCommand"}, {0x948250, "HitTest"},
                          {0x83f290, "width"},     {0x83fd30, "textalign"},  {0x83f3d8, "fontface"},
                          {0x83ff48, "content"},   {0x8387c0, "fontsize"},   {0x83b790, "foreground"},
                          {0x83fb10, "isvisible"}, {0x83fba0, "isenabled"}};
        for (auto p : properties) {
            auto label = Value<char *>(base + p.offset);
            auto length = strlen(p.name) + 1;
            if (!Inside(label, length) || memcmp(label, p.name, length))
                return false;
        }
        auto info = base + 0xd959f0;
        auto name = Value<wchar_t *>(info + 0x20);
        return Inside(name, sizeof(L"AppFrameHelper")) && !memcmp(name, L"AppFrameHelper", sizeof(L"AppFrameHelper")) &&
               Value<Item>(Value<Item>(info)) == base + 0x1c1680 && FalseValue() &&
               Value<short>(FalseValue() + 4) == 3 && Value<int>(FalseValue() + 8) == 0;
    }
    Item FalseValue() const {
        return Value<Item>(base + 0xac8450);
    }
    Item Pin(Item item) const {
        return Export<Item (*)(Item)>(2985)(item);
    }
    void Release(Item value) const {
        if (value)
            Export<void (*)(Item)>(1807)(value);
    }
    Item Get(Item node, size_t property) const {
        return Export<Item (*)(Item, Item, int, unsigned char)>(1013)(node, base + property, 1, 0);
    }
    bool Set(Item node, size_t property, Item value) const {
        if (!value)
            return false;
        if (Value<short>(value + 4) == -1)
            return SUCCEEDED(
                Export<HRESULT (*)(Item, Item, bool, void *)>(7681)(node, base + property, false, nullptr));
        return SUCCEEDED(
            Export<HRESULT (*)(Item, Item, Item, bool, void *)>(1709)(node, base + property, value, false, nullptr));
    }
    bool Assign(Item node, size_t property, Item value) const {
        bool ok = Set(node, property, value);
        Release(value);
        return ok;
    }
    bool Number(Item node, size_t property, int v) const {
        return Assign(node, property, Export<Item (*)(int)>(3487)(v));
    }
    bool Text(Item node, size_t property, const wchar_t *text) const {
        return Assign(node, property,
                      Export<Item (*)(const wchar_t *, HINSTANCE, int, int)>(1447)(text, nullptr, 1, -1));
    }
    bool Create(Item &node) const {
        auto info = base + 0xd959f0;
        return SUCCEEDED(reinterpret_cast<HRESULT (*)(Item, Item *)>(Value<Item>(Value<Item>(info)))(info, &node)) &&
               Kind(node, "AppFrameHelper");
    }
    // A native layout item with no command. Its empty area remains draggable.
    bool StyleInset(Item node, int width) const {
        return Number(node, 0x83f290, width) && Number(node, 0x837128, 1) && Number(node, 0x948250, HTCAPTION);
    }
    // CircleFill occupies the full em at the native title text scale.
    bool Style(Item node, int command, int hit, COLORREF color) const {
        return Number(node, 0x83f290, 20) && Number(node, 0x83fd30, 5) && Number(node, 0x837128, 1) &&
               Number(node, 0x8371a0, command) && Number(node, 0x948250, hit) && Number(node, 0x8387c0, 12) &&
               Text(node, 0x83f3d8, L"Segoe MDL2 Assets") && Face(node, L"\xe91f", color);
    }
    bool Face(Item node, const wchar_t *glyph, COLORREF color) const {
        return Text(node, 0x83ff48, glyph) &&
               Assign(node, 0x83b790, Export<Item (*)(COLORREF)>(1381)(color));
    }
    template <size_t Count> bool Insert(Item parent, std::array<Item, Count> &lamps, Item before) const {
        constexpr unsigned insertBefore = 1, append = 4;
        return SUCCEEDED(Export<HRESULT (*)(Item, Item *, unsigned, Item, unsigned)>(3171)(
            parent, lamps.data(), static_cast<unsigned>(lamps.size()), before, before ? insertBefore : append));
    }
    bool Remove(Item parent, Item child) const {
        return SUCCEEDED(Export<HRESULT (*)(Item, Item *, unsigned)>(2070)(parent, &child, 1));
    }
    void Destroy(Item child) const {
        Export<void (*)(Item, bool)>(4538)(child, true);
    }
};

// Keep original local values, including "unset", until all three controls
// have been handed back. Only mutate the identified system helpers.
bool Alive(Item node) {
    BYTE flags{};
    return node && Read(node + 0x64, &flags, 1) && (flags & 0xc) < 8;
}
struct OriginalGroup {
    NetUI &api;
    struct Property {
        Item node;
        size_t id;
        Item saved;
        Item applied{};
    };
    std::vector<Property> properties;

    bool Save(const CaptionSelection &original) {
        for (auto child : original.buttons) {
            auto glyph = FirstIn(child);
            if (!glyph || NextOf(glyph))
                return false;
            auto visible = api.Get(glyph, 0x83fb10);
            if (!visible)
                return false;
            properties.push_back({glyph, 0x83fb10, visible});
            for (size_t id : {0x83fba0, 0x83fb10, 0x837128, 0x948250}) {
                auto value = api.Get(child, id);
                if (!value)
                    return false;
                properties.push_back({child, id, value});
            }
        }
        return true;
    }
    bool Retire() {
        for (auto &p : properties) {
            if (!Alive(p.node))
                return false;
            // A skin can reassert its own local value. Save that value for
            // detach, and leave properties we still own untouched.
            if (p.applied) {
                auto current = api.Get(p.node, p.id);
                if (!current)
                    return false;
                if (current == p.applied) {
                    api.Release(current);
                    continue;
                }
                api.Release(p.saved);
                p.saved = current;
                api.Release(p.applied);
                p.applied = nullptr;
            }
            bool ok = (p.id == 0x83fba0 || p.id == 0x83fb10)
                          ? api.Set(p.node, p.id, api.FalseValue())
                          : api.Number(p.node, p.id, p.id == 0x837128 ? 0 : HTCAPTION);
            if (!Alive(p.node))
                return false;
            p.applied = api.Get(p.node, p.id);
            if (!ok || !p.applied) {
                if (!p.applied)
                    api.Set(p.node, p.id, p.saved);
                return false;
            }
        }
        return true;
    }
    // A skin can reset individual helper properties without sending a
    // window style notification. Compare retained values only on pane paint.
    bool Unchanged() const {
        const auto get = api.Export<Item (*)(Item, Item, int, unsigned char)>(1013);
        const auto release = api.Export<void (*)(Item)>(1807);
        Item last{};
        for (const auto &p : properties) {
            if (p.node != last && !Alive(p.node))
                return false;
            last = p.node;
            auto value = get(p.node, api.base + p.id, 1, 0);
            if (!value)
                return false;
            const bool same = value == p.applied;
            release(value);
            if (!same)
                return false;
        }
        return true;
    }
    bool Retired() const {
        for (auto &p : properties) {
            if (!Alive(p.node))
                return false;
            auto current = api.Get(p.node, p.id);
            bool same = current && ((p.id == 0x83fba0 || p.id == 0x83fb10)
                                        ? current == api.FalseValue()
                                        : Value<int>(current + 8) == (p.id == 0x837128 ? 0 : HTCAPTION));
            api.Release(current);
            if (!same)
                return false;
        }
        return properties.size() == 15;
    }
    bool Restore() {
        bool ok = true;
        for (auto it = properties.rbegin(); it != properties.rend(); ++it) {
            if (it->applied && Alive(it->node)) {
                auto current = api.Get(it->node, it->id);
                if (current == it->applied)
                    ok &= api.Set(it->node, it->id, it->saved);
                else if (!current)
                    ok = false;
                api.Release(current);
            }
            api.Release(it->applied);
            api.Release(it->saved);
        }
        properties.clear();
        return ok;
    }
};
// Read only the result of native layout. These values never place a control.
struct Cell {
    LONG x, y, w, h;
};
Cell Measured(Item node) {
    return Value<Cell>(node + 0x78);
}
void MeasureRoot(HWND child, bool present = true) {
    RECT r{};
    GetClientRect(child, &r);
    SendMessageW(child, WM_SIZE, SIZE_RESTORED, MAKELPARAM(r.right, r.bottom));
    if (present)
        RedrawWindow(child, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
}

} // namespace
