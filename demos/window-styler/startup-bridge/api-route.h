#pragma once
#include "local-thread.h"
#include "local-bootstrap.h"
#include "../adapter-window-role.h"
#include "../third_party/minhook/include/MinHook.h"
#include <memory>
#include <array>
namespace styler::startup_bridge::api_route {
struct Configuration { WINEVENTPROC dispatch{}; HWINEVENTHOOK policy{}; };
inline std::mutex configurationMutex;
inline Configuration configuration;
inline bool created{};
inline Configuration Snapshot() { std::scoped_lock lock(configurationMutex); return configuration; }
struct Scope {
    std::unique_ptr<LocalThreadRoute> route;
    explicit Scope(bool eligible,DWORD thread=GetCurrentThreadId()) noexcept {
        const auto prior=GetLastError();
        try {
            if (eligible) {const auto config=Snapshot();
                if (config.dispatch) route=std::make_unique<LocalThreadRoute>(config.dispatch,config.policy,thread);}
        } catch (...) { /* Failure must preserve the original application API. */ }
        SetLastError(prior);
    }
    ULONGLONG Defer(HWND window) noexcept {
        const auto prior=GetLastError();ULONGLONG ticket{};
        try {std::scoped_lock lock(configurationMutex);
            if(route&&configuration.dispatch&&route->Ready()&&route->Matches(configuration.dispatch,configuration.policy))ticket=route->HoldShow(window);
        }catch(...){}
        SetLastError(prior);return ticket;
    }
    ~Scope(){const auto result=GetLastError();route.reset();SetLastError(result);}
};
inline bool CreationEligible(DWORD style, DWORD ex, HWND parent) {
    // For a top-level popup, CreateWindowEx's parent parameter is the owner.
    return !(style & WS_CHILD) && (HasManagedStartupWindowStyle(style, ex) ||
           (IsStandaloneStartupPopupStyle(style, ex) && !parent));
}
inline DWORD WindowThread(HWND window) noexcept {
    const auto prior=GetLastError();
    const auto thread=GetWindowThreadProcessId(window,nullptr);
    SetLastError(prior);return thread;
}
inline bool Eligible(HWND window) {
    const auto prior=GetLastError();
    const auto style=window?GetWindowLongPtrW(window,GWL_STYLE):0;
    const auto ex=window?GetWindowLongPtrW(window,GWL_EXSTYLE):0;
    const bool result=window&&!(style&WS_CHILD)&&CanPrepareAdapterWindow(window,style,ex)&&
        !GetPropW(window,L"Macdows.WindowStyler.Owner.v1")&&!GetPropW(window,L"Macdows.WindowStyler.Request.v1");
    SetLastError(prior);return result;
}
inline decltype(&CreateWindowExW) createW{};
inline decltype(&CreateWindowExA) createA{};
inline decltype(&SetWindowTextW) textW{};
inline decltype(&SetWindowTextA) textA{};
inline decltype(&ShowWindow) show{};
inline decltype(&ShowWindowAsync) showAsync{};
inline decltype(&SetWindowPos) position{};
inline decltype(&CreateDialogIndirectParamW) dialogW{};
inline decltype(&CreateDialogIndirectParamA) dialogA{};
inline thread_local LocalRouteTiming timing;
template<class Create> HWND TimedCreate(bool eligible,Create create) {
    const auto begin=GetTickCount64(),dispatchBegin=LocalThreadRoute::DispatchMs();
    ULONGLONG entered{},returned{};DWORD error{};HWND window{};
    {
        Scope scope(eligible);entered=GetTickCount64();window=create();error=GetLastError();returned=GetTickCount64();
    }
    const auto ended=GetTickCount64();
    timing.thread=GetCurrentThreadId();timing.setupMs=entered-begin;timing.originalMs=returned-entered;
    timing.dispatchMs=LocalThreadRoute::DispatchMs()-dispatchBegin;timing.teardownMs=ended-returned;
    SetLastError(error);return window;
}
inline HWND WINAPI CreateW(DWORD ex,LPCWSTR cls,LPCWSTR title,DWORD style,int x,int y,int w,int h,HWND parent,HMENU menu,HINSTANCE instance,LPVOID param) {
    return TimedCreate(CreationEligible(style,ex,parent),[&]{return createW(ex,cls,title,style,x,y,w,h,parent,menu,instance,param);});
}
inline HWND WINAPI CreateA(DWORD ex,LPCSTR cls,LPCSTR title,DWORD style,int x,int y,int w,int h,HWND parent,HMENU menu,HINSTANCE instance,LPVOID param) {
    return TimedCreate(CreationEligible(style,ex,parent),[&]{return createA(ex,cls,title,style,x,y,w,h,parent,menu,instance,param);});
}
template<class SetText> BOOL UpdatedTitle(HWND window,SetText setText) {
    const bool eligible=Eligible(window);
    const auto thread=eligible?WindowThread(window):0;
    Scope scope(eligible,thread);
    const auto result=setText();
    // Cross-thread WM_SETTEXT is observed on the owning GUI thread. A direct
    // callback on the caller would fail the bridge's thread-affinity check.
    if(thread==GetCurrentThreadId())LocalThreadRoute::TitleChanged(window);
    return result;
}
inline BOOL WINAPI TextW(HWND window,LPCWSTR text){return UpdatedTitle(window,[&]{return textW(window,text);});}
inline BOOL WINAPI TextA(HWND window,LPCSTR text){return UpdatedTitle(window,[&]{return textA(window,text);});}
struct DeferredShow {
    HWND window{};ULONGLONG ticket{};bool accepted{};
    DeferredShow(Scope &scope,HWND target,bool defer):window(target),ticket(defer?scope.Defer(target):0){}
    ~DeferredShow(){if(ticket&&!accepted){const auto error=GetLastError();LocalThreadRoute::CancelShow(window,ticket);SetLastError(error);}}
};
inline bool ShowEligible(HWND window,int command) {return command>=SW_SHOWNORMAL&&command<=SW_FORCEMINIMIZE&&Eligible(window);}
inline BOOL WINAPI Show(HWND window,int command){
    const bool eligible=ShowEligible(window,command);
    const auto thread=eligible?WindowThread(window):0;
    Scope scope(eligible,thread);
    DeferredShow deferred(scope,window,eligible&&thread!=GetCurrentThreadId());
    if(thread==GetCurrentThreadId())LocalThreadRoute::PrepareShow(window);
    const auto result=show(window,command);
    // ShowWindow returns the previous visibility, not success. A hidden
    // window's FALSE result must not cancel a still queued first display.
    deferred.accepted=true;return result;
}
inline BOOL WINAPI ShowAsync(HWND window,int command){
    const bool eligible=ShowEligible(window,command);
    const auto thread=eligible?WindowThread(window):0;
    Scope scope(eligible,thread);
    DeferredShow deferred(scope,window,eligible&&thread!=GetCurrentThreadId());
    if(thread==GetCurrentThreadId())LocalThreadRoute::PrepareShow(window);
    const auto result=showAsync(window,command);deferred.accepted=result!=FALSE;return result;
}
inline BOOL WINAPI Position(HWND window,HWND after,int x,int y,int w,int h,UINT flags){
    const bool eligible=(flags&SWP_SHOWWINDOW)&&Eligible(window);
    const auto thread=eligible?WindowThread(window):0;
    Scope scope(eligible,thread);
    DeferredShow deferred(scope,window,eligible&&thread!=GetCurrentThreadId());
    if(thread==GetCurrentThreadId())LocalThreadRoute::PrepareShow(window);
    const auto result=position(window,after,x,y,w,h,flags);deferred.accepted=result!=FALSE;return result;
}
inline HWND WINAPI DialogW(HINSTANCE instance,LPCDLGTEMPLATEW resource,HWND parent,DLGPROC proc,LPARAM data){Scope scope(true);return dialogW(instance,resource,parent,proc,data);}
inline HWND WINAPI DialogA(HINSTANCE instance,LPCDLGTEMPLATEA resource,HWND parent,DLGPROC proc,LPARAM data){Scope scope(true);return dialogA(instance,resource,parent,proc,data);}
struct Hook {const char *name;LPVOID callback;LPVOID *original;LPVOID target{};};
inline std::array<Hook,9> hooks{{
    {"CreateWindowExW",reinterpret_cast<LPVOID>(CreateW),reinterpret_cast<LPVOID*>(&createW)},
    {"CreateWindowExA",reinterpret_cast<LPVOID>(CreateA),reinterpret_cast<LPVOID*>(&createA)},
    {"SetWindowTextW",reinterpret_cast<LPVOID>(TextW),reinterpret_cast<LPVOID*>(&textW)},
    {"SetWindowTextA",reinterpret_cast<LPVOID>(TextA),reinterpret_cast<LPVOID*>(&textA)},
    {"ShowWindowAsync",reinterpret_cast<LPVOID>(ShowAsync),reinterpret_cast<LPVOID*>(&showAsync)},
    {"ShowWindow",reinterpret_cast<LPVOID>(Show),reinterpret_cast<LPVOID*>(&show)},
    {"SetWindowPos",reinterpret_cast<LPVOID>(Position),reinterpret_cast<LPVOID*>(&position)},
    {"CreateDialogIndirectParamW",reinterpret_cast<LPVOID>(DialogW),reinterpret_cast<LPVOID*>(&dialogW)},
    {"CreateDialogIndirectParamA",reinterpret_cast<LPVOID>(DialogA),reinterpret_cast<LPVOID*>(&dialogA)}
}};
inline DWORD Arm(WINEVENTPROC dispatch,HWINEVENTHOOK policy) {
    // Called only from the serialized installer. Trampolines remain alive
    // until process exit so an in-flight original call is never unmapped.
    if(!created){
        if(MH_Initialize()!=MH_OK)return ERROR_DLL_INIT_FAILED;
        auto module=GetModuleHandleW(L"user32.dll");
        for(auto &hook:hooks){
            hook.target=reinterpret_cast<LPVOID>(GetProcAddress(module,hook.name));
            const auto result=hook.target?MH_CreateHook(hook.target,hook.callback,hook.original):MH_ERROR_FUNCTION_NOT_FOUND;
            if(result!=MH_OK){
                for(auto &entry:hooks)if(entry.original&&*entry.original){MH_RemoveHook(entry.target);*entry.original=nullptr;}
                MH_Uninitialize();return ERROR_NOT_SUPPORTED;
            }
        }
        for(auto &hook:hooks)MH_QueueEnableHook(hook.target);
        if(MH_ApplyQueued()!=MH_OK)return ERROR_NOT_SUPPORTED;
        created=true;
    }
    if(!LocalThreadRoute::StartInstaller())return ERROR_NOT_ENOUGH_MEMORY;
    std::scoped_lock lock(configurationMutex);configuration={dispatch,policy};return ERROR_SUCCESS;
}
inline void Revoke() {std::scoped_lock lock(configurationMutex);configuration={};LocalThreadRoute::StopInstaller();LocalThreadRoute::ClearDeferred();}
}
