#include <windows.h>
#include <memory>
#include "native-caption-access.h"
#define WINDOWCHANGER_DWM_IMPLEMENTATION
#include "host-dwm-route.h"
#include "native-caption-frame.h"
#include "native-zoom-menu.h"

bool LocalTkCaption(HWND root, HWND child, bool install) noexcept;

// Explicit integration for a toolkit with an existing full-width layout.
// No process discovery, painting, mouse coordinates or child positioning.
namespace {
constexpr UINT_PTR slot = 1;
constexpr DWORD closeLight = 1, minimizeLight = 2, maximizeLight = 4;
constexpr UINT flags = SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
struct Title {
    HWND child{}, row{};
    NativeCaptionFrame frame;
    styler::DwmCaption dwm;
    styler::InitialZoomMenu initialMenu;
    styler::SystemZoomMenu zoomMenu;
    winrt::com_ptr<IAccessible> hidden;
};
using Owner = std::shared_ptr<Title>;

LRESULT CALLBACK WindowProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR) noexcept;
Owner Find(HWND window) noexcept {
    DWORD_PTR data{};
    if (!window || GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId() ||
        !GetWindowSubclass(window, WindowProc, slot, &data))
        return {};
    return *reinterpret_cast<Owner *>(data);
}
void Release(HWND window, const Owner &owner, bool restore) noexcept {
    DWORD_PTR data{};
    if (!GetWindowSubclass(window, WindowProc, slot, &data) || *reinterpret_cast<Owner *>(data) != owner ||
        !RemoveWindowSubclass(window, WindowProc, slot))
        return;
    delete reinterpret_cast<Owner *>(data);
    if (restore)
        owner->dwm.Update(window, false);
    else
        owner->dwm.Forget(window);
    if (restore && owner->frame.retiredDialogFrame) {
        owner->frame.Restore(window);
        if (IsWindow(window))
            SetWindowPos(window, nullptr, 0, 0, 0, 0, flags);
    }
}
LRESULT CALLBACK WindowProc(HWND window, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) noexcept {
    auto owner = *reinterpret_cast<Owner *>(data);
    if (msg == WM_NCDESTROY) {
        Release(window, owner, false);
    } else if (msg == WM_STYLECHANGING && w == WPARAM(GWL_STYLE) && l) {
        return NativeCaptionFrame::AfterStyle(window, w, l, WindowProc, id, data,
                                              [&](STYLESTRUCT &style) { owner->frame.GuardRefresh(style); });
    } else if (msg == WM_GETMINMAXINFO && l) {
        return owner->frame.AfterLimits(window, w, l, WindowProc, id, data);
    } else if (msg == WM_STYLECHANGED && w == WPARAM(GWL_STYLE)) {
        owner->dwm.Update(window, owner->frame.retiredDialogFrame);
    } else if (owner->frame.retiredDialogFrame) {
        if (styler::DwmCaption::RefreshMessage(msg)) {
            const auto result = DefSubclassProc(window, msg, w, l);
            if (Find(window) == owner)
                owner->dwm.Refresh(window, owner->frame.retiredDialogFrame);
            return result;
        }
        if (msg == WM_ENTERMENULOOP || msg == WM_INITMENU || msg == WM_INITMENUPOPUP || msg == WM_EXITMENULOOP)
            owner->zoomMenu.Observe(window, msg, w);
        LRESULT retiredReply{};
        if (styler::caption_input::RetiredMessage(window, msg, w, l, retiredReply))
            return retiredReply;
        if (msg == WM_NCHITTEST) {
            const auto hit = DefSubclassProc(window, msg, w, l);
            return styler::DwmCaption::RetiredHit(window, w, l, hit) && Find(window) == owner &&
                           owner->frame.retiredDialogFrame
                       ? HTCAPTION
                       : hit;
        }
        if (msg == WM_GETOBJECT && LONG(l) == OBJID_TITLEBAR) {
            if (const auto result = styler::HiddenCaption::Reply(w, owner->hidden))
                return result;
        }
    }
    return DefSubclassProc(window, msg, w, l);
}
UINT Command(DWORD light, bool zoomed) noexcept {
    if (light == closeLight)
        return SC_CLOSE;
    if (light == minimizeLight)
        return SC_MINIMIZE;
    if (light == maximizeLight)
        return zoomed ? SC_RESTORE : SC_MAXIMIZE;
    return 0;
}
bool Allowed(HWND window, UINT command, const Owner &lease) noexcept {
    if (lease)
        return lease->initialMenu.Enabled(window, command);
    auto menu = GetSystemMenu(window, FALSE);
    return menu && !(GetMenuState(menu, command, MF_BYCOMMAND) & (MF_GRAYED | MF_DISABLED));
}
DWORD Read(HWND window, HWND child, int *height, int *border) noexcept {
    if (!child || !window || GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId() ||
        GetWindowThreadProcessId(child, nullptr) != GetCurrentThreadId() || GetParent(child) != window ||
        GetMenu(window))
        return 0;
    auto lease = Find(window);
    auto style = DWORD(GetWindowLongW(window, GWL_STYLE)), ex = DWORD(GetWindowLongW(window, GWL_EXSTYLE));
    if (lease && (lease->child != child || !lease->frame.retiredDialogFrame))
        return 0;
    if ((style & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) != DWORD((lease ? WS_BORDER : WS_CAPTION) | WS_SYSMENU) ||
        (ex & (WS_EX_CONTEXTHELP | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT)) ||
        !GetSystemMenu(window, FALSE))
        return 0;
    if (height && border) {
        auto dpi = GetDpiForWindow(window);
        RECT full{}, plain{};
        if (!dpi || !AdjustWindowRectExForDpi(&full, style | WS_CAPTION, FALSE, ex, dpi) ||
            !AdjustWindowRectExForDpi(&plain, style & ~WS_DLGFRAME, FALSE, ex, dpi))
            return 0;
        *height = GetSystemMetricsForDpi(ex & WS_EX_TOOLWINDOW ? SM_CYSMCAPTION : SM_CYCAPTION, dpi);
        *border = full.right - plain.right;
        if (*border < 0 || *border != full.bottom - plain.bottom || *height <= 0)
            return 0;
    }
    DWORD lights = closeLight;
    if (!(ex & WS_EX_TOOLWINDOW)) {
        if (style & WS_MINIMIZEBOX)
            lights |= minimizeLight;
        if (style & WS_MAXIMIZEBOX)
            lights |= maximizeLight;
    }
    const bool zoomed = IsZoomed(window) != FALSE;
    for (DWORD role : {closeLight, minimizeLight, maximizeLight})
        if ((lights & role) && Allowed(window, Command(role, zoomed), lease))
            lights |= (role << 8);
    return lights | (zoomed ? 0x10000 : 0);
}
} // namespace

