#pragma once
#include "feedback.h"
#include "../native-display-events.h"
// Include after DuiLib's UIlib.h. Build the XML factory and host with the same
// DuiLib headers, compiler and CRT. No assumptions about third-party DLL ABIs.
#include <algorithm>
#include <array>
#include <memory>
#include <initializer_list>
#include <vector>

namespace WindowChangerDui {
using namespace DuiLib;

enum Role { Close, Minimize, Maximize, Restore, None };
inline Role CaptionRole(LPCTSTR name) {
    if (!name) return None;
    if (!_tcsicmp(name, _T("closebtn")) || !_tcsicmp(name, _T("btnClose"))) return Close;
    if (!_tcsicmp(name, _T("minbtn")) || !_tcsicmp(name, _T("btnMin"))) return Minimize;
    if (!_tcsicmp(name, _T("maxbtn")) || !_tcsicmp(name, _T("btnMax"))) return Maximize;
    if (!_tcsicmp(name, _T("restorebtn")) || !_tcsicmp(name, _T("btnRestore"))) return Restore;
    return None;
}

class Title;
class Light;
// Retain the original button's application state. Only its effective
// visibility and input change while the corresponding light is mounted.
class Command final : public CButtonUI {
    friend class Light;
    Light* light_ = nullptr;
    void Changed();
    void CancelGesture();
public:
    ~Command() override;
    bool IsVisible() const override { return !light_ && CButtonUI::IsVisible(); }
    bool IsEnabled() const override { return !light_ && CButtonUI::IsEnabled(); }
    void SetVisible(bool value = true) override { CButtonUI::SetVisible(value); Changed(); }
    void SetInternVisible(bool value = true) override { CButtonUI::SetInternVisible(value); Changed(); }
    void SetEnabled(bool value = true) override { CButtonUI::SetEnabled(value); Changed(); }
    void SetMouseEnabled(bool value = true) override { CButtonUI::SetMouseEnabled(value); Changed(); }
    void SetKeyboardEnabled(bool value = true) override { CButtonUI::SetKeyboardEnabled(value); Changed(); }
    void SetName(LPCTSTR name) override {
        if (GetName() == name) return;
        CancelGesture();
        CButtonUI::SetName(name);
        if (GetParent()) NeedParentUpdate();
    }
    void SetShortcut(TCHAR value) override {
        if (GetShortcut() == value) return;
        CancelGesture();
        CButtonUI::SetShortcut(value);
        if (GetParent()) NeedParentUpdate();
    }
    void SetToolTip(LPCTSTR text) override { CButtonUI::SetToolTip(text); Changed(); }
    bool Mounted() const { return light_ != nullptr; }
};

inline bool SingleButton(CMarkupNode& column) {
    auto item = column.GetChild();
    return item.IsValid() && !_tcsicmp(item.GetName(), DUI_CTR_BUTTON) && !item.GetSibling().IsValid();
}

inline bool CaptionGroupNode(CMarkupNode& node) {
    if (_tcsicmp(node.GetName(), DUI_CTR_HORIZONTALLAYOUT) || !*node.GetAttributeValue(_T("width"))) return false;
    auto parent = node.GetParent();
    if (!parent.IsValid() || _tcsicmp(parent.GetName(), DUI_CTR_HORIZONTALLAYOUT) ||
        !*parent.GetAttributeValue(_T("height"))) return false;
    int count = 0;
    for (auto item = node.GetChild(); item.IsValid(); item = item.GetSibling()) {
        ++count;
        if (count == 2 && !_tcsicmp(item.GetName(), DUI_CTR_CONTROL) && item.GetAttributeCount() == 1 &&
            *item.GetAttributeValue(_T("width")) && !item.GetChild().IsValid()) {
            auto last = item.GetSibling();
            if (!last.IsValid() || last.GetSibling().IsValid()) return false;
            continue;
        }
        if (count > None || _tcsicmp(item.GetName(), DUI_CTR_BUTTON) || !*item.GetAttributeValue(_T("name")))
            return false;
    }
    return count > 0;
}

// A two-item title has no stretching control between its text and close.
// The factory only prepares candidates. Check ownership at layout time.
inline bool CaptionPair(CMarkupNode& row) {
    if (_tcsicmp(row.GetName(), DUI_CTR_HORIZONTALLAYOUT) || !*row.GetAttributeValue(_T("height"))) return false;
    auto text = row.GetChild();
    if (!text.IsValid() || (_tcsicmp(text.GetName(), DUI_CTR_LABEL) && _tcsicmp(text.GetName(), DUI_CTR_TEXT)))
        return false;
    auto button = text.GetSibling();
    return button.IsValid() && !_tcsicmp(button.GetName(), DUI_CTR_BUTTON) &&
        *button.GetAttributeValue(_T("name")) && !button.GetSibling().IsValid();
}

inline bool SoloCaption(CMarkupNode& node) {
    return !_tcsicmp(node.GetName(), DUI_CTR_HORIZONTALLAYOUT) && SingleButton(node) &&
        *node.GetAttributeValue(_T("width")) && *node.GetAttributeValue(_T("height")) &&
        *node.GetAttributeValue(_T("padding"));
}

inline bool ComponentNode(CMarkupNode& node) {
    if (_tcsicmp(node.GetName(), DUI_CTR_HORIZONTALLAYOUT) ||
        !*node.GetAttributeValue(_T("height")) || *node.GetAttributeValue(_T("width"))) return false;
    auto first = node.GetChild();
    if (!first.IsValid()) return false;
    const bool textOnly = !_tcsicmp(first.GetName(), DUI_CTR_LABEL);
    if (!textOnly && _tcsicmp(first.GetName(), DUI_CTR_CONTROL)) return false;
    auto label = textOnly ? first : first.GetSibling();
    if (!label.IsValid() || _tcsicmp(label.GetName(), DUI_CTR_LABEL)) return false;
    const bool anonymous = !textOnly && !*first.GetAttributeValue(_T("name")) &&
        !*label.GetAttributeValue(_T("name"));
    const bool notice = !_tcscmp(first.GetAttributeValue(_T("name")), _T("ctrl_icon")) &&
        !_tcscmp(label.GetAttributeValue(_T("name")), _T("lab_titile"));
    if (!notice && !anonymous && _tcscmp(label.GetAttributeValue(_T("name")), _T("sys_title"))) return false;
    auto gap = label.GetSibling();
    if (!gap.IsValid() || _tcsicmp(gap.GetName(), DUI_CTR_CONTROL) || gap.GetAttributeCount()) return false;
    int count = 0;
    for (auto b = gap.GetSibling(); b.IsValid(); b = b.GetSibling()) {
        if (++count > 7 || _tcsicmp(b.GetName(), DUI_CTR_BUTTON)) return false;
        if (!b.GetSibling().IsValid()) {
            auto name = b.GetAttributeValue(_T("name"));
            if (anonymous && count != 1) return false;
            if (textOnly && count != 1) {
                auto zoom = gap.GetSibling();
                auto restore = zoom.GetSibling();
                return count == 3 && !_tcscmp(zoom.GetAttributeValue(_T("name")), _T("btn_sys_max")) &&
                    !_tcscmp(restore.GetAttributeValue(_T("name")), _T("btn_sys_restore")) &&
                    !_tcscmp(name, _T("btn_sys_close"));
            }
            // A two-line heading may put a business action before a
            // host-declared close button. The name alone grants no role.
            if (!textOnly && !anonymous && !notice && count == 2 && *name) {
                auto block = node.GetParent();
                if (block.IsValid() && !_tcsicmp(block.GetName(), DUI_CTR_VERTICALLAYOUT) &&
                    *block.GetAttributeValue(_T("height")) && node.GetSibling().IsValid() &&
                    !_tcsicmp(node.GetSibling().GetName(), DUI_CTR_HORIZONTALLAYOUT) &&
                    !node.GetSibling().GetSibling().IsValid()) return true;
            }
            if (notice) return count == 1 && !_tcscmp(name, _T("sysclosebutton"));
            // A skin can rename the original close in a shared title.
            // Prepare a candidate only. Match requires live host approval.
            if (!textOnly && !anonymous && !_tcscmp(name, _T("btn_close"))) {
                if (count == 1) return true;
                auto menu = gap.GetSibling();
                return count == 3 && !_tcscmp(menu.GetAttributeValue(_T("name")), _T("btn_sys_menu")) &&
                    !_tcscmp(menu.GetSibling().GetAttributeValue(_T("name")), _T("btn_sys_min"));
            }
            return !_tcscmp(name, _T("btn_sys_close")) || !_tcscmp(name, _T("sysclosebutton"));
        }
    }
    return false;
}

// A navigation title has a group of options followed by one flexible
// action row. Restrict this vocabulary to the named command sequence here.
inline Role NavigationRole(const CDuiString& name) {
    if (name == _T("btn_win_min")) return Minimize;
    if (name == _T("btn_win_max")) return Maximize;
    if (name == _T("btn_win_restore")) return Restore;
    if (name == _T("btn_win_close")) return Close;
    return None;
}

inline bool NavigationActionsNode(CMarkupNode& node) {
    if (!node.IsValid() || _tcsicmp(node.GetName(), DUI_CTR_HORIZONTALLAYOUT) ||
        *node.GetAttributeValue(_T("width"))) return false;
    auto child = node.GetChild();
    if (!child.IsValid() || _tcsicmp(child.GetName(), DUI_CTR_CONTROL) || child.GetAttributeCount()) return false;
    child = child.GetSibling();
    if (!child.IsValid() || _tcsicmp(child.GetName(), DUI_CTR_BUTTON) ||
        !*child.GetAttributeValue(_T("name")) || NavigationRole(child.GetAttributeValue(_T("name"))) != None)
        return false;
    for (auto role : {Minimize, Maximize, Restore, Close}) {
        child = child.GetSibling();
        if (!child.IsValid() || _tcsicmp(child.GetName(), DUI_CTR_BUTTON) ||
            NavigationRole(child.GetAttributeValue(_T("name"))) != role) return false;
    }
    return !child.GetSibling().IsValid();
}

inline bool NavigationNode(CMarkupNode& node) {
    if (!node.IsValid() || _tcsicmp(node.GetName(), DUI_CTR_HORIZONTALLAYOUT) ||
        !*node.GetAttributeValue(_T("height")) || *node.GetAttributeValue(_T("width"))) return false;
    auto child = node.GetChild();
    int options = 0;
    while (child.IsValid() && !_tcsicmp(child.GetName(), DUI_CTR_OPTION)) {
        if (++options > 8 || !*child.GetAttributeValue(_T("group"))) return false;
        child = child.GetSibling();
    }
    return options >= 2 && NavigationActionsNode(child) && !child.GetSibling().IsValid();
}

inline CButtonUI* CreateButton(CMarkupNode* parent, LPCTSTR name) {
    if (CaptionRole(name) != None) return new Command;
    // Only create candidates here. The live window, first row and exact
    // host-declared name are checked before changing a custom action.
    if (parent && name && *name) {
        if (!_tcsicmp(parent->GetName(), DUI_CTR_VERTICALLAYOUT) && SingleButton(*parent) &&
            *parent->GetAttributeValue(_T("height"))) return new Command;
        if (!_tcsicmp(parent->GetName(), DUI_CTR_HORIZONTALLAYOUT)) {
            if (ComponentNode(*parent) || (NavigationRole(name) != None && NavigationActionsNode(*parent)))
                return new Command;
            if (CaptionGroupNode(*parent) || CaptionPair(*parent) || SoloCaption(*parent)) return new Command;
            auto parentColumn = parent->GetParent();
            if (parentColumn.IsValid() && !_tcsicmp(parentColumn.GetName(), DUI_CTR_VERTICALLAYOUT) &&
                *parent->GetAttributeValue(_T("height")) && !*parent->GetAttributeValue(_T("width")))
                return new Command;
            auto spacer = parent->GetChild();
            if (spacer.IsValid() && (!_tcsicmp(spacer.GetName(), DUI_CTR_TEXT) ||
                                     !_tcsicmp(spacer.GetName(), DUI_CTR_LABEL)))
                spacer = spacer.GetSibling();
            if (spacer.IsValid() && !_tcsicmp(spacer.GetName(), DUI_CTR_CONTROL)) {
                auto button = spacer.GetSibling();
                if (button.IsValid() && !button.GetSibling().IsValid()) return new Command;
            }
        }
    }
    return new CButtonUI;
}

// A floating modal shade is part of the skin. Keep the underlying row
// mounted so the original commands never flash through a translucent shade.
class ModalShade final : public CHorizontalLayoutUI {
    void UpdateLights();
public:
    static ModalShade* ForRow(CControlUI* row) {
        auto* page = row ? dynamic_cast<CVerticalLayoutUI*>(row->GetParent()) : nullptr;
        if (!page || page->GetCount() < 2 || page->GetItemAt(0) != row) return nullptr;
        return dynamic_cast<ModalShade*>(page->GetItemAt(page->GetCount()-1));
    }
    static bool Blocks(CControlUI* row) {
        auto* shade = ForRow(row);
        return shade && shade->IsVisible();
    }
    void SetVisible(bool value = true) override {
        const bool old = IsVisible();
        CHorizontalLayoutUI::SetVisible(value);
        if (old != IsVisible()) UpdateLights();
    }
    void SetInternVisible(bool value = true) override {
        const bool old = IsVisible();
        CHorizontalLayoutUI::SetInternVisible(value);
        if (old != IsVisible()) UpdateLights();
    }
};

class Light final : public CButtonUI {
    friend class Command;
    Command* source_ = nullptr;
    Light** slot_ = nullptr;
    Title* owner_ = nullptr;
    CDuiString destination_;
    bool StillCurrent() const;
public:
    static constexpr int ButtonWidth = 20;
    explicit Light(Role role) {
        const DWORD color = role == Close ? 0xffff5f57 : role == Minimize ? 0xffffbd2e : 0xff28c840;
        SetFixedWidth(ButtonWidth);
        SetTextColor(color);
    }

    // Use the rectangle already assigned by the layout. The system font
    // can change independently of the caption and must not size the dot.
    void PaintText(HDC dc) override {
        const RECT box = GetPos();
        const auto diameter = (std::min)(12L, (std::min)(box.right - box.left, box.bottom - box.top));
        if (diameter <= 0) return;
        const WindowChangerDuiFeedback::Face face{GetTextColor(), !!IsEnabled(),
            !!(m_uButtonState & UISTATE_HOT), !!(m_uButtonState & UISTATE_PUSHED),
            GetManager() ? GetManager()->GetPaintWindow() : nullptr};
        const int x = (box.left + box.right) / 2, y = (box.top + box.bottom) / 2;
#ifdef _USE_GDIPLUS
        {
            Gdiplus::Graphics canvas(dc);
            Gdiplus::SolidBrush fill{Gdiplus::Color(face.Color())};
            if (canvas.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias) == Gdiplus::Ok &&
                canvas.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf) == Gdiplus::Ok &&
                canvas.FillEllipse(&fill, x - diameter * .5f, y - diameter * .5f,
                                   float(diameter), float(diameter)) == Gdiplus::Ok) {
                Gdiplus::Pen pen(Gdiplus::Color(0xff4c3f31), 1.3f);
                face.Symbol(x, y, diameter / 4, [&](int a, int b, int c, int d) { canvas.DrawLine(&pen, a, b, c, d); });
                return;
            }
        }
#endif
        const auto previous = ::SaveDC(dc);
        if (!previous) return;
        const auto rgb = face.Color();
        ::SelectObject(dc, ::GetStockObject(DC_BRUSH));
        ::SelectObject(dc, ::GetStockObject(NULL_PEN));
        ::SetDCBrushColor(dc, RGB(rgb >> 16, rgb >> 8, rgb));
        const auto r = diameter / 2;
        ::Ellipse(dc, x-r, y-r, x+r+1, y+r+1);
        ::SelectObject(dc, ::GetStockObject(DC_PEN));
        ::SetDCPenColor(dc, RGB(76,63,49));
        face.Symbol(x, y, diameter / 4, [&](int a, int b, int c, int d) {
            ::MoveToEx(dc, a, b, nullptr); ::LineTo(dc, c, d);
        });
        ::RestoreDC(dc, previous);
    }

    void Connect(Title& owner, Command& source, Light*& slot) {
        owner_ = &owner;
        slot_ = &slot;
        slot = this;
        source_ = &source;
        source.light_ = this;
        Sync();
        source.NeedParentUpdate();
    }

    void CancelPress() {
        m_uButtonState &= ~(UISTATE_CAPTURED | UISTATE_PUSHED);
    }

    void Sync() {
        if (!source_) return;
        auto destination = source_->GetVirtualWnd();
        if (destination != destination_) {
            CancelPress();
            destination_ = destination;
        }
        if (!source_->CButtonUI::IsVisible() || !source_->IsMouseEnabled()) CancelPress();
        SetVisible(source_->CButtonUI::IsVisible());
        const bool blocked = ModalShade::Blocks(GetParent());
        if (blocked) CancelPress();
        SetEnabled(!blocked && source_->CButtonUI::IsEnabled());
        SetMouseEnabled(source_->IsMouseEnabled());
        SetKeyboardEnabled(source_->IsKeyboardEnabled());
        if (GetToolTip() != source_->GetToolTip()) SetToolTip(source_->GetToolTip());
    }

    void Disconnect() {
        owner_ = nullptr;
        if (slot_) *slot_ = nullptr;
        slot_ = nullptr;
        if (source_) {
            source_->light_ = nullptr;
            source_->NeedParentUpdate();
            source_ = nullptr;
        }
    }

    // Implemented by the generated manager, including for a shared build.
    // ReapObjects runs after the derived destructor, when RTTI is gone.
    DUILIB_API void Delete() override;

    ~Light() override {
        // During manager destruction the original parent may already be gone.
        if (source_) source_->light_ = nullptr;
        if (slot_) *slot_ = nullptr;
    }

    Command* Source() const { return source_; }
    bool Activate() override {
        if (!source_ || !CControlUI::Activate() || !source_->CButtonUI::IsVisible() ||
            !source_->CButtonUI::IsEnabled() || (!IsMouseEnabled() && !IsKeyboardEnabled())) return false;
        auto* manager = GetManager();
        if (!manager || source_->GetManager() != manager || source_->GetVirtualWnd() != destination_ || !StillCurrent()) return false;
        // Cached actions can bypass the normal OS input filter.
        const HWND window = manager->GetPaintWindow();
        if (!::IsWindowEnabled(window) || !::IsWindowVisible(window) || ::IsIconic(window)) return false;
        // The original CButtonUI emits exactly one synchronous click. Retain
        // its sender, OnNotify delegate, virtual window and manager notifiers.
        manager->SendNotify(source_, DUI_MSGTYPE_CLICK);
        return true;
    }
};

inline void ModalShade::UpdateLights() {
    auto* page = dynamic_cast<CVerticalLayoutUI*>(GetParent());
    if (!page || page->GetCount() < 2 || page->GetItemAt(page->GetCount()-1) != this) return;
    auto* row = dynamic_cast<CHorizontalLayoutUI*>(page->GetItemAt(0));
    if (!row || row->GetCount() > 4) return;
    for (int i = 0; i < row->GetCount(); ++i)
        if (auto* lamp = dynamic_cast<Light*>(row->GetItemAt(i))) lamp->Sync();
}

inline void CancelPanePresses(CControlUI& member);
inline void Command::CancelGesture() {
    if (light_) light_->CancelPress();
    if (GetParent()) CancelPanePresses(*this);
}
inline void Command::Changed() { if (light_) light_->Sync(); }
inline Command::~Command() {
    if (light_) {
        light_->source_ = nullptr;
        light_->SetEnabled(false);
    }
}

// Certain dialog skins use a separate vertical title slot containing just
// the close command. Let the parent lay it out without the leading spacer.
// The skin's actual padding, including changes made while active, is untouched.
class CloseSlot final : public CVerticalLayoutUI {
    bool ConnectedAt(int index) const {
        if (GetCount() != 2) return false;
        auto* light = dynamic_cast<Light*>(GetItemAt(index));
        return light && light->Source() == GetItemAt(1 - index);
    }
public:
    bool Mirrored() const { return ConnectedAt(1); }
    bool Connected() const { return ConnectedAt(0) || ConnectedAt(1); }
    // A trailing light is the mirrored arrangement. Read the skin values
    // through the base class so a later skin update survives detachment.
    UINT GetChildAlign() const override {
        return ConnectedAt(1) ? DT_RIGHT : CVerticalLayoutUI::GetChildAlign();
    }
    RECT GetPadding() const override {
        RECT padding = CVerticalLayoutUI::GetPadding();
        const bool trailing = ConnectedAt(1);
        if (trailing || ConnectedAt(0)) padding.left = 0;
        if (trailing) padding.right = 0;
        return padding;
    }
};

// A silent tab switch can return to the same page before the next paint.
// Only revoke a pressed lamp whose original command shares this page header.
inline void SplitPageChanging(CTabLayoutUI& tabs) {
    auto* manager = tabs.GetManager();
    if (!manager || !manager->IsCaptured()) return;
    auto* page = dynamic_cast<CVerticalLayoutUI*>(tabs.GetParent());
    if (!page || page->GetCount() != 2 || page->GetItemAt(1) != &tabs) return;
    auto* key = dynamic_cast<Light*>(manager->GetFocus());
    if (key && key->Source() && key->Source()->GetParent() == page->GetItemAt(0))
        key->CancelPress();
}

// Only the two enclosing columns of a mounted, mirrored split title
// participate. DuiLib assigns the remaining width to the trailing column.
// No saved width, window measurements or reference to a retired skin.
class SplitColumn final : public CVerticalLayoutUI {
    bool FollowsTitle() const {
        if (GetCount() != 1 && GetCount() != 2) return false;
        auto* root = GetManager() ? dynamic_cast<CHorizontalLayoutUI*>(GetManager()->GetRoot()) : nullptr;
        if (!root || root->GetCount() != 2) return false;
        auto* pane = dynamic_cast<CVerticalLayoutUI*>(root->GetItemAt(1));
        if (!pane || pane->GetCount() != 1) return false;
        auto* page = dynamic_cast<CVerticalLayoutUI*>(pane->GetItemAt(0));
        if (!page || page->GetCount() != 2 || (this != page && this != pane)) return false;
        auto* slot = dynamic_cast<CloseSlot*>(page->GetItemAt(0));
        return slot && slot->Mirrored();
    }
public:
    int GetFixedWidth() const override {
        const auto width = CVerticalLayoutUI::GetFixedWidth();
        return width && FollowsTitle() ? 0 : width;
    }
};

