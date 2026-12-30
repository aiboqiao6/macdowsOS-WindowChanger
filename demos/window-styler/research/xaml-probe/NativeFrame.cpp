// Exercise the USER32 frame above a real desktop XAML settings view.
// The window and callbacks are local. No target application is launched.
#include <windows.h>
#include <uxtheme.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#include <windows.ui.xaml.hosting.desktopwindowxamlsource.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Markup.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.UI.Xaml.Automation.Provider.h>
#include <cstdio>
#include "../../adapter-registry.h"

namespace x=winrt::Windows::UI::Xaml;
namespace c=x::Controls;
namespace {
struct Host {
    HWND bridge{};
    int veto{};
    bool custom{};
};
bool closing{}, ready{};
int failures{}, commands{}, mixed{};
void Check(bool ok,const char *label) {
    printf("%s %s\n",ok ? "PASS" : "FAIL",label);
    if (!ok) ++failures;
    fflush(stdout);
}
void FitBody(HWND h, HWND bridge) {
    RECT r{};
    if (bridge && GetClientRect(h,&r) && !IsIconic(h))
        SetWindowPos(bridge,nullptr,0,0,r.right,r.bottom,SWP_NOZORDER|SWP_SHOWWINDOW|SWP_NOACTIVATE);
}
bool Row(HWND h, int commands, bool rtl=false) {
    constexpr int count=3;
    auto menu=GetMenu(h);
    RECT bounds{};
    const auto dpi=GetDpiForWindow(h);
    const auto metrics=RegisterWindowMessageW(L"Macdows.WindowStyler.Diagnostics.v1");
    if (!metrics || !dpi || FAILED(DwmGetWindowAttribute(h,DWMWA_EXTENDED_FRAME_BOUNDS,&bounds,sizeof(bounds))))
        return false;
    RECT client{}, red{}, text{};
    if (!GetClientRect(h,&client)) return false;
    MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&client),2);
    TITLEBARINFOEX info{sizeof(info)};
    SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&info));
    constexpr DWORD hidden=STATE_SYSTEM_UNAVAILABLE|STATE_SYSTEM_INVISIBLE;
    for(int i=0;i<count;++i) {
        const UINT pos=rtl?count-i:i;
        const auto state=GetMenuState(menu,pos,MF_BYPOSITION);
        const auto x=LONG(SendMessageW(h,metrics,16,i));
        const auto y=LONG(SendMessageW(h,metrics,17,i));
        RECT cell{};
        if (GetMenuItemID(menu,pos)!=0xefa0u+i || state==UINT(-1) || !!(state&MFS_DISABLED)!=(i>=commands) ||
            !GetMenuItemRect(h,menu,pos,&cell) || !PtInRect(&cell,POINT{x,y}) ||
            abs(x-bounds.left-MulDiv(18+20*i,dpi,96))>1) {
            printf("slot mismatch commands=%d rtl=%d pos=%u id=%x state=%x x=%ld expected=%d\n",
                   commands,rtl,pos,GetMenuItemID(menu,pos),state,x-bounds.left,MulDiv(18+20*i,dpi,96));
            return false;
        }
    }
    return GetMenuItemCount(menu)==count+1 && GetMenuItemID(menu,rtl?0:count)==0xefa3 &&
        GetMenuItemRect(h,menu,rtl?count:0,&red) && GetMenuItemRect(h,menu,rtl?0:count,&text) &&
        red.left>=bounds.left && red.right>red.left &&
        red.right<=text.left && red.top==text.top && red.bottom<=client.top &&
        (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_BORDER &&
        (info.rgstate[2]&hidden)==hidden && (info.rgstate[3]&hidden)==hidden && (info.rgstate[5]&hidden)==hidden;
}
LRESULT CALLBACK Frame(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto host=reinterpret_cast<Host*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(!host) return DefWindowProcW(h,msg,w,l);
    if(msg==WM_NCCALCSIZE && host->custom) return 0;
    if(msg==WM_NCPAINT && GetMenu(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION) ++mixed;
    if(msg==WM_SIZE) FitBody(h,host->bridge);
    if(msg==WM_CLOSE) {
        if(GetMenu(h)) { ++host->veto; return 0; }
        closing=true;
        return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
void QueueSelection(HWND h, UINT id) {
    SendMessageW(h,WM_ENTERMENULOOP,0,0);
    SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(id,MF_MOUSESELECT),LPARAM(GetMenu(h)));
    SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
    SendMessageW(h,WM_EXITMENULOOP,0,0);
}
void Select(HWND h, UINT id) {
    QueueSelection(h,id);
    SendMessageW(h,WM_COMMAND,id,0);
}
}
int wmain(int argc,wchar_t** argv) try {
    const bool owned=argc==3 && !wcscmp(argv[2],L"--owned");
    const bool noTabs=argc==4 && !wcscmp(argv[2],L"--no-tabs");
    const bool composed=noTabs || (argc==3 && !wcscmp(argv[2],L"--composed"));
    const bool pages=argc==3 && !wcscmp(argv[2],L"--pages");
    const bool compact=argc==3 && !wcscmp(argv[2],L"--fixed-main");
    if(argc!=2 && !owned && !composed && !pages && !compact) return 2;
    FILE *file{};
    if(_wfreopen_s(&file,argv[1],L"w",stdout)) return 3;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    auto manager=x::Hosting::WindowsXamlManager::InitializeForCurrentThread();
    x::Hosting::DesktopWindowXamlSource source;
    auto native=source.as<IDesktopWindowXamlSourceNative2>();
    const auto xml=LR"(<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
        xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
        <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="*"/></Grid.RowDefinitions>
        <Grid x:Name="Business"><Grid.ColumnDefinitions><ColumnDefinition Width="Auto"/><ColumnDefinition Width="Auto"/></Grid.ColumnDefinitions>
            <AppBarButton x:Name="Rules" Label="Rules"/><TextBlock Grid.Column="1" Text="Settings"/></Grid>
        <SplitView Grid.Row="1"><TextBox x:Name="Editor" Text="client selection"/></SplitView>
        </Grid>)";
    auto content=x::Markup::XamlReader::Load(xml).as<c::Grid>();
    auto business=content.FindName(L"Business").as<c::Grid>();
    auto rules=content.FindName(L"Rules").as<c::AppBarButton>();
    auto editor=content.FindName(L"Editor").as<c::TextBox>();
    rules.Click([](auto&&,auto&&){++commands;});
    source.Content(content);
    WNDCLASSW type{};
    type.hInstance=GetModuleHandleW(nullptr);
    type.lpfnWndProc=Frame;
    type.lpszClassName=L"DesktopIslandFrameTest";
    winrt::check_bool(RegisterClassW(&type));
    Host primary{}, dialog{};
    x::Hosting::DesktopWindowXamlSource second{nullptr};
    winrt::com_ptr<IDesktopWindowXamlSourceNative2> secondNative;
    const DWORD chrome=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|(compact ? 0 : WS_THICKFRAME);
    auto h=CreateWindowExW(composed ? WS_EX_NOREDIRECTIONBITMAP : compact ? WS_EX_TOPMOST : 0,
        type.lpszClassName,L"Desktop settings",chrome,CW_USEDEFAULT,CW_USEDEFAULT,compact ? 615 : 800,
        compact ? 121 : 440,nullptr,nullptr,type.hInstance,&primary);
    winrt::check_bool(h!=nullptr);
    winrt::check_hresult(native->AttachToWindow(h));
    winrt::check_hresult(native->get_WindowHandle(&primary.bridge));
    const auto bridge=primary.bridge;
    FitBody(h,bridge);
    RECT originalBody{};
    GetWindowRect(bridge,&originalBody);
    auto bodyStable=[&] {
        RECT client{}, current{};
        if (!GetClientRect(h,&client) || !GetWindowRect(bridge,&current)) return false;
        MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&client),2);
        printf("body before=%ld,%ld,%ld,%ld current=%ld,%ld,%ld,%ld\n",
            originalBody.left,originalBody.top,originalBody.right,originalBody.bottom,
            current.left,current.top,current.right,current.bottom);
        return EqualRect(&current,&originalBody) && EqualRect(&client,&originalBody);
    };
    c::Button pageAction{nullptr};
    int pageCommands=0;
    if(pages) {
        second=x::Hosting::DesktopWindowXamlSource();
        secondNative=second.as<IDesktopWindowXamlSourceNative2>();
        pageAction=c::Button();
        pageAction.Content(winrt::box_value(L"Page action"));
        pageAction.Click([&](auto&&,auto&&){++pageCommands;});
        second.Content(pageAction);
        winrt::check_hresult(secondNative->AttachToWindow(h));
        winrt::check_hresult(secondNative->get_WindowHandle(&dialog.bridge));
        ShowWindow(dialog.bridge,SW_HIDE);
    }
    WTA_OPTIONS theme{7,7};
    SetWindowThemeAttribute(h,WTA_NONCLIENT,&theme,sizeof(theme));
    wchar_t cls[128]{}, module[MAX_PATH]{};
    GetClassNameW(bridge,cls,128);
    GetModuleFileNameW(HMODULE(GetClassLongPtrW(bridge,GCLP_HMODULE)),module,MAX_PATH);
    printf("bridge=%ls module=%ls only=%d style=%lx extended=%lx\n",cls,module,
           GetWindow(h,GW_CHILD)==bridge && !GetWindow(bridge,GW_HWNDNEXT),GetWindowLongW(h,GWL_STYLE),GetWindowLongW(h,GWL_EXSTYLE));
    fflush(stdout);
    HWND child{};
    auto until=[&](auto done) {
        MSG m{};
        while(!done() && !closing && GetMessageW(&m,nullptr,0,0)>0) {
            BOOL handled{};
            if(secondNative && ((child && (m.hwnd==child || IsChild(child,m.hwnd))) ||
                (pages && (m.hwnd==dialog.bridge || IsChild(dialog.bridge,m.hwnd)))))
                winrt::check_hresult(secondNative->PreTranslateMessage(&m,&handled));
            else
                winrt::check_hresult(native->PreTranslateMessage(&m,&handled));
            if(!handled) { TranslateMessage(&m); DispatchMessageW(&m); }
        }
    };
    printf("hostThread=%lu\n",GetCurrentThreadId());
    for(auto pane=GetWindow(h,GW_CHILD);pane;pane=GetWindow(pane,GW_HWNDNEXT)) {
        GetClassNameW(pane,cls,128);
        GetModuleFileNameW(HMODULE(GetClassLongPtrW(pane,GCLP_HMODULE)),module,MAX_PATH);
        printf("direct bridge=%d class=%ls module=%ls thread=%lu style=%lx ex=%lx\n",
            pane==bridge,cls,module,GetWindowThreadProcessId(pane,nullptr),
            GetWindowLongW(pane,GWL_STYLE),GetWindowLongW(pane,GWL_EXSTYLE));
    }
    fflush(stdout);
    auto render=x::Media::CompositionTarget::Rendering([&](auto&&,auto&&){
        if(!ready && IsWindowVisible(h)) {
            ready=true;
            const bool ok=(composed ? (!GetMenu(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION)
                                    : Row(h,2)) && business.Children().Size()==2 && business.Children().GetAt(0)==rules;
            SetPropW(h,L"Macdows.WindowStyler.Sample.FirstVisiblePaint",reinterpret_cast<HANDLE>(INT_PTR(ok?2:3)));
            Check(ok,composed ? "no GDI lights on unredirected body" : "first XAML frame with separate system row");
        }
    });
    ShowWindow(h,SW_SHOWNORMAL);
    until([]{return ready;});
    x::Media::CompositionTarget::Rendering(render);
    if(composed) {
        const auto input=FindWindowExW(bridge,nullptr,L"Windows.UI.Input.InputSite.WindowClass",nullptr);
        printf("input=%p thread=%lu ex=%lx\n",input,input ? GetWindowThreadProcessId(input,nullptr) : 0,GetWindowLongW(h,GWL_EXSTYLE));
        Check(input && (GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_NOREDIRECTIONBITMAP),"composed host and input site");
    }
    if(noTabs) {
        auto module=LoadLibraryExW(argv[3],nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        auto probe=module ? reinterpret_cast<styler::AdapterProbeV1>(GetProcAddress(module,"MacdowsTitleLayoutProbeV1")) : nullptr;
        auto controller=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,0,0,nullptr,nullptr,type.hInstance,nullptr);
        winrt::check_bool(probe && controller);
        styler::AdapterContextV1 context;
        context.window=h;
        context.owner=controller;
        context.adapterId=296;
        const DWORD original=GetWindowLongW(h,GWL_STYLE);
        for (DWORD mode : {DWORD(WS_POPUP),DWORD(WS_BORDER | WS_THICKFRAME)}) {
            const DWORD style=WS_VISIBLE | WS_CLIPSIBLINGS | mode;
            SetWindowLongW(h,GWL_STYLE,LONG(style));
            Check(styler::IsIslandContentStyle(GetWindowLongW(h,GWL_STYLE)) &&
                  probe(&context)==ERROR_NOT_SUPPORTED && !GetPropW(h,styler::OwnerProperty) &&
                  DWORD(GetWindowLongW(h,GWL_STYLE))==style && content.Children().Size()==2 &&
                  business.Children().Size()==2 && business.Children().GetAt(0)==rules && rules.IsEnabled(),
                  mode==WS_POPUP ? "fullscreen body without tabs rejected" : "focus body without tabs rejected");
        }
        SetWindowLongW(h,GWL_STYLE,LONG(original));
        DestroyWindow(controller);
    }
    if(ready && GetMenu(h) && owned) {
        editor.Select(7,9);
        second=x::Hosting::DesktopWindowXamlSource();
        secondNative=second.as<IDesktopWindowXamlSourceNative2>();
        c::Button apply;
        apply.Content(winrt::box_value(L"Apply"));
        apply.Click([](auto&&,auto&&){++commands;});
        second.Content(apply);
        child=CreateWindowExW(WS_EX_DLGMODALFRAME,type.lpszClassName,L"Apply settings",
            WS_POPUP|WS_CAPTION|WS_SYSMENU,0,0,480,260,h,nullptr,type.hInstance,&dialog);
        winrt::check_bool(child!=nullptr);
        winrt::check_hresult(secondNative->AttachToWindow(child));
        winrt::check_hresult(secondNative->get_WindowHandle(&dialog.bridge));
        FitBody(child,dialog.bridge);
        bool presented=false;
        auto first=x::Media::CompositionTarget::Rendering([&](auto&&,auto&&){
            if(presented || !IsWindowVisible(child)) return;
            presented=true;
            const bool ok=Row(child,1) && GetWindow(child,GW_OWNER)==h && Row(h,2);
            SetPropW(child,L"Macdows.WindowStyler.Sample.FirstVisiblePaint",reinterpret_cast<HANDLE>(INT_PTR(ok?2:3)));
            Check(ok,"owned first XAML frame with one close and independent parent row");
        });
        ShowWindow(child,SW_SHOWNORMAL);
        until([&]{return presented;});
        x::Media::CompositionTarget::Rendering(first);
        if(presented && GetMenu(child)) {
            Select(child,0xefa1);
            Select(child,0xefa2);
            Check(!IsIconic(child) && !IsZoomed(child) && Row(child,1),"owned inactive slots stay inert");
            auto ex=GetWindowLongW(child,GWL_EXSTYLE);
            SetWindowLongW(child,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
            SendMessageW(child,WM_THEMECHANGED,0,0);
            Check(Row(child,1,true) && Row(h,2),"owned mirror and theme");
            QueueSelection(child,0xefa0);
            SetWindowLongW(child,GWL_STYLE,GetWindowLongW(child,GWL_STYLE)&~WS_SYSMENU);
            Check(!GetMenu(child) && (GetWindowLongW(child,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
                  Row(h,2),"no lights without system commands");
            SetWindowLongW(child,GWL_STYLE,GetWindowLongW(child,GWL_STYLE)|WS_SYSMENU);
            SendMessageW(child,WM_COMMAND,0xefa0,0);
            Check(Row(child,1,true) && dialog.veto==0,"restored close ignores stale command");
            Select(child,0xefa0);
            Check(dialog.veto==1 && primary.veto==0 && Row(child,1,true),"owned close veto independent of parent");
            SetWindowLongW(child,GWL_EXSTYLE,ex);
            x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(apply)
                .as<x::Automation::Provider::IInvokeProvider>().Invoke();
            until([]{return commands!=0;});
            Check(commands==1 && second.Content()==apply && apply.IsEnabled() && Row(child,1) &&
                  editor.SelectedText()==L"selection" && !mixed,"owned business action and preserved parent selection");
        }
    } else if(ready && GetMenu(h)) {
        if(compact) Check(bodyStable(),"fixed bridge retains client area");
        if(pages) {
            editor.Select(7,9);
            auto bar=GetMenu(h);
            QueueSelection(h,0xefa0);
            ShowWindow(bridge,SW_HIDE);
            FitBody(h,dialog.bridge);
            SendMessageW(h,WM_COMMAND,0xefa0,0);
            Check(primary.veto==0 && Row(h,2) && GetMenu(h)==bar,"island switch cancels old close");
            SendMessageW(h,WM_THEMECHANGED,0,0);
            x::Automation::Peers::ButtonAutomationPeer(pageAction)
                .as<x::Automation::Provider::IInvokeProvider>().Invoke();
            until([&]{return pageCommands!=0;});
            Check(pageCommands==1 && second.Content()==pageAction && Row(h,2),"second island command and theme");
            QueueSelection(h,0xefa0);
            ShowWindow(dialog.bridge,SW_HIDE);
            FitBody(h,bridge);
            second.Content(nullptr);
            secondNative=nullptr;
            second.Close();
            SendMessageW(h,WM_COMMAND,0xefa0,0);
            Check(primary.veto==0 && Row(h,2) && editor.SelectedText()==L"selection",
                  "remove second island, restore first selection");
        }
        editor.Select(7,9);
        auto invoke=x::Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(rules)
            .as<x::Automation::Provider::IInvokeProvider>();
        invoke.Invoke();
        until([]{return commands!=0;});
        Check(commands==1 && editor.SelectedText()==L"selection","application button and selection");
        Select(h,0xefa2);
        Check(!IsZoomed(h) && Row(h,2),"disabled zoom stays inert");
        Select(h,0xefa1);
        Check(IsIconic(h),"minimize");
        ShowWindow(h,SW_RESTORE);
        if(compact) {
            Check(Row(h,2) && bodyStable(),"fixed bridge restored with zoom disabled");
        } else {
            SetWindowLongW(h,GWL_STYLE,GetWindowLongW(h,GWL_STYLE)|WS_MAXIMIZEBOX|WS_CAPTION);
            Check(Row(h,3),"add maximize and refresh caption");
            SetWindowLongW(h,GWL_STYLE,GetWindowLongW(h,GWL_STYLE)&~WS_MAXIMIZEBOX);
        }
        auto ex=GetWindowLongW(h,GWL_EXSTYLE);
        SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
        content.FlowDirection(x::FlowDirection::RightToLeft);
        SendMessageW(h,WM_THEMECHANGED,0,0);
        Check(Row(h,2,true),"physical left after direction and theme");
        Select(h,0xefa0);
        Check(primary.veto==1 && commands==1,"red veto");
        SetWindowLongW(h,GWL_EXSTYLE,ex);
        for(bool client:{true,false}) {
            primary.custom=client;
            SetWindowPos(h,nullptr,0,0,0,0,SWP_FRAMECHANGED|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
            Check(client ? !GetMenu(h) : Row(h,2),client ? "custom frame" : "return to system frame");
        }
        Check(!mixed && business.Children().GetAt(0)==rules && rules.IsEnabled() &&
              editor.SelectedText()==L"selection","no mixed caption and no client changes");
    }
    if(!composed) until([]{return closing;});
    if(child) {
        Check(!GetMenu(child) && (GetWindowLongW(child,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
              GetParent(dialog.bridge)==child && dialog.veto==1 && primary.veto==0,"owned detach");
        second.Content(nullptr);
        dialog.bridge=nullptr;
        secondNative=nullptr;
        second.Close();
        DestroyWindow(child);
    }
    Check(ready && (owned ? dialog.veto : primary.veto)==(composed ? 0 : 1) && !GetMenu(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
          GetParent(bridge)==h && business.Children().GetAt(0)==rules,"detach");
    if(compact) Check(bodyStable(),"original bridge bounds after detach");
    source.Content(nullptr);
    primary.bridge=nullptr;
    source.Close();
    DestroyWindow(h);
    printf("failures=%d\n",failures);
    return failures ? 1 : 0;
} catch (winrt::hresult_error const& e) {
    printf("FAIL HRESULT %lx %ls\n",e.code().value,e.message().c_str());
    return 8;
}
