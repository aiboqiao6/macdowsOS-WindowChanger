// Isolated SDK integration. The host has no knowledge of the three title commands.
#include "windows-ribbon-session.h"
#include <UIAutomation.h>
#include <thread>
#include <cstdio>
#include <fstream>
#include <cstring>
#include "layout.h"
#include "layout.session.h"
using namespace Microsoft::WRL;
using Ribbon = WindowChangerRibbonSession;
#define VERIFY(e) do { if (!(e)) { printf("FAIL %d: %s\n", __LINE__, #e); return false; } } while (0)
#define OK(e) do { const auto code = (e); if (FAILED(code)) { printf("FAIL %d: %s %08lx\n", __LINE__, #e, code); return false; } } while (0)

static HWND lastClose;
static HWND lastHelp;
static int helps;
static int closes;
static bool watch;
static bool paletteShow;
static unsigned badShow, shows;
static unsigned reappeared;
static LRESULT CALLBACK Procedure(HWND window, UINT msg, WPARAM w, LPARAM l) {
    if (paletteShow && msg == WM_SHOWWINDOW && w) {
        ++shows;
        if (!(GetWindowLongW(window,GWL_EXSTYLE)&WS_EX_TOOLWINDOW) ||
            (GetWindowLongW(window,GWL_STYLE)&WS_DLGFRAME)) ++badShow;
    }
    if (msg == WM_SYSCOMMAND && (w & 0xfff0) == SC_CONTEXTHELP) {
        ++helps; lastHelp = window; return 0;
    }
    if (msg == WM_CLOSE) { ++closes; lastClose = window; return 0; }
    if (watch && msg == WM_STYLECHANGED && w == WPARAM(GWL_STYLE) &&
        (reinterpret_cast<const STYLESTRUCT*>(l)->styleNew & WS_DLGFRAME)) ++reappeared;
    return DefWindowProcW(window, msg, w, l);
}
struct Host final : RuntimeClass<RuntimeClassFlags<ClassicCom>, IUIApplication, IUICommandHandler> {
    unsigned created{}, destroyed{}, views{}, business{}, unexpected{};
    HRESULT STDMETHODCALLTYPE OnViewChanged(UINT, UI_VIEWTYPE, IUnknown*, UI_VIEWVERB, INT) override {
        ++views;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnCreateUICommand(UINT id, UI_COMMANDTYPE, IUICommandHandler** h) override {
        if (id == WindowChangerRibbonContextHelp ||
            (id >= WindowChangerRibbonClose && id <= WindowChangerRibbonMaximizeRestore)) ++unexpected;
#ifdef WindowChangerRibbonTools
        if (id == WindowChangerRibbonTools) { ++unexpected; return E_INVALIDARG; }
#endif
        ++created;
        return QueryInterface(IID_PPV_ARGS(h));
    }
    HRESULT STDMETHODCALLTYPE OnDestroyUICommand(UINT id, UI_COMMANDTYPE, IUICommandHandler*) override {
        if (id >= WindowChangerRibbonClose && id <= WindowChangerRibbonMaximizeRestore) ++unexpected;
        ++destroyed;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Execute(UINT id, UI_EXECUTIONVERB verb, const PROPERTYKEY*,
                                       const PROPVARIANT*, IUISimplePropertySet*) override {
        if (id == Keep && verb == UI_EXECUTIONVERB_EXECUTE) ++business;
        else ++unexpected;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE UpdateProperty(UINT id, REFPROPERTYKEY, const PROPVARIANT*, PROPVARIANT*) override {
        if (id >= WindowChangerRibbonClose && id <= WindowChangerRibbonMaximizeRestore) ++unexpected;
        return E_NOTIMPL;
    }
};
static void Drain() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
}
static bool Row(Ribbon& session, unsigned lamps, bool business, bool help = false) {
    VERIFY(session.Active() == !!lamps);
    PROPVARIANT v{};
    OK(session.Get()->GetUICommandProperty(Ribbon::ToolsId, UI_PKEY_ItemsSource, &v));
    VERIFY(v.vt == VT_UNKNOWN && v.punkVal);
    ComPtr<IUICollection> items;
    OK(v.punkVal->QueryInterface(IID_PPV_ARGS(&items)));
    PropVariantClear(&v);
    UINT length{};
    OK(items->GetCount(&length));
    printf("lamps=%u business=%d actual=%u\n", lamps, business, length);
    VERIFY(length == lamps + business + help);
    for (UINT i = 0; i < length; ++i) {
        ComPtr<IUnknown> item;
        ComPtr<IUISimplePropertySet> props;
        OK(items->GetItem(i, &item));
        OK(item.As(&props));
        OK(props->GetValue(UI_PKEY_CommandId, &v));
        VERIFY(v.vt == VT_UI4 && v.ulVal == (i < lamps ? WindowChangerRibbonClose + i :
               (help && i == lamps ? WindowChangerRibbonContextHelp : Keep)));
        PropVariantClear(&v);
    }
    return true;
}
static bool InvokeOnWorker(HWND window, const wchar_t* label) {
    ComPtr<IUIAutomation> automation;
    OK(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation)));
    ComPtr<IUIAutomationElement> root, button;
    OK(automation->ElementFromHandle(window, &root));
    ComPtr<IUIAutomationCondition> byName;
    VARIANT v{};
    v.vt = VT_BSTR;
    v.bstrVal = SysAllocString(label);
    OK(automation->CreatePropertyCondition(UIA_NamePropertyId, v, &byName));
    VariantClear(&v);
    OK(root->FindFirst(TreeScope_Descendants, byName.Get(), &button));
    VERIFY(button);
    BOOL off = TRUE;
    OK(button->get_CurrentIsOffscreen(&off));
    VERIFY(!off);
    ComPtr<IUIAutomationInvokePattern> action;
    OK(button->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&action)));
    VERIFY(action);
    OK(action->Invoke());
    return true;
}
static bool Invoke(HWND window, const wchar_t* label) {
    Drain();
    auto desktop = GetThreadDesktop(GetCurrentThreadId());
    bool ok = false;
    std::thread worker([&] {
        if (!SetThreadDesktop(desktop) || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
        ok = InvokeOnWorker(window, label);
        CoUninitialize();
    });
    HANDLE thread = worker.native_handle();
    while (MsgWaitForMultipleObjects(1, &thread, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1) Drain();
    worker.join();
    Drain();
    return ok;
}
// Sample only the fixture's own window DC. Never request a new
// WM_PRINT rendering from the host or target a desktop DC.
static bool VisibleRow(HWND w,unsigned layer,unsigned lamps,const char* stage) {
    RECT rc{};
    GetWindowRect(w,&rc);
    const int width=rc.right-rc.left,height=GetSystemMetricsForDpi(SM_CYCAPTION,GetDpiForWindow(w))*3;
    auto dc=GetWindowDC(w);
    auto mem=CreateCompatibleDC(dc);
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};
    BITMAPFILEHEADER header{0x4d42,DWORD(54+width*height*4),0,0,54};
    void* pixels=nullptr;
    auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    auto old=SelectObject(mem,bitmap);
    bool ok=bitmap && BitBlt(mem,0,0,width,height,dc,0,0,SRCCOPY);
    GdiFlush();
    if(ok){
        unsigned counts[3]{}, gray{};
        const bool focused = GetForegroundWindow() == w;
        const auto data=static_cast<DWORD*>(pixels);
        for(int i=0;i<width*height;++i) {
            switch(data[i]&0xffffff) {
            case 0xb5b5b5: ++gray; break;
            case 0xff5f57: ++counts[0]; break;
            case 0xffbd2e: ++counts[1]; break;
            case 0x28c840: ++counts[2]; break;
            }
        }
        printf("paint %s layer=%u expected=%u pixels=%u,%u,%u\n",stage,layer,lamps,counts[0],counts[1],counts[2]);
        printf("focus=%d inactive=%u\n", focused, gray);
        for(unsigned slot=0;slot<3;++slot) ok &= focused && slot<lamps ? counts[slot]>10 : counts[slot]==0;
        if (!focused && lamps) ok &= gray > lamps * 10;
        char name[64];
        sprintf_s(name,"title-%u-%s.bmp",layer,stage);
        std::ofstream file(name,std::ios::binary);
        file.write((char*)&header,sizeof(header)).write((char*)&info.bmiHeader,sizeof(info.bmiHeader));
        file.write((char*)pixels,width*height*4);
        ok &= file.good();
    }
    SelectObject(mem,old);
    DeleteObject(bitmap);
    DeleteDC(mem);
    ReleaseDC(w,dc);
    return ok;
}
static bool Probe(bool business) {
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = Procedure;
    wc.lpszClassName = L"IsolatedRibbonSession";
    VERIFY(RegisterClassW(&wc));
    auto create = [&](HWND parent) {
        auto style = WS_OVERLAPPEDWINDOW;
        if (parent) style &= ~(WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME);
        return CreateWindowExW(parent ? WS_EX_DLGMODALFRAME : 0, wc.lpszClassName, L"SDK", style,
            CW_USEDEFAULT, CW_USEDEFAULT, 1000, 500, parent, nullptr, wc.hInstance, nullptr);
    };
    auto main = create(nullptr);
    auto child = create(main);
    VERIFY(main && child && GetWindow(child, GW_OWNER) == main);
    auto a = Make<Host>(), b = Make<Host>();
    Ribbon first, second;
    VERIFY(FAILED(first.Load(nullptr, a.Get(), wc.hInstance)));
    VERIFY(FAILED(first.Load(main, a.Get(), wc.hInstance, L"NOT_A_LAYOUT")) && !first.Get());
    OK(first.Load(main, a.Get(), wc.hInstance));
    VERIFY(!IsWindowVisible(main) && Row(first, 3, business));
    VERIFY(FAILED(first.Load(main, a.Get(), wc.hInstance)));
    ShowWindow(main, SW_SHOW);
    OK(second.Load(child, b.Get(), wc.hInstance));
    VERIFY(!IsWindowVisible(child) && Row(second, 1, business));
    EnableWindow(main, FALSE);
    ShowWindow(child, SW_SHOW);
    Drain();
    VERIFY(VisibleRow(child,1,1,"ordinary"));
    VERIFY(Invoke(child, L"Close window") && closes == 1 && lastClose == child && IsWindowVisible(child));
    VERIFY(!IsWindowEnabled(main));
    watch = true;
    ComPtr<IStream> saved;
    OK(CreateStreamOnHGlobal(nullptr, TRUE, &saved));
    OK(second.SaveSettings(saved.Get()));
    VERIFY(Row(second, 1, business));
    OK(saved->Seek({}, STREAM_SEEK_SET, nullptr));
    // Inspect saved settings on the SDK collection before the repair event.
    ComPtr<IUIRibbon> view;
    OK(first.Get()->GetView(0, IID_PPV_ARGS(&view)));
    OK(view->LoadSettingsFromStream(saved.Get()));
    PROPVARIANT source{};
    OK(first.Get()->GetUICommandProperty(Ribbon::ToolsId, UI_PKEY_ItemsSource, &source));
    VERIFY(source.vt == VT_UNKNOWN && source.punkVal);
    ComPtr<IUICollection> loaded;
    OK(source.punkVal->QueryInterface(IID_PPV_ARGS(&loaded)));
    PropVariantClear(&source);
    UINT count{};
    OK(loaded->GetCount(&count));
    VERIFY(count == UINT(business));
    printf("PASS persisted business=%u reserved=0\n", count);
    loaded.Reset();
    view.Reset();
    OK(saved->Seek({}, STREAM_SEEK_SET, nullptr));
    OK(first.LoadSettings(saved.Get()));
    VERIFY(Row(first, 3, business));
    auto style = GetWindowLongW(child, GWL_STYLE);
    SetWindowLongW(child, GWL_STYLE, style | WS_CAPTION | WS_MINIMIZEBOX);
    VERIFY(Row(second, 2, business));
    COLORREF requested = RGB(42, 65, 88), actual{};
    const bool routed = styler::DwmCaption::Requested(child, actual);
    if (routed)
        OK(styler::DwmCaption::SetAttribute(child, DWMWA_BORDER_COLOR, &requested, sizeof(requested)));
    SendMessageW(child, WM_THEMECHANGED, 0, 0);
    if (routed) {
        VERIFY(styler::DwmCaption::Requested(child, actual) && actual == requested);
        puts("PASS Ribbon DWM border route across theme change");
    }
    OK(saved->Seek({}, STREAM_SEEK_SET, nullptr));
    OK(second.LoadSettings(saved.Get()));
    Drain();
    VERIFY(Row(second, 2, business) && !reappeared);
    watch = false;
    VERIFY(Invoke(child, L"Minimize window") && IsIconic(child));
    ShowWindow(child, SW_RESTORE);
    OK(second.Destroy());
    VERIFY(!GetPropW(child, styler::DwmCaption::borderKey));
    VERIFY(!second.Active() && !second.Get() && (GetWindowLongW(child, GWL_STYLE) & WS_DLGFRAME));
    ShowWindow(child, SW_HIDE);
    OK(second.Load(child, b.Get(), wc.hInstance));
    VERIFY(Row(second, 2, business));
    OK(second.Destroy());
    VERIFY(second.Destroy() == S_FALSE);
    DestroyWindow(child);
    EnableWindow(main, TRUE);
    VERIFY(VisibleRow(main,0,3,"ordinary"));
    VERIFY(Invoke(main, L"Maximize or restore window") && IsZoomed(main));
    VERIFY(Invoke(main, L"Close window") && closes == 2 && lastClose == main);
    VERIFY(Invoke(main, L"Original action") && a->business == 1 && b->business == 0);
    OK(first.Destroy());
    VERIFY(!first.Active() && (GetWindowLongW(main, GWL_STYLE) & WS_DLGFRAME));
    VERIFY(a->views && b->views && a->created && b->created && a->destroyed && b->destroyed);
    VERIFY(!a->unexpected && !b->unexpected);
    DestroyWindow(main);
    puts("PASS session: startup, owned modal, 1/2/3 actions, settings, style, theme, veto, business, rebuild, cleanup");
    return true;
}
static bool Context(bool business) {
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = Procedure;
    wc.lpszClassName = L"RibbonContext";
    VERIFY(RegisterClassW(&wc));
    HWND windows[3]{};
    Ribbon sessions[3];
    ComPtr<Host> hosts[3];
    for (int i = 0; i < 3; ++i) {
        auto owner = i ? windows[i-1] : nullptr;
        auto ex = WS_EX_CONTEXTHELP | (i ? WS_EX_DLGMODALFRAME : 0);
        auto w = windows[i] = CreateWindowExW(ex, wc.lpszClassName, L"SDK help",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT,
            970, 460, owner, nullptr, wc.hInstance, nullptr);
        VERIFY(w && GetWindow(w,GW_OWNER)==owner);
        auto& r = sessions[i];
        hosts[i] = Make<Host>();
        OK(r.Load(w, hosts[i].Get(), wc.hInstance));
        VERIFY(!IsWindowVisible(w) && Row(r,1,business,true));
        VERIFY(!(GetWindowLongW(w,GWL_STYLE)&WS_DLGFRAME));
        if (owner) EnableWindow(owner, FALSE);
        ShowWindow(w, SW_SHOW);
        Drain();
        VERIFY(Invoke(w,L"Context help") && lastHelp == w && helps == 2*i+1);
        VERIFY(Invoke(w,L"Close window") && lastClose == w && closes == i+1);
        VERIFY(Invoke(w,L"Original action") && hosts[i]->business==1);
        watch = true;
        ComPtr<IStream> saved;
        OK(CreateStreamOnHGlobal(nullptr,TRUE,&saved));
        OK(r.SaveSettings(saved.Get()));
        auto flags = GetWindowLongW(w,GWL_EXSTYLE);
        SetWindowLongW(w,GWL_EXSTYLE,flags & ~WS_EX_CONTEXTHELP);
        VERIFY(Row(r,1,business));
        auto style = GetWindowLongW(w,GWL_STYLE);
        SetWindowLongW(w,GWL_STYLE,style|WS_DLGFRAME|WS_MAXIMIZEBOX|WS_MINIMIZEBOX);
        VERIFY(Row(r,3,business));
        SetWindowLongW(w,GWL_STYLE,style);
        SetWindowLongW(w,GWL_EXSTYLE,flags|WS_EX_CONTEXTHELP);
        SendMessageW(w,WM_THEMECHANGED,0,0);
        OK(saved->Seek({},STREAM_SEEK_SET,nullptr));
        OK(r.LoadSettings(saved.Get()));
        Drain();
        VERIFY(Row(r,1,business,true) && !reappeared);
        watch = false;
        VERIFY(Invoke(w,L"Context help") && lastHelp==w && helps==2*i+2);
        VERIFY(!owner || !IsWindowEnabled(owner));
        printf("PASS help window %d: original SC_CONTEXTHELP, business, veto and synchronous rebuild\n",i);
    }
    for (int i = 2; i >= 0; --i) {
        auto w = windows[i];
        OK(sessions[i].Destroy());
        VERIFY((GetWindowLongW(w,GWL_STYLE)&WS_CAPTION)==WS_CAPTION);
        VERIFY(GetWindowLongW(w,GWL_EXSTYLE)&WS_EX_CONTEXTHELP);
        VERIFY(!i || (GetWindowLongW(w,GWL_EXSTYLE)&WS_EX_DLGMODALFRAME));
        VERIFY(!hosts[i]->unexpected);
        if (i) EnableWindow(windows[i-1], TRUE);
        DestroyWindow(w);
    }
    puts("PASS session: context help, owned, nested, no native button flash, handback");
    return true;
}
// Capture only the fixture's own title after its first layout. No layout
// decisions in the adapter use these test dimensions.
static bool Palette(bool business) {
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = Procedure;
    wc.lpszClassName = L"SdkRibbonPalette";
    VERIFY(RegisterClassW(&wc));
    HWND windows[3]{};
    Ribbon sessions[3];
    ComPtr<Host> hosts[3];
    paletteShow = true;
    for (unsigned i=0;i<3;++i) {
        auto owner = i ? windows[i-1] : nullptr;
        auto ex = WS_EX_TOOLWINDOW | (i ? WS_EX_DLGMODALFRAME : 0);
        DWORD style = WS_OVERLAPPEDWINDOW;
        if (i) style &= ~WS_MAXIMIZEBOX;
        if (i==2) style &= ~(WS_MINIMIZEBOX | WS_THICKFRAME);
        auto w = windows[i] = CreateWindowExW(ex,wc.lpszClassName,L"Tool palette",style,
            CW_USEDEFAULT,CW_USEDEFAULT,960,500,owner,nullptr,wc.hInstance,nullptr);
        VERIFY(w && GetWindow(w,GW_OWNER)==owner);
        auto& r=sessions[i];
        hosts[i]=Make<Host>();
        if (!i) {
            VERIFY(FAILED(r.Load(w,hosts[i].Get(),wc.hInstance,L"MISSING_PALETTE")));
            VERIFY(!r.Get() && (GetWindowLongW(w,GWL_EXSTYLE)&WS_EX_TOOLWINDOW));
            VERIFY(!IsWindowVisible(w) && !shows);
        }
        OK(r.Load(w,hosts[i].Get(),wc.hInstance));
        VERIFY(!IsWindowVisible(w) && (GetWindowLongW(w,GWL_EXSTYLE)&WS_EX_TOOLWINDOW));
        VERIFY(Row(r,3-i,business) && GetWindow(w,GW_OWNER)==owner);
        if (owner) EnableWindow(owner,FALSE);
        ShowWindow(w,SW_SHOW);
        Drain();
        VERIFY(shows==i+1 && !badShow);
        VERIFY(VisibleRow(w,i,3-i,"show"));

        VERIFY(Invoke(w,L"Close window") && lastClose==w && closes==2*i+1);
        VERIFY(Invoke(w,L"Original action") && hosts[i]->business==1);
        if (!i) {
            VERIFY(Invoke(w,L"Maximize or restore window") && IsZoomed(w));
            VERIFY(Invoke(w,L"Maximize or restore window") && !IsZoomed(w));
        }
        if (i==1) {
            VERIFY(Invoke(w,L"Minimize window") && IsIconic(w));
            ShowWindow(w,SW_RESTORE);
            Drain();
        }
        watch=true;
        ComPtr<IStream> saved;
        OK(CreateStreamOnHGlobal(nullptr,TRUE,&saved));
        OK(r.SaveSettings(saved.Get()));
        auto current=GetWindowLongW(w,GWL_STYLE);
        SetWindowLongW(w,GWL_STYLE,(current|WS_CAPTION)&~(WS_MAXIMIZEBOX|WS_MINIMIZEBOX));
        VERIFY(Row(r,1,business));
        Drain();
        VERIFY(VisibleRow(w,i,1,"compact"));
        SetWindowLongW(w,GWL_STYLE,current|WS_CAPTION);
        SetWindowLongW(w,GWL_EXSTYLE,GetWindowLongW(w,GWL_EXSTYLE)|WS_EX_ACCEPTFILES);
        SendMessageW(w,WM_THEMECHANGED,0,0);
        OK(saved->Seek({},STREAM_SEEK_SET,nullptr));
        OK(r.LoadSettings(saved.Get()));
        Drain();
        VERIFY(Row(r,3-i,business) && !reappeared);
        VERIFY(VisibleRow(w,i,3-i,"reload"));
        VERIFY(Invoke(w,L"Close window") && lastClose==w && closes==2*i+2);
        VERIFY(Invoke(w,L"Original action") && hosts[i]->business==2);
        VERIFY(!owner || !IsWindowEnabled(owner));
        VERIFY(GetWindow(w,GW_OWNER)==owner);
        VERIFY(GetWindowLongW(w,GWL_EXSTYLE)&WS_EX_TOOLWINDOW);
        watch=false;
        printf("PASS palette layer %u: hidden setup, commands, veto, reload, theme, parent retained\n",i);
    }
    for(int i=2;i>=0;--i) {
        auto w=windows[i];
        OK(sessions[i].Destroy());
        const DWORD ex=GetWindowLongW(w,GWL_EXSTYLE);
        VERIFY((ex & (WS_EX_ACCEPTFILES|WS_EX_TOOLWINDOW))==(WS_EX_ACCEPTFILES|WS_EX_TOOLWINDOW));
        VERIFY(!i || (ex & WS_EX_DLGMODALFRAME));
        VERIFY((GetWindowLongW(w,GWL_STYLE)&WS_CAPTION)==WS_CAPTION);
        VERIFY(!hosts[i]->unexpected);
        VERIFY(sessions[i].Load(w,hosts[i].Get(),wc.hInstance)==E_INVALIDARG);
        if (i) EnableWindow(windows[i-1],TRUE);
        DestroyWindow(w);
    }
    VERIFY(!badShow && !reappeared);
    puts("PASS session: palette style rollback, pre-show, three layers, private commands and handback");
    return true;
}
int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    wchar_t name[80];
    swprintf_s(name, L"RibbonSession%lu", GetCurrentProcessId());
    auto desktop = CreateDesktopW(name, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop) || FAILED(OleInitialize(nullptr))) return 2;
    bool ok = argc > 1 && !std::strcmp(argv[1], "--palette") ? Palette(argc == 2) :
              argc > 1 && !std::strcmp(argv[1], "--context") ? Context(argc == 2) : Probe(argc == 1);
    OleUninitialize();
    return ok ? 0 : 1;
}
