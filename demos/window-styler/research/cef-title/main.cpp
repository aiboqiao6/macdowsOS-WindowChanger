#include <windows.h>
#include "include/cef_version.h"
#if __has_include("include/cef_api_hash.h")
#include "include/cef_api_hash.h"
#endif
#include "include/capi/cef_app_capi.h"
#if CHROME_VERSION_MAJOR == 85
#include "include/capi/views/cef_browser_view_capi.h"
#include "include/capi/cef_client_capi.h"
#endif
#include "include/capi/views/cef_window_delegate_capi.h"
#include "include/capi/views/cef_button_delegate_capi.h"
#include "../../cef-views-title.h"
#include "../../adapter-api.h"
#include <utility>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace {
using namespace styler::cefviews;
struct Api {
    decltype(&cef_string_userfree_utf16_free) freeText{};
    decltype(&cef_api_hash) hash{};
    decltype(&cef_initialize) init{};
    decltype(&cef_execute_process) process{};
    decltype(&cef_do_message_loop_work) work{};
    decltype(&cef_shutdown) stop{};
    decltype(&cef_window_create_top_level) window{};
    decltype(&cef_panel_create) panel{};
    decltype(&cef_image_create) image{};
    decltype(&cef_label_button_create) label{};
    HMODULE dll{};
    bool Load(bool renamed) {
        dll = LoadLibraryExW(renamed ? L"ViewsRuntime.dll" : L"libcef.dll", nullptr,
                             LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dll) { std::printf("load error %lu\n", GetLastError()); return false; }
#define BIND(field, name) if (!(field = reinterpret_cast<decltype(field)>(GetProcAddress(dll, #name)))) return false
        BIND(hash, cef_api_hash);
        BIND(freeText, cef_string_userfree_utf16_free);
        if (std::strcmp(hash(0), CEF_API_HASH_PLATFORM) || std::strcmp(hash(1), CEF_API_HASH_UNIVERSAL)) return false;
        BIND(init, cef_initialize);
        BIND(process, cef_execute_process);
        BIND(work, cef_do_message_loop_work);
        BIND(stop, cef_shutdown);
        BIND(window, cef_window_create_top_level);
        BIND(panel, cef_panel_create);
        BIND(image, cef_image_create);
        BIND(label, cef_label_button_create);
#undef BIND
        return true;
    }
} api;

unsigned checks = 0;
void Check(bool ok, const char* name) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) TerminateProcess(GetCurrentProcess(), 2);
    ++checks;
}
cef_string_t Text(const wchar_t* s) {
    return {reinterpret_cast<char16*>(const_cast<wchar_t*>(s)), std::wcslen(s), nullptr};
}
// Bounded message dispatch for this external test only.
void Pump(unsigned milliseconds = 80) {
    auto until = GetTickCount64() + milliseconds;
    do {
        api.work();
        Sleep(2);
    } while (GetTickCount64() < until);
}
struct Window;
using RefBase = decltype(cef_view_t::base);
template<class T> struct Delegate {
    T data{};
    std::atomic<unsigned> refs{1};
    Window* owner;
    static Delegate& Object(RefBase* self) { return *reinterpret_cast<Delegate*>(self); }
    static Window& Get(T* self) { return *reinterpret_cast<Delegate*>(self)->owner; }
    static void CEF_CALLBACK Add(RefBase* self) { ++Object(self).refs; }
    static int CEF_CALLBACK Drop(RefBase* self) { return --Object(self).refs == 0; }
    static int CEF_CALLBACK Single(RefBase* self) { return Object(self).refs == 1; }
    static int CEF_CALLBACK Live(RefBase* self) { return Object(self).refs != 0; }
    template<class Base> static void InitReferenceChecks(Base& base) {
        base.has_one_ref = Single;
        if constexpr (requires { base.has_at_least_one_ref; }) base.has_at_least_one_ref = Live;
    }
    explicit Delegate(Window* window) : owner(window) {
        auto& base = *reinterpret_cast<RefBase*>(&data);
        base.size = sizeof(data);
        base.add_ref = Add;
        base.release = Drop;
        InitReferenceChecks(base);
    }
    T* PassRef() { ++refs; return &data; }
};
using Windows = Delegate<cef_window_delegate_t>;
using Buttons = Delegate<cef_button_delegate_t>;

struct Window {
    Windows windows{this};
    Buttons buttons{this};
    cef_window_t* frame{};
    cef_panel_t* row{};
    cef_panel_t* controls{};
    cef_panel_t* toggles{};
    cef_panel_t* body{};
    cef_label_button_t* menu{};
    cef_label_button_t* tab{};
    cef_label_button_t* help{};
    Title title{};
    Policy policy{};
    Binding<Window> binding{*this};
    WindowEvents<Window> events{*this, binding};
    unsigned transitions{}, themeEvents{};
    bool edge = true, leased{}, accept = true, closed{}, child{}, permitClose{}, mirrored{};
    int titleInset{};
    unsigned takes{}, business{}, closeRequests{};
    std::array<unsigned, 4> actions{};