// A normal-flow tab used to inherit the skin's column width. Keep the
// constraint on the tab while its title takes the extra space. Read the
// live skin properties, never a measured rectangle or a saved width.
class SplitTabs final : public CTabLayoutUI {
    // Preserve the skin's original content budget. DuiLib subtracts the
    // child's padding before applying fixed and maximum widths.
    int ContentWidth(int outer, int inner) const {
        int limit = outer ? outer : inner;
        if (inner) limit = (std::min)(limit, inner);
        const auto pad = GetPadding();
        if (pad.left < 0 || pad.right < 0 || pad.left >= limit || pad.right >= limit - pad.left)
            return 0;
        limit -= pad.left + pad.right;
        if (GetFixedWidth()) limit = (std::min)(limit, GetFixedWidth());
        return (std::min)(limit, CTabLayoutUI::GetMaxWidth());
    }
    int BodyLimit(bool minimum) const {
        if (IsFloat()) return 0;
        auto* page = dynamic_cast<CVerticalLayoutUI*>(GetParent());
        if (!page || page->GetCount() != 2 || page->GetItemAt(1) != this) return 0;
        auto* slot = dynamic_cast<CloseSlot*>(page->GetItemAt(0));
        if (!slot || !slot->Mirrored()) return 0;
        auto* pane = dynamic_cast<CVerticalLayoutUI*>(page->GetParent());
        auto* root = GetManager() ? dynamic_cast<CHorizontalLayoutUI*>(GetManager()->GetRoot()) : nullptr;
        if (!pane || !root || root->GetCount() != 2 || root->GetItemAt(1) != pane ||
            pane->GetCount() != 1 || pane->GetItemAt(0) != page) return 0;
        const int outer = pane->CVerticalLayoutUI::GetFixedWidth();
        const int inner = page->CVerticalLayoutUI::GetFixedWidth();
        // A flexible outer pane already allowed the page to shrink.
        if (!outer && (minimum || !inner)) return 0;
        return ContentWidth(outer, inner);
    }
public:
    bool CanConstrain(int outer, int inner) const {
        const int width = ContentWidth(outer, inner);
        return width > 0 && CTabLayoutUI::GetMinWidth() <= width;
    }
    int GetMaxWidth() const override {
        const int cap = BodyLimit(false);
        return cap ? cap : CTabLayoutUI::GetMaxWidth();
    }
    int GetMinWidth() const override {
        const int cap = BodyLimit(true);
        return cap ? cap : CTabLayoutUI::GetMinWidth();
    }
};

// Split titles can place a logo and caption on one side and a dedicated
// close slot on the other. Reuse the logo's leading whitespace instead of
// squeezing its text. The application's padding itself is never modified.
class TitleIcon final : public CLabelUI {
public:
    RECT GetPadding() const override {
        auto result = CLabelUI::GetPadding();
        auto* parent = dynamic_cast<CHorizontalLayoutUI*>(GetParent());
        if (parent && parent->GetCount() == 3 && parent->GetItemAt(1) == this) {
            auto* light = dynamic_cast<Light*>(parent->GetItemAt(0));
            if (light && light->Source() && light->Source()->GetParent() != parent)
                result.left = 0;
        }
        return result;
    }
};

// A spacer between commands is only disposable while it is still a
// plain, anonymous Control. A skin can repurpose the same object.
template<class Base> class PlainSpace : public Base {
public:
    bool Plain() const {
        static const int limit = CHorizontalLayoutUI().GetMaxWidth();
        return this->IsVisible() && !this->IsFloat() && !this->GetMinWidth() && this->GetMaxWidth() == limit && this->GetName().IsEmpty() &&
            !this->GetBkColor() && !this->GetBkColor2() && !this->GetBkColor3() && !this->GetCover() && !this->GetShortcut() &&
            this->m_diBk.sDrawString.IsEmpty() && this->m_diFore.sDrawString.IsEmpty() && !this->GetBorderColor() &&
            !this->GetControlFlags() && !this->GetTag() && this->GetToolTip().IsEmpty() && this->m_sUserData.IsEmpty() &&
            this->GetText().IsEmpty() && !this->GetPadding().left && !this->GetPadding().right;
    }
};

using PlainGap = PlainSpace<CControlUI>;

class ActionGap final : public PlainGap {
    void RefreshRow() {
        auto* group = dynamic_cast<CContainerUI*>(GetParent());
        if (group && group->GetParent()) group->NeedParentUpdate();
    }
public:
    void SetText(LPCTSTR value) override { CControlUI::SetText(value); RefreshRow(); }
    void SetToolTip(LPCTSTR value) override { CControlUI::SetToolTip(value); RefreshRow(); }
    void SetName(LPCTSTR value) override { CControlUI::SetName(value); RefreshRow(); }
};

// A fixed caption followed by a fixed button group otherwise leaves a
// second, empty group or clips the lights when the dialog becomes narrow.
// Let the parent's horizontal layout give the freed width to the label.
template<class Layout> class ActionGroup final : public Layout {
public:
    using Layout::GetParent;
    using Layout::GetCount;
    using Layout::GetItemAt;
    using Layout::NeedParentUpdate;
    bool Replaced() const {
        if (!GetCount() || GetCount() > None) return false;
        for (int i = 0; i < GetCount(); ++i) {
            auto* item = GetItemAt(i);
            if (i == 1 && GetCount() == 3)
                if (auto* gap = dynamic_cast<ActionGap*>(item)) {
                    if (!gap->Plain()) return false;
                    continue;
                }
            auto* button = dynamic_cast<Command*>(item);
            if (!button || !button->Mounted()) return false;
        }
        return true;
    }
    // A zero-width group's invalidation cannot repaint its parent when a
    // menu or help button is added. Invalidate the row on that transition.
    template<class Change> bool UpdateGroup(Change change) {
        const bool before = Replaced();
        const bool changed = change();
        if (changed && before != Replaced() && GetParent()) NeedParentUpdate();
        return changed;
    }
    bool Add(CControlUI* item) override {
        return UpdateGroup([&] { return Layout::Add(item); });
    }
    bool AddAt(CControlUI* item, int index) override {
        return UpdateGroup([&] { return Layout::AddAt(item, index); });
    }
    bool Remove(CControlUI* item, bool keep = false) override {
        return UpdateGroup([&] { return Layout::Remove(item, keep); });
    }
    bool RemoveAt(int index, bool keep = false) override {
        return UpdateGroup([&] { return Layout::RemoveAt(index, keep); });
    }
    void RemoveAll() override {
        const bool before = Replaced();
        Layout::RemoveAll();
        if (before && GetParent()) NeedParentUpdate();
    }
    int GetMaxWidth() const override {
        return Replaced() ? 0 : Layout::GetMaxWidth();
    }
};

using DialogActions = ActionGroup<CHorizontalLayoutUI>;
using CloseColumn = ActionGroup<CVerticalLayoutUI>;

inline bool FixedCloseColumn(CMarkupNode& node) {
    auto parent = node.GetParent();
    return parent.IsValid() && !_tcsicmp(parent.GetName(), DUI_CTR_HORIZONTALLAYOUT) &&
        *parent.GetAttributeValue(_T("height")) && *node.GetAttributeValue(_T("width")) &&
        !*node.GetAttributeValue(_T("padding")) && SingleButton(node);
}

// A two-row skin shares a horizontal inset between its title and body.
// Transfer just the leading inset to body padding. The original vertical
// layout still sizes both rows, and the body keeps its own inner spacing.
class InsetPage final : public CVerticalLayoutUI {
    RECT skin_{};
    bool active_ = false, mirror_ = false;
public:
    RECT SkinInset() const { return active_ ? skin_ : GetInset(); }
    void SetInset(RECT value) override {
        skin_ = value;
        if (active_) (mirror_ ? value.right : value.left) = 0;
        CVerticalLayoutUI::SetInset(value);
    }
    void Adapt(bool active, bool mirror = false) {
        if (active_ == active && (!active || mirror_ == mirror)) return;
        skin_ = SkinInset();
        active_ = active;
        mirror_ = mirror;
        SetInset(skin_);
    }
    bool Ready(bool mirror) const { return active_ && mirror_ == mirror; }
    RECT BodyPadding(RECT pad) const {
        if (active_) {
            if (mirror_) pad.right = skin_.right;
            else pad.left = skin_.left;
        }
        return pad;
    }
    bool Remove(CControlUI* child, bool keep = false) override {
        if (child && child == GetItemAt(0)) Adapt(false);
        return CVerticalLayoutUI::Remove(child, keep);
    }
    bool RemoveAt(int index, bool keep = false) override {
        return Remove(GetItemAt(index), keep);
    }
    void RemoveAll() override {
        Adapt(false);
        CVerticalLayoutUI::RemoveAll();
    }
};

template<class Base> class InsetContent : public Base {
public:
    RECT GetPadding() const override {
        auto* page = dynamic_cast<InsetPage*>(this->GetParent());
        auto pad = Base::GetPadding();
        return page && page->GetItemAt(1) == this ? page->BodyPadding(pad) : pad;
    }
};

using InsetBody = InsetContent<CVerticalLayoutUI>;
class InsetTabs final : public InsetContent<CTabLayoutUI> {
public:
    void SetName(LPCTSTR name) override;
};

// A resizable sidebar can own the caption text while the adjacent pane
// owns the system commands. Prepare both original rows for either flow.
inline bool PaneHeaderNode(CMarkupNode& row, bool commands) {
    if (!row.IsValid() || _tcsicmp(row.GetName(), DUI_CTR_HORIZONTALLAYOUT) ||
        !*row.GetAttributeValue(_T("height")) || *row.GetAttributeValue(_T("width"))) return false;
    auto item = row.GetChild();
    if (!item.IsValid() || _tcsicmp(item.GetName(), DUI_CTR_CONTROL)) return false;
    item = item.GetSibling();
    if (!commands)
        return item.IsValid() && !_tcsicmp(item.GetName(), DUI_CTR_LABEL) &&
            !_tcscmp(item.GetAttributeValue(_T("name")), _T("sys_title")) && !item.GetSibling().IsValid();
    for (auto name : {_T("btn_sys_menu"), _T("btn_sys_min"), _T("btn_sys_max"),
                      _T("btn_sys_restore"), _T("btn_sys_close")}) {
        if (!item.IsValid() || _tcsicmp(item.GetName(), DUI_CTR_BUTTON) ||
            _tcscmp(item.GetAttributeValue(_T("name")), name)) return false;
        item = item.GetSibling();
    }
    return !item.IsValid();
}

inline bool InsetPageNode(CMarkupNode& node) {
    if (!node.IsValid() || _tcsicmp(node.GetName(), DUI_CTR_VERTICALLAYOUT) ||
        !*node.GetAttributeValue(_T("inset"))) return false;
    auto title = node.GetChild();
    if (!title.IsValid()) return false;
    const bool navigation = NavigationNode(title) || PaneHeaderNode(title, true);
    if (!navigation && (!ComponentNode(title) || _tcsicmp(title.GetChild().GetName(), DUI_CTR_LABEL)))
        return false;
    auto body = title.GetSibling();
    return body.IsValid() && (navigation ? (!_tcsicmp(body.GetName(), DUI_CTR_TABLAYOUT) ||
        !_tcsicmp(body.GetName(), _T("Component"))) : !_tcsicmp(body.GetName(), DUI_CTR_VERTICALLAYOUT)) &&
        !body.GetSibling().IsValid() && !*body.GetAttributeValue(_T("width")) &&
        !*body.GetAttributeValue(_T("height")) && !*body.GetAttributeValue(_T("padding"));
}

inline CTabLayoutUI* CreateTabs(CMarkupNode* parent) {
    // Some builders parse the shared tab component separately.
    if (parent && (InsetPageNode(*parent) || !_tcsicmp(parent->GetName(), _T("cmpt"))))
        return new InsetTabs;
    if (parent && !_tcsicmp(parent->GetName(), DUI_CTR_VERTICALLAYOUT)) {
        auto title = parent->GetChild();
        if (title.IsValid() && !_tcsicmp(title.GetName(), DUI_CTR_VERTICALLAYOUT)) {
            auto tabs = title.GetSibling();
            if (tabs.IsValid() && !_tcsicmp(tabs.GetName(), DUI_CTR_TABLAYOUT) &&
                !tabs.GetSibling().IsValid()) return new SplitTabs;
        }
    }
    return new CTabLayoutUI;
}

inline CVerticalLayoutUI* CreateColumn(CMarkupNode& node) {
    if (InsetPageNode(node)) return new InsetPage;
    auto parent = node.GetParent();
    if (InsetPageNode(parent)) return new InsetBody;
    if (FixedCloseColumn(node)) return new CloseColumn;
    if (*node.GetAttributeValue(_T("height")) &&
        ((*node.GetAttributeValue(_T("padding")) && !*node.GetAttributeValue(_T("width"))) ||
         SingleButton(node))) return new CloseSlot;
    if (*node.GetAttributeValue(_T("width")) && !*node.GetAttributeValue(_T("padding")))
        return new SplitColumn;
    return new CVerticalLayoutUI;
}

// A fixed label, a real spacer and a close command share this entire
// content row. During replacement let the parent column and horizontal
// layout allocate the row and caption. Keep the spacer and skin properties.
inline bool SpacedCaption(CMarkupNode& row) {
    if (_tcsicmp(row.GetName(), DUI_CTR_HORIZONTALLAYOUT) || !*row.GetAttributeValue(_T("height")) ||
        !*row.GetAttributeValue(_T("width")) || !*row.GetAttributeValue(_T("padding"))) return false;
    auto text = row.GetChild();
    if (!text.IsValid() || _tcsicmp(text.GetName(), DUI_CTR_LABEL) || !*text.GetAttributeValue(_T("width"))) return false;
    auto gap = text.GetSibling();
    if (!gap.IsValid() || _tcsicmp(gap.GetName(), DUI_CTR_CONTROL) || !*gap.GetAttributeValue(_T("width"))) return false;
    auto action = gap.GetSibling();
    return action.IsValid() && !_tcsicmp(action.GetName(), DUI_CTR_BUTTON) &&
        *action.GetAttributeValue(_T("name")) && !action.GetSibling().IsValid();
}

// A full-width first row inside two flexible columns. The skin retains
// ownership of the declared width when the window grows or changes direction.
class FullDialogRow final : public CHorizontalLayoutUI {
public:
    int GetFixedWidth() const override {
        if (GetCount() == 3 || GetCount() == 4)
            for (int i : {0, GetCount()-1}) {
                auto* key = dynamic_cast<Light*>(GetItemAt(i));
                if (key && key->Source() && key->Source()->GetParent() == this) return 0;
            }
        return CHorizontalLayoutUI::GetFixedWidth();
    }
};

// Let the original layout place the floating label beside the light. Keep
// the skin's current float flag and dimensions intact for handback.
class FlowLabel final : public CLabelUI {
    FlowLabel** slot_ = nullptr;
    bool requested_ = false;
    bool hasStretchSibling_ = false;
public:
    ~FlowLabel() override { if (slot_) *slot_ = nullptr; }
    void SetFloat(bool value = true) override {
        if (slot_) requested_ = value;
        else CLabelUI::SetFloat(value);
    }
    int GetFixedWidth() const override { return slot_ && !hasStretchSibling_ ? 0 : CLabelUI::GetFixedWidth(); }
    int GetFixedHeight() const override { return slot_ && hasStretchSibling_ ? 0 : CLabelUI::GetFixedHeight(); }
    void Join(FlowLabel*& slot, bool hasStretchSibling = false) {
        hasStretchSibling_ = hasStretchSibling;
        requested_ = IsFloat();
        slot_ = &slot;
        slot = this;
        CLabelUI::SetFloat(false);
    }
    void Leave() {
        *slot_ = nullptr;
        slot_ = nullptr;
        CLabelUI::SetFloat(requested_);
    }
};

inline bool FullDialogNode(CMarkupNode& row) {
    if (_tcsicmp(row.GetName(), DUI_CTR_HORIZONTALLAYOUT) || !*row.GetAttributeValue(_T("width")) ||
        !*row.GetAttributeValue(_T("height")) || *row.GetAttributeValue(_T("padding"))) return false;
    auto page = row.GetParent();
    if (!page.IsValid() || _tcsicmp(page.GetName(), DUI_CTR_VERTICALLAYOUT) ||
        *page.GetAttributeValue(_T("width"))) return false;
    auto skin = page.GetParent();
    if (!skin.IsValid() || _tcsicmp(skin.GetName(), DUI_CTR_VERTICALLAYOUT) ||
        *skin.GetAttributeValue(_T("width"))) return false;
    auto label = row.GetChild();
    if (!label.IsValid() || _tcsicmp(label.GetName(), DUI_CTR_LABEL)) return false;
    auto next = label.GetSibling();
    if (next.IsValid() && !_tcsicmp(next.GetName(), DUI_CTR_CONTROL) && !next.GetAttributeCount())
        next = next.GetSibling();
    return next.IsValid() && !_tcsicmp(next.GetName(), DUI_CTR_BUTTON) &&
        *next.GetAttributeValue(_T("name")) && !next.GetSibling().IsValid();
}

class SpacedDialogRow final : public CHorizontalLayoutUI {
    const int originalCount_;
    bool Replaced() const {
        if (GetCount() != originalCount_ + 1) return false;
        auto* key = dynamic_cast<Light*>(GetItemAt(0));
        if (!key) key = dynamic_cast<Light*>(GetItemAt(originalCount_));
        return key && key->Source() && key->Source()->GetParent() == this;
    }
public:
    explicit SpacedDialogRow(int count = 3) : originalCount_(count) {}
    bool PaddedPair() const { return originalCount_ == 2; }
    int GetFixedWidth() const override {
        return Replaced() ? 0 : CHorizontalLayoutUI::GetFixedWidth();
    }
    RECT GetPadding() const override {
        auto padding = CHorizontalLayoutUI::GetPadding();
        if (Replaced()) padding.left = 0;
        return padding;
    }
};

// DuiLib reads the stored inset directly in its layout pass. Keep the
// latest skin value even if the host changes it while the light is present.
class ColumnTitle : public CHorizontalLayoutUI {
    RECT skin_{};
    bool active_ = false, mirror_ = false;
public:
    void SetInset(RECT value) override {
        skin_ = value;
        if (active_) (mirror_ ? value.right : value.left) = 0;
        CHorizontalLayoutUI::SetInset(value);
    }
    RECT SkinInset() const { return active_ ? skin_ : GetInset(); }
    void Adapt(bool active, bool mirror = false) {
        if (!active_) skin_ = GetInset();
        active_ = active;
        mirror_ = mirror;
        SetInset(skin_);
    }
};

// Role changes can be undone by the same skin transaction. Cancel while
// the old gesture is still identifiable, without forcing an early repaint.
inline void CancelRowPresses(CHorizontalLayoutUI* row) {
    if (!row) return;
    for (int i = 0; i < row->GetCount(); ++i)
        if (auto* light = dynamic_cast<Light*>(row->GetItemAt(i))) light->CancelPress();
}

// A page can cover and uncover the title during one UI transaction.
// Clear the pending press on the transition, even if no paint intervenes.
class ChildPage final : public CChildLayoutUI {
    void BeforeShow(bool visible) {
        if (!visible || IsVisible() || !GetManager() || GetParent() != GetManager()->GetRoot()) return;
        auto* wrapper = dynamic_cast<CContainerUI*>(GetParent());
        if (!wrapper || !wrapper->GetCount()) return;
        auto* base = dynamic_cast<CVerticalLayoutUI*>(wrapper->GetItemAt(0));
        if (base && base->GetCount()) CancelRowPresses(dynamic_cast<CHorizontalLayoutUI*>(base->GetItemAt(0)));
    }
public:
    void SetVisible(bool value = true) override {
        BeforeShow(value);
        CChildLayoutUI::SetVisible(value);
    }
    void SetInternVisible(bool value = true) override {
        BeforeShow(value);
        CChildLayoutUI::SetInternVisible(value);
    }
};

inline CChildLayoutUI* CreateChildPage(CMarkupNode& node) {
    auto parent = node.GetParent();
    if (parent.IsValid() && !_tcsicmp(parent.GetName(), DUI_CTR_CONTAINER)) {
        auto window = parent.GetParent();
        if (window.IsValid() && !_tcsicmp(window.GetName(), _T("Window"))) return new ChildPage;
    }
    return new CChildLayoutUI;
}

class PaneTitle final : public ColumnTitle {};

// Either original row may hold the lights. Cancel a gesture on its peer
// too, including when a skin restores the same name before the next paint.
inline void CancelPanePresses(CControlUI& member) {
    auto* row = dynamic_cast<PaneTitle*>(member.GetParent());
    if (!row || !row->GetManager()) return;
    auto* root = dynamic_cast<CHorizontalLayoutUI*>(row->GetManager()->GetRoot());
    if (!root || root->GetCount() != 2) return;
    auto* side = dynamic_cast<CHorizontalLayoutUI*>(root->GetItemAt(0));
    auto* page = dynamic_cast<InsetPage*>(root->GetItemAt(1));
    if (!side || !page || !side->GetCount()) return;
    auto* column = dynamic_cast<CVerticalLayoutUI*>(side->GetItemAt(0));
    if (!column || !column->GetCount() || !page->GetCount()) return;
    auto* text = dynamic_cast<PaneTitle*>(column->GetItemAt(0));
    auto* commands = dynamic_cast<PaneTitle*>(page->GetItemAt(0));
    if (row == text || row == commands) {
        CancelRowPresses(text);
        CancelRowPresses(commands);
    }
}

inline void TitleMemberChanged(CControlUI& member);

// A separately loaded XML root keeps its own background, navigation and
// commands. Do not put the lights next to this root in the outer slot.
class FragmentTitle final : public ColumnTitle {};

// This template stacks a label, a plain background and a button row.
// Exchange the visible label with the row's elastic spacer. Both controls
// keep their object identity, and no new header or paint surface is needed.
class LayerActions;
class LayerText final : public CLabelUI {
    friend class LayerActions;
    bool stretch_ = false;
public:
    int GetFixedWidth() const override { return stretch_ ? 0 : CLabelUI::GetFixedWidth(); }
    void SetName(LPCTSTR name) override {
        if (GetName() == name) return;
        CLabelUI::SetName(name);
        TitleMemberChanged(*this);
    }
    void SetShortcut(TCHAR key) override {
        if (GetShortcut() == key) return;
        CLabelUI::SetShortcut(key);
        TitleMemberChanged(*this);
    }
};

class LayerBox final : public CContainerUI {
    friend class LayerActions;
    LayerActions* active_ = nullptr;
public:
    ~LayerBox() override;
    bool Remove(CControlUI* item, bool keep = false) override;
    bool RemoveAt(int i, bool keep = false) override { return Remove(GetItemAt(i), keep); }
    void RemoveAll() override;
    void SetName(LPCTSTR name) override;
};

class LayerActions final : public ColumnTitle {
    friend class LayerBox;
    LayerBox* box_ = nullptr;
    LayerText* text_ = nullptr;
    ActionGap* gap_ = nullptr;