#define HOST_API extern "C" __declspec(dllexport)
HOST_API HRESULT WINAPI CaptionGetWindowAttribute(HWND w, DWORD attribute, PVOID value, DWORD size) noexcept {
    return styler::presentation::GetAttribute(w, attribute, value, size);
}
HOST_API HRESULT WINAPI CaptionExtendFrame(HWND w, const MARGINS *margins) noexcept {
    return styler::presentation::ExtendFrame(w, margins);
}
HOST_API HRESULT WINAPI CaptionSetWindowAttribute(HWND w, DWORD attribute, LPCVOID value, DWORD size) noexcept {
    return styler::presentation::SetAttribute(w, attribute, value, size);
}
HOST_API BOOL WINAPI CaptionDefWindowProc(HWND window, UINT message, WPARAM w, LPARAM l, LRESULT *result) noexcept {
    return styler::presentation::Dispatch(window, message, w, l, result);
}
HOST_API DWORD CaptionRead(HWND w, HWND child, int *height, int *border) noexcept {
    return Read(w, child, height, border);
}
HOST_API BOOL CaptionMount(HWND w, HWND child, HWND row) noexcept {
    if (!Read(w, child, nullptr, nullptr) || !row || GetParent(row) != child ||
        GetWindowThreadProcessId(row, nullptr) != GetCurrentThreadId())
        return FALSE;
    if (auto live = Find(w))
        return live->row == row;
    try {
        auto owner = std::make_shared<Title>();
        owner->child = child;
        owner->row = row;
        owner->initialMenu.Capture(w);
        auto token = std::make_unique<Owner>(owner);
        if (!SetWindowSubclass(w, WindowProc, slot, reinterpret_cast<DWORD_PTR>(token.get())))
            return FALSE;
        token.release();
        if (owner->frame.RetireProxy(w) && owner->frame.retiredDialogFrame && Find(w) == owner) {
            owner->dwm.Update(w, true);
            if (Find(w) == owner && SetWindowPos(w, nullptr, 0, 0, 0, 0, flags) && Find(w) == owner)
                return TRUE;
        }
        Release(w, owner, true);
    } catch (...) {
    }
    return FALSE;
}
HOST_API void CaptionReturn(HWND w, HWND child, HWND row) noexcept {
    if (auto live = Find(w); live && live->child == child && live->row == row)
        Release(w, live, true);
}
HOST_API BOOL CaptionAction(HWND w, HWND child, HWND row, DWORD role, DWORD snapshot) noexcept {
    auto live = Find(w);
    if (!live || live->row != row || live->child != child || GetParent(row) != child || !IsWindowEnabled(w) ||
        !IsWindowVisible(w) || !IsWindowVisible(row) || IsIconic(w))
        return FALSE;
    auto state = Read(w, child, nullptr, nullptr);
    if (!state || state != snapshot)
        return FALSE;
    if (role == 8 || role == 16) {
        ReleaseCapture();
        if (Find(w) != live)
            return FALSE;
        SendMessageW(w, role == 8 ? WM_NCLBUTTONDOWN : WM_NCRBUTTONUP, HTCAPTION, GetMessagePos());
        return TRUE;
    }
    auto command = Command(role, (state & 0x10000) != 0);
    if (!command || !(state & (role << 8)))
        return FALSE;
    SendMessageW(w, WM_SYSCOMMAND, command, 0);
    return TRUE;
}

