// Stable WinEvent entry point. No toolkit, application name, or styling code.
#include "api.h"
#include "../caption-geometry.h"
#include <cwchar>
#include <iterator>

namespace {
struct PolicyView {
    HANDLE section{};
    const styler::startup_bridge::Policy *policy{};
    ~PolicyView() {
        if (policy) UnmapViewOfFile(policy);
        if (section) CloseHandle(section);
    }
};
struct Implementation {
    std::wstring path;
    WINEVENTPROC callback{};
};
thread_local Implementation implementation;
thread_local bool dispatching{};
thread_local UINT_PTR messageSource{};
struct Dispatch {
    Dispatch() { dispatching = true; }
    ~Dispatch() { dispatching = false; }
};
WINEVENTPROC Resolve(const std::wstring &path, DWORD &error) {
    if (implementation.callback && implementation.path == path) return implementation.callback;
    auto module = LoadLibraryExW(path.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!module) { error = GetLastError(); return nullptr; }
    auto callback = reinterpret_cast<WINEVENTPROC>(GetProcAddress(module, "MacdowsStartupHook"));
    if (!callback) callback = reinterpret_cast<WINEVENTPROC>(GetProcAddress(module, "_MacdowsStartupHook@28"));
    HMODULE pinned{};
    if (!callback) error = ERROR_PROC_NOT_FOUND;
    else if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                 reinterpret_cast<LPCWSTR>(callback), &pinned)) error = GetLastError();
    FreeLibrary(module);
    if (error) return nullptr;
    implementation.path = path;
    implementation.callback = callback;
    return callback;
}
}
extern "C" __declspec(dllexport) void CALLBACK MacdowsStartupBridge(
    HWINEVENTHOOK hook, DWORD event, HWND window, LONG object, LONG child, DWORD eventThread, DWORD time) {
    using namespace styler::startup_bridge;
    if (dispatching || (event != EVENT_OBJECT_CREATE && event != EVENT_OBJECT_NAMECHANGE) ||
        object != OBJID_WINDOW || child != CHILDID_SELF || !window || eventThread != GetCurrentThreadId() ||
        GetPropW(window, L"Macdows.WindowStyler.Owner.v1") ||
        GetPropW(window, L"Macdows.WindowStyler.Request.v1") || IsWindowVisible(window)) return;
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    if ((style & WS_CHILD) || !styler::IsDesktopTopLevelWindow(window)) return;
    DWORD pid{};
    if (GetWindowThreadProcessId(window, &pid) != eventThread || pid != GetCurrentProcessId()) return;
    Dispatch dispatch;
    // Own-thread title discovery can invoke application code and reenter.
    if (!styler::HasStartupWindowIdentity(window, style, GetWindowLongPtrW(window, GWL_EXSTYLE))) return;
    try {
        PolicyView view;
        const auto name = PolicyName(hook);
        view.section = OpenFileMappingW(FILE_MAP_READ, FALSE, name.c_str());
        if (!view.section) return;
        view.policy = static_cast<const Policy *>(MapViewOfFile(view.section, FILE_MAP_READ, 0, 0, sizeof(Policy)));
        if (!view.policy || view.policy->size != sizeof(Policy) || view.policy->version != Version ||
            (view.policy->targetPid != pid && view.policy->targetPid != DesktopTarget) ||
            !view.policy->implementation[0] || view.policy->implementation[std::size(view.policy->implementation)-1]) return;
        const auto owner = view.policy->owner;
        wchar_t ownerClass[64]{};
        if (!GetClassNameW(owner, ownerClass, ARRAYSIZE(ownerClass)) || wcscmp(ownerClass, HostClass) ||
            GetPropW(owner, HookProperty(event)) != hook) return;
        if (view.policy->targetPid == DesktopTarget) {
            const auto parent = static_cast<HWND>(GetPropW(owner, L"Macdows.WindowStyler.Host.Parent.v2"));
            DWORD parentPid{};
            GetWindowThreadProcessId(parent, &parentPid);
            static const auto identity = CurrentIdentity();
            if (!parentPid || parentPid == pid ||
                reinterpret_cast<UINT_PTR>(GetPropW(parent, L"Macdows.WindowStyler.StartupExclude.v1")) == pid ||
                !IsValidSid(const_cast<BYTE *>(identity.user)) || !IsValidSid(const_cast<BYTE *>(view.policy->identity.user)) ||
                !EqualSid(const_cast<BYTE *>(identity.user), const_cast<BYTE *>(view.policy->identity.user)) ||
                identity.integrity > view.policy->identity.integrity) return;
        }
        const std::wstring path(view.policy->implementation);
        // Only absolute paths published by the controlling host are accepted.
        if (!((path.size() >= 3 && path[1] == L':' && (path[2] == L'\\' || path[2] == L'/')) ||
              (path.size() >= 3 && path[0] == L'\\' && path[1] == L'\\'))) return;
        DWORD error{};
        auto callback = Resolve(path, error);
        if (!callback) {
            SetPropW(window, ErrorProperty, reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(error)));
            return;
        }
        // Keep the entry point and its TLS alive across asynchronous unhooking.
        HMODULE pinned{};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                reinterpret_cast<LPCWSTR>(&MacdowsStartupBridge), &pinned)) return;
        if (GetPropW(owner, HookProperty(event)) != hook) return;
        RemovePropW(window, ErrorProperty);
        callback(hook, event, window, object, child, eventThread, time);
        static const bool traceSource = [] {
            wchar_t value[2]{};
            return GetEnvironmentVariableW(L"MACDOWS_TRACE_STARTUP_SOURCE", value, std::size(value)) == 1 &&
                value[0] == L'1';
        }();
        if (traceSource && GetPropW(window, L"Macdows.WindowStyler.Startup.Synchronous.v1") == owner &&
            GetPropW(window, L"Macdows.WindowStyler.Owner.v1") == owner) {
            const auto source = messageSource ? messageSource :
                static_cast<UINT_PTR>(MAKELONG(event, static_cast<WORD>(SourceTrace::WinEvent)));
            SetPropW(window, SourceTraceProperty, reinterpret_cast<HANDLE>(source));
        }
    } catch (...) {
        // Never unwind through the application's WinEvent dispatch boundary.
        SetPropW(window, ErrorProperty, reinterpret_cast<HANDLE>(ERROR_NOT_ENOUGH_MEMORY));
    }
}

