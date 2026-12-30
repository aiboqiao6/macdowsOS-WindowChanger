#pragma once
// DuiLib and NIM share the same 12 DIP face. Keep the drawing backends
// separate so layered NIM windows retain their premultiplied alpha.
namespace WindowChangerDuiFeedback {
struct Face {
    DWORD original;
    bool enabled, hot, down;
    HWND window;
    DWORD Color() const {
        if (!enabled) return 0xff969696;
        const DWORD c = window && GetAncestor(window, GA_ROOT) != GetForegroundWindow() ? 0xffb5b5b5 : original;
        return !down ? c : 0xff000000 | ((c & 0xfcfcfc) >> 2) * 3;
    }
    template<class Draw>
    void Symbol(int x, int y, int r, Draw draw) const {
        if (!enabled || !(hot || down) || !r) return;
        int d = original == 0xffff5f57 ? r : 0;
        draw(x-r, y-d, x+r, y+d);
        if (original != 0xffffbd2e) draw(x+d, y-r, x-d, y+r);
    }
};
}
