#pragma once
#include "win32-mdi-title.h"
#include <cwchar>
#include <memory>
#include <new>

namespace styler {
// Leave application menu handles and indices intact. USER32 lays out
// a separate row borrowing popups and images. Native extensions can mix
// string items with the owner-drawn popups supplied by an AWT peer.
struct NativeMenuRow {
    static constexpr UINT firstCommand = 0xefa0, titleCommand = firstCommand + 3;
    HMENU source{};
    bool byPosition{}, sourceByPosition{};
    struct Link {
        HMENU popup;
        ULONG_PTR data;
        UINT id;
    };
    std::unique_ptr<Link[]> links;
    int count{};

    static bool Read(HMENU menu, int index, MENUITEMINFOW &item, bool positional) {
        item = win32_mdi::Item();
        item.fMask |= MIIM_CHECKMARKS;
        if (!GetMenuItemInfoW(menu, index, TRUE, &item) || (item.hSubMenu && !IsMenu(item.hSubMenu)))
            return false;
        const UINT type = item.fType & ~(MFT_RIGHTJUSTIFY | MFT_RIGHTORDER);
        // Preserve a non-command separator at its native ordinal. It has
        // no label and must not acquire a command when copied into our row.
        if (type == MFT_SEPARATOR)
            return !item.wID && !item.hSubMenu && !item.hbmpItem && !item.hbmpChecked && !item.hbmpUnchecked;
        // USER32 owns the pseudo-bitmaps for system and MDI commands.
        // Borrow only application bitmaps or the host's draw callback.
        if (item.hbmpItem && item.hbmpItem != HBMMENU_CALLBACK && GetObjectType(item.hbmpItem) != OBJ_BITMAP)
            return false;
        if (type & ~(MFT_MENUBREAK | MFT_OWNERDRAW | MFT_RADIOCHECK))
            return false;
        if ((type & MFT_OWNERDRAW) && !item.dwItemData)
            return false;
        return item.hSubMenu || positional || (item.wID && item.wID < 0x10000);
    }
    static bool Accepts(HMENU menu, UINT first, UINT last) {
        const auto n = GetMenuItemCount(menu);
        MENUINFO info{sizeof(info), MIM_STYLE};
        if (n < 0 || !GetMenuInfo(menu, &info))
            return false;
        const bool positional = (info.dwStyle & MNS_NOTIFYBYPOS) != 0;
        for (int i = 0; i < n; ++i) {
            MENUITEMINFOW item{};
            if (!Read(menu, i, item, positional) || (item.wID >= first && item.wID <= last))
                return false;
        }
        return true;
    }
    static std::unique_ptr<wchar_t[]> Label(HMENU menu, int index) {
        MENUITEMINFOW label{sizeof(label), MIIM_STRING};
        if (!GetMenuItemInfoW(menu, index, TRUE, &label))
            return {};
        std::unique_ptr<wchar_t[]> text(new (std::nothrow) wchar_t[size_t(label.cch) + 1]);
        if (!text)
            return {};
        ++label.cch;
        label.dwTypeData = text.get();
        if (!GetMenuItemInfoW(menu, index, TRUE, &label))
            return {};
        return text;
    }
    bool MatchesKey(int index, wchar_t key) const {
        if (index < 0 || index >= count)
            return false;
        auto text = Label(source, index);
        if (!text)
            return false;
        for (auto p = text.get(); *p && *p != L'\t'; ++p) {
            if (*p != L'&' || !p[1])
                continue;
            if (*++p != L'&')
                return CompareStringOrdinal(p, 1, &key, 1, TRUE) == CSTR_EQUAL;
        }
        return false;
    }
    bool Populate(HMENU target, UINT first, UINT last, bool routeByPosition, UINT offset = 0) {
        if (!source)
            return true;
        const auto n = GetMenuItemCount(source);
        MENUINFO info{sizeof(info), MIM_STYLE | MIM_MENUDATA | MIM_HELPID | MIM_BACKGROUND};
        if (n < 0 || !GetMenuInfo(source, &info))
            return false;
        sourceByPosition = (info.dwStyle & MNS_NOTIFYBYPOS) != 0;
        byPosition = sourceByPosition || routeByPosition;
        if (byPosition)
            info.dwStyle |= MNS_NOTIFYBYPOS;
        if (!SetMenuInfo(target, &info))
            return false;
        if (!n)
            return true;
        links.reset(new (std::nothrow) Link[n]);
        if (!links)
            return false;
        for (int i = 0; i < n; ++i) {
            MENUITEMINFOW item{};
            if (!Read(source, i, item, sourceByPosition) || (item.wID >= first && item.wID <= last))
                return false;
            std::unique_ptr<wchar_t[]> text;
            if (!(item.fType & (MFT_OWNERDRAW | MFT_SEPARATOR))) {
                text = Label(source, i);
                if (!text)
                    return false;
                item.fMask |= MIIM_STRING;
                item.dwTypeData = text.get();
            }
            if (!i)
                item.fType |= MFT_MENUBREAK;
            item.fState &= ~MFS_HILITE;
            if (!InsertMenuItemW(target, offset + i, TRUE, &item))
                return false;
            links[count++] = {item.hSubMenu, item.dwItemData, item.wID};
        }
        return true;
    }
    bool Current(HMENU target, UINT slots, bool compareContent = false) const {
        if (GetMenuItemCount(target) != int(slots) + count)
            return false;
        if (!source)
            return true;
        if (GetMenuItemCount(source) != count)
            return false;
        {
            MENUINFO info{sizeof(info), MIM_STYLE | MIM_MENUDATA | MIM_HELPID | MIM_BACKGROUND};
            auto shown = info;
            if (!GetMenuInfo(source, &info) || bool(info.dwStyle & MNS_NOTIFYBYPOS) != sourceByPosition)
                return false;
            if (byPosition)
                info.dwStyle |= MNS_NOTIFYBYPOS;
            if (!GetMenuInfo(target, &shown) || shown.dwStyle != info.dwStyle || shown.dwMenuData != info.dwMenuData ||
                shown.dwContextHelpID != info.dwContextHelpID || shown.hbrBack != info.hbrBack)
                return false;
        }
        for (int i = 0; i < count; ++i) {
            MENUITEMINFOW original{};
            auto displayed = win32_mdi::Item();
            displayed.fMask |= MIIM_CHECKMARKS;
            if (!Read(source, i, original, sourceByPosition) ||
                !GetMenuItemInfoW(target, slots + i, TRUE, &displayed) || displayed.hSubMenu != original.hSubMenu ||
                displayed.dwItemData != original.dwItemData || displayed.hbmpItem != original.hbmpItem ||
                displayed.wID != original.wID || displayed.hbmpChecked != original.hbmpChecked ||
                displayed.hbmpUnchecked != original.hbmpUnchecked ||
                ((displayed.fState ^ original.fState) & (MFS_DISABLED | MFS_CHECKED | MFS_DEFAULT)) ||
                displayed.fType != (original.fType | (i ? 0 : MFT_MENUBREAK)))
                return false;
            if (compareContent && !(original.fType & (MFT_OWNERDRAW | MFT_SEPARATOR))) {
                const auto a = Label(source, i);
                const auto b = Label(target, slots + i);
                if (!a || !b || std::wcscmp(a.get(), b.get()))
                    return false;
            }
        }
        return true;
    }
    void Unlink(HMENU target) {
        // RemoveMenu leaves the popup alive. DeleteMenu or destroying a
        // nonempty parent would also destroy the application's submenus.
        for (int i = GetMenuItemCount(target) - 1; count && i >= 0; --i) {
            auto item = win32_mdi::Item();
            if (!GetMenuItemInfoW(target, i, TRUE, &item))
                continue;
            for (int j = count - 1; j >= 0; --j) {
                if (item.hSubMenu == links[j].popup && item.dwItemData == links[j].data && item.wID == links[j].id) {
                    RemoveMenu(target, i, MF_BYPOSITION);
                    links[j] = links[--count];
                    break;
                }
            }
        }
        links.reset();
        count = 0;
    }
};
} // namespace styler