    // Both slots already exist. Avoid AddAt, which would run Init and
    // register an already-live control with the paint manager a second time.
    bool Exchange(LayerBox& box, CControlUI* outer, CControlUI* inner) {
        const int a = box.GetItemIndex(outer), b = GetItemIndex(inner);
        if (a < 0 || b < 0) return false;
        box.m_items.SetAt(a, inner);
        m_items.SetAt(b, outer);
        inner->SetManager(box.GetManager(), &box, false);
        outer->SetManager(GetManager(), this, false);
        inner->SetInternVisible(box.IsVisible());
        outer->SetInternVisible(IsVisible());
        return true;
    }
public:
    LayerText* Caption() const { return text_; }
    ActionGap* Spacer() const { return gap_; }
    void RestoreLabel(bool invalidate = true) {
        if (!box_) return;
        auto* box = box_;
        text_->stretch_ = false;
        Exchange(*box, gap_, text_);
        box->active_ = nullptr;
        box_ = nullptr;
        text_ = nullptr;
        gap_ = nullptr;
        if (invalidate) box->NeedUpdate();
    }
    bool SyncLabel() {
        if (text_) {
            if (!text_->IsVisible()) RestoreLabel();
            return true;
        }
        auto* box = dynamic_cast<LayerBox*>(GetParent());
        if (!box || box->active_) return false;
        auto* text = dynamic_cast<LayerText*>(box->GetItemAt(0));
        if (!text) return false;
        if (!text->IsVisible()) return true;
        for (int i = 0; i < GetCount(); ++i) {
            auto* gap = dynamic_cast<ActionGap*>(GetItemAt(i));
            if (!gap) continue;
            if (!Exchange(*box, text, gap)) return false;
            box->active_ = this;
            box_ = box;
            text_ = text;
            text_->stretch_ = true;
            gap_ = gap;
            box->NeedUpdate();
            return true;
        }
        return false;
    }
    bool LabelReady() const {
        if (text_) return text_->IsVisible();
        auto* box = dynamic_cast<LayerBox*>(GetParent());
        return box && box->GetItemAt(0) && !box->GetItemAt(0)->IsVisible();
    }
    bool Remove(CControlUI* item, bool keep = false) override {
        if (item && item == text_) {
            auto* box = box_;
            RestoreLabel();
            return box->Remove(item, keep);
        }
        if (item && item == gap_) RestoreLabel();
        return ColumnTitle::Remove(item, keep);
    }
    bool RemoveAt(int i, bool keep = false) override { return Remove(GetItemAt(i), keep); }
    void RemoveAll() override {
        RestoreLabel();
        ColumnTitle::RemoveAll();
    }
};

inline void TitleMemberChanged(CControlUI& member) {
    if (auto* parent = member.GetParent()) {
        CancelPanePresses(member);
        // A hidden label belongs to the outer box. The visible label
        // has already exchanged slots with the action row's spacer.
        auto* box = dynamic_cast<LayerBox*>(parent);
        CancelRowPresses(box ? dynamic_cast<LayerActions*>(box->GetItemAt(2))
                             : dynamic_cast<ColumnTitle*>(parent));
        member.NeedParentUpdate();
    }
}

inline void LayerBox::SetName(LPCTSTR name) {
    if (GetName() == name) return;
    CancelRowPresses(dynamic_cast<LayerActions*>(GetItemAt(2)));
    CContainerUI::SetName(name);
    if (GetParent()) NeedParentUpdate();
}

// Return siblings before a skin removes the row, even for immediate deletion.
inline LayerBox::~LayerBox() {
    if (active_) active_->RestoreLabel(false);
}
inline bool LayerBox::Remove(CControlUI* item, bool keep) {
    if (active_ && item == active_->Spacer()) {
        auto* row = active_;
        row->RestoreLabel();
        return row->Remove(item, keep);
    }
    if (active_ && (item == active_ || item == active_->Caption())) active_->RestoreLabel();
    return CContainerUI::Remove(item, keep);
}
inline void LayerBox::RemoveAll() {
    if (active_) active_->RestoreLabel();
    CContainerUI::RemoveAll();
}

inline bool LayerHeader(CMarkupNode& node) {
    return !_tcsicmp(node.GetName(), DUI_CTR_CONTAINER) &&
        !_tcscmp(node.GetAttributeValue(_T("name")), _T("title_layout"));
}

inline CContainerUI* CreateContainer(CMarkupNode& node) {
    if (LayerHeader(node)) return new LayerBox;
    return new CContainerUI;
}

// Some builders expand a shared component into a direct first row, with
// visibility and names overridden by the caller. Keep this vocabulary local
// to that template. A similarly named action elsewhere is never a caption.
class NavigationTitle final : public ColumnTitle {};

inline void InsetTabs::SetName(LPCTSTR name) {
    if (GetName() == name) return;
    CTabLayoutUI::SetName(name);
    auto* page = dynamic_cast<InsetPage*>(GetParent());
    if (page && page->GetItemAt(1) == this) {
        CancelRowPresses(dynamic_cast<NavigationTitle*>(page->GetItemAt(0)));
        NeedParentUpdate();
    }
}

// SetGroup is nonvirtual, but ends by calling Selected even when the
// selection did not change. Request one layout only for a new group.
class NavigationOption final : public COptionUI {
    CDuiString group_, target_;
public:
    void Selected(bool selected, bool notify = true) override {
        if (group_ != GetGroup()) {
            group_ = GetGroup();
            TitleMemberChanged(*this);
        }
        COptionUI::Selected(selected, notify);
    }
    void SetAttribute(LPCTSTR name, LPCTSTR value) override {
        if (!_tcsicmp(name, _T("bindtab")) && target_ != value) {
            target_ = value;
            TitleMemberChanged(*this);
        }
        COptionUI::SetAttribute(name, value);
    }
    const CDuiString& Target() const { return target_; }
};

inline COptionUI* CreateOption(CMarkupNode* parent) {
    if (parent && NavigationNode(*parent)) return new NavigationOption;
    return new COptionUI;
}

class ComponentTitle final : public ColumnTitle {
public:
    explicit ComponentTitle(CMarkupNode first)
        : textOnly(!_tcsicmp(first.GetName(), DUI_CTR_LABEL)),
          anonymous(!textOnly && !*first.GetSibling().GetAttributeValue(_T("name"))) {}
    const bool textOnly, anonymous;

    static Role CommandRole(const CDuiString& name, bool foreground = false) {
        if (foreground && name == _T("sysminbutton")) return Minimize;
        if (name == _T("btn_sys_close") || name == _T("sysclosebutton")) return Close;
        if (name == _T("btn_sys_min")) return Minimize;
        if (name == _T("btn_sys_max")) return Maximize;
        if (name == _T("btn_sys_restore")) return Restore;
        return None;
    }
};

// A page can declare its single-slot title at the skin's original width.
// While mounted, let the page lay it out at its full current width. Never
// change the declared width or the sizing of the other page's controls.
class PageCloseRow final : public CHorizontalLayoutUI {
public:
    int GetFixedWidth() const override {
        auto* slot = GetCount() == 1 ? dynamic_cast<CloseSlot*>(GetItemAt(0)) : nullptr;
        return slot && slot->Connected() ? 0 : CHorizontalLayoutUI::GetFixedWidth();
    }
};

// The only item in this row is an optional close command. The mirrored
// horizontal layout needs a non-interactive sibling to absorb the remainder.
class MirrorSpace final : public CControlUI {
public:
    MirrorSpace() {
        SetMouseEnabled(false);
        SetKeyboardEnabled(false);
        SetEnabled(false);
    }
};

class SoloTitle final : public CHorizontalLayoutUI {
    bool Connected() const {
        if (GetCount() != 2 && GetCount() != 3) return false;
        auto* key = dynamic_cast<Light*>(GetItemAt(GetCount() == 2 ? 0 : 2));
        return key && key->Source() && key->Source()->GetParent() == this;
    }
public:
    int GetFixedWidth() const override {
        return Connected() ? 0 : CHorizontalLayoutUI::GetFixedWidth();
    }
    RECT GetPadding() const override {
        auto value = CHorizontalLayoutUI::GetPadding();
        if (Connected()) value.right = 0;
        return value;
    }
    void ClearSpace() {
        for (int i = 0; i < GetCount(); ++i)
            if (auto* space = dynamic_cast<MirrorSpace*>(GetItemAt(i))) {
                Remove(space);
                break;
            }
    }
};

// During a page change the old caption and its placeholder can both be
// hidden for one layout pass. Let the original empty leading layout stretch
// only then. Neither label needs a synthetic value or an extra visible row.
class CaptionSpace final : public PlainSpace<CHorizontalLayoutUI> {
    void RefreshRow() {
        if (GetParent()) NeedParentUpdate();
    }
public:
    void SetText(LPCTSTR value) override { CHorizontalLayoutUI::SetText(value); RefreshRow(); }
    void SetToolTip(LPCTSTR value) override { CHorizontalLayoutUI::SetToolTip(value); RefreshRow(); }
    void SetName(LPCTSTR value) override { CHorizontalLayoutUI::SetName(value); RefreshRow(); }
    bool CanFill(const CHorizontalLayoutUI& row) const;
    int GetFixedWidth() const override;
};

// A fixed title with an icon and a version label has no flexible sibling.
// Let its final spacer/close group absorb the width change, leaving both
// labels and their bindings alone. The group keeps its latest skin width.
class CloseTail final : public CHorizontalLayoutUI {
public:
    int GetFixedWidth() const override {
        auto* close = GetCount() == 2 ? dynamic_cast<Command*>(GetItemAt(1)) : nullptr;
        return close && close->Mounted() ? 0 : CHorizontalLayoutUI::GetFixedWidth();
    }
};

// A floating caption and button flank an empty, stretching layout.
// The source locations remain owned by the skin and are never used for the light.
class FloatingTitle final : public ColumnTitle {};

inline bool FloatingTitleNode(CMarkupNode& row) {
    if (_tcsicmp(row.GetName(), DUI_CTR_HORIZONTALLAYOUT) || !*row.GetAttributeValue(_T("height")) ||
        *row.GetAttributeValue(_T("width"))) return false;
    auto label = row.GetChild();
    if (!label.IsValid() || _tcsicmp(label.GetName(), DUI_CTR_LABEL) ||
        _tcsicmp(label.GetAttributeValue(_T("float")), _T("true"))) return false;
    auto gap = label.GetSibling();
    if (!gap.IsValid() || _tcsicmp(gap.GetName(), DUI_CTR_HORIZONTALLAYOUT) ||
        gap.GetAttributeCount() || gap.GetChild().IsValid()) return false;
    auto button = gap.GetSibling();
    return button.IsValid() && !_tcsicmp(button.GetName(), DUI_CTR_BUTTON) &&
        !_tcsicmp(button.GetAttributeValue(_T("float")), _T("true")) &&
        *button.GetAttributeValue(_T("name")) && !button.GetSibling().IsValid();
}

inline CHorizontalLayoutUI* CreateRow(CMarkupNode& node) {
    if (!_tcsicmp(node.GetAttributeValue(_T("name")), _T("cover")) &&
        !_tcsicmp(node.GetAttributeValue(_T("float")), _T("true")) &&
        !node.GetChild().IsValid() && !node.GetSibling().IsValid()) {
        auto page = node.GetParent();
        if (page.IsValid() && !_tcsicmp(page.GetName(), DUI_CTR_VERTICALLAYOUT)) {
            auto first = page.GetChild();
            if (first.IsValid() && !_tcsicmp(first.GetName(), DUI_CTR_HORIZONTALLAYOUT) &&
                !_tcsicmp(first.GetAttributeValue(_T("name")), _T("titlebar"))) return new ModalShade;
        }
    }
    if (SoloCaption(node)) return new SoloTitle;
    if (FloatingTitleNode(node)) return new FloatingTitle;
    auto first = node.GetChild();
    if (first.IsValid() && !_tcsicmp(first.GetName(), DUI_CTR_CONTROL) && !first.GetAttributeCount() &&
        *node.GetAttributeValue(_T("width")) && !node.GetSibling().IsValid()) {
        auto parent = node.GetParent(), last = first.GetSibling();
        if (parent.IsValid() && !_tcsicmp(parent.GetName(), DUI_CTR_HORIZONTALLAYOUT) &&
            *parent.GetAttributeValue(_T("width")) && *parent.GetAttributeValue(_T("height")) &&
            last.IsValid() && !_tcsicmp(last.GetName(), DUI_CTR_BUTTON) && !last.GetSibling().IsValid() &&
            CaptionRole(last.GetAttributeValue(_T("name"))) == Close) return new CloseTail;
    }
    if (ComponentNode(node)) return new ComponentTitle(first);
    if (PaneHeaderNode(node, false) || PaneHeaderNode(node, true)) return new PaneTitle;
    if (NavigationNode(node)) return new NavigationTitle;
    auto layer = node.GetParent();
    if (layer.IsValid() && LayerHeader(layer)) return new LayerActions;
    if (first.IsValid() && !_tcsicmp(first.GetName(), DUI_CTR_HORIZONTALLAYOUT)) {
        auto parent = node.GetParent(), commands = first.GetSibling();
        if (parent.IsValid() && !_tcsicmp(parent.GetName(), _T("Window")) &&
            commands.IsValid() && !_tcsicmp(commands.GetName(), DUI_CTR_VERTICALLAYOUT) &&
            !commands.GetSibling().IsValid()) return new FragmentTitle;
    }
    if (!first.IsValid() && node.GetAttributeCount() == 1 && *node.GetAttributeValue(_T("width"))) {
        auto label = node.GetSibling();
        if (label.IsValid() && !_tcsicmp(label.GetName(), DUI_CTR_LABEL)) {
            auto other = label.GetSibling();
            if (other.IsValid() && !_tcsicmp(other.GetName(), DUI_CTR_LABEL)) {
                auto group = other.GetSibling();
                if (group.IsValid() && CaptionGroupNode(group) && !group.GetSibling().IsValid())
                    return new CaptionSpace;
            }
        }
    }
    if (first.IsValid() && !_tcsicmp(first.GetName(), DUI_CTR_VERTICALLAYOUT) &&
        !first.GetSibling().IsValid() && SingleButton(first) &&
        *node.GetAttributeValue(_T("width")) && *node.GetAttributeValue(_T("height")))
        return new PageCloseRow;
    if (first.IsValid() && (!_tcsicmp(first.GetName(), DUI_CTR_TEXT) ||
                            !_tcsicmp(first.GetName(), DUI_CTR_VERTICALLAYOUT))) {
        auto gap = first.GetSibling();
        if (gap.IsValid() && !_tcsicmp(gap.GetName(), DUI_CTR_VERTICALLAYOUT) && !gap.GetChild().IsValid()) {
            auto column = gap.GetSibling();
            if (column.IsValid() && !_tcsicmp(column.GetName(), DUI_CTR_VERTICALLAYOUT) &&
                !column.GetSibling().IsValid() && FixedCloseColumn(column)) return new ColumnTitle;
        }
    }
    if (first.IsValid() && !_tcsicmp(first.GetName(), DUI_CTR_LABEL) &&
        *node.GetAttributeValue(_T("inset")) && *first.GetAttributeValue(_T("width"))) {
        auto group = first.GetSibling();
        if (group.IsValid() && CaptionGroupNode(group) && !group.GetSibling().IsValid()) return new ColumnTitle;
    }
    if (SpacedCaption(node)) return new SpacedDialogRow;
    if (CaptionPair(node) && *node.GetAttributeValue(_T("width")) &&
        *node.GetAttributeValue(_T("padding")) && !_tcsicmp(first.GetName(), DUI_CTR_LABEL) &&
        *first.GetSibling().GetAttributeValue(_T("padding"))) {
        auto parent = node.GetParent();
        if (parent.IsValid() && !_tcsicmp(parent.GetName(), DUI_CTR_VERTICALLAYOUT) &&
            *parent.GetAttributeValue(_T("width"))) {
            auto window = parent.GetParent();
            if (window.IsValid() && !_tcsicmp(window.GetName(), _T("Window"))) return new SpacedDialogRow(2);
        }
    }
    if (FullDialogNode(node)) return new FullDialogRow;
    if (CaptionGroupNode(node)) return new DialogActions;
    // A skin can add an inset after the XML has been built. The factory
    // prepares full-width root rows only. Match still requires a title
    // command on the first row before Adapt changes any layout property.
    if (first.IsValid() && *node.GetAttributeValue(_T("height")) &&
        !*node.GetAttributeValue(_T("width"))) {
        auto parent = node.GetParent();
        if (parent.IsValid() && !_tcsicmp(parent.GetName(), DUI_CTR_VERTICALLAYOUT)) {
            auto window = parent.GetParent();
            if (window.IsValid() && !_tcsicmp(window.GetName(), _T("Window"))) return new ColumnTitle;
        }
    }
    return new CHorizontalLayoutUI;
}

// A plain, unnamed leading gap can take the remainder in a title made
// solely of two spacers and a confirmed close command. Leave the trailing
// spacer alone. Never treat an illustrated or interactive control as a gap.
class DialogGap final : public PlainGap {
public:
    bool CanFill(const CHorizontalLayoutUI& row, const Command& button) const {
        const int count = row.GetCount();
        if (count != (button.Mounted() ? 4 : 3) || row.GetChildPadding() || !Plain()) return false;
        const int first = dynamic_cast<Light*>(row.GetItemAt(0)) ? 1 : 0;
        auto* tail = row.GetItemAt(first + 2);
        return row.GetItemAt(first) == this && row.GetItemAt(first + 1) == &button &&
            tail && !_tcscmp(tail->GetClass(), DUI_CTR_CONTROL) && tail->GetFixedWidth() > 0 &&
            tail->GetName().IsEmpty() && tail->IsVisible() && !tail->IsFloat() && !tail->GetCover();
    }
    int GetFixedWidth() const override {
        auto* row = dynamic_cast<CHorizontalLayoutUI*>(GetParent());
        if (row && row->GetCount() == 4) {
            auto* light = dynamic_cast<Light*>(row->GetItemAt(3));
            if (light && light->Source() && CanFill(*row, *light->Source())) return 0;
        }
        return CControlUI::GetFixedWidth();
    }
};

// The upstream name and shortcut setters do not invalidate layout.
// Request a normal layout only when the identity of a title member changes.
template<class Base> class ComponentMember final : public Base {
public:
    void SetName(LPCTSTR value) override {
        if (this->GetName() == value) return;
        Base::SetName(value);
        TitleMemberChanged(*this);
    }
    void SetShortcut(TCHAR value) override {
        if (this->GetShortcut() == value) return;
        Base::SetShortcut(value);
        TitleMemberChanged(*this);
    }
};

// The blank top cell above a fixed banner is the leading half of a split
// caption. Keep its normal stretch behaviour. Only a mounted light needs
// a minimum height, so the lower spacer can yield space on compact skins.
class BannerGap final : public PlainSpace<CHorizontalLayoutUI> {
public:
    int GetMinHeight() const override {
        const int height = CHorizontalLayoutUI::GetMinHeight();
        return GetCount() == 1 && dynamic_cast<Light*>(GetItemAt(0))
            ? (std::max)(height, Light::ButtonWidth) : height;
    }
    void SetName(LPCTSTR name) override {
        if (GetName() == name) return;
        CancelRowPresses(this);
        CHorizontalLayoutUI::SetName(name);
        if (GetParent()) NeedParentUpdate();
    }
    void SetText(LPCTSTR value) override {
        if (GetText() == value) return;
        CancelRowPresses(this);
        CHorizontalLayoutUI::SetText(value);
        if (GetParent()) NeedParentUpdate();
    }
};

inline bool BannerGapNode(CMarkupNode& node, CMarkupNode& column, CMarkupNode& root) {
    if (!root.IsValid() || _tcsicmp(root.GetName(), DUI_CTR_HORIZONTALLAYOUT) ||
        _tcsicmp(column.GetName(), DUI_CTR_VERTICALLAYOUT) || !*column.GetAttributeValue(_T("width")))
        return false;
    auto window = root.GetParent(), page = column.GetSibling(), banner = node.GetSibling();
    if (!window.IsValid() || _tcsicmp(window.GetName(), _T("Window")) ||
        !page.IsValid() || _tcsicmp(page.GetName(), DUI_CTR_VERTICALLAYOUT) || page.GetSibling().IsValid() ||
        !banner.IsValid() || _tcsicmp(banner.GetName(), DUI_CTR_CONTAINER) ||
        !*banner.GetAttributeValue(_T("width")) || !*banner.GetAttributeValue(_T("height"))) return false;
    auto bottom = banner.GetSibling(), row = page.GetChild();
    if (!bottom.IsValid() || _tcsicmp(bottom.GetName(), DUI_CTR_CONTROL) || bottom.GetAttributeCount() ||
        bottom.GetSibling().IsValid() || !row.IsValid() || _tcsicmp(row.GetName(), DUI_CTR_HORIZONTALLAYOUT) ||
        !*row.GetAttributeValue(_T("height"))) return false;
    auto fill = row.GetChild();
    if (!fill.IsValid() || _tcsicmp(fill.GetName(), DUI_CTR_CONTROL) || fill.GetAttributeCount()) return false;
    auto button = fill.GetSibling();
    return button.IsValid() && !_tcsicmp(button.GetName(), DUI_CTR_BUTTON) &&
        *button.GetAttributeValue(_T("name")) && !button.GetSibling().IsValid();
}

inline CControlUI* CreateGap(CMarkupNode& node) {
    auto parent = node.GetParent();
    if (parent.IsValid() && (ComponentNode(parent) || PaneHeaderNode(parent, false) || PaneHeaderNode(parent, true)))
        return new ComponentMember<CControlUI>;
    if (parent.IsValid() && !node.GetAttributeCount() && !node.GetChild().IsValid()) {
        auto outer = parent.GetParent();
        if (BannerGapNode(node, parent, outer)) return new BannerGap;
        if (LayerHeader(parent) || (!_tcsicmp(parent.GetName(), DUI_CTR_HORIZONTALLAYOUT) &&
            outer.IsValid() && LayerHeader(outer))) return new ActionGap;
    }
    if (parent.IsValid() && CaptionGroupNode(parent)) return new ActionGap;
    if (parent.IsValid() && !_tcsicmp(parent.GetName(), DUI_CTR_HORIZONTALLAYOUT) &&
        *parent.GetAttributeValue(_T("height")) && node.GetAttributeCount() == 1 &&
        *node.GetAttributeValue(_T("width"))) {
        auto button = node.GetSibling();
        if (button.IsValid() && !_tcsicmp(button.GetName(), DUI_CTR_CONTROL) &&
            !button.GetAttributeCount() && !button.GetChild().IsValid() && !node.GetChild().IsValid()) {
            auto close = button.GetSibling();
            if (close.IsValid() && !_tcsicmp(close.GetName(), DUI_CTR_BUTTON) &&
                !close.GetSibling().IsValid()) return new PlainGap;
        }
        if (button.IsValid() && !_tcsicmp(button.GetName(), DUI_CTR_BUTTON) &&
            *button.GetAttributeValue(_T("name"))) {
            auto tail = button.GetSibling();
            if (tail.IsValid() && !_tcsicmp(tail.GetName(), DUI_CTR_CONTROL) && tail.GetAttributeCount() == 1 &&
                *tail.GetAttributeValue(_T("width")) && !tail.GetSibling().IsValid()) return new DialogGap;
        }
    }
    return new CControlUI;
}

template<class Base> class DialogCaption final : public Base {
public:
    int GetFixedWidth() const override {
        const int width = Base::GetFixedWidth();
        auto* parent = dynamic_cast<CHorizontalLayoutUI*>(this->GetParent());
        if (!width || !parent || parent->GetCount() > 8) return width;
        for (int i : {0, parent->GetCount() - 1}) {
            if (i < 0 || i >= parent->GetCount()) continue;
            auto* light = dynamic_cast<Light*>(parent->GetItemAt(i));
            if (!light || !light->Source()) continue;
            auto* owner = light->Source()->GetParent();
            if (dynamic_cast<DialogActions*>(owner) ||
                (owner == parent && (parent->GetCount() == 3 || dynamic_cast<SpacedDialogRow*>(parent))))
                return 0;
        }
        return width;
    }
};

using DialogLabel = DialogCaption<CLabelUI>;
using DialogText = DialogCaption<CTextUI>;

