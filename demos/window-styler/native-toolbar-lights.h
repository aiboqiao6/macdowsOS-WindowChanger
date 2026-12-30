#pragma once
#include "win32-mdi-title.h"

namespace styler {
// Dedicated caption toolbars only. The host owns the row and the commands.
// The toolbar owns layout and hit testing. Image lists remain caller-owned.
class NativeToolbarLights {
    // Regular, hot, pressed and unavailable. The toolbar chooses its own
    // current state, including keyboard and capture cancellation.
    using Lists = std::array<HIMAGELIST, 4>;
    Lists images{};
    HWND root{}, toolbar{};
    const UINT diameter;
    UINT dpi{};
    int side{};
    bool active{};
    static constexpr UINT messages[]{TB_SETIMAGELIST, TB_SETHOTIMAGELIST,
                                     TB_SETPRESSEDIMAGELIST, TB_SETDISABLEDIMAGELIST};
    static void Release(Lists &lists) {
        for (auto &image : lists) if (image) {
            ImageList_Destroy(image);
            image = nullptr;
        }
    }
    HIMAGELIST Make(UINT scale, bool focused, unsigned state, int extent) const {
        auto list = ImageList_Create(extent, extent, ILC_COLOR32, 3, 0);
        if (!list) return nullptr;
        for (unsigned i = 0; i < 3; ++i) {
            const light::Face face{i, state != 3, focused, state == 1, state == 2};
            auto dot = win32_mdi::DotInSlot((std::min)(scale, UINT(extent * 8)), 0, extent, extent, 0, &face);
            const bool ok = dot && ImageList_Add(list, dot, nullptr) >= 0;
            if (dot) DeleteObject(dot);
            if (!ok) { ImageList_Destroy(list); return nullptr; }
        }
        return list;
    }
    bool Paint(UINT scale, bool focused, int extent) {
        if (!IsWindow(toolbar) || extent <= 0) return false;
        if (scale == dpi && side == extent && active == focused &&
            HIMAGELIST(SendMessageW(toolbar, TB_GETIMAGELIST, 0, 0)) == images[0] &&
            HIMAGELIST(SendMessageW(toolbar, TB_GETDISABLEDIMAGELIST, 0, 0)) == images[3]) return true;
        Lists next{};
        for (unsigned i = 0; i < next.size(); ++i)
            if (!(next[i] = Make(scale, focused, i, extent))) { Release(next); return false; }
        for (unsigned i = 0; i < next.size(); ++i)
            SendMessageW(toolbar, messages[i], 0, LPARAM(next[i]));
        images.swap(next);
        Release(next);
        dpi = scale;
        side = extent;
        active = focused;
        InvalidateRect(toolbar, nullptr, FALSE);
        return true;
    }
    static LRESULT CALLBACK Activation(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
        auto &self = *reinterpret_cast<NativeToolbarLights *>(ref);
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(w, Activation, id);
            self.root = self.toolbar = nullptr;
        } else if (msg == WM_ACTIVATE && self.dpi) {
            self.Paint(self.dpi, LOWORD(wp) != WA_INACTIVE, self.side);
        }
        return DefSubclassProc(w, msg, wp, lp);
    }
  public:
    explicit NativeToolbarLights(UINT imageDip = 14) : diameter(imageDip) {}
    NativeToolbarLights(const NativeToolbarLights &) = delete;
    NativeToolbarLights &operator=(const NativeToolbarLights &) = delete;
    ~NativeToolbarLights() { Clear(); }
    void Clear() {
        if (root) RemoveWindowSubclass(root, Activation, UINT_PTR(this));
        if (IsWindow(toolbar) && images[0] &&
            HIMAGELIST(SendMessageW(toolbar, TB_GETIMAGELIST, 0, 0)) == images[0])
            for (auto message : messages) SendMessageW(toolbar, message, 0, 0);
        root = toolbar = nullptr;
        Release(images);
        dpi = 0;
    }
    bool Install(HWND bar, UINT scale, int available = 0) {
        if (!bar || !scale) return false;
        auto frame = GetAncestor(bar, GA_ROOT);
        if (toolbar != bar || root != frame) {
            Clear();
            if (!SetWindowSubclass(frame, Activation, UINT_PTR(this), DWORD_PTR(this))) return false;
            root = frame;
            toolbar = bar;
        }
        const int preferred = MulDiv(diameter, scale, 96);
        return Paint(scale, GetForegroundWindow() == root, available > 0 ? (std::min)(preferred, available) : preferred);
    }
    void Layout(HWND bar, UINT first, int height, int slot = 0) const {
        if (!bar || !dpi || height <= 0)
            return;
        const int width = slot > 0 ? slot : win32_mdi::LampWidth(dpi);
        SendMessageW(bar, TB_SETPADDING, 0, 0);
        SendMessageW(bar, TB_SETBUTTONSIZE, 0, MAKELPARAM(width, height));
        TBBUTTONINFOW info{sizeof(info), TBIF_SIZE};
        info.cx = WORD(width);
        for (UINT i = 0; i < 3; ++i)
            SendMessageW(bar, TB_SETBUTTONINFOW, first + i, LPARAM(&info));
        SendMessageW(bar, TB_AUTOSIZE, 0, 0);
    }
};
} // namespace styler
