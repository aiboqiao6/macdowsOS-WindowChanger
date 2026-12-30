#pragma once
#include "native-toolbar-lights.h"

#if defined(_M_X64)
#include <atlbase.h>
#include <atlwin.h>
#include <oleacc.h>

// The x64 WUI Unibar ABI publishes the ATL message map as each part's
// child ID. Use MSVC RTTI for the sibling interfaces, never assume offsets
// between them. A TForm has a separate ATL window implementation.
namespace wui::unibar {
class Part {
  public:
    virtual ~Part() = default;
};
class Bar {
  public:
    virtual ~Bar() = default;
};
class XuiToolbar {
  public:
    virtual ~XuiToolbar() = default;
};
} // namespace wui::unibar
namespace xui {
class TControl {
  public:
    virtual ~TControl() = default;
};
class TButton {
  public:
    virtual ~TButton() = default;
};
class TForm {
  public:
    virtual ~TForm() = default;
    class TFormImpl;
};
class TForm::TFormImpl : public ATL::CWindowImpl<TFormImpl, ATL::CWindow, ATL::CWinTraits<0x6cf0000, 0x40100>> {
  public:
    TForm *owner;
};
} // namespace xui

namespace styler {
class XuiCaption {
    using Part = wui::unibar::Part;
    using Bar = wui::unibar::Bar;
    using Action = void (*)(xui::TButton *);
    using Order = void (*)(Bar *, Part **, unsigned);
    static constexpr UINT first = 0xefa0;
    struct Parts {
        Bar *bar{};
        Part *items[8]{};
        HWND host{};
        xui::TButton *buttons[3]{};
        Action action{};
        Order order{};
        UINT enabled{};
        static ATL::CMessageMap *Map(HWND h) {
            if (GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId())
                return nullptr;
            const auto id = GetWindowLongPtrW(h, GWLP_ID);
            return id > 65535 ? reinterpret_cast<ATL::CMessageMap *>(id) : nullptr;
        }
        bool Read(HWND row) {
            auto mod = GetModuleHandleW(L"vmwarewui.dll");
            if (!mod || !row || (GetWindowLongW(row, GWL_EXSTYLE) & WS_EX_LAYOUTRTL))
                return false;
            auto handle =
                reinterpret_cast<HWND (*)(void *)>(GetProcAddress(mod, "?GetHandle@TForm@xui@@QEAAPEAUHWND__@@XZ"));
            auto acc = reinterpret_cast<IAccessible *(*)(void *)>(
                GetProcAddress(mod, "?GetAccInterface@TForm@xui@@QEAAPEAUIAccessible@@XZ"));
            auto child = reinterpret_cast<xui::TControl *(*)(void *, int)>(
                GetProcAddress(mod, "?GetChildFromID@TForm@xui@@QEAAPEAVTControl@2@H@Z"));
            action = reinterpret_cast<Action>(GetProcAddress(mod, "?DoAction@TButton@xui@@UEAAXXZ"));
            order =
                reinterpret_cast<Order>(GetProcAddress(mod, "?ReorderParts@Bar@unibar@wui@@QEAAXPEAPEAVPart@23@I@Z"));
            if (!handle || !acc || !child || !action || !order)
                return false;
            bar = dynamic_cast<Bar *>(Map(row));
            if (!bar)
                return false;
            // Pin, selector, menu, command strip, tabs, dropdown, overflow,
            // caption. Unknown roles must not inherit the caption commands.
            constexpr long counts[]{2, 2, 0, 38, 0, 0, 3, 5};
            unsigned n = 0;
            for (auto h = GetWindow(row, GW_CHILD); h; h = GetWindow(h, GW_HWNDNEXT)) {
                if (n >= 8)
                    return false;
                wchar_t cls[64]{};
                if (!GetClassNameW(h, cls, ARRAYSIZE(cls)))
                    return false;
                if (counts[n] && wcscmp(cls, L"xui::TForm"))
                    return false;
                if ((n == 2 || n == 5) && wcscmp(cls, L"wui.unibar.Toolbar"))
                    return false;
                auto map = Map(h);
                if (!map)
                    return false;
                if (!counts[n])
                    items[n] = dynamic_cast<Part *>(map);
                else {
                    auto impl = dynamic_cast<xui::TForm::TFormImpl *>(map);
                    if (!impl || impl->m_hWnd != h)
                        return false;
                    auto toolbarForm = impl->owner;
                    if (!toolbarForm || !dynamic_cast<wui::unibar::XuiToolbar *>(toolbarForm) ||
                        handle(toolbarForm) != h)
                        return false;
                    items[n] = dynamic_cast<Part *>(toolbarForm);
                    auto tree = acc(toolbarForm);
                    long count{};
                    if (!tree || FAILED(tree->get_accChildCount(&count)) || count != counts[n])
                        return false;
                    if (n == 7) {
                        host = h;
                        if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_LAYOUTRTL)
                            return false;
                        // Child 2 is a collapsed slot. Keep its state intact.
                        constexpr int ids[]{5, 3, 4};
                        for (unsigned i = 0; i < 3; ++i) {
                            buttons[i] = dynamic_cast<xui::TButton *>(child(toolbarForm, ids[i]));
                            VARIANT id{}, state{};
                            id.vt = VT_I4;
                            id.lVal = ids[i];
                            if (!buttons[i] || FAILED(tree->get_accState(id, &state)))
                                return false;
                            bool valid = state.vt == VT_I4;
                            if (valid && !(state.lVal & (STATE_SYSTEM_UNAVAILABLE | STATE_SYSTEM_INVISIBLE)))
                                enabled |= 1u << i;
                            VariantClear(&state);
                            if (!valid)
                                return false;
                        }
                    }
                }
                if (!items[n++])
                    return false;
            }
            return n == 8;
        }
        bool Match(HWND row) {
            // A child ID is not necessarily a message map on other ABIs.
            __try {
                return Read(row);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }
        void Leading() {
            std::rotate(items, items + 7, items + 8);
            order(bar, items, 8);
        }
    };
    HWND root{}, form{}, strip{};
    NativeToolbarLights lamps;
    bool busy{}, arrange{};
    COLORREF surface{};
    void Palette() {
        auto mod = GetModuleHandleW(L"vmwarewui.dll");
        auto color = reinterpret_cast<const void *>(GetProcAddress(mod, "?CommandBarTop@Palette@wui@@3VWColor@2@A"));
        auto convert =
            reinterpret_cast<COLORREF (*)(const void *)>(GetProcAddress(mod, "?ToCOLORREF@WColor@wui@@QEBAKXZ"));
        surface = color && convert ? convert(color) : GetSysColor(COLOR_BTNFACE);
    }
    void Layout() {
        RECT client{};
        if (GetClientRect(form, &client))
            lamps.Layout(strip, first, client.bottom);
    }
    bool Full() const {
        return !(GetWindowLongW(root, GWL_STYLE) & WS_CAPTION);
    }
    bool Icons() {
        return lamps.Install(strip, GetDpiForWindow(form));
    }
    void Clear() {
        form = strip = nullptr;
        lamps.Clear();
    }
    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref) {
        auto &self = *reinterpret_cast<XuiCaption *>(ref);
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(h, Proc, id);
            self.Clear();
        } else if (self.strip) {
            if (msg == WM_SHOWWINDOW && w)
                self.arrange = true;
            // WUI commits its own order as it enters fullscreen. Resume
            // after that handoff, before painting the newly visible form.
            if (self.arrange && !self.busy && (msg == WM_PAINT || msg == WM_PRINTCLIENT)) {
                self.arrange = false;
                self.busy = true;
                Parts p;
                if (p.Match(GetParent(h)) && p.host == h)
                    p.Leading();
                self.busy = false;
            }
            if (msg == WM_COMMAND && reinterpret_cast<HWND>(l) == self.strip) {
                unsigned index = LOWORD(w) - first;
                Parts p;
                if (index < 3 && !self.busy && self.Full() && IsWindowVisible(h) && IsWindowEnabled(h) &&
                    !IsIconic(self.root) && p.Match(GetParent(h)) && p.host == h && (p.enabled & (1u << index)))
                    p.action(p.buttons[index]); // may destroy the entire frame
                return 0;
            }
            // Retire the entire virtual button surface, including its input
            // and accessibility provider. The native toolbar owns all hits.
            if (msg == WM_GETOBJECT || (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) ||
                (msg >= WM_KEYFIRST && msg <= WM_KEYLAST) || msg == WM_POINTERDOWN || msg == WM_POINTERUP ||
                msg == WM_POINTERUPDATE || msg == WM_CONTEXTMENU)
                return DefWindowProcW(h, msg, w, l);
            if (msg == WM_PRINT)
                return DefWindowProcW(h, msg, w, l);
            if (msg == WM_ERASEBKGND || msg == WM_PAINT || msg == WM_PRINTCLIENT) {
                PAINTSTRUCT paint{};
                auto dc = msg == WM_PAINT ? BeginPaint(h, &paint) : reinterpret_cast<HDC>(w);
                RECT client{};
                GetClientRect(h, &client);
                auto old = SetDCBrushColor(dc, self.surface);
                FillRect(dc, &client, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
                SetDCBrushColor(dc, old);
                if (msg == WM_PAINT)
                    EndPaint(h, &paint);
                return msg == WM_ERASEBKGND ? TRUE : 0;
            }
            if (msg == WM_SIZE || msg == WM_DPICHANGED_AFTERPARENT || msg == WM_THEMECHANGED ||
                win32_mdi::TitlePaletteChanged(msg, w)) {
                self.Palette();
                self.Icons();
                self.Layout();
            }
        }
        return DefSubclassProc(h, msg, w, l);
    }
    void Restore(bool destroy) {
        if (!form)
            return;
        auto h = form;
        auto child = strip;
        RemoveWindowSubclass(h, Proc, 1);
        strip = nullptr;
        if (child)
            DestroyWindow(child);
        Clear();
        Parts p;
        if (!destroy && p.Match(GetParent(h)) && p.host == h) {
            p.order(p.bar, p.items, 8);
            InvalidateRect(h, nullptr, FALSE);
        }
    }
    void Apply(HWND frame) {
        root = frame;
        if (!Full())
            return Restore(false);
        Parts p;
        if (form) {
            if (!p.Match(GetParent(form)) || p.host != form)
                return Restore(false);
            Palette();
            for (unsigned i = 0; i < 3; ++i)
                SendMessageW(strip, TB_ENABLEBUTTON, first + i, !!(p.enabled & (1u << i)));
            return;
        }
        if (!GetModuleHandleW(L"vmwarewui.dll"))
            return;
        for (auto band = GetWindow(root, GW_CHILD); band; band = GetWindow(band, GW_HWNDNEXT)) {
            auto row = FindWindowExW(band, nullptr, L"wui.unibar.Bar", nullptr);
            if (!row)
                continue;
            p = {};
            if (!p.Match(row) || GetWindow(p.host, GW_CHILD))
                continue;
            if (!SetWindowSubclass(p.host, Proc, 1, reinterpret_cast<DWORD_PTR>(this)))
                return;
            form = p.host;
            Palette();
            // CCS_TOP + TB_AUTOSIZE use the host's client layout. No screen
            // geometry, hit-test offsets or independently placed window.
            strip = CreateWindowExW(WS_EX_NOPARENTNOTIFY, TOOLBARCLASSNAMEW, nullptr,
                                    WS_CHILD | CCS_TOP | CCS_NODIVIDER | TBSTYLE_FLAT | TBSTYLE_TRANSPARENT, 0, 0, 0, 0,
                                    form, nullptr, nullptr, nullptr);
            if (!strip)
                return Restore(false);
            SendMessageW(strip, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
            if (!Icons())
                return Restore(false);
            SendMessageW(strip, TB_SETMAXTEXTROWS, 0, 0);
            const auto labels =
                SendMessageW(strip, TB_ADDSTRINGW, 0, reinterpret_cast<LPARAM>(L"关闭\0最小化\0退出全屏\0"));
            TBBUTTON keys[3]{};
            for (int i = 0; i < 3; ++i) {
                keys[i].iBitmap = i;
                keys[i].idCommand = first + i;
                keys[i].fsState = p.enabled & (1u << i) ? TBSTATE_ENABLED : 0;
                keys[i].iString = labels < 0 ? -1 : labels + i;
            }
            if (!SendMessageW(strip, TB_ADDBUTTONS, 3, reinterpret_cast<LPARAM>(keys)))
                return Restore(false);
            arrange = true;
            Layout();
            ShowWindow(strip, SW_SHOWNOACTIVATE);
            InvalidateRect(form, nullptr, FALSE);
            return;
        }
    }

  public:
    void Refresh(HWND frame) {
        if (busy)
            return;
        busy = true;
        Apply(frame);
        busy = false;
    }
    void Stop(bool destroy) {
        busy = true;
        Restore(destroy);
    }
};
} // namespace styler
#else
namespace styler {
struct XuiCaption {
    void Refresh(HWND) {}
    void Stop(bool) {}
};
} // namespace styler
#endif