// Keep all Win32 calls that may run Tk callbacks inside Tcl evaluation.
// Calling SendMessage from a Python foreign-function call bypasses
// _tkinter's saved interpreter/thread state during a modal loop.
namespace {
struct Interp;
struct Obj;
using TclProc = int(__cdecl *)(void *, Interp *, int, Obj *const *);
struct Tcl86 {
    void *(__cdecl *create)(Interp *, const char *, TclProc, void *, void(__cdecl *)(void *)){};
    int(__cdecl *integer)(Interp *, Obj *, long long *){};
    Obj *(__cdecl *number)(long long){};
    Obj *(__cdecl *list)(int, Obj *const *){};
    void(__cdecl *result)(Interp *, Obj *){};
    template <class T> static T Symbol(HMODULE lib, const char *name) noexcept {
        auto symbol = GetProcAddress(lib, name);
        T typed{};
        static_assert(sizeof(typed) == sizeof(symbol));
        memcpy(&typed, &symbol, sizeof(symbol));
        return typed;
    }
    Tcl86() noexcept {
        // Only use the toolkit already loaded by this interpreter.
        auto module = GetModuleHandleW(L"tcl86t.dll");
        auto plain = GetModuleHandleW(L"tcl86.dll");
        // Never use the object allocator of another loaded interpreter.
        if (module && plain && module != plain)
            return;
        if (!module)
            module = plain;
        if (!module)
            return;
        create = Symbol<decltype(create)>(module, "Tcl_CreateObjCommand");
        integer = Symbol<decltype(integer)>(module, "Tcl_GetWideIntFromObj");
        number = Symbol<decltype(number)>(module, "Tcl_NewWideIntObj");
        list = Symbol<decltype(list)>(module, "Tcl_NewListObj");
        result = Symbol<decltype(result)>(module, "Tcl_SetObjResult");
    }
};
int __cdecl Dispatch(void *data, Interp *interp, int argc, Obj *const *argv) noexcept {
    const auto &t = *static_cast<Tcl86 *>(data);
    long long values[6]{};
    if (argc < 4 || argc > 7)
        return 1;
    for (int i = 1; i < argc; ++i)
        if (t.integer(interp, argv[i], &values[i - 1]))
            return 1;
    auto hwnd = [](long long v) { return reinterpret_cast<HWND>(static_cast<UINT_PTR>(v)); };
    HWND w = hwnd(values[1]), child = hwnd(values[2]), row = hwnd(values[3]);
    if ((values[0] == 4 || values[0] == 5) && argc == 4) {
        t.result(interp, t.number(LocalTkCaption(w, child, values[0] == 4)));
    } else if (values[0] == 0 && argc == 4) {
        int height{}, border{};
        const DWORD state = CaptionRead(w, child, &height, &border);
        Obj *items[] = {t.number(state), t.number(height), t.number(border)};
        t.result(interp, t.list(3, items));
    } else if (values[0] == 1 && argc == 5) {
        t.result(interp, t.number(CaptionMount(w, child, row)));
    } else if (values[0] == 2 && argc == 5) {
        CaptionReturn(w, child, row);
    } else if (values[0] == 3 && argc == 7) {
        t.result(interp, t.number(CaptionAction(w, child, row, DWORD(values[4]), DWORD(values[5]))));
    } else
        return 1;
    return 0;
}
} // namespace

HOST_API int Tkcaptionhost_Init(Interp *interp) noexcept {
    static Tcl86 t;
    if (!t.create || !t.integer || !t.number || !t.list || !t.result)
        return 1;
    return t.create(interp, "::windowChangerCaptionV1", Dispatch, &t, nullptr) ? 0 : 1;
}
