// Own-thread message transport contracts; no global registration or visible frames.
#include "api.h"
#include "../startup-window-role.h"
#include "local-thread.h"
#include <filesystem>
#include <iostream>
#include <new>
#include <algorithm>
namespace {
constexpr wchar_t Calls[]=L"WindowChanger.BridgeTest.Calls";
struct Traits {bool reject{},zero{},reenter{};unsigned queries{},nested{};
    bool deferUntilCalculated{},calculated{},showInCreate{},frameless{};UINT_PTR createCalls{},showCalls{};};
LRESULT CALLBACK Target(HWND window,UINT message,WPARAM wp,LPARAM lp){
    if(message==WM_NCCREATE)SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
    const auto traits=reinterpret_cast<Traits*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if(message==WM_GETTEXTLENGTH&&traits&&traits->deferUntilCalculated&&!traits->calculated)return 0;
    if(message==WM_NCCALCSIZE&&traits){traits->calculated=true;if(traits->frameless)return 0;}
    if(message==WM_CREATE&&traits&&traits->showInCreate){
        traits->createCalls=reinterpret_cast<UINT_PTR>(GetPropW(window,Calls));ShowWindow(window,SW_SHOWNOACTIVATE);
    }
    if(message==WM_SHOWWINDOW&&wp&&traits)traits->showCalls=reinterpret_cast<UINT_PTR>(GetPropW(window,Calls));
    if(message==WM_GETTEXTLENGTH&&traits&&traits->reenter){++traits->queries;if(++traits->nested<=3)SendMessageW(window,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"Reentrant actual title"));--traits->nested;}
    if(message==WM_SETTEXT&&traits){
        if(traits->reject){SetLastError(0x1234);return 0;}
        const auto result=DefWindowProcW(window,message,wp,lp);SetLastError(0x2345);return traits->zero?0:result;
    }
    return DefWindowProcW(window,message,wp,lp);
}
struct Section {HANDLE handle{};void *view{};~Section(){if(view)UnmapViewOfFile(view);if(handle)CloseHandle(handle);}};
}
int wmain(int argc,wchar_t **argv){
    using namespace styler::startup_bridge;if(argc!=3&&argc!=4)return 2;
    const bool localMode=argc==4&&!wcscmp(argv[3],L"--local-thread");if(argc==4&&!localMode)return 2;
    unsigned checks{},failures{};auto check=[&](bool ok,const char *message){++checks;failures+=!ok;std::cout<<(ok?"PASS ":"FAIL ")<<message<<std::endl;return ok;};
    const auto previous=GetThreadDesktop(GetCurrentThreadId());const auto name=L"WindowChanger-StartupTest-message-contract-"+std::to_wstring(GetCurrentProcessId());
    auto desktop=CreateDesktopW(name.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);if(!check(desktop&&SetThreadDesktop(desktop),"isolate real GUI-message contracts on an owned desktop"))return 1;
    auto module=LoadLibraryExW(argv[1],nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    auto entry=[&](const char *plain,const char *decorated){auto value=module?GetProcAddress(module,plain):nullptr;return value?value:module?GetProcAddress(module,decorated):nullptr;};
    auto before=reinterpret_cast<HOOKPROC>(entry("MacdowsStartupBefore","_MacdowsStartupBefore@12"));auto after=reinterpret_cast<HOOKPROC>(entry("MacdowsStartupAfter","_MacdowsStartupAfter@12"));
    if(!check(before&&after,"load both explicit message route exports"))return 1;
    const auto instance=GetModuleHandleW(nullptr);WNDCLASSW host{},target{};host.hInstance=target.hInstance=instance;host.lpfnWndProc=DefWindowProcW;target.lpfnWndProc=Target;
    host.lpszClassName=HostClass;target.lpszClassName=L"WindowChanger.StartupMessage.Contract";RegisterClassW(&host);RegisterClassW(&target);
    auto owner=CreateWindowW(HostClass,L"Owned message publisher",0,0,0,0,0,nullptr,nullptr,instance,nullptr);
    const auto token=reinterpret_cast<HWINEVENTHOOK>(static_cast<UINT_PTR>(GetCurrentProcessId())+0x70000);Section section;
    section.handle=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Policy),PolicyName(token).c_str());
    if(section.handle)section.view=MapViewOfFile(section.handle,FILE_MAP_WRITE,0,0,sizeof(Policy));
    if(!check(owner&&section.view,"create the owned policy and its exact publisher"))return 1;
    auto policy=new(section.view) Policy;policy->owner=owner;policy->targetPid=GetCurrentProcessId();const auto path=std::filesystem::absolute(argv[2]).wstring();if(path.size()>=std::size(policy->implementation))return 2;std::copy_n(path.c_str(),path.size()+1,policy->implementation);
    HHOOK first{},second{};std::unique_ptr<LocalThreadRoute> local;
    if(localMode){auto dispatch=reinterpret_cast<WINEVENTPROC>(entry("MacdowsStartupBridge","_MacdowsStartupBridge@28"));
        if(dispatch)local=std::make_unique<LocalThreadRoute>(dispatch,token);
    }else{first=SetWindowsHookExW(WH_CALLWNDPROC,before,nullptr,GetCurrentThreadId());second=SetWindowsHookExW(WH_CALLWNDPROCRET,after,nullptr,GetCurrentThreadId());}
    if(!check(localMode?(local&&local->Error()==ERROR_SUCCESS):(first&&second),"install only the current owned GUI thread without a hook-module slot"))return 1;
    auto publish=[&](bool yes){for(auto event:{EVENT_OBJECT_CREATE,EVENT_OBJECT_NAMECHANGE})if(yes)SetPropW(owner,HookProperty(event),token);else RemovePropW(owner,HookProperty(event));};
    auto create = [&](Traits &traits, const wchar_t *title = L"") {
        const DWORD frame = *title ? WS_OVERLAPPEDWINDOW : WS_CAPTION | WS_THICKFRAME;
        const DWORD style = traits.frameless ? WS_POPUP | WS_THICKFRAME | WS_SYSMENU : frame;
        return CreateWindowW(target.lpszClassName, title, style, 0, 0, 600, 360, nullptr, nullptr, instance, &traits);
    };
    auto calls=[&](HWND window){return reinterpret_cast<UINT_PTR>(GetPropW(window,Calls));};
    Traits normal;auto window=create(normal,L"Unpublished target");publish(false);SendMessageW(window,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"No publisher"));check(!calls(window),"an unpublished owner cannot inject during actual title messages");
    publish(true);policy->targetPid=GetCurrentProcessId()+1;SendMessageW(window,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"Wrong target"));check(!calls(window),"a policy for a different process cannot dispatch");policy->targetPid=GetCurrentProcessId();
    SendMessageW(window,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"Published target"));const auto titleError=GetLastError();check(calls(window)==1,"a completed real title update reaches the published payload exactly once");check(titleError==0x2345,"message transport preserves the application handler LastError");
    SendMessageW(window,WM_TIMER,1,0);check(calls(window)==1,"unrelated real GUI messages do not dispatch a payload");
    publish(false);SendMessageW(window,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"Revoked target"));check(calls(window)==1,"revocation prevents later real message dispatch without stale cached policy");DestroyWindow(window);publish(true);
    Traits empty;empty.reject=true;window=create(empty);SendMessageW(window,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"Rejected text"));check(!GetWindowTextLengthW(window)&&!calls(window),"rejected title text leaves the actual empty HWND unmodified");DestroyWindow(window);
    Traits zero;zero.zero=true;window=create(zero);auto result=SendMessageW(window,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"Actual title with zero result"));check(!result&&calls(window)==1,"a zero-result handler with a real title dispatches once and retains its return value");DestroyWindow(window);
    Traits recursion;window=create(recursion);recursion.reenter=true;SendMessageW(window,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"Outer title"));
    check(calls(window)==1&&recursion.queries<=2,"application reentry during title discovery cannot recursively dispatch the same transport");DestroyWindow(window);
    for(bool frameless:{false,true}){
        Traits creation;creation.deferUntilCalculated=creation.showInCreate=true;creation.frameless=frameless;
        window=create(creation,L"Title becomes queryable after non-client calculation");
        std::cout<<"creation-order; local="<<localMode<<"; frameless="<<frameless<<"; calculated="<<creation.calculated
            <<"; at-create="<<creation.createCalls<<"; at-first-show="<<creation.showCalls<<std::endl;
        check(window&&creation.calculated&&creation.createCalls,"prepare before the application can display or draw from its CREATE callback");
        check(window&&creation.showCalls,"the application's self-show callback observes completed preparation");
        if(window)DestroyWindow(window);
    }
    if (!localMode) {
        Traits showRetry;
        window = create(showRetry, L"Deferred title surface");
        const auto beforeShow = calls(window);
        SetPropW(window, CaptionRetryOnShowProperty, owner);
        SendMessageW(window, WM_SHOWWINDOW, TRUE, 0);
        check(window && !IsWindowVisible(window) && showRetry.showCalls == beforeShow + 1 &&
            calls(window) == beforeShow + 2 && !GetPropW(window, CaptionRetryOnShowProperty),
            "a deferred hidden title gets one additional preparation after the show handler");
        SendMessageW(window, WM_SHOWWINDOW, TRUE, 0);
        check(calls(window) == beforeShow + 3, "a later show notification does not repeat the consumed retry");
        if (window) DestroyWindow(window);

        WNDCLASSW directUI = host;
        directUI.lpszClassName = styler::DirectUIHostWindowClass;
        const auto hostClass = RegisterClassW(&directUI);
        directUI.lpszClassName = styler::DirectUIContentWindowClass;
        const auto contentClass = RegisterClassW(&directUI);
        publish(false);
        const auto root = CreateWindowW(styler::DirectUIHostWindowClass, L"DirectUI host",
            WS_OVERLAPPEDWINDOW, 0, 0, 600, 360, nullptr, nullptr, instance, nullptr);
        publish(true);
        const auto unrelated = root ? CreateWindowW(L"STATIC", L"", WS_CHILD,
            0, 0, 10, 10, root, nullptr, instance, nullptr) : nullptr;
        check(unrelated && !calls(root), "an unrelated child does not start preparation for the DirectUI host");
        const auto content = root ? CreateWindowW(styler::DirectUIContentWindowClass, L"", WS_CHILD,
            0, 0, 100, 100, root, nullptr, instance, nullptr) : nullptr;
        check(content && calls(root) == 1 && !IsWindowVisible(root),
            "DirectUI content creation routes preparation to its hidden host");
        if (root) DestroyWindow(root);
        if (contentClass) UnregisterClassW(styler::DirectUIContentWindowClass, instance);
        if (hostClass) UnregisterClassW(styler::DirectUIHostWindowClass, instance);
    }
    publish(false);local.reset();if(second)UnhookWindowsHookEx(second);if(first)UnhookWindowsHookEx(first);DestroyWindow(owner);UnregisterClassW(target.lpszClassName,instance);UnregisterClassW(host.lpszClassName,instance);FreeLibrary(module);
    check(SetThreadDesktop(previous)&&CloseDesktop(desktop),"revoke and release the owned message hooks and desktop");
    std::cout<<"checks="<<checks<<"; failures="<<failures<<"; global-registration-verified=false; compositor-frames-verified=false"<<std::endl;return failures?1:0;
}