// Before-show desktop message transport. Session publishes both policies before
// installing these hooks. Resolve only published policies; never derive an
// implementation path from a target or application identity.
namespace {
struct MessageDispatch {
    MessageDispatch(UINT message, styler::startup_bridge::SourceTrace source) {
        messageSource = static_cast<UINT_PTR>(MAKELONG(message, static_cast<WORD>(source)));
    }
    ~MessageDispatch() { messageSource = 0; }
};
void RouteStartupMessage(HWND window, DWORD event, UINT message, styler::startup_bridge::SourceTrace source){
    using namespace styler::startup_bridge;
    if(messageSource||dispatching||!window||GetPropW(window,L"Macdows.WindowStyler.Owner.v1")||
       GetPropW(window,L"Macdows.WindowStyler.Request.v1")||IsWindowVisible(window))return;
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    if ((style & WS_CHILD) || !styler::IsDesktopTopLevelWindow(window)) return;
    DWORD pid{};
    if(GetWindowThreadProcessId(window,&pid)!=GetCurrentThreadId()||pid!=GetCurrentProcessId())return;
    MessageDispatch scope(message, source);
    if (!styler::HasStartupWindowIdentity(window, style, GetWindowLongPtrW(window, GWL_EXSTYLE))) return;
    // The same bounded discovery applies to every GUI technology. The bridge
    // revalidates target PID, publisher identity, publication and exact policy.
    HWND owner{};
    for(unsigned visited=0;visited<64;++visited){
        owner=FindWindowExW(nullptr,owner,HostClass,nullptr);
        if(!owner)break;
        auto policy=reinterpret_cast<HWINEVENTHOOK>(GetPropW(owner,HookProperty(event)));
        if(!policy)continue;
        MacdowsStartupBridge(policy,event,window,OBJID_WINDOW,CHILDID_SELF,GetCurrentThreadId(),GetTickCount());
        if(GetPropW(window,L"Macdows.WindowStyler.Owner.v1")||GetPropW(window,L"Macdows.WindowStyler.Request.v1"))break;
    }
}

void RouteDirectUIHost(HWND child) {
    if (messageSource || dispatching || !(GetWindowLongPtrW(child, GWL_STYLE) & WS_CHILD))
        return;
    wchar_t className[32]{};
    if (!GetClassNameW(child, className, ARRAYSIZE(className)) || wcscmp(className, styler::DirectUIContentWindowClass))
        return;
    const auto parent = GetAncestor(child, GA_PARENT);
    if (parent && GetClassNameW(parent, className, ARRAYSIZE(className)) &&
        !wcscmp(className, styler::DirectUIHostWindowClass))
        RouteStartupMessage(parent, EVENT_OBJECT_CREATE, WM_CREATE,
                            styler::startup_bridge::SourceTrace::AfterChildCreate);
}
}
extern "C" __declspec(dllexport) LRESULT CALLBACK MacdowsStartupBefore(int code,WPARAM wp,LPARAM lp){
    const auto prior=GetLastError();
    try{if(code>=0&&lp){
        const auto &message=*reinterpret_cast<const CWPSTRUCT*>(lp);
        // CREATE can synchronously show or draw before its handler returns.
        if(message.message==WM_CREATE||(message.message==WM_SHOWWINDOW&&message.wParam)||
           (message.message==WM_WINDOWPOSCHANGING&&message.lParam&&
            (reinterpret_cast<const WINDOWPOS*>(message.lParam)->flags&SWP_SHOWWINDOW)))
            RouteStartupMessage(message.hwnd, EVENT_OBJECT_CREATE, message.message,
                                styler::startup_bridge::SourceTrace::BeforeMessage);
    }}catch(...){/* Never unwind through the application's hook chain. */}
    SetLastError(prior);return CallNextHookEx(nullptr,code,wp,lp);
}
extern "C" __declspec(dllexport) LRESULT CALLBACK MacdowsStartupAfter(int code,WPARAM wp,LPARAM lp){
    const auto prior=GetLastError();
    try{if(code>=0&&lp){
        const auto &message=*reinterpret_cast<const CWPRETSTRUCT*>(lp);
        if((message.message==WM_NCCREATE&&message.lResult)||
           (message.message==WM_CREATE&&message.lResult!=-1)||message.message==WM_INITDIALOG) {
            RouteStartupMessage(message.hwnd, EVENT_OBJECT_CREATE, message.message,
                                styler::startup_bridge::SourceTrace::AfterMessage);
            if (message.message == WM_CREATE) RouteDirectUIHost(message.hwnd);
        } else if (message.message == WM_SHOWWINDOW && message.wParam && !messageSource && !dispatching &&
                   RemovePropW(message.hwnd, styler::startup_bridge::CaptionRetryOnShowProperty)) {
            // The application's show handler can finish building its title.
            // Route once after it returns, while the HWND is still hidden.
            RouteStartupMessage(message.hwnd, EVENT_OBJECT_CREATE, message.message,
                                styler::startup_bridge::SourceTrace::AfterMessage);
            RemovePropW(message.hwnd, styler::startup_bridge::CaptionRetryOnShowProperty);
        } else if(message.message==WM_SETTEXT)
            RouteStartupMessage(message.hwnd, EVENT_OBJECT_NAMECHANGE, message.message,
                                styler::startup_bridge::SourceTrace::AfterMessage);
    }}catch(...){/* Never unwind through the application's hook chain. */}
    SetLastError(prior);return CallNextHookEx(nullptr,code,wp,lp);
}
