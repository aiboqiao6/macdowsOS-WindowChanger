#pragma once
// Include after NIM Duilib's UIlib.h.
#include <utility>

namespace WindowChangerNim { namespace detail {

// The SDK submits a layered DIB as-is even when USER32 mirrors the client.
// Opt in only for the stock box/label/button GDI+ skins. Reflect the renderer's
// destination rectangles, including damage and clips, once per draw operation.
// Never flip glyphs or images, change layout allocations, or remap input.
class LayeredSurface final : public ui::RenderContext_GdiPlus {
    using Gdi = ui::RenderContext_GdiPlus;
    using Rect = ui::UiRect;
    HWND window_;
    bool rtl_ = false;
    int width_ = 0;
    Rect Surface(const Rect& r) const {
        return rtl_ ? Rect(width_ - r.right, r.top, width_ - r.left, r.bottom) : r;
    }
    ui::CPoint Origin(ui::CPoint p) const {
        if (rtl_) p.x = -p.x;
        return p;
    }
public:
    explicit LayeredSurface(HWND window) : window_(window) {}
    bool Resize(int width, int height, bool flip) override {
        // Window::Paint calls Resize after arranging the tree, before alpha
        // repair. A direction change needs one complete paint on the same DIB.
        bool next = (::GetWindowLongPtrW(window_, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
        bool changed = next != rtl_;
        rtl_ = next;
        width_ = width;
        return Gdi::Resize(width, height, flip) || changed;
    }
    void ClearAlpha(const Rect& r, int a) override { Gdi::ClearAlpha(Surface(r), a); }
    void RestoreAlpha(const Rect& r, const Rect& margin, int a) override {
        auto pad = margin;
        if (rtl_) std::swap(pad.left, pad.right);
        Gdi::RestoreAlpha(Surface(r), pad, a);
    }
    ui::CPoint OffsetWindowOrg(ui::CPoint p) override { return Origin(Gdi::OffsetWindowOrg(Origin(p))); }
    ui::CPoint SetWindowOrg(ui::CPoint p) override { return Origin(Gdi::SetWindowOrg(Origin(p))); }
    ui::CPoint GetWindowOrg() const override { return Origin(Gdi::GetWindowOrg()); }
    void SetClip(const Rect& r) override { Gdi::SetClip(Surface(r)); }
    void SetRoundClip(const Rect& r, int w, int h) override { Gdi::SetRoundClip(Surface(r), w, h); }
    using Gdi::DrawColor;
    // The SDK's named-color overload delegates to the virtual DWORD overload.
    void DrawColor(const Rect& r, DWORD color, BYTE fade) override {
        Gdi::DrawColor(Surface(r), color, fade);
    }
    void DrawText(const Rect& r, const std::wstring& text, DWORD color, const std::wstring& font,
                  UINT style, BYTE fade, bool limit) override {
        Gdi::DrawText(Surface(r), text, color, font, style, fade, limit);
    }
    void DrawImage(const Rect& paint, HBITMAP image, bool alpha, const Rect& dest, const Rect& src,
                   const Rect& corners, BYTE fade, bool tileX, bool tileY) override {
        Gdi::DrawImage(Surface(paint), image, alpha, Surface(dest), src, corners, fade, tileX, tileY);
    }
    bool AlphaBlend(int x, int y, int w, int h, HDC src, int sx, int sy, int sw, int sh, BYTE fade) override {
        return Gdi::AlphaBlend(rtl_ ? width_ - x - w : x, y, w, h, src, sx, sy, sw, sh, fade);
    }
    using Gdi::DrawLine;
    void DrawLine(const Rect& r, int size, DWORD color) override {
        auto line = Surface(r);
        if (rtl_) {
            // Lines have inclusive endpoints, unlike fill rectangles.
            std::swap(line.left, line.right);
            --line.left;
            --line.right;
        }
        Gdi::DrawLine(line, size, color);
    }
    void DrawRect(const Rect& r, int size, DWORD color) override {
        Gdi::DrawRect(Surface(r), size, color);
    }
    void DrawRoundRect(const Rect& r, const ui::CSize& round, int size, DWORD color) override {
        Gdi::DrawRoundRect(Surface(r), round, size, color);
    }
};

}} // namespace WindowChangerNim::detail