inline bool CaptionSpace::CanFill(const CHorizontalLayoutUI& row) const {
    if (row.GetCount() < 4 || row.GetCount() > 8 || row.GetItemAt(0) != this ||
        GetCount() || !Plain() || GetHorizontalScrollBar() || GetVerticalScrollBar()) return false;
    for (int index : {1, 2}) {
        auto* label = dynamic_cast<DialogLabel*>(row.GetItemAt(index));
        if (!label || label->IsVisible() || label->IsFloat()) return false;
    }
    return dynamic_cast<DialogActions*>(row.GetItemAt(3)) != nullptr;
}

inline int CaptionSpace::GetFixedWidth() const {
    auto* row = dynamic_cast<CHorizontalLayoutUI*>(GetParent());
    if (row && row->GetCount() > 4 && CanFill(*row)) {
        auto* light = dynamic_cast<Light*>(row->GetItemAt(row->GetCount()-1));
        if (light && light->Source() && light->Source()->GetParent() == row->GetItemAt(3)) return 0;
    }
    return CHorizontalLayoutUI::GetFixedWidth();
}

inline CTextUI* CreateText(CMarkupNode& node) {
    auto parent = node.GetParent();
    if (parent.IsValid() && CaptionPair(parent)) return new DialogText;
    return new CTextUI;
}

inline CLabelUI* CreateLabel(CMarkupNode& node) {
    auto parent = node.GetParent();
    if (parent.IsValid() && LayerHeader(parent)) return new LayerText;
    if (parent.IsValid() && (ComponentNode(parent) || PaneHeaderNode(parent, false)))
        return new ComponentMember<CLabelUI>;
    if (parent.IsValid() && FloatingTitleNode(parent)) return new FlowLabel;
    if (parent.IsValid() && FullDialogNode(parent) && CaptionPair(parent) &&
        !_tcsicmp(node.GetAttributeValue(_T("float")), _T("true"))) return new FlowLabel;
    if (parent.IsValid() && (CaptionPair(parent) || SpacedCaption(parent))) return new DialogLabel;
    if (*node.GetAttributeValue(_T("padding")) && *node.GetAttributeValue(_T("width")) &&
        *node.GetAttributeValue(_T("height"))) return new TitleIcon;
    if (parent.IsValid() && !_tcsicmp(parent.GetName(), DUI_CTR_HORIZONTALLAYOUT) &&
        *node.GetAttributeValue(_T("width")) && *parent.GetAttributeValue(_T("height"))) {
        auto next = node.GetSibling();
        if (next.IsValid() && !_tcsicmp(next.GetName(), DUI_CTR_LABEL)) next = next.GetSibling();
        if (next.IsValid() && CaptionGroupNode(next) && !next.GetSibling().IsValid()) return new DialogLabel;
    }
    return new CLabelUI;
}

// For a skin that delegates non-client handling to the host instead of
// declaring Window.caption. The host must verify the current window's own
// full-width title row and close command. The callback is read-only.
using ConfirmDialogTitle = bool (*)(CHorizontalLayoutUI&, CButtonUI&);

// Construct on the UI thread after manager.Init(), destroy before the manager.
class Title final : public IMessageFilterUI {
    friend class Light;
    using Sources = std::array<Command*, None>;
    CPaintManagerUI& manager_;
    CDuiString dialogClose_, dialogMinimize_;
    std::vector<CDuiString> pageCloseNames_;
    ConfirmDialogTitle confirmDialogTitle_;
    CContainerUI* row_ = nullptr;
    FlowLabel* flowing_ = nullptr;
    std::array<Light*, None> lights_{};
    bool busy_ = false;
    bool releasingMouse_ = false;

    bool RowDestroyed(void*) {
        row_ = nullptr;
        return true;
    }

    bool Inspect(CContainerUI& group, Sources& found, unsigned depth, bool firstLine = true) const {
        if (depth > 4 || group.GetCount() > 64) return false;
        for (int i = 0; i < group.GetCount(); ++i) {
            auto* item = group.GetItemAt(i);
            if (!item) return false;
            const bool inTitle = firstLine && (!i || _tcscmp(group.GetClass(), DUI_CTR_VERTICALLAYOUT));
            const auto name = item->GetName();
            auto role = CaptionRole(name);
            if (!dialogClose_.IsEmpty() && (depth == 0 || (depth == 1 && dynamic_cast<DialogActions*>(&group))) &&
                manager_.GetCaptionRect().bottom > 0) {
                if (name == dialogClose_) {
                    if (role != None && role != Close) return false;
                    role = Close;
                } else if (!dialogMinimize_.IsEmpty() && name == dialogMinimize_) {
                    if (role != None && role != Minimize) return false;
                    role = Minimize;
                }
            }
            if (role != None) {
                auto* source = dynamic_cast<Command*>(item);
                if (!inTitle || !source || source->IsFocused() || found[role] || source->IsFloat() || source->GetShortcut() ||
                    source->GetCover()) return false;
                found[role] = source;
            } else if (auto* nested = dynamic_cast<CContainerUI*>(item)) {
                if (item->IsFloat() || dynamic_cast<FragmentTitle*>(nested)) return false;
                if (_tcscmp(nested->GetClass(), DUI_CTR_VERTICALLAYOUT) &&
                    _tcscmp(nested->GetClass(), DUI_CTR_HORIZONTALLAYOUT)) return false;
                if (!Inspect(*nested, found, depth + 1, inTitle)) return false;
            } else if (!depth && item->IsFloat()) return false;
        }
        return true;
    }

    bool PageCloseName(const CDuiString& name) const {
        return name == dialogClose_ ||
            std::find(pageCloseNames_.begin(), pageCloseNames_.end(), name) != pageCloseNames_.end();
    }

    // The page title is either its direct first row or the first row in a
    // full-width header containing more material below the caption.
    static bool FullPagePart(CContainerUI& part, bool sharedInset = false, UINT align = DT_LEFT) {
        static const int limit = CVerticalLayoutUI().GetMaxWidth();
        const auto inset = part.GetInset(), pad = part.GetPadding();
        return part.IsVisible() && !part.IsFloat() && !part.GetCover() && part.IsMouseChildEnabled() &&
            !part.GetHorizontalScrollBar() && !part.GetVerticalScrollBar() &&
            !part.GetMinWidth() && part.GetMaxWidth() == limit && part.GetChildAlign() == align &&
            (sharedInset || (!inset.left && !inset.right)) && !inset.top && !pad.left && !pad.right && !pad.top;
    }
    CContainerUI* PageActions(CHorizontalLayoutUI& top, Sources& found) const {
        auto* row = &top;
        if (top.GetFixedWidth()) return nullptr;
        if (top.GetCount() == 1) {
            auto* column = dynamic_cast<CVerticalLayoutUI*>(top.GetItemAt(0));
            if (!column || column->GetCount() < 2 || column->GetFixedWidth() || !FullPagePart(*column))
                return nullptr;
            row = dynamic_cast<CHorizontalLayoutUI*>(column->GetItemAt(0));
            if (!row || row->GetFixedWidth() || !FullPagePart(*row)) return nullptr;
        }
        if (row->GetFixedHeight() <= 0 || !row->IsAutoDestroy() || row->GetCount() > 4) return nullptr;
        CControlUI* caption = nullptr;
        DialogActions* actions = nullptr;
        for (int i = 0; i < row->GetCount(); ++i) {
            auto* item = row->GetItemAt(i);
            if (dynamic_cast<Light*>(item)) continue;
            if (!caption) caption = item;
            else if (actions || !(actions = dynamic_cast<DialogActions*>(item))) return nullptr;
        }
        static const int limit = CHorizontalLayoutUI().GetMaxWidth();
        if (!caption || !caption->IsVisible() || caption->IsFloat() || caption->GetFixedWidth() ||
            caption->GetMinWidth() || caption->GetMaxWidth() != limit ||
            (_tcscmp(caption->GetClass(), DUI_CTR_CONTROL) && !dynamic_cast<CHorizontalLayoutUI*>(caption)) ||
            !actions || actions->IsFloat() || !actions->IsVisible() || !actions->IsMouseChildEnabled() ||
            actions->GetCount() != 2 || actions->GetCover() || !actions->GetFixedWidth()) return nullptr;
        for (int i = 0; i < 2; ++i) {
            auto* command = dynamic_cast<Command*>(actions->GetItemAt(i));
            if (!command || command->IsFloat() || command->GetCover() || command->GetShortcut() ||
                command->IsFocused()) return nullptr;
            const auto name = command->GetName();
            const bool close = PageCloseName(name), minimize = name == dialogMinimize_;
            if (close == minimize) return nullptr;
            const auto role = close ? Close : Minimize;
            if (found[role] || (CaptionRole(name) != None && CaptionRole(name) != role)) return nullptr;
            found[role] = command;
        }
        return row;
    }