    static int CEF_CALLBACK Yes(cef_window_delegate_t*, cef_window_t* w) { Release(w); return 1; }
    static int CEF_CALLBACK CanClose(cef_window_delegate_t* self, cef_window_t* w) {
        auto& host = Windows::Get(self);
        ++host.closeRequests;
        if (host.permitClose) { host.events.Stop(); host.binding.Detach(); }
        Release(w);
        return host.permitClose;
    }
    static void CEF_CALLBACK Destroy(cef_window_delegate_t* self, cef_window_t* w) {
        auto& host = Windows::Get(self);
        host.closed = true;
        Release(w);
        Release(std::exchange(host.frame, nullptr));
    }
    static void CEF_CALLBACK Press(cef_button_delegate_t* self, cef_button_t* button) {
        auto& host = Buttons::Get(self);
        if (Same(&button->base, &host.help->base.base) || Same(&button->base, &host.menu->base.base) ||
            Same(&button->base, &host.tab->base.base)) ++host.business;
        else if (!host.binding.Invoke(button) && !host.leased) {
            for (unsigned i = 0; i < host.title.originals.size(); ++i) {
                auto* key = host.title.originals[i];
                if (key && Same(&key->base, &button->base) && host.policy.original[i].visible &&
                    host.policy.original[i].enabled) host.Dispatch(static_cast<Command>(i), key);
            }
        }
        Release(button);
    }
    static cef_box_layout_t* Layout(cef_panel_t* panel, bool horizontal) {
        cef_box_layout_settings_t settings{};
        settings.horizontal = horizontal;
        settings.cross_axis_alignment = CEF_CROSS_AXIS_ALIGNMENT_STRETCH;
        auto* box = panel->set_to_box_layout(panel, &settings);
        if (!box) std::exit(3);
        return box;
    }
    static void Add(cef_panel_t* parent, cef_view_t* view) {
        parent->add_child_view(parent, Pass(view));
    }
    template<class Factory> cef_label_button_t* Label(Factory create, const cef_string_t& text) {
        if constexpr (requires { create(buttons.PassRef(), &text); })
            return create(buttons.PassRef(), &text);
        else
            return create(buttons.PassRef(), &text, 0);
    }
    cef_label_button_t* Button(const wchar_t* name, cef_panel_t* parent = nullptr) {
        auto text = Text(name);
        auto* item = Label(api.label, text);
        if (!item) std::exit(4);
        if (parent) Add(parent, &item->base.base);
        return item;
    }
    cef_image_t* CreateImage() { return api.image(); }
    static constexpr const wchar_t* names[]{L"Close", L"Minimize", L"Maximize", L"Restore"};
    cef_string_t CommandLabel(Command command) const { return Text(names[unsigned(command)]); }
    void Create(HWND owner, bool rtl, bool minimizeOnly = false) {
        mirrored = rtl;
        child = owner != nullptr;
        windows.data.is_frameless = Yes;
        windows.data.can_resize = Yes;
        windows.data.can_minimize = Yes;
        windows.data.can_maximize = Yes;
        windows.data.can_close = CanClose;
        windows.data.on_window_destroyed = Destroy;
        buttons.data.on_button_pressed = Press;
        frame = api.window(windows.PassRef());
        Check(frame && frame->get_window_handle(frame), "native Views window created");
        if (owner) {
            SetWindowLongPtrW(Hwnd(), GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
            Check(GetWindow(Hwnd(), GW_OWNER) == owner, "independent owned window");
        }
        auto* root = &frame->base;
        row = api.panel(nullptr);
        controls = api.panel(nullptr);
        body = api.panel(nullptr);
        Check(row && controls && body, "original native panels");
        auto* column = Layout(root, false);
        auto* strip = Layout(row, true);
        Release(Layout(controls, true));
        Add(root, &row->base);
        Add(root, &body->base);
        column->set_flex_for_view(column, Pass(&body->base), 1);
        Release(column);
        menu = Button(L"Menu", row);
        tab = Button(L"Document", row);
        help = Button(L"Help", row);
        strip->set_flex_for_view(strip, Pass(&tab->base.base), 1);
        Release(strip);
        Add(row, &controls->base);
        title.row = row;
        title.controls = controls;
        policy.mirrored = mirrored;
        const unsigned first = minimizeOnly ? 1u : 0u;
        for (unsigned i = first; i < (child ? first + 1 : 4u); ++i) {
            if (i == 2) {
                toggles = api.panel(nullptr);
                Release(Layout(toggles, true));
                Add(controls, &toggles->base);
            }
            title.groups[i] = toggles;
            auto* key = Button(names[i], toggles ? toggles : controls);
            title.originals[i] = &key->base;
            policy.original[i] = {i != 3, true};
            if (i == 3) key->base.base.set_visible(&key->base.base, 0);
        }
        for (unsigned i = first; i < (child ? first + 1 : 3u); ++i) {
            title.lights[i] = Button(L"");
        }
        const cef_size_t size = child ? cef_size_t{410, 180} : cef_size_t{660, 330};
        frame->center_window(frame, &size);
        root->layout(root);
    }
    HWND Hwnd() const { return frame->get_window_handle(frame); }
    bool OwnsTitle(Title const& t, Policy const& state) const {
        return edge && t.row == row && t.controls == title.controls && t.originals == title.originals && t.groups == title.groups &&
               state.mirrored == mirrored && Parent(&row->base, &frame->base) && (t.controls == row || Parent(&controls->base, row));
    }
    bool SetTitleInset(Title const& t, int dip) {
        if (t.row != row || !Parent(&tab->base.base, row)) return false;
        if (titleInset == dip) return true;
        cef_box_layout_settings_t settings{};
        settings.horizontal = true;
        settings.cross_axis_alignment = CEF_CROSS_AXIS_ALIGNMENT_STRETCH;
        settings.inside_border_insets.left = settings.inside_border_insets.right = dip;
        auto* box = row->set_to_box_layout(row, &settings);
        if (!box) return false;
        box->set_flex_for_view(box, Pass(&tab->base.base), 1);
        Release(box);
        titleInset = dip;
        return true;
    }
    bool TakeInput(Title const&) { ++takes; return leased = accept; }
    bool InputMatches(Title const&) const { return leased; }
    void RestoreInput(Title const&) { leased = false; }
    bool Dispatch(Command command, cef_button_t* key) {
        const auto index = static_cast<unsigned>(command);
        if (key != title.originals[index]) return false;
        ++actions[index];
        switch (command) {
        case Command::Minimize: frame->minimize(frame); break;
        case Command::Maximize: frame->maximize(frame); break;
        case Command::Restore: frame->restore(frame); break;
        case Command::Close: frame->close(frame); break;
        }
        return true;
    }
    void TitleChanged(bool zoom, bool style) {
        if (!leased) return;
        if (style) ++themeEvents;
        if (child) { binding.Refresh(policy, style); return; }
        if (policy.original[3].visible != zoom) ++transitions;
        policy.original[2].visible = !zoom;
        policy.original[3].visible = zoom;
        binding.Refresh(policy, style);
    }
    bool Retired() const {
        for (auto* key : title.originals) {
            if (key && (key->base.is_visible(&key->base) || key->base.is_enabled(&key->base))) return false;
        }
        return true;
    }
    bool AtLeft(unsigned slot = 0) const {
        auto* red = &title.lights[slot]->base.base;
        auto a = row->base.get_bounds_in_screen(&row->base);
        auto b = red->get_bounds_in_screen(red);
        auto w = frame->base.base.get_bounds_in_screen(&frame->base.base);
        std::printf("window=%d strip=%d lamp%u=%d width=%d height=%d inset=%d\n",w.x,a.x,slot,b.x,b.width,b.height,titleInset);
        return b.width == 20 && b.height > 0 && a.x + 18 == b.x + b.width/2 && red->is_drawn(red);
    }
    // A single optional native paint sample, not an acceptance threshold.
    void Sample() const {
        RECT area{};
        GetClientRect(Hwnd(), &area);
        HDC dc = CreateCompatibleDC(nullptr);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = area.right;
        info.bmiHeader.biHeight = -area.bottom;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* bytes{};
        HBITMAP image = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bytes, nullptr, 0);
        auto previous = SelectObject(dc, image);
        if (bytes && PrintWindow(Hwnd(), dc, PW_CLIENTONLY | PW_RENDERFULLCONTENT)) {
            GdiFlush();
            unsigned counts[3]{};
            for (long i = 0; i < area.right * area.bottom; ++i) {
                auto pixel = static_cast<unsigned*>(bytes)[i] & 0xffffff;
                counts[0] += pixel == 0xff5f57;
                counts[1] += pixel == 0xffbd2e;
                counts[2] += pixel == 0x28c840;
            }
            std::printf("native paint red=%u yellow=%u green=%u\n", counts[0], counts[1], counts[2]);
        }
        SelectObject(dc, previous);
        DeleteObject(image);
        DeleteDC(dc);
    }
    // Observation and native input in the isolated fixture only.
    void Click(cef_label_button_t* label, bool changeSkin = false, bool cycle = false,
               void (*during)(Window&) = nullptr) {
        auto* v = &label->base.base;
        auto b = v->get_bounds_in_screen(v);
        POINT p{b.x + b.width/2, b.y + b.height/2};
        ScreenToClient(Hwnd(), &p);
        auto point = MAKELPARAM(p.x, p.y);
        SendMessageW(Hwnd(), WM_MOUSEMOVE, 0, point);
        SendMessageW(Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, point);
        if (during) during(*this);
        if (cycle) {
            constexpr UINT keep = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;
            Check(SetWindowPos(Hwnd(), nullptr, 0,0,0,0, keep | SWP_HIDEWINDOW) && !IsWindowVisible(Hwnd()) &&
                  SetWindowPos(Hwnd(), nullptr, 0,0,0,0, keep | SWP_SHOWWINDOW) && IsWindowVisible(Hwnd()),
                  "native visibility transition during press");
        }
        if (changeSkin) {
            SendMessageW(Hwnd(), WM_THEMECHANGED, 0, 0);
            // A modifier round trip is independent of the held mouse button.
            SendMessageW(Hwnd(), WM_KEYDOWN, VK_SHIFT, 1);
            SendMessageW(Hwnd(), WM_KEYUP, VK_SHIFT, LPARAM(0xc0000001));
        }
        SendMessageW(Hwnd(), WM_LBUTTONUP, 0, point);
        Pump();
    }
    void ReleaseTree() {
        events.Stop();
        binding.Detach();
        for (auto* lamp : title.lights) Release(lamp);
        for (auto* key : title.originals) Release(key);
        Release(menu); Release(tab); Release(help); Release(body); Release(toggles); Release(controls); Release(row);
    }
};
void NativeTest(bool explicitLoad, bool automatic, bool browserTest) {
    Window main;
    auto& delegate = main.windows.data;
    delegate.can_close = Window::CanClose;
    delegate.on_window_destroyed = Window::Destroy;
    delegate.can_minimize = delegate.can_maximize = delegate.can_resize = Window::Yes;
    auto* frame = main.frame = api.window(main.windows.PassRef());
    Check(frame && main.Hwnd(), "default Views top level");
    auto text = Text(L"Default frame");
    frame->set_title(frame, &text);
    const cef_size_t size{640, 380};
    frame->center_window(frame, &size);
    const auto hwnd = main.Hwnd();
    auto inspect = [&](const char* stage) {
        RECT bounds{};
        wchar_t cls[128]{}, child[128]{}, path[MAX_PATH]{};
        GetClassNameW(hwnd, cls, ARRAYSIZE(cls));
        GetClassNameW(GetWindow(hwnd, GW_CHILD), child, ARRAYSIZE(child));
        GetModuleFileNameW(HMODULE(GetClassLongPtrW(hwnd, GCLP_HMODULE)), path, ARRAYSIZE(path));
        GetWindowRect(hwnd, &bounds);
        WINDOWPOS pos{hwnd,nullptr,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED};
        NCCALCSIZE_PARAMS actual{{bounds,bounds,bounds},&pos};
        auto system = actual;
        SendMessageW(hwnd, WM_NCCALCSIZE, TRUE, LPARAM(&actual));
        DefWindowProcW(hwnd, WM_NCCALCSIZE, TRUE, LPARAM(&system));
        std::printf("frame=%s class=%ls child=%ls module=%ls style=%lx ex=%lx menu=%d top=%ld system=%ld equal=%d\n",
            stage, cls, child, std::wcsrchr(path,L'\\') ? std::wcsrchr(path,L'\\')+1 : path,GetWindowLongW(hwnd,GWL_STYLE),
            GetWindowLongW(hwnd,GWL_EXSTYLE), !!GetMenu(hwnd), actual.rgrc[0].top-bounds.top,
            system.rgrc[0].top-bounds.top, EqualRect(actual.rgrc,system.rgrc));
    };
#if CHROME_VERSION_MAJOR == 85
    static Delegate<cef_client_t> client(nullptr);
    cef_browser_view_t* view{};
    cef_browser_t* browser{};
    if (browserTest) {
        auto create = reinterpret_cast<decltype(&cef_browser_view_create)>(
            GetProcAddress(api.dll, "cef_browser_view_create"));
        cef_browser_settings_t settings{};
        settings.size = sizeof(settings);
        auto url = Text(L"data:text/html,%3Ctitle%3EOffline%3C/title%3E%3Cinput%20value=local%3E");
        view = create ? create(client.PassRef(), &url, &settings, nullptr, nullptr, nullptr) : nullptr;
        Check(view != nullptr, "create offline BrowserView");
        Window::Add(&frame->base, &view->base);
        frame->base.layout(&frame->base);
        browser = view->get_browser(view);
        Check(browser != nullptr, "browser hosted by top level");
    }
#else
    if (browserTest) std::exit(3);
#endif
    inspect("hidden");
    HMODULE dll{};
    if (explicitLoad) {
        dll = LoadLibraryExW(L"FrameTest.dll", nullptr, LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dll) std::printf("load error %lu\n", GetLastError());
        Check(dll != nullptr,"load requested native adapter");
    }
    HWND owner{};
    styler::AdapterAttachV1 attach{};
    if (dll) {
        attach = reinterpret_cast<styler::AdapterAttachV1>(GetProcAddress(dll, "_MacdowsTitleLayoutAttachV1@4"));
        if (!attach) attach = reinterpret_cast<styler::AdapterAttachV1>(GetProcAddress(dll, "MacdowsTitleLayoutAttachV1"));
        owner = CreateWindowW(L"STATIC", L"", 0,0,0,0,0,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        Check(attach && owner,"test adapter and owner");
    }
    auto bind = [&](HWND h) {
        styler::AdapterContextV1 ctx{};
        ctx.owner = owner;
        ctx.window = h;
        ctx.adapterId = 301;
        SetPropW(h, styler::RequestProperty, owner);
        SetPropW(h, styler::PendingShowProperty, owner);
        auto rc = attach(&ctx);
        RemovePropW(h, styler::PendingShowProperty);
        RemovePropW(h, styler::RequestProperty);
        return rc;
    };
    if (attach && browserTest) {
        auto extra = CreateWindowW(L"STATIC", L"", WS_CHILD, 0,0,0,0,hwnd,nullptr,GetModuleHandleW(nullptr),nullptr);
        Check(extra && bind(hwnd) == ERROR_NOT_SUPPORTED && !GetMenu(hwnd) && DestroyWindow(extra),
              "mixed native/browser content left untouched");
    }
    if (attach) Check(!bind(hwnd) && !IsWindowVisible(hwnd), "attach before first show");
    auto bar = GetMenu(hwnd);
    auto row = [&] {
        RECT red{};
        POINT edge{};
        return bar && GetMenu(hwnd) == bar && GetMenuItemCount(bar)==4 &&
            GetMenuItemID(bar,0)==0xefa0 && GetMenuItemID(bar,1)==0xefa1 && GetMenuItemID(bar,2)==0xefa2 &&
            (GetWindowLongW(hwnd,GWL_STYLE)&WS_CAPTION)==WS_BORDER && ClientToScreen(hwnd,&edge) &&
            GetMenuItemRect(hwnd,bar,0,&red) && red.left==edge.x && red.right>red.left;
    };
    auto dispatch = [](HWND target, HMENU menu, UINT id) {
        SendMessageW(target,WM_ENTERMENULOOP,0,0);
        SendMessageW(target,WM_MENUSELECT,MAKEWPARAM(id,MF_MOUSESELECT),LPARAM(menu));
        SendMessageW(target,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
        SendMessageW(target,WM_EXITMENULOOP,0,0);
        SendMessageW(target,WM_COMMAND,id,0);
        Pump();
    };
    auto command = [&](UINT id) { dispatch(hwnd, bar, id); };
    frame->show(frame);
    Pump();
#if CHROME_VERSION_MAJOR == 85
    auto loaded = [&] {
        for (int i = 0; i < 60 && (!browser->has_document(browser) || browser->is_loading(browser)); ++i)
            Pump(40);
        auto bounds = view->base.get_bounds(&view->base);
        std::printf("content document=%d loading=%d width=%d height=%d\n", browser->has_document(browser),
                    browser->is_loading(browser), bounds.width, bounds.height);
        return browser->has_document(browser) && !browser->is_loading(browser) &&
               Parent(&view->base, &frame->base) && bounds.width > 0 && bounds.height > 0;
    };
    if (view) {
        inspect("browser");
        for (auto child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            wchar_t cls[128]{};
            GetClassNameW(child, cls, ARRAYSIZE(cls));
            std::printf("direct child=%ls thread=%d module=%d style=%lx ex=%lx\n", cls,
                GetWindowThreadProcessId(child,nullptr)==GetCurrentThreadId(),
                GetClassLongPtrW(child,GCLP_HMODULE)==GetClassLongPtrW(hwnd,GCLP_HMODULE),
                GetWindowLongW(child,GWL_STYLE), GetWindowLongW(child,GWL_EXSTYLE));
        }
        Check(FindWindowExW(hwnd, nullptr, L"Chrome_RenderWidgetHostHWND", nullptr) &&
              loaded(), "offline page loaded in original view");
    }
#endif
    inspect("visible");
    if (automatic) {
        bar = GetMenu(hwnd);
        Check(GetPropW(hwnd,styler::AttachTimingProperty)==HANDLE(1) &&
              GetPropW(hwnd,styler::InlineProperty)==HANDLE(301) &&
              GetPropW(hwnd,styler::SynchronousStartupProperty), "controller attached synchronously before show");
    }
    if (attach || automatic) {
        Check(row(),"leading lamps, stock frame retired");
        SendMessageW(hwnd, WM_THEMECHANGED,0,0);
        Pump();
        Check(row(),"theme preserves row");
        command(0xefa2);
    } else { frame->maximize(frame); Pump(); }
    inspect("maximized");
    if (attach || automatic) {
        Check(row() && IsZoomed(hwnd),"maximize by green");
        command(0xefa2);
    } else { frame->restore(frame); Pump(); }
    inspect("restored");
    if (attach || automatic) {
        Check(row() && !IsZoomed(hwnd),"restore by green");
        command(0xefa0);
        Check(row() && !main.closed && main.closeRequests==1,"original delegate veto");
        command(0xefa1);
        Check(IsIconic(hwnd),"minimize by yellow");
        SendMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
        Pump();
        inspect("taskbar-restore");
        std::printf("after restore: menu replaced=%d\n",GetMenu(hwnd)!=bar);
        bar = GetMenu(hwnd);
        Check(row() && !IsIconic(hwnd),"restored with leading lamps");
        const auto style = GetWindowLongW(hwnd,GWL_STYLE);
        SetWindowLongW(hwnd,GWL_STYLE,style & ~WS_MAXIMIZEBOX);
        Pump();
        bar = GetMenu(hwnd);
        Check(bar && GetMenuItemCount(bar)==3 && GetMenuItemID(bar,0)==0xefa0 &&
              GetMenuItemID(bar,1)==0xefa1,"host removes maximize");
        SetWindowLongW(hwnd,GWL_STYLE,style);
        Pump();
        bar = GetMenu(hwnd);
        Check(row(),"host restores maximize");
        command(0xefa2);
        Check(IsZoomed(hwnd),"rebuilt green still works");
        command(0xefa2);
        Check(!IsZoomed(hwnd),"rebuilt green restores");
    }
    if (attach || automatic) {
        Window owned;
        auto& callbacks = owned.windows.data;
        callbacks.can_close = Window::CanClose;
        callbacks.on_window_destroyed = Window::Destroy;
        owned.buttons.data.on_button_pressed = Window::Press;
        auto* dialog = owned.frame = api.window(owned.windows.PassRef());
        Check(dialog && owned.Hwnd(),"owned Views frame created");
        const auto child = owned.Hwnd();
        SetWindowLongPtrW(child,GWLP_HWNDPARENT,LONG_PTR(hwnd));
        SetWindowLongW(child,GWL_STYLE,GetWindowLongW(child,GWL_STYLE) & ~(WS_MINIMIZEBOX|WS_MAXIMIZEBOX));
        const cef_size_t dialogSize{390,180};
        dialog->center_window(dialog,&dialogSize);
        Release(Window::Layout(&dialog->base,true));
        owned.help = owned.Button(L"Help",&dialog->base);
        dialog->base.layout(&dialog->base);
        if (attach) Check(!bind(child),"attach owned frame");
        dialog->show(dialog);
        Pump();
        const auto local = GetMenu(child);
        Check(GetWindow(child,GW_OWNER)==hwnd && local && local!=bar && GetMenuItemCount(local)==2 &&
              GetMenuItemID(local,0)==0xefa0 && (!automatic || GetPropW(child,styler::SynchronousStartupProperty)),
              "owned close-only frame");
        SendMessageW(child,WM_THEMECHANGED,0,0);
        Pump();
        owned.Click(owned.help);
        Check(owned.business==1 && GetMenu(child)==local,"owned help survives theme");
        owned.permitClose = true;
        owned.ReleaseTree();
        dispatch(child,local,0xefa0);
        Check(owned.closed && owned.closeRequests==1 && !main.closed && row(),"independent owned red");
        Window custom;
        custom.Create(hwnd,false);
        if (automatic) {
            custom.frame->show(custom.frame);
            Pump();
        }
        Check((automatic ? !GetPropW(custom.Hwnd(),styler::OwnerProperty) :
               bind(custom.Hwnd())==ERROR_NOT_SUPPORTED) && !GetMenu(custom.Hwnd()),
              "leave frameless Views row to its host");
        custom.permitClose = true;
        custom.ReleaseTree();
        custom.frame->close(custom.frame);
        Pump();
        Check(custom.closed && !main.closed,"independent custom window close");
        if (attach) {
            Check(SendMessageW(hwnd,styler::DetachMessage(),WPARAM(owner),0)==styler::Acknowledged &&
                  !GetMenu(hwnd) && (GetWindowLongW(hwnd,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"restore original frame");
        }
        if (owner) DestroyWindow(owner);
    }
#if CHROME_VERSION_MAJOR == 85
    if (view) {
        browser->reload(browser);
        Pump();
        auto current = view->get_browser(view);
        Check(current && browser->get_identifier(browser) == current->get_identifier(current) && loaded() && (!automatic || row()), "offline reload preserves browser and frame");
        Release(current);
        auto host = browser->get_host(browser);
        host->close_browser(host, 1);
        Release(host);
        Release(browser);
        Pump();
        std::printf("client refs after close=%u\n", client.refs.load());
        if (Parent(&view->base, &frame->base))
            frame->base.remove_child_view(&frame->base, Pass(&view->base));
        Release(view);
        Pump();
    }
#endif
    main.permitClose = true;
    frame->close(frame);
    Pump();
    Check(main.closed,"default frame closed");
}
void MixedTest(bool rtl) {
    Window main, child;
    main.Create(nullptr, rtl);
    // Move all original roles and the toggle panel directly beside the
    // business buttons. The CEF shell and tab stay in place.
    auto* row = main.row;
    for (auto* v : {&main.title.originals[0]->base, &main.title.originals[1]->base,
                    &main.toggles->base}) {
        main.controls->remove_child_view(main.controls, Pass(v));
        Window::Add(row, v);
    }
    row->remove_child_view(row, Pass(&main.controls->base));
    main.title.controls = row;
    main.policy.original[1].visible = false;
    auto* min = &main.title.originals[1]->base;
    min->set_visible(min, false);
    Check(main.events.Start(row) && main.binding.Show(main.frame, main.title, main.policy),
          "flat mixed title commits before show");
    Pump();
    auto spacing = [](Window& host, unsigned right) {
        auto rect = [&](unsigned i) {
            auto* v = &host.title.lights[i]->base.base;
            return v->get_bounds_in_screen(v);
        };
        auto first = rect(0), next = rect(right);
        return first.width == 20 && next.width == 20 && next.x - first.x == 20;
    };
    Check(main.Retired() && main.AtLeft() && spacing(main,2), "red green adjacent without yellow");
    main.Click(main.menu);
    main.Click(main.help);
    Check(main.business == 2, "mixed row business commands preserved");
    auto* old = main.title.lights[0];
    main.title.lights[0] = main.Button(L"");
    main.policy.original[1].visible = true;
    main.policy.original[2].visible = false;
    Check(main.binding.Commit(main.title,main.policy,true) && main.Retired() &&
          main.AtLeft() && spacing(main,1) && !main.binding.Invoke(&old->base),
          "red yellow after template and permission switch");
    Release(old);
    // PrintWindow can read the last presented frame until CEF pumps paint.
    Pump();
    main.Sample();
    child.Create(main.Hwnd(),rtl);
    Check(!child.binding.Show(main.frame,child.title,child.policy) && !IsWindowVisible(child.Hwnd()),
          "wrong frame cannot present owned controls");
    Check(child.events.Start(child.row) && child.binding.Show(child.frame,child.title,child.policy),
          "owned single command presented");
    Pump();
    Check(child.AtLeft() && child.Retired(), "owned close at physical left");
    child.Click(child.title.lights[0]);
    Check(child.closeRequests == 1 && !main.closeRequests, "child veto independent");
    child.permitClose = true;
    child.Click(child.title.lights[0]);
    Check(child.closed, "child close");
    child.ReleaseTree();
    main.events.Stop();
    main.binding.Detach();
    Check(min->is_visible(min) && !main.title.originals[2]->base.is_visible(&main.title.originals[2]->base),
          "restore current policy");
    main.permitClose = true;
    main.frame->close(main.frame);
    Pump();
    Check(main.closed, "flat title released");
    main.ReleaseTree();
}
void Test(bool rtl) {
    Window main, child;
    main.Create(nullptr, rtl);
    main.accept = false;
    Check(!main.binding.Commit(main.title, main.policy) && !main.leased &&
          main.title.originals[0]->base.is_visible(&main.title.originals[0]->base),
          "input refusal leaves original controls usable");
    main.accept = true;
    Check(main.binding.Commit(main.title, main.policy) && main.Retired(), "handoff before show includes inactive restore key");
    Check(main.events.Start(main.row), "title window events before first show");
    main.frame->show(main.frame);
    Pump(180);
    Check(main.AtLeft(), "red is first on physical left of existing title");
    main.Sample();
    for (auto* lamp : main.title.lights) {
        auto* image = lamp->get_image(lamp, CEF_BUTTON_STATE_NORMAL);
        auto bounds = lamp->base.base.get_bounds(&lamp->base.base);
        Check(image && image->get_width(image) == 12 && image->get_height(image) == 12 &&
              bounds.width == 20, "fixed 12 DIP image and 20 DIP button");
        Release(image);
    }
    auto previous = main.title.lights;
    for (auto*& light : main.title.lights) light = main.Button(L"");
    Check(main.binding.Commit(main.title, main.policy) && main.Retired() && main.AtLeft() &&
        !main.binding.Invoke(&previous[0]->base) && Parent(&previous[0]->base.base, nullptr),
        "replaced title buttons retire old commands before returning");
    for (auto* light : previous) Release(light);
    unsigned takes = main.takes;
    Check(main.binding.Commit(main.title,main.policy) && main.takes == takes, "unchanged event skips input and layout");
    auto visible = [&](unsigned i, bool expected) {
        auto* lamp = &main.title.lights[i]->base;
        return !!lamp->base.is_visible(&lamp->base) == expected &&
               !!lamp->base.is_enabled(&lamp->base) == expected &&
               (expected || !main.binding.Invoke(lamp));
    };
    main.policy.original[1].visible = main.policy.original[2].visible = false;
    Check(main.binding.Refresh(main.policy) && main.Retired() && main.AtLeft() &&
          visible(0,true) && visible(1,false) && visible(2,false), "three lights to close only");
    main.Click(main.help);
    Check(main.business == 1 && main.leased, "help works with two lamps hidden");
    main.policy.original[0].visible = false;
    main.policy.original[1].visible = true;
    Check(main.binding.Refresh(main.policy) && main.AtLeft(1) && main.Retired() &&
          visible(0,false) && visible(1,true) && visible(2,false), "yellow alone occupies first slot");
    main.policy.original[1].visible = false;
    Check(main.binding.Refresh(main.policy) && main.Retired() && visible(0,false) &&
          visible(1,false) && visible(2,false) && !main.titleInset, "no window commands leaves only application controls");
    main.Click(main.menu);
    Check(main.business == 2 && main.leased, "menu works when all lights are hidden");
    main.business = 0;
    main.policy.original[0].visible = main.policy.original[1].visible = main.policy.original[2].visible = true;
    Check(main.binding.Refresh(main.policy) && main.AtLeft() && main.Retired() &&
          visible(0,true) && visible(1,true) && visible(2,true), "same binding recovers all commands");
    auto* toggles = &main.toggles->base;
    toggles->set_visible(toggles, 0);
    Check(!main.binding.Invoke(&main.title.lights[2]->base) && main.binding.Refresh(main.policy) &&
          visible(0,true) && visible(1,true) && visible(2,false) && main.Retired() && main.AtLeft(),
          "hidden toggle group retires only green");
    toggles->set_visible(toggles, 1);
    Check(main.binding.Refresh(main.policy) && visible(2,true), "toggle panel resumes in original row");
    main.Click(main.title.lights[2], false, false, [](Window& w) {
        auto* group = &w.toggles->base;
        auto* green = &w.title.lights[2]->base;
        group->set_enabled(group, 0);
        Check(w.binding.Refresh(w.policy) && !green->base.is_enabled(&green->base) &&
              green->base.is_visible(&green->base) && !w.binding.Invoke(green) && w.Retired(),
              "disabled nested group blocks held green");
        group->set_enabled(group, 1);
        Check(w.binding.Refresh(w.policy) && green->base.is_enabled(&green->base),
              "nested group can resume within one gesture");
    });
    Check(!main.actions[2] && !main.actions[3], "stale press cannot change window state");
    // A whole command panel can change independently of the window roles.
    // Test the transient state while the original button callbacks are live.
    main.Click(main.title.lights[0], false, false, [](Window& w) {
        auto* panel = &w.controls->base;
        panel->set_enabled(panel, 0);
        auto* red = &w.title.lights[0]->base;
        Check(!w.binding.Invoke(red) && w.binding.Refresh(w.policy) && w.leased && w.Retired() &&
              red->base.is_visible(&red->base) && !red->base.is_enabled(&red->base) && !w.binding.Invoke(red),
              "disabled command panel keeps lamps in place and blocks commands");
        panel->set_enabled(panel, 1);
        Check(w.binding.Refresh(w.policy) && red->base.is_enabled(&red->base) && w.AtLeft(),
              "re-enabled panel resumes without mounting a second time");
    });
    Check(!main.actions[0] && !main.closeRequests, "panel disable cancels the held close");
    auto* group = &main.controls->base;
    group->set_visible(group, 0);
    Check(main.binding.Refresh(main.policy) && main.Retired() && visible(0,false) &&
          visible(1,false) && visible(2,false), "hidden command group removes all lamp slots");
    main.Click(main.help);
    Check(main.business == 1 && main.leased, "help remains clickable with hidden command group");
    main.business = 0;
    main.policy.original[0].visible = false;
    group->set_visible(group, 1);
    Check(main.binding.Refresh(main.policy) && main.AtLeft(1) && visible(0,false) &&
          visible(1,true) && visible(2,true), "shown panel uses latest roles at the left edge");
    auto* strip = &main.row->base;
    strip->set_visible(strip, 0);
    Check(main.binding.Refresh(main.policy) && visible(1,false) && visible(2,false) &&
          main.Retired(), "row hidden without releasing commands");
    main.policy.original[0].visible = true;
    strip->set_visible(strip, 1);
    Check(main.binding.Refresh(main.policy) && main.Retired() && main.AtLeft() &&
          visible(0,true) && visible(1,true) && visible(2,true), "row shown with restored roles");
    main.policy.original[2].enabled = false;
    auto* green = &main.title.lights[2]->base;
    Check(main.binding.Refresh(main.policy) && !green->base.is_enabled(&green->base) &&
          !main.binding.Invoke(green) && main.Retired(), "disabled maximize stays unavailable");
    main.Click(main.title.lights[2]);
    Check(!main.actions[2] && !main.frame->is_maximized(main.frame), "disabled green ignores native click");
    main.policy.original[2].enabled = true;
    Check(main.binding.Refresh(main.policy) && green->base.is_enabled(&green->base) &&
          main.AtLeft() && main.Retired(), "re-enable green in existing row");
    main.Click(main.help);
    Check(main.business == 1, "native help click preserved");
    main.Click(main.title.lights[2]);
    Check(main.actions[2] == 1 && main.frame->is_maximized(main.frame), "green maximizes real window once");
    Check(main.transitions == 1 && main.policy.original[3].visible && main.Retired(), "restore selected by native size event");
    main.Click(main.title.lights[2]);
    Check(main.actions[3] == 1 && !main.frame->is_maximized(main.frame), "green switches to original restore");
    Check(main.transitions == 2 && main.policy.original[2].visible && main.Retired(), "maximize selected by native size event");
    main.Click(main.title.lights[1]);
    Check(main.actions[1] == 1 && main.frame->is_minimized(main.frame), "yellow minimizes real window");
    main.frame->restore(main.frame);
    Pump();
    // Host view-tree refresh without a system theme notification.
    auto* yellow = main.title.lights[1];
    main.row->remove_child_view(main.row, Pass(&yellow->base.base));
    auto reset = Text(L"Reset");
    yellow->set_text(yellow, &reset);
    Check(main.binding.Refresh(main.policy) && main.AtLeft() && main.Retired(),
          "ordinary view refresh reinserts missing light");
    auto* glyph = yellow->get_text(yellow);
    auto* rebuilt = yellow->get_image(yellow, CEF_BUTTON_STATE_NORMAL);
    bool styled = (!glyph || !glyph->length) && rebuilt && rebuilt->get_width(rebuilt) == 12;
    Release(rebuilt);
    if (glyph) api.freeText(glyph);
    main.Click(main.title.lights[0], false, false, [](Window& w) {
        SendMessageW(w.Hwnd(), WM_ENTERMENULOOP, TRUE, 0);
        SendMessageW(w.Hwnd(), WM_EXITMENULOOP, TRUE, 0);
    });
    std::printf("refresh image=%d menu close requests=%u\n", styled, main.closeRequests);
    Check(styled, "reinserted button recovers light image before layout");
    Check(!main.closeRequests && !main.actions[0], "menu loop cancels held close");
    auto* old = &main.title.originals[3]->base;
    main.row->remove_child_view(main.row, Pass(&main.title.lights[1]->base.base));
    old->set_visible(old, 1);
    old->set_enabled(old, 1);
    Check(!main.binding.Invoke(&main.title.lights[0]->base), "no dispatch during skin reactivation");
    SendMessageW(main.Hwnd(), WM_THEMECHANGED, 0, 0);
    Check(main.themeEvents && main.Retired() && main.AtLeft() && Parent(&main.title.lights[1]->base.base, main.row),
          "theme event repairs lost lamp and retires revived original key");
    main.Click(main.title.lights[0], false, true);
    Check(!main.closeRequests && !main.actions[0], "visibility transition cancels old close");
    main.Click(main.title.lights[0], true);
    Check(!main.closeRequests && !main.actions[0], "modifier round trip cannot revive held red after theme change");
    main.Click(main.title.lights[0]);
    Check(main.closeRequests == 1 && main.actions[0] == 1 && !main.closed, "new press still reaches the original close veto");
    Window tool;
    tool.Create(main.Hwnd(), rtl, true);
    auto mismatched = tool.title;
    mismatched.lights[1] = nullptr;
    Check(!tool.binding.Mount(mismatched, tool.policy) && !tool.leased &&
          tool.title.originals[1]->base.is_enabled(&tool.title.originals[1]->base),
          "missing yellow leaves minimize available");
    Check(tool.binding.Commit(tool.title, tool.policy) && tool.events.Start(tool.row) && tool.Retired(),
          "minimize-only tool takes over without a close button");
    tool.frame->show(tool.frame);
    Pump();
    Check(tool.AtLeft(1), "tool yellow leads original row");
    tool.Click(tool.title.lights[1], false, false, [](Window& w) {
        SendMessageW(w.Hwnd(), WM_SETTINGCHANGE, SPI_SETHIGHCONTRAST, 0);
    });
    std::printf("tool settings=%u minimize=%u iconic=%d\n", tool.themeEvents, tool.actions[1], IsIconic(tool.Hwnd()));
    Check(tool.themeEvents && !tool.actions[1] && !IsIconic(tool.Hwnd()) && tool.Retired() && tool.AtLeft(1),
          "contrast notification cancels pending minimize");
    tool.Click(tool.title.lights[1], false, false, [](Window& w) {
        SendMessageW(w.Hwnd(), WM_DISPLAYCHANGE, 32, 0);
    });
    Check(!tool.actions[1] && !IsIconic(tool.Hwnd()) && tool.Retired() && tool.AtLeft(1),
          "display notification cancels pending minimize");
    tool.Click(tool.title.lights[1], false, false, [](Window& w) {
        SendMessageW(w.Hwnd(), WM_DWMCOMPOSITIONCHANGED, 0, 0);
    });
    Check(!tool.actions[1] && !IsIconic(tool.Hwnd()) && tool.Retired() && tool.AtLeft(1),
          "composition notification cancels pending minimize");
    tool.Click(tool.title.lights[1], false, false, [](Window& w) {
        SendMessageW(w.Hwnd(), WM_DWMCOLORIZATIONCOLORCHANGED, 0, 0);
    });
    Check(!tool.actions[1] && !IsIconic(tool.Hwnd()) && tool.Retired() && tool.AtLeft(1),
          "accent notification cancels pending minimize");
    tool.Click(tool.help);
    tool.Click(tool.title.lights[1]);
    Check(tool.business == 1 && tool.actions[1] == 1 && IsIconic(tool.Hwnd()) && !IsIconic(main.Hwnd()),
          "help and new minimize remain local to tool");
    tool.frame->restore(tool.frame);
    Pump();
    tool.events.Stop();
    tool.binding.Detach();
    Check(tool.titleInset == 0, "host spacing restored on detach");
    auto* originalMin = &tool.title.originals[1]->base;
    Check(originalMin->is_visible(originalMin) && originalMin->is_enabled(originalMin) &&
          Parent(&tool.title.lights[1]->base.base, nullptr), "tool returns its only command");
    tool.permitClose = true;
    tool.frame->close(tool.frame);
    Pump();
    Check(tool.closed && !main.closed, "tool released independently");
    tool.ReleaseTree();

    child.Create(main.Hwnd(), rtl);
    auto* ownedGroup = &child.controls->base;
    ownedGroup->set_visible(ownedGroup, 0);
    Check(child.binding.Commit(child.title, child.policy) && child.Retired() &&
          !child.title.lights[0]->base.base.is_visible(&child.title.lights[0]->base.base),
          "owned command panel initially hidden before first show");
    ownedGroup->set_visible(ownedGroup, 1);
    Check(child.binding.Refresh(child.policy), "close-only owned title");
    Check(child.events.Start(child.row), "owned title has independent event source");
    child.frame->show(child.frame);
    Pump();
    Check(child.AtLeft() && child.Retired(), "owned first visible layout");
    child.Click(child.title.lights[0], false, false, [](Window& w) {
        SendMessageW(w.Hwnd(), WM_ENTERSIZEMOVE, 0, 0);
        SendMessageW(w.Hwnd(), WM_EXITSIZEMOVE, 0, 0);
    });
    Check(!child.closeRequests && !child.actions[0], "move loop cancels owned close");
    child.Click(child.title.lights[0], false, false, [](Window& w) {
        SendMessageW(w.Hwnd(), WM_ACTIVATEAPP, FALSE, 0);
        SendMessageW(w.Hwnd(), WM_ACTIVATEAPP, TRUE, 0);
    });
    Check(!child.closeRequests && !child.actions[0], "app activation round trip cancels owned close");
    child.Click(child.title.lights[0]);
    Check(child.closeRequests == 1 && !child.closed && main.closeRequests == 1, "original close veto stays local");
    child.permitClose = true;
    child.Click(child.title.lights[0]);
    Check(child.closed && !main.closed && child.actions[0] == 2, "red closes only the owned window");
    child.ReleaseTree();
    main.Click(main.help, true);
    Check(main.business == 2, "theme during a business click does not cancel that action");
    main.edge = false;
    Check(!main.binding.Refresh(main.policy) && !main.leased && !main.binding.Invoke(&main.title.lights[0]->base) &&
          old->is_enabled(old) && !old->is_visible(old), "lost edge restores inactive toggle and rejects stale input");
    main.Click(main.menu);
    Check(main.business == 3, "original menu still clickable after detach");
    main.permitClose = true;
    main.ReleaseTree();
    main.frame->close(main.frame);
    Pump();
    Check(main.closed, "native window destroyed");
}
}
int wmain(int argc, wchar_t** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // Restrict this fixture before loading a copy of the machine's CEF.
    // Child processes inherit the lower integrity level.
    if (GetEnvironmentVariableW(L"WC_CEF_LOW_TEST", nullptr, 0)) {
        alignas(DWORD) BYTE sid[SECURITY_MAX_SID_SIZE]{};
        DWORD length = sizeof(sid);
        HANDLE token{};
        if (!CreateWellKnownSid(WinLowLabelSid, nullptr, sid, &length) ||
            !OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_DEFAULT, &token)) return 6;
        TOKEN_MANDATORY_LABEL label{{sid, SE_GROUP_INTEGRITY}};
        const bool lowered = SetTokenInformation(token, TokenIntegrityLevel, &label, sizeof(label) + length) != FALSE;
        CloseHandle(token);
        if (!lowered) return 6;
        std::puts("low integrity before CEF load");
    }
    const auto option = [&](const wchar_t* arg) {
        for (int i = 1; i < argc; ++i)
            if (!std::wcscmp(argv[i], arg)) return true;
        return false;
    };
    const bool renamed = option(L"--renamed-runtime");
    if (!api.Load(renamed)) return 3;
    cef_main_args_t args{GetModuleHandleW(nullptr)};
    int rc = api.process(&args, nullptr, nullptr);
    if (rc >= 0) return rc;
    std::printf("CEF %s %s\n", CEF_VERSION, api.hash(0));
    cef_settings_t settings{};
    settings.size = sizeof(settings);
    settings.no_sandbox = true;
    settings.log_severity = LOGSEVERITY_WARNING;
    if (!api.init(&args, &settings, nullptr, nullptr)) return 5;
    Pump();
    if (renamed) Check(!GetModuleHandleW(L"libcef.dll") && GetModuleHandleW(L"ViewsRuntime.dll") == api.dll,
                       "renamed Views runtime only");
    if (option(L"--native-test")) NativeTest(option(L"--check-frame"), option(L"--auto-frame"), option(L"--browser-test"));
    else if (option(L"--mixed-test")) MixedTest(option(L"--rtl-test"));
    else Test(argc > 1 && !std::wcscmp(argv[1], L"--rtl-test"));
    Pump();
    std::puts("stopping CEF");
    api.stop();
    std::printf("checks=%u\n", checks);
}