    // A stack of mutually exclusive full-width pages may repeat the same
    // command name. Resolve it within the visible first row, never globally.
    CContainerUI* MatchPageTitle(CVerticalLayoutUI& root, Sources& found, bool mirror) const {
        static const int limit = CVerticalLayoutUI().GetMaxWidth();
        if (dialogClose_.IsEmpty() || root.GetCount() < 2 ||
            root.GetCount() > 32 || root.GetFixedWidth() || root.GetMaxWidth() != limit ||
            root.GetInset().left || root.GetInset().right || root.GetInset().top || root.GetVerticalScrollBar() ||
            !root.IsMouseChildEnabled() || root.GetCover() || manager_.GetCaptionRect().bottom <= 0) return nullptr;
        CVerticalLayoutUI* active = nullptr;
        for (int i = 0; i < root.GetCount(); ++i) {
            auto* page = dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(i));
            if (!page || page->IsFloat()) return nullptr;
            if (!page->IsVisible()) continue;
            if (active) return nullptr;
            active = page;
        }
        if (!active || active->GetCount() < 2 || active->GetFixedWidth() || !FullPagePart(*active)) return nullptr;
        auto* top = dynamic_cast<CHorizontalLayoutUI*>(active->GetItemAt(0));
        if (!top || !FullPagePart(*top) || top->GetFixedHeight() <= 0) return nullptr;
        if (!dialogMinimize_.IsEmpty()) return PageActions(*top, found);
        auto* row = dynamic_cast<PageCloseRow*>(top);
        if (!row || row->GetCount() != 1 || row->CHorizontalLayoutUI::GetFixedWidth() <= 0 ||
            row->CHorizontalLayoutUI::GetFixedWidth() != manager_.GetInitSize().cx) return nullptr;
        auto* slot = VerifyCloseSlot(*row, found, mirror, true);
        if (!slot || slot->GetFixedWidth() || slot->GetFixedHeight() != row->GetFixedHeight() ||
            slot->GetPadding().top || !DeclaredClose(*found[Close])) return nullptr;
        return slot;
    }

    static bool HasFlexibleSibling(CHorizontalLayoutUI& row) {
        static const int defaultLimit = CHorizontalLayoutUI().GetMaxWidth();
        bool fills = false;
        for (int i = 0; i < row.GetCount(); ++i) {
            auto* item = row.GetItemAt(i);
            if (item->IsVisible() && !item->IsFloat() && !item->GetFixedWidth() &&
                !dynamic_cast<Command*>(item))
                fills = item->GetMaxWidth() == defaultLimit;
        }
        return fills;
    }

    CContainerUI* MatchFullDialog(CVerticalLayoutUI& root, Sources& found, bool mirror) const {
        const auto cap = manager_.GetCaptionRect();
        const int width = manager_.GetInitSize().cx;
        if (dialogClose_.IsEmpty() || !dialogMinimize_.IsEmpty() || !pageCloseNames_.empty() ||
            cap.left || cap.top || cap.right || cap.bottom <= 0 || root.GetCount() != 1 ||
            !FullPagePart(root) || width <= Light::ButtonWidth) return nullptr;
        auto* page = dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(0));
        if (!page || !FullPagePart(*page) || page->GetFixedWidth() || page->GetCount() < 2) return nullptr;
        // A single virtual page may wrap a flexible title with business
        // actions. Its direct close must notify this same virtual window.
        auto* header = dynamic_cast<CHorizontalLayoutUI*>(page->GetItemAt(0));
        if (header && !dynamic_cast<FullDialogRow*>(header) && !header->GetFixedWidth() &&
            !root.GetVirtualWnd().IsEmpty()) {
            if (page->GetFixedHeight() || !FullPagePart(*header) || !header->IsAutoDestroy() ||
                header->GetSepWidth() || header->GetFixedHeight() <= 0 || header->GetFixedHeight() > cap.bottom ||
                !Inspect(*header, found, 0) || !found[Close] || !DeclaredClose(*found[Close]) ||
                found[Close]->GetParent() != header || found[Minimize] || found[Maximize] || found[Restore] ||
                found[Close]->GetVirtualWnd() != root.GetVirtualWnd() ||
                header->GetVirtualWnd() != root.GetVirtualWnd()) return nullptr;
            if (mirror && !HasFlexibleSibling(*header)) return nullptr;
            return header;
        }
        auto* row = dynamic_cast<FullDialogRow*>(page->GetItemAt(0));
        if (!row || !FullPagePart(*row) || !row->IsAutoDestroy() || row->GetChildPadding() ||
            row->GetSepWidth() || row->GetChildVAlign() != DT_TOP || row->GetFixedHeight() <= 0 ||
            row->CHorizontalLayoutUI::GetFixedWidth() != width) return nullptr;
        const bool mounted = row == row_ && lights_[Close];
        const int first = mounted && row->GetItemAt(0) == lights_[Close] ? 1 : 0;
        const int count = row->GetCount() - int(mounted);
        if ((count != 2 && count != 3) || (mounted && !first && row->GetItemAt(count) != lights_[Close]))
            return nullptr;
        auto* label = row->GetItemAt(first);
        auto* close = dynamic_cast<Command*>(row->GetItemAt(first + count - 1));
        if (!label || _tcscmp(label->GetClass(), DUI_CTR_LABEL) || !label->IsVisible() || label->GetCover() ||
            !close || !DeclaredClose(*close) || close->IsFocused() || close->GetCover() || close->GetShortcut() ||
            close->GetFixedHeight() <= 0 || close->GetFixedHeight() > cap.bottom) return nullptr;
        const auto top = close->GetPadding().top;
        if (top < 0 || top + 1LL * close->GetFixedHeight() > (std::min)(cap.bottom, LONG(row->GetFixedHeight())))
            return nullptr;
        if (count == 2) {
            auto* text = dynamic_cast<FlowLabel*>(label);
            if (!text || !close->IsFloat() || (mounted && text != flowing_) ||
                text->GetMinWidth() || text->GetMaxWidth() != row->GetMaxWidth() ||
                text->GetPadding().left || text->GetPadding().right) return nullptr;
        } else {
            auto* gap = row->GetItemAt(first + 1);
            auto pad = label->GetPadding();
            if (close->IsFloat() || label->IsFloat() || pad.left < 0 || pad.right < 0 ||
                label->GetFixedWidth() <= 0 || 1LL * label->GetFixedWidth() + pad.left + pad.right +
                    Light::ButtonWidth > width || !gap || _tcscmp(gap->GetClass(), DUI_CTR_CONTROL) ||
                gap->IsFloat() || !gap->IsVisible() || gap->GetFixedWidth() || gap->GetMinWidth() ||
                gap->GetMaxWidth() != row->GetMaxWidth() || gap->GetCover()) return nullptr;
        }
        found[Close] = close;
        return row;
    }

    // Shadow margins belong to the original content column. No caption
    // rectangle is required when the host declares both window commands.
    CContainerUI* MatchShadedTitle(CVerticalLayoutUI& root, Sources& found) const {
        if (dialogClose_.IsEmpty() || dialogMinimize_.IsEmpty() || !pageCloseNames_.empty() ||
            root.GetCount() != 1 || root.GetFixedWidth() || !FullPagePart(root)) return nullptr;
        auto* page = dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(0));
        if (!page || page->GetCount() < 3 || page->GetCount() > 32 || !page->IsVisible() ||
            page->IsFloat() || page->GetFixedWidth() || page->GetMinWidth() ||
            page->GetMaxWidth() != root.GetMaxWidth() || page->GetChildAlign() != DT_LEFT ||
            page->GetCover() || !page->IsMouseChildEnabled() || page->GetHorizontalScrollBar() ||
            page->GetVerticalScrollBar() || page->GetInset().left || page->GetInset().right) return nullptr;
        const auto pad = page->GetPadding();
        if (pad.left < 0 || pad.left != pad.right || pad.top < 0 || pad.bottom < 0) return nullptr;
        auto* shade = dynamic_cast<ModalShade*>(page->GetItemAt(page->GetCount()-1));
        auto* row = dynamic_cast<CHorizontalLayoutUI*>(page->GetItemAt(0));
        if (!shade || !shade->IsFloat() || !row || !FullPagePart(*row) || row->GetSepWidth() ||
            _tcsicmp(row->GetName(), _T("titlebar")) || row->GetFixedHeight() < Light::ButtonWidth)
            return nullptr;
        for (int i = 1; i < page->GetCount()-1; ++i)
            if (page->GetItemAt(i)->IsFloat()) return nullptr;
        return PageActions(*row, found) == row ? row : nullptr;
    }

    CContainerUI* MatchCloseSlot(CVerticalLayoutUI& root, Sources& found, bool mirror) const {
        if (!root.GetFixedWidth() && !dialogMinimize_.IsEmpty()) return MatchShadedTitle(root, found);
        if (!root.GetFixedWidth()) return MatchFullDialog(root, found, mirror);
        // One outer skin and one vertical content column. A title inside a
        // horizontal split or tab belongs to a panel, not to the window.
        // A floating hint label is outside the flow and reserves no column.
        // Do not accept another page, interactive button or in-flow sibling.
        if (root.GetCount() == 2) {
            auto* hint = root.GetItemAt(1);
            if (!hint || !hint->IsFloat() || _tcscmp(hint->GetClass(), DUI_CTR_LABEL) || hint->GetCover())
                return nullptr;
        } else if (root.GetCount() != 1) return nullptr;
        if (root.GetFixedWidth() != manager_.GetInitSize().cx ||
            root.GetInset().left || root.GetInset().right || root.GetVerticalScrollBar() ||
            !root.IsMouseChildEnabled() || root.GetCover() || manager_.GetCaptionRect().bottom <= 0) return nullptr;
        auto* page = dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(0));
        if (!page || !page->IsVisible() || page->IsFloat() || page->GetCount() < 2 || page->GetChildAlign() != DT_LEFT ||
            page->GetInset().left || page->GetInset().right || page->GetVerticalScrollBar() ||
            page->GetHorizontalScrollBar() || page->GetCover() || !page->IsMouseChildEnabled() ||
            !page->GetPadding().left || page->GetPadding().left != page->GetPadding().right) return nullptr;
        if (auto* horizontal = dynamic_cast<CHorizontalLayoutUI*>(page->GetItemAt(0)))
            return DialogRow(*page, *horizontal, found);
        return VerifyCloseSlot(*page, found, mirror, true);
    }

    bool DeclaredClose(const Command& button) const {
        if (dialogClose_.IsEmpty() || dialogClose_ != button.GetName()) return false;
        const auto role = CaptionRole(button.GetName());
        return role == None || role == Close;
    }

    static CVerticalLayoutUI* SoleVisibleColumn(CContainerUI& parent) {
        if (parent.GetCount() > 8) return nullptr;
        CVerticalLayoutUI* active = nullptr;
        for (int i = 0; i < parent.GetCount(); ++i) {
            auto* column = dynamic_cast<CVerticalLayoutUI*>(parent.GetItemAt(i));
            if (!column || (column->IsVisible() && active)) return nullptr;
            if (column->IsVisible()) active = column;
        }
        return active;
    }

    CContainerUI* MatchConfirmedTitle(Sources& found, bool mirror) const {
        if (auto* root = dynamic_cast<CVerticalLayoutUI*>(manager_.GetRoot())) {
            auto* row = root->GetCount() ? dynamic_cast<ComponentTitle*>(root->GetItemAt(0)) : nullptr;
            if (row) {
                if (dialogClose_ != _T("btn_close") || row->textOnly || row->anonymous ||
                    root->GetFixedHeight() || row->GetParent() != root ||
                    !MatchComponent(*root, *row, found, mirror) || !DeclaredClose(*found[Close]))
                    return nullptr;
                return confirmDialogTitle_(*row, *found[Close]) ? row : nullptr;
            }
        }
        auto* skin = dynamic_cast<CContainerUI*>(manager_.GetRoot());
        if (!skin || (!dynamic_cast<CVerticalLayoutUI*>(skin) && !dynamic_cast<CHorizontalLayoutUI*>(skin)) ||
            dialogClose_.IsEmpty() || !dialogMinimize_.IsEmpty() || !pageCloseNames_.empty() ||
            !FullPagePart(*skin) || skin->GetFixedWidth() <= 0 ||
            skin->GetFixedWidth() != manager_.GetInitSize().cx) return nullptr;
        auto* page = SoleVisibleColumn(*skin);
        if (!page || page->GetCount() < 2 || page->GetFixedWidth() || page->GetMinWidth() ||
            !page->IsVisible() || page->IsFloat() || page->GetChildAlign() != DT_LEFT ||
            page->GetInset().left || page->GetInset().right || page->GetInset().top ||
            page->GetHorizontalScrollBar() || page->GetVerticalScrollBar() || page->GetCover() ||
            !page->IsMouseChildEnabled() || page->GetPadding().left < 0 ||
            page->GetPadding().left != page->GetPadding().right) return nullptr;
        auto* column = dynamic_cast<CVerticalLayoutUI*>(page->GetItemAt(0));
        if (column) {
            column = SoleVisibleColumn(*page);
            if (!dynamic_cast<CVerticalLayoutUI*>(skin) || !column ||
                page->GetMaxWidth() != skin->GetMaxWidth() || !FullPagePart(*column) ||
                column->GetFixedWidth() || column->GetCount() < 2) return nullptr;
        } else if (skin->GetCount() != 1) return nullptr;
        auto& body = column ? *column : *page;
        auto* row = dynamic_cast<CHorizontalLayoutUI*>(body.GetItemAt(0));
        if (!row || !FullPagePart(*row) || row->GetFixedWidth() ||
            !DialogRow(body, *row, found, column ? page : nullptr)) return nullptr;
        return confirmDialogTitle_(*row, *found[Close]) ? row : nullptr;
    }

    // An optional title precedes the stretching spacer. Preserve the label,
    // its bindings and the remaining siblings in their original layout.
    CHorizontalLayoutUI* DialogRow(CVerticalLayoutUI& page, CHorizontalLayoutUI& row, Sources& found,
                                   CVerticalLayoutUI* outer = nullptr) const {
        static const int limit = CHorizontalLayoutUI().GetMaxWidth();
        auto* spaced = dynamic_cast<SpacedDialogRow*>(&row);
        if (dialogClose_.IsEmpty() || page.GetMaxWidth() != limit || row.GetChildPadding() ||
            !row.IsAutoDestroy() || row.GetMinWidth() || row.GetMaxWidth() != limit ||
            row.GetFixedHeight() <= 0 || (!spaced && row.GetPadding().left) || row.GetPadding().right ||
            row.GetInset().left || row.GetInset().right || row.GetChildAlign() != DT_LEFT ||
            row.GetHorizontalScrollBar() || row.GetVerticalScrollBar() || row.GetCover() ||
            !row.IsMouseChildEnabled() || row.IsFloat() || !row.IsVisible()) return nullptr;
        const bool mounted = row_ == &row && lights_[Close];
        const int count = row.GetCount() - (mounted ? 1 : 0);
        if (spaced ? count != (spaced->PaddedPair() ? 2 : 3) : (count != 2 && count != 3)) return nullptr;
        int first = 0;
        if (mounted) {
            if (row.GetItemAt(0) == lights_[Close]) first = 1;
            else if (row.GetItemAt(count) != lights_[Close]) return nullptr;
        }
        if (count == 3) {
            auto* leading = row.GetItemAt(first++);
            if (!leading || leading->IsFloat() || leading->GetCover() || !leading->IsVisible()) return nullptr;
            if (outer) {
                // Both spacers stay in flow. Only check the declared space budget.
                auto* gap = dynamic_cast<PlainGap*>(leading);
                if (!gap || !gap->Plain() || gap->GetFixedWidth() <= 0 ||
                    2LL * outer->GetPadding().left + gap->GetFixedWidth() + Light::ButtonWidth >
                        manager_.GetInitSize().cx) return nullptr;
            } else if (confirmDialogTitle_) {
                // Keep the original mode switch, its padding and command in place.
                if (!dynamic_cast<CButtonUI*>(leading) || leading->GetName().IsEmpty() ||
                    leading->GetName() == dialogClose_ || CaptionRole(leading->GetName()) != None ||
                    leading->GetFixedWidth() <= 0) return nullptr;
            } else if (_tcscmp(leading->GetClass(), DUI_CTR_TEXT) && _tcscmp(leading->GetClass(), DUI_CTR_LABEL))
                return nullptr;
        }
        auto* fill = row.GetItemAt(first);
        auto* close = dynamic_cast<Command*>(row.GetItemAt(first + 1));
        if (!fill || fill->IsFloat() || !fill->IsVisible() || fill->GetMaxWidth() != limit ||
            fill->GetMinWidth() || fill->GetCover() || !close || !DeclaredClose(*close) || close->IsFloat() ||
            close->IsFocused() || close->GetCover() || close->GetShortcut()) return nullptr;
        if (outer) {
            if (fill->GetPadding().left || fill->GetPadding().right ||
                close->GetFixedWidth() < Light::ButtonWidth || !close->CButtonUI::IsVisible()) return nullptr;
            if (count == 2) {
                // DialogCaption becomes flexible only while this row owns a light.
                if ((!dynamic_cast<DialogText*>(fill) && !dynamic_cast<DialogLabel*>(fill)) ||
                    2LL * outer->GetPadding().left + Light::ButtonWidth >= manager_.GetInitSize().cx)
                    return nullptr;
                found[Close] = close;
                return &row;
            }
            if (!fill->GetName().IsEmpty()) return nullptr;
        }
        if (confirmDialogTitle_ && (spaced || _tcscmp(fill->GetClass(), DUI_CTR_CONTROL) ||
            fill->GetFixedWidth() || !close->CButtonUI::IsVisible())) return nullptr;
        if (spaced && spaced->PaddedPair()) {
            // Some fixed dialogs put the gap on the close button itself.
            // Verify the frame margins, then let the original label stretch.
            const auto pad = spaced->CHorizontalLayoutUI::GetPadding();
            const auto width = spaced->CHorizontalLayoutUI::GetFixedWidth();
            if (!dynamic_cast<DialogLabel*>(fill) || pad.left <= 0 || width <= 0 ||
                width + 2LL * pad.left != page.GetFixedWidth() || close->GetPadding().left <= 0 ||
                !close->CButtonUI::IsVisible() || fill->GetPadding().left + 1LL * fill->GetPadding().right +
                    Light::ButtonWidth >= width) return nullptr;
        } else if (spaced) {
            auto* label = dynamic_cast<DialogLabel*>(row.GetItemAt(first - 1));
            const auto padding = page.GetPadding();
            const auto frame = manager_.GetInitSize().cx;
            const auto declared = row.CHorizontalLayoutUI::GetFixedWidth();
            if (!label || label->GetMinWidth() || label->GetMaxWidth() != limit ||
                _tcscmp(fill->GetClass(), DUI_CTR_CONTROL) || fill->GetFixedWidth() <= 0 ||
                !spaced->CHorizontalLayoutUI::GetPadding().left || page.GetMinWidth() || declared <= 0 ||
                declared + padding.left + padding.right != frame ||
                (page.GetFixedWidth() != declared && page.GetFixedWidth() != frame)) return nullptr;
        } else if (count == 2 && (dynamic_cast<DialogLabel*>(fill) || dynamic_cast<DialogText*>(fill))) {
            // Only a full fixed content column may own a fixed title row.
            // The label keeps its original padding and returns to its latest
            // declared width as soon as the light leaves the layout.
            const auto padding = page.GetPadding();
            if (page.GetFixedWidth() <= 0 || page.GetMinWidth() ||
                page.GetFixedWidth() + padding.left + padding.right != manager_.GetInitSize().cx ||
                (row.GetFixedWidth() && row.GetFixedWidth() != page.GetFixedWidth())) return nullptr;
        } else if (row.GetFixedWidth() || _tcscmp(fill->GetClass(), DUI_CTR_CONTROL) || fill->GetFixedWidth()) {
            return nullptr;
        }
        found[Close] = close;
        return &row;
    }

    CloseSlot* VerifyCloseSlot(CContainerUI& page, Sources& found, bool mirror, bool dialog = false) const {
        auto* slot = dynamic_cast<CloseSlot*>(page.GetItemAt(0));
        static const int defaultLimit = CVerticalLayoutUI().GetMaxWidth();
        if (!slot || !slot->IsVisible() || !slot->IsAutoDestroy() || slot->GetMinWidth() ||
            slot->GetMaxWidth() != defaultLimit ||
            slot->GetFixedHeight() <= 0 || slot->CVerticalLayoutUI::GetChildAlign() != DT_LEFT || slot->IsFloat() ||
            slot->GetHorizontalScrollBar() || slot->GetVerticalScrollBar() || slot->GetCover() ||
            !slot->IsMouseChildEnabled() || (mirror ? slot->GetInset().right : slot->GetInset().left)) return nullptr;
        // Some skins put the leading gap on the original button itself.
        // A fixed title slot must declare the same width as its content
        // column. A nested panel or a partial column is not a window title.
        if (slot->GetFixedWidth()) {
            const auto padding = slot->CVerticalLayoutUI::GetPadding();
            if (!dialog || slot->GetFixedWidth() != page.GetFixedWidth() || padding.left || padding.right)
                return nullptr;
        }
        int sourceIndex = 0;
        if (slot == row_ && lights_[Close]) {
            if (slot->GetCount() != 2) return nullptr;
            if (slot->GetItemAt(0) == lights_[Close]) sourceIndex = 1;
            else if (slot->GetItemAt(1) != lights_[Close]) return nullptr;
        } else if (slot->GetCount() != 1) return nullptr;
        auto* close = dynamic_cast<Command*>(slot->GetItemAt(sourceIndex));
        if (!close || close->IsFloat() || close->GetCover() || close->GetShortcut() || close->IsFocused()) return nullptr;
        if (CaptionRole(close->GetName()) != Close && !(dialog && DeclaredClose(*close))) return nullptr;
        found[Close] = close;
        return slot;
    }

    // A horizontal root can host mutually exclusive full-window pages.
    // Its detail page may put a Back action where the main page had Close.
    // Accept only a declared single command in the nested title header.
    CContainerUI* MatchHorizontalPages(CHorizontalLayoutUI& root, Sources& found) const {
        if (dialogClose_.IsEmpty() || !dialogMinimize_.IsEmpty() || root.GetCount() != 2 ||
            !FullPagePart(root) || root.GetFixedWidth() || manager_.GetCaptionRect().bottom <= 0)
            return nullptr;
        auto* first = dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(0));
        auto* second = dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(1));
        if (!first || !second || first->IsFloat() || second->IsFloat() ||
            first->IsVisible() == second->IsVisible()) return nullptr;
        auto* page = first->IsVisible() ? first : second;
        if (page->GetCount() < 2 || !FullPagePart(*page) || page->GetFixedWidth()) return nullptr;
        auto* header = dynamic_cast<CVerticalLayoutUI*>(page->GetItemAt(0));
        if (!header || !FullPagePart(*header) || header->GetCount() < 2 ||
            header->GetFixedHeight() <= 0 || header->GetFixedWidth() <= 0 ||
            header->GetFixedWidth() != manager_.GetInitSize().cx ||
            header->GetFixedWidth() != manager_.GetClientSize().cx) return nullptr;
        auto* row = dynamic_cast<CHorizontalLayoutUI*>(header->GetItemAt(0));
        if (!row || !FullPagePart(*row) || !row->IsAutoDestroy() || row->GetFixedWidth() ||
            row->GetFixedHeight() <= 0 || row->GetFixedHeight() > header->GetFixedHeight() ||
            row->GetChildPadding()) return nullptr;
        const int offset = row == row_ && lights_[Close] && row->GetItemAt(0) == lights_[Close] ? 1 : 0;
        if (row->GetCount() != (row == row_ && lights_[Close] ? 3 : 2)) return nullptr;
        auto* label = dynamic_cast<CHorizontalLayoutUI*>(row->GetItemAt(offset));
        auto* actions = dynamic_cast<DialogActions*>(row->GetItemAt(offset + 1));
        if (!label || !FullPagePart(*label) || label->GetFixedWidth() || label->GetCount() != 1 ||
            !dynamic_cast<CTextUI*>(label->GetItemAt(0)) || !label->GetItemAt(0)->IsFloat() ||
            !actions || !actions->IsVisible() || !actions->IsMouseChildEnabled() || actions->GetCover() ||
            actions->IsFloat() || actions->GetFixedWidth() <= 0 || actions->GetMinWidth() ||
            actions->GetCount() != 1) return nullptr;
        auto* close = dynamic_cast<Command*>(actions->GetItemAt(0));
        if (!close || !DeclaredClose(*close) || close->IsFloat() || !close->CButtonUI::IsVisible() ||
            close->GetCover() || close->IsFocused() || close->GetShortcut()) return nullptr;
        found[Close] = close;
        return row;
    }

    CContainerUI* MatchPanes(CHorizontalLayoutUI& root, Sources& found, bool mirror) const {
        auto* side = dynamic_cast<CHorizontalLayoutUI*>(root.GetItemAt(0));
        auto* page = dynamic_cast<InsetPage*>(root.GetItemAt(1));
        const auto cap = manager_.GetCaptionRect();
        if (!side || !page || !dialogClose_.IsEmpty() || !dialogMinimize_.IsEmpty() || !pageCloseNames_.empty() ||
            cap.left || cap.top || cap.right != -1 || cap.bottom <= 0 || !FullPagePart(root) ||
            root.GetFixedWidth() || root.GetFixedHeight() || root.GetChildPadding() || root.GetSepWidth() ||
            side->GetCount() != 3 || side->GetSepWidth() <= 0 || side->GetFixedWidth() <= 0 ||
            side->GetFixedWidth() < side->GetMinWidth() || side->GetFixedWidth() > side->GetMaxWidth() ||
            side->GetFixedHeight() || side->GetChildPadding() || side->IsFloat() || !side->IsVisible() ||
            !side->IsMouseChildEnabled() || side->GetCover() || side->GetHorizontalScrollBar() ||
            side->GetVerticalScrollBar() || side->GetChildAlign() != DT_LEFT || side->GetInset().top ||
            side->GetInset().left || side->GetInset().right || side->GetPadding().left ||
            side->GetPadding().right || side->GetPadding().top || !FullPagePart(*page, true) ||
            page->GetCount() != 2 || page->GetFixedWidth() || page->GetFixedHeight()) return nullptr;
        auto* column = dynamic_cast<CVerticalLayoutUI*>(side->GetItemAt(0));
        auto* tabs = dynamic_cast<InsetTabs*>(page->GetItemAt(1));
        if (!column || !FullPagePart(*column) || column->GetCount() != 2 || column->GetFixedWidth() ||
            column->GetFixedHeight() || column->GetItemAt(1)->IsFloat() ||
            !dynamic_cast<CVerticalLayoutUI*>(column->GetItemAt(1)) || !tabs || tabs->IsFloat() ||
            !tabs->IsVisible() || tabs->GetFixedWidth() || tabs->GetFixedHeight() || tabs->GetMinWidth() ||
            tabs->GetMaxWidth() != root.GetMaxWidth() || tabs->CTabLayoutUI::GetPadding().left ||
            tabs->CTabLayoutUI::GetPadding().right) return nullptr;
        auto* text = dynamic_cast<PaneTitle*>(column->GetItemAt(0));
        auto* actions = dynamic_cast<PaneTitle*>(page->GetItemAt(0));
        if (!text || !actions || actions->GetFixedHeight() > cap.bottom ||
            text->GetFixedHeight() < actions->GetFixedHeight()) return nullptr;
        for (auto* row : {text, actions}) {
            const auto skin = row->SkinInset();
            if (!FullPagePart(*row, true) || !row->IsAutoDestroy() || row->GetFixedWidth() ||
                row->GetFixedHeight() <= 0 || row->GetSepWidth() || row->GetChildPadding() ||
                skin.left < 0 || skin.right < 0 || skin.bottom < 0 || skin.bottom >= row->GetFixedHeight())
                return nullptr;
        }
        // Ignore only our own edge items, even during a change of flow.
        auto originals = [&](PaneTitle* row, int count) {
            if (row->GetCount() == count) return true;
            if (row_ != row || row->GetCount() != count + None) return false;
            for (int i = 0; i < None; ++i)
                if (!lights_[i] || row->GetItemAt(row == text ? i : row->GetCount()-1-i) != lights_[i])
                    return false;
            return true;
        };
        if (!originals(text, 2) || !originals(actions, 6)) return nullptr;
        const int skip = text->GetCount() - 2;
        auto* icon = text->GetItemAt(skip);
        auto* label = text->GetItemAt(skip+1);
        auto* gap = actions->GetItemAt(0);
        auto* menu = dynamic_cast<CButtonUI*>(actions->GetItemAt(1));
        if (_tcscmp(icon->GetClass(), DUI_CTR_CONTROL) || !icon->GetName().IsEmpty() ||
            _tcscmp(label->GetClass(), DUI_CTR_LABEL) || label->GetName() != _T("sys_title") ||
            _tcscmp(gap->GetClass(), DUI_CTR_CONTROL) || !gap->GetName().IsEmpty() ||
            !menu || menu->GetName() != _T("btn_sys_menu") ||
            _tcscmp(side->GetItemAt(1)->GetClass(), DUI_CTR_CONTROL) ||
            !dynamic_cast<CVerticalLayoutUI*>(side->GetItemAt(2))) return nullptr;
        for (auto* item : {icon, label, gap, static_cast<CControlUI*>(menu), side->GetItemAt(1), side->GetItemAt(2)})
            if (!item->IsVisible() || item->IsFloat() || item->GetCover() || item->GetPadding().left < 0 ||
                item->GetPadding().right < 0 || item->GetManager() != &manager_) return nullptr;
        for (auto* flex : {label, gap})
            if (flex->GetFixedWidth() || flex->GetMinWidth() || flex->GetMaxWidth() != root.GetMaxWidth())
                return nullptr;
        const auto margins = page->SkinInset();
        if (margins.left < 0 || margins.right < 0) return nullptr;
        // Compare minimum layout demands only. The splitter keeps ownership
        // of both pane widths and the two stretch items take the remainder.
        long long left = text->SkinInset().right + static_cast<long long>(label->GetPadding().left) +
            label->GetPadding().right + (mirror ? text->SkinInset().left : 0);
        long long right = margins.left + static_cast<long long>(actions->SkinInset().left) +
            gap->GetPadding().left + gap->GetPadding().right;
        if (!mirror) right += static_cast<long long>(margins.right) + actions->SkinInset().right;
        for (auto* item : {icon, side->GetItemAt(1), side->GetItemAt(2), static_cast<CControlUI*>(menu)}) {
            const int width = item->GetFixedWidth();
            if (width <= 0 || width < item->GetMinWidth() || width > item->GetMaxWidth()) return nullptr;
            (item == menu ? right : left) += static_cast<long long>(width) +
                item->GetPadding().left + item->GetPadding().right;
        }
        int index = 2;
        for (auto role : {Minimize, Maximize, Restore, Close}) {
            auto* source = dynamic_cast<Command*>(actions->GetItemAt(index++));
            if (!source || source->GetManager() != &manager_ || source->GetParent() != actions ||
                source->IsFloat() || source->GetCover() || source->IsFocused() || source->GetShortcut() ||
                ComponentTitle::CommandRole(source->GetName()) != role ||
                (role == Close && source->GetName() != _T("btn_sys_close"))) return nullptr;
            found[role] = source;
            if (source->CButtonUI::IsVisible()) (mirror ? right : left) += Light::ButtonWidth;
        }
        if (!found[Close]->CButtonUI::IsVisible() || (found[Maximize]->CButtonUI::IsVisible() &&
            found[Restore]->CButtonUI::IsVisible()) || left >= side->GetFixedWidth() ||
            right + side->GetFixedWidth() >= manager_.GetClientSize().cx) return nullptr;
        return mirror ? actions : text;
    }

    CContainerUI* MatchBanner(CHorizontalLayoutUI& root, CVerticalLayoutUI& side, BannerGap& gap,
                              Sources& found, bool mirror) const {
        const auto inset = root.GetInset(), caption = manager_.GetCaptionRect();
        const auto client = manager_.GetClientSize();
        if (!dialogMinimize_.IsEmpty() || !pageCloseNames_.empty() || root.GetCount() != 2 ||
            root.GetFixedWidth() || root.GetFixedHeight() || root.GetSepWidth() || root.GetChildPadding() ||
            root.IsFloat() || !root.IsVisible() || root.GetCover() || !root.IsMouseChildEnabled() ||
            root.GetHorizontalScrollBar() || root.GetVerticalScrollBar() || root.GetChildVAlign() != DT_TOP ||
            inset.left < 0 || inset.top < 0 || inset.right < 0 || inset.bottom < 0 ||
            caption.top || caption.left || caption.right || caption.bottom < inset.top + 1LL * Light::ButtonWidth ||
            !FullPagePart(side) || side.GetCount() != 3 || side.GetFixedHeight() || side.GetChildPadding() ||
            side.GetFixedWidth() < Light::ButtonWidth || side.GetInset().bottom || side.GetSepHeight() ||
            !gap.Plain() || !FullPagePart(gap) || gap.GetFixedHeight() || gap.GetFixedWidth() ||
            gap.GetInset().bottom || gap.GetPadding().bottom || gap.GetChildVAlign() != DT_TOP ||
            !gap.IsAutoDestroy() || gap.GetMaxHeight() < Light::ButtonWidth ||
            gap.GetMinHeight() > Light::ButtonWidth) return nullptr;
        auto* banner = dynamic_cast<CContainerUI*>(side.GetItemAt(1));
        auto* bottom = side.GetItemAt(2);
        auto* page = dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(1));
        if (!banner || _tcscmp(banner->GetClass(), DUI_CTR_CONTAINER) || !banner->IsVisible() ||
            banner->IsFloat() || banner->GetFixedWidth() != side.GetFixedWidth() || banner->GetFixedHeight() <= 0 ||
            banner->GetPadding().top || banner->GetPadding().bottom || banner->GetMinHeight() > banner->GetFixedHeight() ||
            !bottom || _tcscmp(bottom->GetClass(), DUI_CTR_CONTROL) || !bottom->IsVisible() || bottom->IsFloat() ||
            !bottom->GetName().IsEmpty() || bottom->GetFixedHeight() || bottom->GetMinHeight() ||
            bottom->GetPadding().top || bottom->GetPadding().bottom ||
            1LL * inset.top + inset.bottom + banner->GetFixedHeight() + Light::ButtonWidth > client.cy ||
            !page || !FullPagePart(*page) || page->GetCount() != 2 || page->GetFixedWidth() ||
            page->GetFixedHeight() || !dynamic_cast<CVerticalLayoutUI*>(page->GetItemAt(1))) return nullptr;
        auto* row = dynamic_cast<CHorizontalLayoutUI*>(page->GetItemAt(0));
        if (!row || !FullPagePart(*row) || !row->IsAutoDestroy() || row->GetFixedWidth() ||
            row->GetSepWidth() || row->GetChildPadding() || row->GetFixedHeight() != caption.bottom ||
            row->GetInset().bottom || 1LL * inset.left + inset.right + side.GetFixedWidth() +
                Light::ButtonWidth > client.cx) return nullptr;
        // A direction change is matched against the old attachment first.
        const bool left = row_ == &gap && lights_[Close], right = row_ == row && lights_[Close];
        if (gap.GetCount() != (left ? 1 : 0) || (left && gap.GetItemAt(0) != lights_[Close]) ||
            row->GetCount() != (right ? 3 : 2) || (right && row->GetItemAt(2) != lights_[Close])) return nullptr;
        auto* fill = row->GetItemAt(0);
        auto* close = dynamic_cast<Command*>(row->GetItemAt(1));
        if (!fill || _tcscmp(fill->GetClass(), DUI_CTR_CONTROL) || fill->IsFloat() || !fill->IsVisible() ||
            !fill->GetName().IsEmpty() || fill->GetFixedWidth() || fill->GetMinWidth() ||
            fill->GetMaxWidth() != row->GetMaxWidth() || fill->GetCover() || !close || close->IsFloat() ||
            close->GetCover() || close->IsFocused() || close->GetShortcut() ||
            !close->CButtonUI::IsVisible() || close->GetFixedHeight() != row->GetFixedHeight() ||
            close->GetFixedWidth() < Light::ButtonWidth ||
            (dialogClose_.IsEmpty() ? CaptionRole(close->GetName()) != Close : !DeclaredClose(*close)))
            return nullptr;
        found[Close] = close;
        return mirror ? row : &gap;
    }

    CContainerUI* MatchSplit(CHorizontalLayoutUI& root, Sources& found, bool mirror) const {
        if (root.GetCount() == 2)
            if (auto* side = dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(0))) {
                auto* gap = side->GetCount() == 3 ? dynamic_cast<BannerGap*>(side->GetItemAt(0)) : nullptr;
                if (gap) return MatchBanner(root, *side, *gap, found, mirror);
            }
        if (root.GetCount() != 2 || root.GetInset().left || root.GetInset().right ||
            root.GetHorizontalScrollBar() || root.GetChildPadding() || root.GetCover() ||
            !root.IsMouseChildEnabled() || manager_.GetCaptionRect().bottom <= 0) return nullptr;
        auto* leading = dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(0));
        auto* trailing = dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(1));
        if (!leading || !trailing || leading->GetCount() < 2 || trailing->GetCount() != 1 ||
            !leading->GetFixedWidth()) return nullptr;
        auto* page = dynamic_cast<CVerticalLayoutUI*>(trailing->GetItemAt(0));
        if (!page || page->GetCount() != 2 || !dynamic_cast<CTabLayoutUI*>(page->GetItemAt(1))) return nullptr;
        for (auto* part : {leading, trailing, page}) {
            auto padding = part->GetPadding(), inset = part->GetInset();
            if (!part->IsVisible() || part->IsFloat() || part->GetCover() || part->GetHorizontalScrollBar() ||
                part->GetVerticalScrollBar() || part->GetChildAlign() != DT_LEFT || !part->IsMouseChildEnabled() ||
                padding.left || padding.right || padding.top || inset.left || inset.right || inset.top) return nullptr;
        }
        auto* row = dynamic_cast<CHorizontalLayoutUI*>(leading->GetItemAt(0));
        if (!row || row->IsFloat() || !row->IsVisible() || row->GetFixedWidth() ||
            !row->IsAutoDestroy() || row->GetFixedHeight() <= 0 || !row->IsMouseChildEnabled() ||
            row->GetChildPadding() || row->GetInset().left || row->GetPadding().left || row->GetPadding().top ||
            row->GetHorizontalScrollBar() || row->GetVerticalScrollBar() || row->GetCover()) return nullptr;
        const int skip = row == row_ && lights_[Close] && row->GetItemAt(0) == lights_[Close] ? 1 : 0;
        if (row->GetCount() != 2 + skip) return nullptr;
        auto* icon = dynamic_cast<TitleIcon*>(row->GetItemAt(skip));
        auto* caption = dynamic_cast<CTextUI*>(row->GetItemAt(skip + 1));
        if (!icon || !caption || icon->IsFloat() || caption->IsFloat() || !icon->IsVisible() ||
            !caption->IsVisible() || icon->CLabelUI::GetPadding().left < Light::ButtonWidth) return nullptr;
        auto* slot = VerifyCloseSlot(*page, found, mirror);
        if (!slot || !slot->IsVisible()) return nullptr;
        if (!mirror) return row;
        // Stretch the title only when the tab can keep its original sizing.
        static const int limit = CVerticalLayoutUI().GetMaxWidth();
        for (auto* part : {trailing, page}) {
            if (part->GetMaxWidth() != limit || part->GetMinWidth()) return nullptr;
            if (part->CVerticalLayoutUI::GetFixedWidth() && !dynamic_cast<SplitColumn*>(part))
                return nullptr;
        }
        if (trailing->CVerticalLayoutUI::GetFixedWidth() || page->CVerticalLayoutUI::GetFixedWidth()) {
            auto* body = page->GetItemAt(1);
            if (body->IsFloat()) {
                const auto relative = body->GetFloatPercent();
                if (!body->GetFixedWidth() || !body->GetFixedHeight() ||
                    relative.left || relative.right) return nullptr;
            } else {
                auto* tabs = dynamic_cast<SplitTabs*>(body);
                if (!tabs || !tabs->CanConstrain(trailing->CVerticalLayoutUI::GetFixedWidth(),
                                                page->CVerticalLayoutUI::GetFixedWidth())) return nullptr;
            }
        }
        return slot;
    }

    static bool FlexibleCaption(CHorizontalLayoutUI& row, const Sources& found) {
        if (row.GetCount() > 8) return false;
        auto* group = dynamic_cast<DialogActions*>(found[Close]->GetParent());
        if (!group || group->GetParent() != &row || !group->IsVisible() || group->IsFloat() ||
            group->GetMinWidth() || group->GetCover() || !group->GetFixedWidth() ||
            group->GetCount() > None || group->GetHorizontalScrollBar() || group->GetVerticalScrollBar())
            return false;
        for (int i = 0; i < group->GetCount(); ++i) {
            auto* button = dynamic_cast<Command*>(group->GetItemAt(i));
            if (!button || std::find(found.begin(), found.end(), button) == found.end()) return false;
        }
        static const int limit = CLabelUI().GetMaxWidth();
        bool label = false, end = false;
        for (int i = 0; i < row.GetCount(); ++i) {
            auto* item = row.GetItemAt(i);
            if (dynamic_cast<Light*>(item)) continue;
            if (end) return false;
            if (item == group) { end = true; continue; }
            if (auto* caption = dynamic_cast<DialogLabel*>(item)) {
                if (caption->GetMinWidth() || caption->GetMaxWidth() != limit || caption->IsFloat()) return false;
                if (caption->IsVisible()) label = true;
            } else {
                auto* gap = dynamic_cast<CHorizontalLayoutUI*>(item);
                if (!gap || gap->GetCount() || !gap->GetFixedWidth() || gap->IsFloat()) return false;
            }
        }
        if (!end) return false;
        if (label) return true;
        auto* gap = dynamic_cast<CaptionSpace*>(row.GetItemAt(0));
        return gap && gap->CanFill(row);
    }

    bool FragmentCommands(CHorizontalLayoutUI& slot, FragmentTitle& title, Sources& found) const {
        if (manager_.GetCaptionRect().bottom <= 0 || !dialogClose_.IsEmpty() ||
            !FullPagePart(slot) || !FullPagePart(title) || !title.IsAutoDestroy() ||
            title.GetFixedWidth() || (title.GetFixedHeight() && title.GetFixedHeight() != slot.GetFixedHeight()) ||
            title.GetCount() > 2 + None) return false;
        // Only the separate trailing column owns the window commands. The
        // navigation pane may have independent close buttons of its own.
        std::array<CControlUI*, 2> panels{};
        size_t count = 0;
        for (int i = 0; i < title.GetCount(); ++i) {
            auto* child = title.GetItemAt(i);
            if (dynamic_cast<Light*>(child)) continue;
            if (count == panels.size()) return false;
            panels[count++] = child;
        }
        auto* navigation = dynamic_cast<CHorizontalLayoutUI*>(panels[0]);
        auto* commands = dynamic_cast<CVerticalLayoutUI*>(panels[1]);
        return navigation && !navigation->GetFixedWidth() && !navigation->IsFloat() && navigation->IsVisible() &&
            commands && commands->GetFixedWidth() > 0 && !commands->IsFloat() &&
            commands->IsVisible() && commands->IsMouseChildEnabled() && !commands->GetCover() &&
            Inspect(*commands, found, 1);
    }

    SoloTitle* MatchSolo(CVerticalLayoutUI& root, SoloTitle& row, Sources& found) const {
        static const int limit = CHorizontalLayoutUI().GetMaxWidth();
        const int width = row.CHorizontalLayoutUI::GetFixedWidth();
        const auto pad = row.CHorizontalLayoutUI::GetPadding();
        if (dialogClose_.IsEmpty() || !dialogMinimize_.IsEmpty() || root.GetCount() < 2 ||
            root.GetFixedWidth() || !FullPagePart(root) || manager_.GetCaptionRect().bottom <= 0 ||
            width <= 0 || width != manager_.GetInitSize().cx || row.GetFixedHeight() <= 0 ||
            !row.IsAutoDestroy() || row.GetCount() > 3 || row.GetChildPadding() || !row.IsVisible() ||
            row.IsFloat() || row.GetCover() || !row.IsMouseChildEnabled() || row.GetChildAlign() != DT_LEFT ||
            row.GetVerticalScrollBar() || row.GetHorizontalScrollBar() || row.GetMaxWidth() != limit ||
            row.GetMinWidth() || pad.top || pad.left || row.GetInset().left || row.GetInset().right) return nullptr;
        for (int i = 0; i < row.GetCount(); ++i) {
            auto* item = row.GetItemAt(i);
            if (dynamic_cast<Light*>(item) || dynamic_cast<MirrorSpace*>(item)) continue;
            auto* button = dynamic_cast<Command*>(item);
            if (!button || found[Close] || !DeclaredClose(*button) || !button->CButtonUI::IsVisible() ||
                button->GetCover() || button->GetShortcut() || button->IsFloat() || button->IsFocused()) return nullptr;
            found[Close] = button;
        }
        return found[Close] ? &row : nullptr;
    }

    // Never resolve a duplicate command through the manager name map.
    CVerticalLayoutUI* SelectedPage(CTabLayoutUI& tabs, bool direct = false) const {
        const int selected = tabs.GetCurSel();
        const auto cap = manager_.GetCaptionRect();
        if (dialogClose_.IsEmpty() || !dialogMinimize_.IsEmpty() ||
            (cap.bottom <= 0 && !(direct && cap.bottom == -1 && !cap.left && !cap.right && !cap.top)) ||
            !FullPagePart(tabs) || tabs.GetFixedWidth() || selected < 0 || selected >= tabs.GetCount())
            return nullptr;
        for (int i = 0; i < tabs.GetCount(); ++i)
            if (tabs.GetItemAt(i)->IsVisible() != (i == selected)) return nullptr;
        return dynamic_cast<CVerticalLayoutUI*>(tabs.GetItemAt(selected));
    }

    // A notification can have a separate footer and floating actions after
    // the tab host. They are never candidates for window commands.
    CHorizontalLayoutUI* MatchNoticeTitle(CVerticalLayoutUI& root, CTabLayoutUI& tabs, Sources& found) const {
        if (!FullPagePart(root) || root.GetFixedWidth() || root.GetCount() < 2 || root.GetCount() > 8 ||
            root.GetChildPadding()) return nullptr;
        auto* footer = dynamic_cast<CHorizontalLayoutUI*>(root.GetItemAt(1));
        if (!footer || footer->IsFloat() || footer->GetFixedHeight() <= 0) return nullptr;
        for (int i = 2; i < root.GetCount(); ++i) {
            auto* tip = dynamic_cast<CButtonUI*>(root.GetItemAt(i));
            if (!tip || !tip->IsFloat() || PageCloseName(tip->GetName()) ||
                CaptionRole(tip->GetName()) != None) return nullptr;
        }
        auto* page = SelectedPage(tabs);
        if (!page || !FullPagePart(*page) || page->GetFixedWidth() || page->GetCount() < 2) return nullptr;
        auto* row = dynamic_cast<CHorizontalLayoutUI*>(page->GetItemAt(0));
        if (!row || !FullPagePart(*row) || row->GetFixedHeight() <= 0 || row->GetFixedWidth() ||
            !row->IsAutoDestroy() || row->GetChildPadding() || row->GetCount() > 7) return nullptr;
        std::array<CControlUI*, 6> parts{};
        size_t count = 0;
        for (int i = 0; i < row->GetCount(); ++i) {
            auto* item = row->GetItemAt(i);
            if (item == lights_[Close]) continue;
            if (!item || count == parts.size() || item->IsFloat() || item->GetCover()) return nullptr;
            parts[count++] = item;
        }
        if (count != parts.size()) return nullptr;
        for (int index : {0, 2, 5}) {
            auto* gap = parts[index];
            if (_tcscmp(gap->GetClass(), DUI_CTR_CONTROL) || !gap->IsVisible() ||
                gap->GetFixedWidth() <= 0 || !gap->GetName().IsEmpty() || gap->GetShortcut()) return nullptr;
        }
        auto* icon = dynamic_cast<CVerticalLayoutUI*>(parts[1]);
        auto* label = parts[3];
        auto* close = dynamic_cast<Command*>(parts[4]);
        static const int limit = CLabelUI().GetMaxWidth();
        if (!icon || !icon->IsVisible() || icon->GetFixedWidth() <= 0 || icon->GetCount() != 3 ||
            _tcscmp(icon->GetItemAt(1)->GetClass(), DUI_CTR_LABEL) ||
            _tcscmp(label->GetClass(), DUI_CTR_LABEL) || !label->IsVisible() || label->GetFixedWidth() ||
            label->GetMinWidth() || label->GetMaxWidth() != limit || !close || !PageCloseName(close->GetName()) ||
            (CaptionRole(close->GetName()) != None && CaptionRole(close->GetName()) != Close) ||
            close->IsFocused() || close->GetShortcut() || !close->CButtonUI::IsVisible()) return nullptr;
        found[Close] = close;
        return row;
    }

    CHorizontalLayoutUI* MatchTabTitle(CTabLayoutUI& tabs, Sources& found) const {
        auto* skin = SelectedPage(tabs, true);
        if (!skin || !FullPagePart(*skin) || !skin->GetCount()) return nullptr;
        // Virtual wizard pages can omit the title entirely while a task runs.
        // Resolve the original sender inside this page, including after silent selection.
        if (skin->GetCount() > 1) {
            auto* row = dynamic_cast<CHorizontalLayoutUI*>(skin->GetItemAt(0));
            if (skin->GetFixedWidth() || skin->GetFixedHeight() || !row || !FullPagePart(*row) ||
                row->GetFixedWidth() || row->GetFixedHeight() <= 0 || row->GetChildPadding() ||
                !row->IsAutoDestroy() || row->GetCount() > 3) return nullptr;
            std::array<CControlUI*, 2> parts{};
            size_t count = 0;
            for (int i = 0; i < row->GetCount(); ++i) {
                auto* item = row->GetItemAt(i);
                if (item == lights_[Close]) continue;
                if (count == parts.size()) return nullptr;
                parts[count++] = item;
            }
            auto* gap = dynamic_cast<CHorizontalLayoutUI*>(parts[0]);
            auto* close = dynamic_cast<Command*>(parts[1]);
            if (!gap || !FullPagePart(*gap) || gap->GetCount() || gap->GetFixedWidth() ||
                !gap->GetName().IsEmpty() || !close || close->IsFloat() || close->GetCover() ||
                close->GetShortcut() || close->IsFocused() || !close->CButtonUI::IsVisible() ||
                !PageCloseName(close->GetName()) ||
                (CaptionRole(close->GetName()) != None && CaptionRole(close->GetName()) != Close))
                return nullptr;
            found[Close] = close;
            return row;
        }
        if (manager_.GetCaptionRect().bottom <= 0) return nullptr;
        // A fixed skin must be the full client width, including after
        // resize. This is only a guard. The row allocates every position.
        if (skin->GetFixedWidth() && (skin->GetFixedWidth() != manager_.GetInitSize().cx ||
            skin->GetFixedWidth() != manager_.GetClientSize().cx)) return nullptr;
        auto* page = dynamic_cast<CVerticalLayoutUI*>(skin->GetItemAt(0));
        static const int limit = CVerticalLayoutUI().GetMaxWidth();
        if (!page || !page->IsVisible() || page->IsFloat() || page->GetCount() < 2 || page->GetCover() ||
            page->GetFixedWidth() || page->GetMinWidth() || page->GetMaxWidth() != limit ||
            page->GetChildAlign() != DT_LEFT || page->GetHorizontalScrollBar() || page->GetVerticalScrollBar() ||
            page->GetInset().left || page->GetInset().right || page->GetInset().top || !page->IsMouseChildEnabled() ||
            page->GetPadding().left < 0 || page->GetPadding().left != page->GetPadding().right) return nullptr;
        auto* row = dynamic_cast<CHorizontalLayoutUI*>(page->GetItemAt(0));
        if (!row || !FullPagePart(*row) || row->GetFixedHeight() <= 0 || row->GetFixedWidth() ||
            !row->IsAutoDestroy() || row->GetChildPadding() || row->GetCount() > 4) return nullptr;
        std::array<CControlUI*, 3> parts{};
        size_t count = 0;
        for (int i = 0; i < row->GetCount(); ++i) {
            auto* item = row->GetItemAt(i);
            if (item == lights_[Close]) continue;
            if (count == parts.size() || item->IsFloat() || item->GetCover()) return nullptr;
            parts[count++] = item;
        }
        if (count != parts.size()) return nullptr;
        auto* action = dynamic_cast<CButtonUI*>(parts[0]);
        auto* gap = parts[1];
        auto* close = dynamic_cast<Command*>(parts[2]);
        if (!action || !action->IsVisible() || !action->GetFixedWidth() || action->GetName().IsEmpty() ||
            CaptionRole(action->GetName()) != None || PageCloseName(action->GetName()) ||
            _tcscmp(gap->GetClass(), DUI_CTR_CONTROL) || !gap->IsVisible() || gap->GetFixedWidth() ||
            gap->GetMinWidth() || gap->GetMaxWidth() != limit || !gap->GetName().IsEmpty() ||
            !close || !DeclaredClose(*close) || close->IsFocused() || close->GetShortcut() ||
            !close->CButtonUI::IsVisible()) return nullptr;
        found[Close] = close;
        return row;
    }

    // A tab can select either a complete page or just a title component.
    // Resolve by the selected child, never by the duplicate command names.
    CContainerUI* MatchComponentTabs(CVerticalLayoutUI& root, CTabLayoutUI& tabs,
                                     Sources& found, bool mirror) const {
        const int selected = tabs.GetCurSel();
        if (!FullPagePart(tabs) || tabs.GetFixedWidth() || tabs.GetInset().bottom ||
            tabs.GetCount() > 64 || selected < 0 || selected >= tabs.GetCount()) return nullptr;
        for (int i = 0; i < tabs.GetCount(); ++i)
            if (tabs.GetItemAt(i)->IsVisible() != (i == selected)) return nullptr;
        auto* part = tabs.GetItemAt(selected);
        if (auto* title = dynamic_cast<ComponentTitle*>(part)) {
            if (tabs.GetFixedHeight() != title->GetFixedHeight() || title->GetPadding().bottom)
                return nullptr;
            return MatchComponent(root, *title, found, mirror);
        }
        auto* page = dynamic_cast<CVerticalLayoutUI*>(part);
        if (!page || tabs.GetFixedHeight() || !FullPagePart(*page) || page->GetFixedWidth() ||
            page->GetFixedHeight() || page->GetCount() < 2) return nullptr;
        auto* title = dynamic_cast<ComponentTitle*>(page->GetItemAt(0));
        if (!title || page->GetParent() != &tabs || tabs.GetParent() != &root ||
            !FullPagePart(root) || root.GetFixedWidth()) return nullptr;
        // The selected page owns the body, even when the outer vertical
        // layout has no permanent footer or other sibling of the tab host.
        return MatchComponent(*page, *title, found, mirror);
    }

    CContainerUI* MatchNavigation(CVerticalLayoutUI& root, InsetPage& page, Sources& found, bool mirror) const {
        auto* row = dynamic_cast<NavigationTitle*>(page.GetItemAt(0));
        auto* tabs = dynamic_cast<InsetTabs*>(page.GetItemAt(1));
        const auto caption = manager_.GetCaptionRect(), margins = page.SkinInset();
        if (!row || !tabs || !dialogClose_.IsEmpty() || !dialogMinimize_.IsEmpty() || !pageCloseNames_.empty() ||
            &root != manager_.GetRoot() || root.GetCount() != 1 || root.GetFixedWidth() || root.GetFixedHeight() ||
            !FullPagePart(root) || page.GetParent() != &root || page.GetCount() != 2 || page.GetFixedHeight() ||
            page.GetFixedWidth() || !FullPagePart(page, true) ||
            margins.left < 0 || margins.right < 0 || row->GetParent() != &page || !FullPagePart(*row) ||
            row->GetFixedWidth() || row->GetFixedHeight() <= 0 || row->GetSepWidth() || row->GetChildPadding() ||
            !row->IsAutoDestroy() || row->GetCount() > 13 || caption.left || caption.top || caption.right != -1 ||
            caption.bottom < row->GetFixedHeight() || tabs->GetParent() != &page || tabs->IsFloat() ||
            !tabs->IsVisible() || tabs->GetFixedWidth() || tabs->GetFixedHeight() || tabs->GetMinWidth() ||
            tabs->GetMaxWidth() != root.GetMaxWidth() || tabs->CTabLayoutUI::GetPadding().left ||
            tabs->CTabLayoutUI::GetPadding().right || tabs->GetName().IsEmpty()) return nullptr;
        const auto skin = row->SkinInset();
        if (skin.left || skin.right) return nullptr;

        // Only test for sufficient room. The two original horizontal layouts
        // allocate space to the options, flexible spacer, action and lights.
        long long demand = mirror ? margins.left : margins.right;
        auto reserve = [&](CControlUI& item) {
            const auto pad = item.GetPadding();
            const int width = item.GetFixedWidth();
            if (pad.left < 0 || pad.right < 0 || width <= 0 || width < item.GetMinWidth() ||
                width > item.GetMaxWidth() || item.IsFloat() || item.GetCover()) return false;
            demand += static_cast<long long>(width) + pad.left + pad.right;
            return true;
        };
        int options = 0;
        CDuiString group, target;
        CHorizontalLayoutUI* actions = nullptr;
        for (int i = 0; i < row->GetCount(); ++i) {
            auto* child = row->GetItemAt(i);
            if (dynamic_cast<Light*>(child)) continue;
            if (actions || child->GetParent() != row || !child->IsVisible()) return nullptr;
            if (auto* option = dynamic_cast<NavigationOption*>(child)) {
                if (++options > 8 || !reserve(*option) || !option->GetGroup() || !*option->GetGroup()) return nullptr;
                if (options == 1) {
                    group = option->GetGroup();
                    target = option->Target();
                    if (target.IsEmpty() || target != tabs->GetName()) return nullptr;
                } else if (group != option->GetGroup() || target != option->Target()) return nullptr;
            } else {
                actions = dynamic_cast<CHorizontalLayoutUI*>(child);
                if (!actions) return nullptr;
            }
        }
        if (options < 2 || tabs->GetCount() != options || !actions || !FullPagePart(*actions) ||
            actions->GetCount() != 6 || actions->GetFixedWidth() || actions->GetFixedHeight() ||
            actions->GetChildPadding() || actions->GetSepWidth()) return nullptr;
        auto* gap = actions->GetItemAt(0);
        auto* action = dynamic_cast<CButtonUI*>(actions->GetItemAt(1));
        if (gap->GetParent() != actions || gap->GetCover() || _tcscmp(gap->GetClass(), DUI_CTR_CONTROL) ||
            !gap->GetName().IsEmpty() || gap->IsFloat() || !gap->IsVisible() ||
            gap->GetFixedWidth() || gap->GetMinWidth() || gap->GetPadding().left ||
            gap->GetPadding().right || gap->GetMaxWidth() != root.GetMaxWidth() || !action ||
            action->GetParent() != actions || _tcscmp(action->GetClass(), DUI_CTR_BUTTON) ||
            action->GetName().IsEmpty() || NavigationRole(action->GetName()) != None ||
            CaptionRole(action->GetName()) != None || ComponentTitle::CommandRole(action->GetName()) != None ||
            (action->IsVisible() && !reserve(*action))) return nullptr;
        int index = 2;
        for (auto role : {Minimize, Maximize, Restore, Close}) {
            auto* source = dynamic_cast<Command*>(actions->GetItemAt(index++));
            if (!source || source->GetParent() != actions || source->GetManager() != &manager_ ||
                source->GetShortcut() || source->IsFocused() || source->IsFloat() || source->GetCover() ||
                NavigationRole(source->GetName()) != role) return nullptr;
            found[role] = source;
            if (source->CButtonUI::IsVisible()) demand += Light::ButtonWidth;
        }
        if (!found[Close]->CButtonUI::IsVisible() || demand > manager_.GetClientSize().cx ||
            (found[Maximize]->CButtonUI::IsVisible() && found[Restore]->CButtonUI::IsVisible())) return nullptr;
        return row;
    }

    // WindowImplBase excludes caption.right from dragging. It does not
    // constrain the first row. Establish full width from the live layout
    // and leave the original hit test, including the detail band, intact.
    bool BoundedNotice(CVerticalLayoutUI& root, ComponentTitle& row, const RECT& caption) const {
        if (&root != manager_.GetRoot() || root.GetCount() != 4 || root.GetItemAt(0) != &row ||
            row.GetParent() != &root || root.GetFixedHeight() || root.GetChildPadding() ||
            row.GetChildVAlign() != DT_VCENTER || row.GetPadding().bottom || row.textOnly || row.anonymous ||
            caption.right <= 0 || caption.right >= manager_.GetClientSize().cx) return false;
        auto* details = dynamic_cast<CContainerUI*>(root.GetItemAt(1));
        auto* body = dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(2));
        auto* footer = dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(3));
        if (!details || !body || !footer ||
            (!dynamic_cast<CTabLayoutUI*>(details) && !dynamic_cast<CVerticalLayoutUI*>(details)) ||
            !FullPagePart(*details) || details->GetFixedHeight() <= 0 ||
            static_cast<long long>(row.GetFixedHeight()) + details->GetFixedHeight() > caption.bottom ||
            !FullPagePart(*body, true) || body->GetFixedHeight() || footer->GetFixedHeight() <= 0) return false;
        for (int i = 1; i < 4; ++i) {
            auto* item = root.GetItemAt(i);
            const auto pad = item->GetPadding();
            if (item->GetParent() != &root || item->GetManager() != &manager_ || !item->IsVisible() ||
                item->IsFloat() || item->GetCover() || item->GetFixedWidth() || item->GetMinWidth() ||
                item->GetMaxWidth() != root.GetMaxWidth() || pad.left || pad.top || pad.right || pad.bottom)
                return false;
        }
        return true;
    }

    enum class ComponentLayout { Standard, Foreground, TwoRows, StripNotice };

    // A skin may put a non-interactive status strip above the original
    // notification row. Both span the window. Keep the root's centering,
    // body tabs and footer intact and let the vertical layout place them.
    bool StripNotice(CVerticalLayoutUI& root, ComponentTitle& row, const RECT& caption) const {
        if (&root != manager_.GetRoot() || root.GetCount() != 3 || root.GetItemAt(1) != &row ||
            root.GetFixedHeight() || root.GetChildPadding() || caption.right != -1 || caption.bottom <= 0 ||
            row.GetParent() != &root || row.GetManager() != &manager_ || row.GetPadding().bottom ||
            row.GetChildVAlign() != DT_VCENTER || row.textOnly || row.anonymous) return false;
        auto* strip = root.GetItemAt(0);
        auto* body = dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(2));
        if (!strip || _tcscmp(strip->GetClass(), DUI_CTR_CONTROL) || strip->GetControlFlags() ||
            strip->GetParent() != &root || strip->GetManager() != &manager_ || strip->IsFloat() ||
            strip->GetCover() || strip->GetShortcut() || strip->IsContextMenuUsed() ||
            strip->GetFixedWidth() || strip->GetMinWidth() || strip->GetMaxWidth() != root.GetMaxWidth() ||
            strip->GetFixedHeight() <= 0 || strip->GetMinHeight() > strip->GetFixedHeight() ||
            strip->GetMaxHeight() < strip->GetFixedHeight()) return false;
        const auto pad = strip->GetPadding();
        if (pad.left || pad.top || pad.right || pad.bottom ||
            static_cast<long long>(row.GetFixedHeight()) + (strip->IsVisible() ? strip->GetFixedHeight() : 0)
                > caption.bottom) return false;
        if (!body || body->GetParent() != &root || body->GetManager() != &manager_ ||
            !FullPagePart(*body, true) || body->GetFixedWidth() || body->GetFixedHeight() ||
            body->GetCount() != 2 || body->GetChildPadding() < 0) return false;
        auto* tabs = dynamic_cast<CTabLayoutUI*>(body->GetItemAt(0));
        auto* footer = dynamic_cast<CHorizontalLayoutUI*>(body->GetItemAt(1));
        return tabs && footer && !tabs->IsFloat() && !footer->IsFloat() && !tabs->GetFixedHeight() &&
            tabs->GetPadding().top >= 0 && footer->GetPadding().top >= 0 && footer->GetFixedHeight() > 0;
    }

    CContainerUI* MatchComponent(CVerticalLayoutUI& root, ComponentTitle& row,
                                 Sources& found, bool mirror,
                                 ComponentLayout layout = ComponentLayout::Standard) const {
        const bool foreground = layout == ComponentLayout::Foreground;
        const bool twoRows = layout == ComponentLayout::TwoRows;
        const bool stripNotice = layout == ComponentLayout::StripNotice;
        const auto caption = manager_.GetCaptionRect();
        if (stripNotice && !StripNotice(root, row, caption)) return nullptr;
        const auto inset = row.SkinInset();
        auto* page = dynamic_cast<InsetPage*>(&root);
        long long pageDemand = 0;
        if (page) {
            const auto margins = page->SkinInset();
            auto* body = dynamic_cast<InsetBody*>(root.GetItemAt(1));
            if (page != manager_.GetRoot() || root.GetCount() != 2 || root.GetItemAt(0) != &row ||
                !row.textOnly || !body || body->GetParent() != page || body->IsFloat() ||
                body->GetFixedWidth() || body->GetFixedHeight() || body->GetMinWidth() ||
                body->GetMaxWidth() != root.GetMaxWidth() || margins.left < 0 || margins.right < 0 ||
                body->CVerticalLayoutUI::GetPadding().left || body->CVerticalLayoutUI::GetPadding().right ||
                static_cast<long long>(margins.left) + margins.right >= manager_.GetClientSize().cx)
                return nullptr;
            pageDemand = mirror ? margins.left : margins.right;
        }
        // WindowImplBase uses the caption rectangle for dragging. A full
        // first row may extend below that band. Accept this only for a named
        // icon/title/spacer row whose centered controls fit the drag height.
        // A notification may explicitly have no drag band. The two original
        // rows and the complete icon/label/spacer/close contract must identify
        // the title independently. Do not change WindowImplBase hit testing.
        const bool clientNotice = caption.bottom == -1;
        if (clientNotice) {
            auto* body = root.GetCount() == 2 ? dynamic_cast<CVerticalLayoutUI*>(root.GetItemAt(1)) : nullptr;
            if (&root != manager_.GetRoot() || root.GetItemAt(0) != &row || !body ||
                root.GetFixedHeight() || root.GetChildPadding() < 0 ||
                body->GetParent() != &root || body->GetFixedWidth() || body->GetFixedHeight() ||
                !FullPagePart(*body, true) || row.GetChildVAlign() != DT_VCENTER || row.GetPadding().bottom)
                return nullptr;
        }
        const bool shortBand = !clientNotice && caption.bottom < row.GetFixedHeight();
        if (shortBand && (&root != manager_.GetRoot() || root.GetItemAt(0) != &row ||
            row.textOnly || row.anonymous || row.GetChildVAlign() != DT_VCENTER ||
            inset.top || inset.bottom || row.GetPadding().bottom || root.GetChildPadding() < 0))
            return nullptr;
        const bool bounded = !twoRows && caption.right != -1;
        if (bounded && !BoundedNotice(root, row, caption)) return nullptr;
        if (caption.left || caption.top || (!clientNotice && caption.bottom <= 0) ||
            root.GetCount() < 2 || !FullPagePart(root, page != nullptr, (foreground || stripNotice) ? DT_CENTER : DT_LEFT) || root.GetFixedWidth() ||
            (!twoRows && !confirmDialogTitle_ && !dialogClose_.IsEmpty()) || !dialogMinimize_.IsEmpty() || !pageCloseNames_.empty() ||
            !row.IsVisible() || !row.IsAutoDestroy() || row.IsFloat() || row.GetCover() ||
            !row.IsMouseChildEnabled() || row.GetChildAlign() != DT_LEFT ||
            row.GetFixedHeight() <= 0 || row.GetFixedWidth() || row.GetMinWidth() ||
            row.GetMaxWidth() != root.GetMaxWidth() || row.GetHorizontalScrollBar() || row.GetVerticalScrollBar() ||
            row.GetPadding().left || row.GetPadding().right || row.GetPadding().top ||
            row.GetChildPadding() < 0 || row.GetSepWidth() ||
            inset.left < 0 || inset.right < 0 || inset.top < 0 || inset.bottom < 0 ||
            static_cast<long long>(inset.top) + inset.bottom >= row.GetFixedHeight() ||
            row.GetCount() > 13) return nullptr;
        // Measure only minimum demand. Placement and the stretch remainder
        // belong to the original horizontal layout, including in RTL.
        long long demand = pageDemand + (mirror ? inset.left : inset.right);
        int occupied = 0;
        int part = row.textOnly ? 1 : 0;
        bool notice = false;
        unsigned extras = 0;
        static const int limit = CHorizontalLayoutUI().GetMaxWidth();
        for (int i = 0; i < row.GetCount(); ++i) {
            auto* item = row.GetItemAt(i);
            if (dynamic_cast<Light*>(item)) continue;
            if (!item || item->GetParent() != &row || item->GetManager() != &manager_ ||
                item->IsFloat() || item->GetCover() || found[Close]) return nullptr;
            const auto pad = item->GetPadding();
            if (pad.left < 0 || pad.right < 0) return nullptr;
            const auto name = item->GetName();
            if (shortBand && part != 2 && (item->GetFixedHeight() <= 0 ||
                item->GetFixedHeight() > caption.bottom || pad.top || pad.bottom ||
                item->GetMinHeight() > item->GetFixedHeight() ||
                item->GetMaxHeight() < item->GetFixedHeight())) return nullptr;
            if (part < 3) {
                if (!item->IsVisible() || item->GetShortcut()) return nullptr;
                if (part == 1) {
                    if (_tcscmp(item->GetClass(), DUI_CTR_LABEL) ||
                        name != (notice ? _T("lab_titile") : row.anonymous ? _T("") : _T("sys_title")) ||
                        item->GetFixedWidth() || item->GetMinWidth()) return nullptr;
                } else {
                    if (_tcscmp(item->GetClass(), DUI_CTR_CONTROL)) return nullptr;
                    if (part == 0) {
                        notice = name == _T("ctrl_icon");
                        if ((shortBand && notice) || (!notice && !name.IsEmpty()) || item->GetFixedWidth() <= 0)
                            return nullptr;
                    } else if (!name.IsEmpty() || item->GetFixedWidth() || item->GetMinWidth() ||
                               item->GetMaxWidth() != limit || pad.left || pad.right) return nullptr;
                }
            } else {
                auto* button = dynamic_cast<CButtonUI*>(item);
                if (!button) return nullptr;
                if (notice && name != _T("sysclosebutton")) return nullptr;
                Role role = ComponentTitle::CommandRole(name, foreground);
                if (confirmDialogTitle_) {
                    // Resolve the fully expanded controls, including renamed
                    // shared components. No tooltip or icon implies a command.
                    if (part == 3 && name == _T("btn_close")) role = Close;
                    else if (part == 3 && name == _T("btn_sys_menu")) role = None;
                    else if (part == 4 && name == _T("btn_sys_min")) role = Minimize;
                    else if (part == 5 && name == _T("btn_close")) role = Close;
                    else return nullptr;
                }
                if (twoRows) {
                    if (part == 3) {
                        if (name.IsEmpty() || name == dialogClose_ || role != None || CaptionRole(name) != None)
                            return nullptr;
                    } else {
                        auto* close = dynamic_cast<Command*>(button);
                        if (part != 4 || !close || !DeclaredClose(*close) || (role != None && role != Close))
                            return nullptr;
                        role = Close;
                    }
                }
                if (foreground && ((part == 3 && name != _T("sysminbutton")) ||
                    (part == 4 && name != _T("sysclosebutton")) || part > 4)) return nullptr;
                if (row.anonymous && role != Close) return nullptr;
                if (row.textOnly && (role == None || role == Minimize ||
                    (role == Close && (found[Maximize] != nullptr) != (found[Restore] != nullptr)))) return nullptr;
                if (role != None) {
                    auto* command = dynamic_cast<Command*>(button);
                    if (!command || found[role] || command->IsFocused() || command->GetShortcut() ||
                        (role == Minimize && found[Maximize]) ||
                        (role == Restore && !found[Maximize])) return nullptr;
                    found[role] = command;
                    if (command->CButtonUI::IsVisible()) {
                        demand += Light::ButtonWidth;
                        ++occupied;
                    }
                    ++part;
                    continue;
                }
                const unsigned bit = twoRows ? 8 : name == _T("btn_sys_menu") ? 1 : name == _T("btn_sys_shortcut") ? 2 :
                    name == _T("btn_sys_link") ? 4 : 0;
                if (!bit || (extras & bit) || found[Minimize] || found[Maximize] ||
                    (item->IsVisible() && item->GetFixedWidth() <= 0)) return nullptr;
                extras |= bit;
            }
            if (item->IsVisible()) {
                if (item->GetFixedWidth() < item->GetMinWidth() ||
                    item->GetFixedWidth() > item->GetMaxWidth()) return nullptr;
                demand += static_cast<long long>(item->GetFixedWidth()) + pad.left + pad.right;
                ++occupied;
            }
            ++part;
        }
        // DuiLib leaves one child gap between consecutive visible items.
        // Hidden original buttons and their hidden lights consume no gaps.
        if (occupied > 1) demand += static_cast<long long>(occupied - 1) * row.GetChildPadding();
        if (((clientNotice || bounded || stripNotice) && !notice) || !found[Close] || !found[Close]->CButtonUI::IsVisible() ||
            (found[Restore] && found[Restore]->CButtonUI::IsVisible() &&
             found[Maximize]->CButtonUI::IsVisible()) || demand > manager_.GetClientSize().cx)
            return nullptr;
        return &row;
    }

    // A full-width, fixed-height block owns two consecutive rows. Do
    // not reinterpret a dialect's caption.right as the title width. Keep
    // the second row and WindowImplBase's native drag band untouched.
    CContainerUI* MatchTwoRows(CVerticalLayoutUI& root, CVerticalLayoutUI& block,
                               ComponentTitle& row, Sources& found, bool mirror) const {
        auto cap = manager_.GetCaptionRect();
        auto* details = block.GetCount() == 2 ? dynamic_cast<CHorizontalLayoutUI*>(block.GetItemAt(1)) : nullptr;
        if (dialogClose_.IsEmpty() || &root != manager_.GetRoot() || root.GetCount() < 2 ||
            root.GetFixedWidth() || root.GetFixedHeight() || !FullPagePart(root) || root.GetChildPadding() < 0 ||
            block.GetParent() != &root || block.GetChildPadding() || block.GetInset().bottom ||
            row.GetParent() != &block || row.textOnly || row.anonymous || row.GetPadding().bottom ||
            !details || !details->GetCount() || details->GetParent() != &block || !FullPagePart(*details, true) ||
            details->GetFixedWidth() || details->GetFixedHeight() <= 0 || details->GetPadding().bottom ||
            details->GetInset().left < 0 || details->GetInset().right < 0 ||
            static_cast<long long>(row.GetFixedHeight()) + details->GetFixedHeight() != block.GetFixedHeight() ||
            cap.bottom < block.GetFixedHeight() || cap.right < -1 ||
            (cap.right > 0 && cap.right >= manager_.GetClientSize().cx)) return nullptr;
        return MatchComponent(block, row, found, mirror, ComponentLayout::TwoRows);
    }

    CContainerUI* MatchFloatingTitle(CVerticalLayoutUI& root, FloatingTitle& row, Sources& found) const {
        const auto cap = manager_.GetCaptionRect();
        if (dialogClose_.IsEmpty() || !dialogMinimize_.IsEmpty() || !pageCloseNames_.empty() ||
            cap.top || cap.left || cap.right || cap.bottom <= 0 || root.GetCount() != 2 ||
            !FullPagePart(root) || root.GetFixedWidth() || !dynamic_cast<CTabLayoutUI*>(root.GetItemAt(1)) ||
            !FullPagePart(row) || row.GetFixedWidth() || row.GetFixedHeight() != cap.bottom ||
            row.GetChildPadding() || row.GetSepWidth() || !row.IsAutoDestroy() || row.GetInset().bottom ||
            row.SkinInset().left || row.SkinInset().right) return nullptr;
        const bool mounted = row_ == &row && lights_[Close];
        const int first = mounted && row.GetItemAt(0) == lights_[Close] ? 1 : 0;
        if (row.GetCount() != (mounted ? 4 : 3) || (mounted && !first && row.GetItemAt(3) != lights_[Close]))
            return nullptr;
        auto* label = dynamic_cast<FlowLabel*>(row.GetItemAt(first));
        auto* gap = dynamic_cast<CHorizontalLayoutUI*>(row.GetItemAt(first + 1));
        auto* close = dynamic_cast<Command*>(row.GetItemAt(first + 2));
        if (!label || !label->IsVisible() || label->GetCover() || label->GetMinWidth() ||
            (mounted && label != flowing_) || label->GetFixedWidth() <= 0 || label->GetPadding().left ||
            label->GetPadding().right || label->GetFixedWidth() + 1LL * Light::ButtonWidth > manager_.GetClientSize().cx ||
            !gap || !FullPagePart(*gap) || gap->GetCount() || gap->GetFixedWidth() || gap->GetSepWidth() ||
            !gap->GetName().IsEmpty() || !close || !DeclaredClose(*close) || !close->IsFloat() ||
            close->IsFocused() || close->GetShortcut() || close->GetCover() || !close->CButtonUI::IsVisible())
            return nullptr;
        found[Close] = close;
        return &row;
    }

    CHorizontalLayoutUI* MatchFixedHeader(CVerticalLayoutUI& root, CHorizontalLayoutUI& row,
                                         Sources& found) const {
        const int width = root.GetFixedWidth();
        if (!FullPagePart(root) || !FullPagePart(row) || width <= 0 || width != manager_.GetInitSize().cx ||
            row.GetFixedWidth() != width || root.GetCount() < 2 || row.GetFixedHeight() <= 0 ||
            row.GetFixedHeight() > manager_.GetCaptionRect().bottom || !row.IsAutoDestroy() ||
            row.GetChildPadding() || row.GetSepWidth() || !dialogMinimize_.IsEmpty() ||
            !pageCloseNames_.empty()) return nullptr;
        const bool attached = row_ == &row && lights_[Close];
        if (row.GetCount() != (attached ? 4 : 3)) return nullptr;
        const int start = attached && row.GetItemAt(0) == lights_[Close] ? 1 : 0;
        if (attached && !start && row.GetItemAt(3) != lights_[Close]) return nullptr;
        auto* tail = dynamic_cast<CloseTail*>(row.GetItemAt(start + 2));
        if (!tail || !FullPagePart(*tail) || tail->GetCount() != 2 ||
            tail->CHorizontalLayoutUI::GetFixedWidth() <= 0 || tail->GetSepWidth()) return nullptr;
        auto* gap = tail->GetItemAt(0);
        auto* close = dynamic_cast<Command*>(tail->GetItemAt(1));
        if (!gap || _tcscmp(gap->GetClass(), DUI_CTR_CONTROL) || gap->IsFloat() || !gap->IsVisible() ||
            !gap->GetName().IsEmpty() || gap->GetFixedWidth() || gap->GetMinWidth() || gap->GetCover() ||
            !close || CaptionRole(close->GetName()) != Close || close->IsFloat() || close->IsFocused() ||
            close->GetCover() || close->GetShortcut() || (!dialogClose_.IsEmpty() && !DeclaredClose(*close)))
            return nullptr;
        long long required = Light::ButtonWidth;
        for (int i = start; i < start + 2; ++i) {
            auto* label = dynamic_cast<CLabelUI*>(row.GetItemAt(i));
            if (!label || !label->IsVisible() || label->IsFloat() || label->GetFixedWidth() <= 0 ||
                label->GetPadding().left < 0 || label->GetPadding().right < 0) return nullptr;
            required += 1LL * label->GetFixedWidth() + label->GetPadding().left + label->GetPadding().right;
        }
        if (required >= width) return nullptr;
        found[Close] = close;
        return &row;
    }

    // A plain Container paints later siblings on top. Only the last,
    // full-width vertical stack may own the title. Its centered body is
    // independent of the stretching first row. Leave both back layers alone.
    CContainerUI* MatchForeground(CContainerUI& wrapper, Sources& found, bool mirror) const {
        auto* base = dynamic_cast<CVerticalLayoutUI*>(wrapper.GetItemAt(0));
        auto* effects = dynamic_cast<CVerticalLayoutUI*>(wrapper.GetItemAt(1));
        auto* page = dynamic_cast<CVerticalLayoutUI*>(wrapper.GetItemAt(2));
        if (!base || !effects || !page || wrapper.GetFixedHeight() || wrapper.GetInset().bottom ||
            page->GetFixedHeight() || page->GetChildPadding() < 0 || page->GetCount() < 2 ||
            page->GetCount() > 32 || page->GetParent() != &wrapper || page->GetManager() != &manager_ ||
            !dynamic_cast<CTabLayoutUI*>(page->GetItemAt(1))) return nullptr;
        for (auto* layer : {base, effects}) {
            if (layer->IsFloat() || layer->GetCover() || !layer->GetCount() ||
                _tcscmp(layer->GetItemAt(0)->GetClass(), DUI_CTR_CONTROL)) return nullptr;
        }
        for (int i = 1; i < page->GetCount(); ++i) {
            auto* body = page->GetItemAt(i);
            if (body->IsFloat() || body->GetPadding().top < 0 || body->GetPadding().bottom < 0)
                return nullptr;
        }
        auto* row = dynamic_cast<ComponentTitle*>(page->GetItemAt(0));
        if (!row || row->anonymous || row->textOnly || row->GetPadding().bottom < 0 ||
            row->GetParent() != page || row->GetManager() != &manager_) return nullptr;
        return MatchComponent(*page, *row, found, mirror, ComponentLayout::Foreground);
    }

    CContainerUI* MatchLayer(CVerticalLayoutUI& root, CContainerUI& header, Sources& found, bool mirror) const {
        const auto caption = manager_.GetCaptionRect();
        if (!dialogClose_.IsEmpty() || !dialogMinimize_.IsEmpty() || !pageCloseNames_.empty() ||
            caption.left || caption.top || caption.right || caption.bottom < header.GetFixedHeight() ||
            !FullPagePart(root) || root.GetFixedWidth() || root.GetCount() < 2 ||
            !FullPagePart(header) || header.GetFixedWidth() || header.GetFixedHeight() <= 0 ||
            header.GetInset().bottom || header.GetName() != _T("title_layout") || header.GetCount() != 3)
            return nullptr;
        auto* background = dynamic_cast<ActionGap*>(header.GetItemAt(1));
        auto* row = dynamic_cast<LayerActions*>(header.GetItemAt(2));
        if (!dynamic_cast<LayerBox*>(&header) || !header.IsAutoDestroy() ||
            !background || !background->Plain() || !row || !row->IsVisible() || row->IsFloat() ||
            !row->IsAutoDestroy() || !row->IsMouseChildEnabled() || row->GetCover() ||
            row->GetChildAlign() != DT_LEFT || row->GetChildPadding() || row->GetSepWidth() ||
            row->GetHorizontalScrollBar() || row->GetVerticalScrollBar() ||
            row->GetFixedWidth() || row->GetMinWidth() || row->GetFixedHeight() ||
            row->GetMaxWidth() != background->GetMaxWidth() || row->GetCount() > 5) return nullptr;
        auto* label = row->Caption() ? row->Caption() : dynamic_cast<LayerText*>(header.GetItemAt(0));
        if (!label || !label->GetName().IsEmpty() || label->GetShortcut() || label->IsFloat() ||
            label->IsFocused() || label->GetCover() || label->GetControlFlags() ||
            label->GetTag() || label->IsShowHtml() || label->IsMultiLine() ||
            label->GetMinWidth() || label->GetMaxWidth() != background->GetMaxWidth() ||
            label->GetManager() != &manager_ || row->GetParent() != &header ||
            (row->Caption() && row->Spacer() != header.GetItemAt(0))) return nullptr;
        const auto margin = label->GetPadding();
        if (margin.left || margin.top || margin.right || margin.bottom) return nullptr;
        const auto pad = row->GetPadding(), inset = row->SkinInset();
        if (pad.left || pad.right || pad.top || pad.bottom || inset.left < 0 || inset.right < 0 ||
            inset.top < 0 || inset.bottom < 0 ||
            static_cast<long long>(inset.top) + inset.bottom >= header.GetFixedHeight() ||
            2LL * Light::ButtonWidth + (mirror ? inset.left : inset.right) +
                (label->IsVisible() ? label->CLabelUI::GetFixedWidth() : 0) > manager_.GetClientSize().cx)
            return nullptr;
        int part = 0;
        for (int i = 0; i < row->GetCount(); ++i) {
            auto* item = row->GetItemAt(i);
            if (dynamic_cast<Light*>(item)) continue;
            if (!part) {
                if (row->Caption() && item != label) return nullptr;
                auto* space = row->Caption() ? row->Spacer() : dynamic_cast<ActionGap*>(item);
                if (!space || !space->Plain() || space->GetFixedWidth()) return nullptr;
            } else {
                auto* source = dynamic_cast<Command*>(item);
                const auto role = part == 1 ? Minimize : Close;
                if (part > 2 || !source || CaptionRole(source->GetName()) != role || source->IsFloat() ||
                    source->IsFocused() || source->GetShortcut() || source->GetCover()) return nullptr;
                found[role] = source;
            }
            ++part;
        }
        return part == 3 && found[Close]->CButtonUI::IsVisible() ? row : nullptr;
    }

    CContainerUI* Match(Sources& found, bool& mirror) const {
        const HWND window = manager_.GetPaintWindow();
        if (!window || (GetWindowLongPtr(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) return nullptr;
        mirror = (GetWindowLongPtr(window, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
        if (confirmDialogTitle_) return MatchConfirmedTitle(found, mirror);
        if (auto* tabs = dynamic_cast<CTabLayoutUI*>(manager_.GetRoot()))
            return MatchTabTitle(*tabs, found);
        auto* root = dynamic_cast<CVerticalLayoutUI*>(manager_.GetRoot());
        if (auto* split = dynamic_cast<CHorizontalLayoutUI*>(manager_.GetRoot())) {
            // A single, unconstrained wrapper can host a full-width notice.
            // Never take over just one pane after a sidebar appears.
            auto* column = split->GetCount() == 1 ? dynamic_cast<CVerticalLayoutUI*>(split->GetItemAt(0)) : nullptr;
            if (column && column->GetCount() && dynamic_cast<ComponentTitle*>(column->GetItemAt(0))) {
                if (!FullPagePart(*split) || split->GetFixedWidth() || split->GetSepWidth() ||
                    column->GetFixedWidth() || column->GetFixedHeight()) return nullptr;
                root = column;
            } else {
                if (auto* pageRow = MatchHorizontalPages(*split, found)) return pageRow;
                if (split->GetCount() == 2 && dynamic_cast<CHorizontalLayoutUI*>(split->GetItemAt(0)))
                    return MatchPanes(*split, found, mirror);
                return MatchSplit(*split, found, mirror);
            }
        }
        // A single content column or a verified foreground title only.
        if (!root) {
            auto* wrapper = dynamic_cast<CContainerUI*>(manager_.GetRoot());
            if (!wrapper || _tcscmp(wrapper->GetClass(), DUI_CTR_CONTAINER) ||
                !FullPagePart(*wrapper) || wrapper->GetFixedWidth()) return nullptr;
            if (wrapper->GetCount() == 3 && dynamic_cast<CVerticalLayoutUI*>(wrapper->GetItemAt(2)))
                return MatchForeground(*wrapper, found, mirror);
            if (!wrapper->GetCount() || wrapper->GetCount() > 32) return nullptr;
            root = dynamic_cast<CVerticalLayoutUI*>(wrapper->GetItemAt(0));
            if (!root || !root->GetCount() || root->GetFixedHeight()) return nullptr;
            if (wrapper->GetCount() == 1) {
                if (!dynamic_cast<ComponentTitle*>(root->GetItemAt(0))) return nullptr;
            } else {
                // Only the base owns this caption. Never act through a visible child page.
                if (!FullPagePart(*root) || root->GetFixedWidth() || root->GetCount() < 2 ||
                    manager_.GetCaptionRect().bottom <= 0 ||
                    !dynamic_cast<CHorizontalLayoutUI*>(root->GetItemAt(0))) return nullptr;
                for (int i = 1; i < wrapper->GetCount(); ++i) {
                    auto* page = dynamic_cast<ChildPage*>(wrapper->GetItemAt(i));
                    if (!page || page->IsVisible()) return nullptr;
                }
            }
        }
        if (root->GetChildAlign() == DT_CENTER && root->GetCount() == 3) {
            auto* row = dynamic_cast<ComponentTitle*>(root->GetItemAt(1));
            return row ? MatchComponent(*root, *row, found, mirror, ComponentLayout::StripNotice) : nullptr;
        }
        if (!root->GetCount() || root->GetHorizontalScrollBar() ||
            root->GetChildAlign() != DT_LEFT || root->IsFloat()) return nullptr;
        if (auto* page = dynamic_cast<InsetPage*>(root->GetItemAt(0)))
            if (dynamic_cast<NavigationTitle*>(page->GetItemAt(0)))
                return MatchNavigation(*root, *page, found, mirror);
        if (auto* tabs = dynamic_cast<CTabLayoutUI*>(root->GetItemAt(0)))
            return dialogClose_.IsEmpty() ? MatchComponentTabs(*root, *tabs, found, mirror)
                                          : MatchNoticeTitle(*root, *tabs, found);
        auto* row = dynamic_cast<CHorizontalLayoutUI*>(root->GetItemAt(0));
        if (!row) {
            auto* block = dynamic_cast<CVerticalLayoutUI*>(root->GetItemAt(0));
            if (block && block->GetCount() == 2)
                if (auto* first = dynamic_cast<ComponentTitle*>(block->GetItemAt(0)))
                    return MatchTwoRows(*root, *block, *first, found, mirror);
            auto* header = dynamic_cast<CContainerUI*>(root->GetItemAt(0));
            if (header && !_tcscmp(header->GetClass(), DUI_CTR_CONTAINER))
                return MatchLayer(*root, *header, found, mirror);
            if (root->GetCount() > 1 && !root->GetFixedWidth()) return MatchPageTitle(*root, found, mirror);
            return MatchCloseSlot(*root, found, mirror);
        }
        if (auto* component = dynamic_cast<ComponentTitle*>(row))
            return MatchComponent(*root, *component, found, mirror);
        if (auto* inner = dynamic_cast<ComponentTitle*>(row->GetItemAt(0))) {
            if (row->GetCount() != 1 || !FullPagePart(*row) || row->GetFixedWidth() ||
                row->GetSepWidth() || row->GetInset().bottom || inner->GetPadding().bottom ||
                row->GetFixedHeight() != inner->GetFixedHeight()) return nullptr;
            return MatchComponent(*root, *inner, found, mirror);
        }
        if (auto* floating = dynamic_cast<FloatingTitle*>(row)) return MatchFloatingTitle(*root, *floating, found);
        if (auto* solo = dynamic_cast<SoloTitle*>(row)) return MatchSolo(*root, *solo, found);
        auto* spaced = dynamic_cast<SpacedDialogRow*>(row);
        if (spaced && spaced->PaddedPair()) {
            if (!FullPagePart(*root) || root->GetCount() < 2 || !dialogMinimize_.IsEmpty() ||
                !pageCloseNames_.empty() || root->GetFixedWidth() != manager_.GetInitSize().cx ||
                manager_.GetCaptionRect().bottom < row->GetFixedHeight() || row->GetSepWidth()) return nullptr;
            return DialogRow(*root, *row, found);
        }
        if (row->GetFixedWidth()) return MatchFixedHeader(*root, *row, found);
        // The upstream default is a sentinel. A constrained row may be a
        // center panel even when it is the first child of the root.
        static const int defaultLimit = CHorizontalLayoutUI().GetMaxWidth();
        if (root->GetInset().left != root->GetInset().right || root->GetVerticalScrollBar() ||
            !root->IsMouseChildEnabled() || root->GetCover() || !row->IsVisible() ||
            !row->IsAutoDestroy() || row->GetMinWidth() || row->GetMaxWidth() != defaultLimit ||
            row->GetFixedHeight() <= 0 || row->GetChildAlign() != DT_LEFT ||
            row->GetHorizontalScrollBar() || row->GetVerticalScrollBar() || row->IsFloat() ||
            row->GetPadding().left || !row->IsMouseChildEnabled() || row->GetCover()) return nullptr;
        if (!dynamic_cast<ColumnTitle*>(row) && (mirror ? row->GetInset().right : row->GetInset().left))
            return nullptr;
        if (row->GetCount() == 1 && dynamic_cast<CloseSlot*>(row->GetItemAt(0))) {
            if (root->GetCount() < 2 || manager_.GetCaptionRect().bottom <= 0 ||
                row->GetPadding().right || row->GetInset().left || row->GetInset().right ||
                !dialogMinimize_.IsEmpty()) return nullptr;
            auto* slot = VerifyCloseSlot(*row, found, mirror, true);
            if (!slot || (!dialogClose_.IsEmpty() && !DeclaredClose(*found[Close]))) return nullptr;
            return slot;
        }
        auto* fragment = row->GetCount() == 1 ? dynamic_cast<FragmentTitle*>(row->GetItemAt(0)) : nullptr;
        if (fragment) {
            if (root->GetCount() < 2 || !FragmentCommands(*row, *fragment, found)) return nullptr;
            row = fragment;
        } else if (!Inspect(*row, found, 0)) return nullptr;
        if (!found[Close] || (found[Restore] && !found[Maximize])) return nullptr;
        if (!dialogClose_.IsEmpty() && (found[Close]->GetName() != dialogClose_ ||
            (!dialogMinimize_.IsEmpty() && (!found[Minimize] || found[Minimize]->GetName() != dialogMinimize_))))
            return nullptr;
        if (mirror) {
            // WS_EX_LAYOUTRTL mirrors the client area. The last logical child
            // reaches the physical left edge only when the last flexible sibling
            // can take the remainder that DuiLib assigns to it.
            bool fills = HasFlexibleSibling(*row);
            if (!fills && !dialogClose_.IsEmpty() && row->GetCount() >= 3) {
                auto* gap = dynamic_cast<DialogGap*>(row->GetItemAt(dynamic_cast<Light*>(row->GetItemAt(0)) ? 1 : 0));
                fills = gap && gap->CanFill(*row, *found[Close]);
            }
            if (row->GetPadding().right || (!fills && !FlexibleCaption(*row, found))) return nullptr;
        }
        if (found[Restore] && found[Restore]->CButtonUI::IsVisible() &&
            found[Maximize]->CButtonUI::IsVisible()) return nullptr;
        return row;
    }

    bool Current(CContainerUI* row, const Sources& sources, bool mirror) const {
        if (!row || row_ != row) return false;
        if (dynamic_cast<SoloTitle*>(row) && (row->GetCount() != (mirror ? 3 : 2) ||
            (mirror && !dynamic_cast<MirrorSpace*>(row->GetItemAt(0))))) return false;
        int index = 0;
        for (unsigned i = 0; i < None; ++i) {
            if (!sources[i] && !lights_[i]) continue;
            if (!lights_[i] || !sources[i] || lights_[i]->Source() != sources[i] ||
                row->GetItemAt(mirror ? row->GetCount() - 1 - index : index) != lights_[i] ||
                lights_[i]->IsFloat() || lights_[i]->GetFixedWidth() <= 0) return false;
            ++index;
        }
        return true;
    }

    // On a flow change the physical leading edge belongs to the other
    // pane. Move the same controls without dropping any command connection.
    bool MoveAcrossPanes(PaneTitle& target, const Sources& sources, bool mirror) {
        auto* old = dynamic_cast<PaneTitle*>(row_);
        if (!old || old == &target || !Current(old, sources, !mirror)) return false;
        if (auto* page = SharedPage()) page->Adapt(false);
        old->Adapt(false);
        for (int i = 0; i < None; ++i) {
            auto* light = lights_[i];
            light->CancelPress();
            if (old->Remove(light, true)) {
                if (target.AddAt(light, mirror ? target.GetCount()-i : i)) continue;
                light->Disconnect();
                light->Delete();
            }
            // Refresh releases all remaining items in the old row. Clean
            // up only the ones already inserted in the new parent here.
            for (int j = 0; j < i; ++j) {
                auto* moved = lights_[j];
                moved->Disconnect();
                target.Remove(moved);
            }
            return false;
        }
        old->OnDestroy -= MakeDelegate(this, &Title::RowDestroyed);
        row_ = &target;
        row_->OnDestroy += MakeDelegate(this, &Title::RowDestroyed);
        target.Adapt(true, mirror);
        return Current(row_, sources, mirror);
    }

    bool MoveToEdge(CContainerUI* row, const Sources& sources, bool mirror) {
        if (auto* pane = dynamic_cast<PaneTitle*>(row))
            return MoveAcrossPanes(*pane, sources, mirror);
        auto* title = dynamic_cast<ColumnTitle*>(row);
        if (!Current(row, sources, !mirror)) return false;
        auto* page = row->GetParent();
        if (!title && !ModalShade::ForRow(row) && !dynamic_cast<FullDialogRow*>(row) && !dynamic_cast<SpacedDialogRow*>(row) &&
            !confirmDialogTitle_ && !dynamic_cast<CTabLayoutUI*>(manager_.GetRoot()) &&
            (!page || !dynamic_cast<CTabLayoutUI*>(page->GetParent()))) return false;
        // Reorder the same controls inside their original parent. Keeping
        // the source connections avoids enabling the old commands mid-change.
        for (auto it = lights_.rbegin(); it != lights_.rend(); ++it) {
            if (!*it) continue;
            (*it)->CancelPress();
            if (!row->SetItemIndex(*it, mirror ? row->GetCount() - 1 : 0)) return false;
        }
        if (title) title->Adapt(true, mirror);
        return Current(row, sources, mirror);
    }

    InsetPage* SharedPage() const {
        if (!row_ || (!dynamic_cast<ComponentTitle*>(row_) && !dynamic_cast<NavigationTitle*>(row_) &&
                      !dynamic_cast<PaneTitle*>(row_)))
            return nullptr;
        return dynamic_cast<InsetPage*>(row_->GetParent());
    }

    void Release() {
        auto* split = dynamic_cast<CloseSlot*>(row_) ?
            dynamic_cast<CHorizontalLayoutUI*>(manager_.GetRoot()) : nullptr;
        if (flowing_) flowing_->Leave();
        auto* layoutParent = (dynamic_cast<BannerGap*>(row_) || dynamic_cast<FullDialogRow*>(row_) || dynamic_cast<SpacedDialogRow*>(row_) || dynamic_cast<CloseSlot*>(row_))
            ? row_->GetParent() : nullptr;
        if (auto* solo = dynamic_cast<SoloTitle*>(row_)) {
            layoutParent = solo->GetParent();
            solo->ClearSpace();
        }
        if (auto* layer = dynamic_cast<LayerActions*>(row_)) layer->RestoreLabel();
        if (auto* title = dynamic_cast<ColumnTitle*>(row_)) title->Adapt(false);
        if (auto* page = SharedPage()) page->Adapt(false);
        if (row_) row_->OnDestroy -= MakeDelegate(this, &Title::RowDestroyed);
        for (auto* light : lights_) {
            if (!light) continue;
            light->Disconnect();
            if (row_) row_->Remove(light);
        }
        row_ = nullptr;
        if (split) split->NeedUpdate();
        if (layoutParent) layoutParent->NeedUpdate();
        if (dynamic_cast<PageCloseRow*>(layoutParent)) layoutParent->NeedParentUpdate();
    }

    bool Install(CContainerUI& row, const Sources& sources, bool mirror) {
        std::array<Light*, None> added{};
        int index = 0;
        for (unsigned i = 0; i < None; ++i) {
            if (!sources[i]) continue;
            std::unique_ptr<Light> button(new Light(static_cast<Role>(i)));
            if (dynamic_cast<BannerGap*>(&row)) button->SetFixedHeight(Light::ButtonWidth);
            const int slot = mirror ? row.GetCount() - index : index;
            if (sources[i]->Mounted() || !row.AddAt(button.get(), slot)) {
                for (auto* prior : added) if (prior) row.Remove(prior);
                return false;
            }
            added[i] = button.release();
            ++index;
            if (row.GetItemAt(slot) != added[i] || added[i]->GetManager() != &manager_ ||
                added[i]->GetParent() != &row) {
                for (auto* prior : added) if (prior) row.Remove(prior);
                return false;
            }
        }
        if (mirror && dynamic_cast<SoloTitle*>(&row)) {
            std::unique_ptr<MirrorSpace> space(new MirrorSpace);
            if (!row.AddAt(space.get(), 0)) {
                row.Remove(added[Close]);
                return false;
            }
            space.release();
        }
        if (auto* layer = dynamic_cast<LayerActions*>(&row)) {
            if (!layer->SyncLabel()) {
                for (auto* prior : added) if (prior) row.Remove(prior);
                return false;
            }
        }
        row_ = &row;
        row_->OnDestroy += MakeDelegate(this, &Title::RowDestroyed);
        for (unsigned i = 0; i < None; ++i)
            if (added[i]) added[i]->Connect(*this, *sources[i], lights_[i]);
        if (auto* title = dynamic_cast<ColumnTitle*>(&row)) title->Adapt(true, mirror);
        const bool floating = dynamic_cast<FloatingTitle*>(&row) != nullptr;
        if (floating || dynamic_cast<FullDialogRow*>(&row)) {
            if (auto* label = dynamic_cast<FlowLabel*>(row.GetItemAt(mirror ? 0 : 1)))
                label->Join(flowing_, floating);
            row.NeedParentUpdate();
        }
        if (dynamic_cast<BannerGap*>(&row) || dynamic_cast<SpacedDialogRow*>(&row) || dynamic_cast<CloseSlot*>(&row) ||
            dynamic_cast<SoloTitle*>(&row)) row.NeedParentUpdate();
        if (auto* pageRow = dynamic_cast<PageCloseRow*>(row.GetParent())) pageRow->NeedParentUpdate();
        if (mirror && dynamic_cast<CloseSlot*>(&row))
            if (auto* root = dynamic_cast<CHorizontalLayoutUI*>(manager_.GetRoot())) root->NeedUpdate();
        return true;
    }

public:
    explicit Title(CPaintManagerUI& manager, LPCTSTR dialogClose = _T(""), LPCTSTR dialogMinimize = _T(""),
                   std::initializer_list<LPCTSTR> alternatePageCloses = {}, ConfirmDialogTitle confirm = nullptr)
        : manager_(manager), dialogClose_(dialogClose ? dialogClose : _T("")),
          dialogMinimize_(dialogMinimize ? dialogMinimize : _T("")), confirmDialogTitle_(confirm) {
        for (auto* name : alternatePageCloses)
            if (name && *name) pageCloseNames_.emplace_back(name);
        manager_.AddMessageFilter(this);
        Refresh();
    }
    Title(const Title&) = delete;
    Title& operator=(const Title&) = delete;
    ~Title() {
        manager_.RemoveMessageFilter(this);
        Release();
    }
    bool Refresh() {
        if (busy_) return false;
        busy_ = true;
        Sources sources{};
        bool mirror = false;
        auto* row = Match(sources, mirror);
        if (row && row == row_) {
            auto* layer = dynamic_cast<LayerActions*>(row);
            if (layer && !layer->LabelReady()) {
                for (auto* light : lights_) if (light) light->CancelPress();
                if (!layer->SyncLabel()) row = nullptr;
            }
        }
        if (!Current(row, sources, mirror) && !MoveToEdge(row, sources, mirror)) {
            Release();
            if (row) Install(*row, sources, mirror);
        } else {
            for (auto* light : lights_) if (light) light->Sync();
        }
        // A tall header can extend below the drag band. Keep the lamp in
        // the original button's vertical layout slot without its side margins.
        if (dynamic_cast<FullDialogRow*>(row_) && lights_[Close]) {
            auto* key = lights_[Close];
            auto* button = key->Source();
            const auto top = button->GetPadding().top;
            if (key->GetFixedHeight() != button->GetFixedHeight()) key->SetFixedHeight(button->GetFixedHeight());
            if (key->GetPadding().top != top) key->SetPadding({0, top, 0, 0});
        }
        // A skin may detach and reinsert the same title before the next
        // paint. Its lamps are still connected, but the page inset reset.
        if (auto* page = SharedPage()) page->Adapt(page->GetItemAt(0) == row_, mirror);
        busy_ = false;
        return row_ != nullptr;
    }
    LRESULT MessageHandler(UINT msg, WPARAM value, LPARAM next, bool&) override {
        // The manager releases capture synchronously after filtering mouse-up.
        // Exempt that one release, never a transfer or a later gesture.
        if (msg == WM_ACTIVATE) ::InvalidateRect(manager_.GetPaintWindow(), nullptr, FALSE);
        const bool normalRelease = releasingMouse_ && !next;
        if (msg == WM_LBUTTONUP)
            releasingMouse_ = ::GetCapture() == manager_.GetPaintWindow();
        else if (msg == WM_CAPTURECHANGED || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK)
            releasingMouse_ = false;
        // Hide/show and modal disable/enable can both complete before mouse-up.
        // SetWindowPos can change visibility without WM_SHOWWINDOW.
        // The host may consume the position change before WM_MOVE or WM_SIZE.
        const auto pos = msg == WM_WINDOWPOSCHANGED ? reinterpret_cast<const WINDOWPOS*>(next) : nullptr;
        constexpr UINT stationary = SWP_NOMOVE | SWP_NOSIZE;
        if (msg == WM_CANCELMODE || msg == WM_KILLFOCUS || (msg == WM_CAPTURECHANGED && !normalRelease) ||
            msg == WM_ENTERMENULOOP || msg == WM_ENTERSIZEMOVE ||
            ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && value == VK_ESCAPE) ||
            (msg == WM_ACTIVATE && LOWORD(value) == WA_INACTIVE) || (msg == WM_ACTIVATEAPP && !value) ||
            msg == WM_ENABLE || msg == WM_SHOWWINDOW || msg == WM_SIZE ||
            msg == WM_THEMECHANGED || msg == WM_DPICHANGED ||
            styler::TitleDisplayChanged(msg) || msg == WM_SYSCOLORCHANGE || msg == WM_SETTINGCHANGE ||
            (pos && ((pos->flags & stationary) != stationary || (pos->flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW)))))
            for (auto* light : lights_) if (light) light->CancelPress();
        if ((msg == WM_PAINT && manager_.IsUpdateNeeded()) || msg == WM_STYLECHANGED) Refresh();
        return 0;
    }
};
// A skin can change the command names or switch pages before WM_PAINT.
// Recheck the same title and role bindings without mutating the tree from
// the button callback. Refresh will perform any needed layout change.
inline bool Light::StillCurrent() const {
    if (!owner_ || owner_->busy_ || !slot_ || *slot_ != this || !owner_->row_) return false;
    Title::Sources found{};
    bool mirror = false;
    auto* row = owner_->Match(found, mirror);
    if (auto* layer = dynamic_cast<LayerActions*>(row))
        if (!layer->LabelReady()) return false;
    if (auto* page = owner_->SharedPage())
        if (!page->Ready(mirror)) return false;
    return !ModalShade::Blocks(row) && owner_->Current(row, found, mirror);
}
} // namespace WindowChangerDui
