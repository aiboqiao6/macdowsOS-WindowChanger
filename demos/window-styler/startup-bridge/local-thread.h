#pragma once
#include <windows.h>
#include <map>
#include <mutex>
#include <atomic>
#include <memory>
#include <deque>

namespace styler::startup_bridge {
// Process-local experiment. Requires prior loading and installation for each GUI
// thread; it cannot bootstrap an arbitrary new process or future GUI thread.
// The caller revokes published policy before cross-thread teardown. Callbacks
// already in flight still validate that publication inside the real bridge.
class LocalThreadRoute {
    struct Route {
        WINEVENTPROC dispatch{}; HWINEVENTHOOK policy{}; DWORD thread{};
        HHOOK before{},after{};
        HANDLE threadHandle{},exitWait{};std::mutex waitMutex;
        bool WatchExit();
        ~Route();
    };
    struct Slot { std::weak_ptr<Route> state; const Route *identity{}; };
    // Cross-thread API requests install from the existing persistent installer.
    // A GUI thread may own its own hooks for its lifetime; a short-lived foreign
    // caller must not own hooks that survive its return or thread exit.
    struct InstallRequest {DWORD thread{};HHOOK before{},after{};DWORD error{};HANDLE done{};};
    inline static std::mutex installerMutex;
    inline static std::deque<InstallRequest*> installQueue;
    inline static DWORD installerThread{};
    inline static bool installerStopped{};
    static void InstallHere(InstallRequest &request) {
        request.before=SetWindowsHookExW(WH_CALLWNDPROC,Before,nullptr,request.thread);
        if(request.before)request.after=SetWindowsHookExW(WH_CALLWNDPROCRET,After,nullptr,request.thread);
        if(!request.before||!request.after)request.error=GetLastError();
    }
    static void InstallHooks(InstallRequest &request) {
        bool queued{};
        {std::scoped_lock lock(installerMutex);
         if(installerStopped){request.error=ERROR_OPERATION_ABORTED;return;}
         if(installerThread&&installerThread!=GetCurrentThreadId()&&request.thread!=GetCurrentThreadId()){
             request.done=CreateEventW(nullptr,FALSE,FALSE,nullptr);
             if(!request.done){request.error=GetLastError();return;}
             try{installQueue.push_back(&request);}catch(...){CloseHandle(request.done);request.done=nullptr;throw;}
             SetEvent(InstallerEvent());queued=true;
         }}
        if(queued){WaitForSingleObject(request.done,INFINITE);CloseHandle(request.done);request.done=nullptr;}
        else InstallHere(request);
    }
    inline static std::mutex mutex;
    inline static std::map<DWORD, Slot> routes;
    struct Pending { HWND window{};std::shared_ptr<Route> route; };
    using PendingKey=std::pair<UINT_PTR,ULONGLONG>;
    inline static std::mutex pendingMutex;
    using PendingMap=std::map<PendingKey,Pending>;
    static PendingMap &Deferred() {
        // This module is pinned in API mode. Never destroy live route leases
        // from CRT/DllMain process-detach callbacks under the loader lock.
        static auto *value=new PendingMap;return *value;
    }
    inline static std::atomic<ULONGLONG> nextTicket{};
    std::shared_ptr<Route> route_;
    DWORD error_{};
    static std::shared_ptr<Route> Find(DWORD thread) {
        std::scoped_lock lock(mutex);
        const auto found=routes.find(thread);
        return found==routes.end()?nullptr:found->second.state.lock();
    }
    static void Retire(const Route *route) {
        std::scoped_lock lock(mutex);
        const auto found=routes.find(route->thread);
        if(found!=routes.end()&&found->second.identity==route)routes.erase(found);
    }
    inline static std::atomic<DWORD> beforeCalls{}, afterCalls{}, forwardCalls{};
    inline static thread_local ULONGLONG dispatchMs{};
    static std::shared_ptr<Route> Forward(HWND window, DWORD event) {
        if (!window || GetPropW(window, L"Macdows.WindowStyler.Owner.v1") ||
            GetPropW(window, L"Macdows.WindowStyler.Request.v1") || IsWindowVisible(window) ||
            (GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD)) return {};
        auto route=Find(GetCurrentThreadId());
        if(!route)return {};
        ++forwardCalls;
        const auto begin=GetTickCount64();
        route->dispatch(route->policy, event, window, OBJID_WINDOW, CHILDID_SELF, GetCurrentThreadId(), GetTickCount());
        dispatchMs+=GetTickCount64()-begin;
        return route;
    }
    static LRESULT CALLBACK Before(int code, WPARAM wp, LPARAM lp) {
        const auto prior=GetLastError();
        ++beforeCalls;
        std::shared_ptr<Route> delivery;
        try {
            delivery=Find(GetCurrentThreadId());
            if (code >= 0 && lp) {
                auto &message = *reinterpret_cast<const CWPSTRUCT *>(lp);
                if(message.message==WM_NCDESTROY)CompleteDeferred(message.hwnd);

                // Prepare before application CREATE code can call ShowWindow.
                if (message.message == WM_CREATE || (message.message == WM_SHOWWINDOW && message.wParam) ||
                    (message.message == WM_WINDOWPOSCHANGING && message.lParam &&
                     (reinterpret_cast<WINDOWPOS *>(message.lParam)->flags & SWP_SHOWWINDOW)))
                    Forward(message.hwnd, EVENT_OBJECT_CREATE);
            }
        } catch (...) { /* Never unwind across the application's message dispatch. */ }
        SetLastError(prior);
        const auto result=CallNextHookEx(nullptr,code,wp,lp);
        const auto error=GetLastError();delivery.reset();SetLastError(error);
        return result;
    }
    static LRESULT CALLBACK After(int code, WPARAM wp, LPARAM lp) {
        const auto prior=GetLastError();
        ++afterCalls;
        std::shared_ptr<Route> delivery;
        try {
            delivery=Find(GetCurrentThreadId());
            if (code >= 0 && lp) {
                auto &message = *reinterpret_cast<const CWPRETSTRUCT *>(lp);
                if((message.message==WM_SHOWWINDOW&&message.wParam)||
                   (message.message==WM_WINDOWPOSCHANGED&&message.lParam&&
                    (reinterpret_cast<WINDOWPOS*>(message.lParam)->flags&SWP_SHOWWINDOW)))CompleteDeferred(message.hwnd);

                if ((message.message == WM_CREATE && message.lResult != -1) || message.message == WM_INITDIALOG)
                    Forward(message.hwnd, EVENT_OBJECT_CREATE);
                // A custom window procedure may update its HWND title and return zero.
                // The bridge validates the actual nonempty title before attachment.
                else if (message.message == WM_SETTEXT)
                    Forward(message.hwnd, EVENT_OBJECT_NAMECHANGE);
            }
        } catch (...) { /* Never unwind across the application's message dispatch. */ }
        SetLastError(prior);
        const auto result=CallNextHookEx(nullptr,code,wp,lp);
        const auto error=GetLastError();delivery.reset();SetLastError(error);
        return result;
    }
  public:
    LocalThreadRoute(WINEVENTPROC dispatch, HWINEVENTHOOK policy, DWORD thread = GetCurrentThreadId()) {
        DWORD owner = thread == GetCurrentThreadId() ? GetCurrentProcessId() : 0;
        if (!owner) {
            auto probe = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, thread);
            if (probe) { owner = GetProcessIdOfThread(probe); CloseHandle(probe); }
        }
        if (!dispatch || !policy || owner != GetCurrentProcessId()) { error_ = ERROR_INVALID_PARAMETER; return; }
        if(auto current=Find(thread)) {
            if(current->dispatch==dispatch&&current->policy==policy)route_=std::move(current);
            else error_=ERROR_ALREADY_EXISTS;
            return;
        }
        // Install before publication: another caller must never acquire a
        // half-installed pair. Concurrent candidates converge under the lock;
        // losing candidates unhook outside the registry lock.
        auto candidate=std::make_shared<Route>();
        candidate->dispatch=dispatch;candidate->policy=policy;candidate->thread=thread;
        InstallRequest request{};request.thread=thread;InstallHooks(request);
        candidate->before=request.before;candidate->after=request.after;
        if(!candidate->before||!candidate->after){error_=request.error;return;}
        std::shared_ptr<Route> current;
        {
            std::scoped_lock lock(mutex);
            auto &slot=routes[thread];
            current=slot.state.lock();
            if(current) {
                if(current->dispatch==dispatch&&current->policy==policy)route_=std::move(current);
                else error_=ERROR_ALREADY_EXISTS;
            } else {route_=candidate;slot={candidate,candidate.get()};}
        }
    }
    ~LocalThreadRoute() = default;
    LocalThreadRoute(const LocalThreadRoute &) = delete;
    LocalThreadRoute &operator=(const LocalThreadRoute &) = delete;
    static HANDLE InstallerEvent() {
        static const HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);return event;
    }
    static bool StartInstaller() {
        if(!InstallerEvent()||!CleanupEvent())return false;
        std::scoped_lock lock(installerMutex);installerThread=GetCurrentThreadId();installerStopped=false;return true;
    }
    static void ServiceInstalls() {
        for(;;){InstallRequest *request{};
            {std::scoped_lock lock(installerMutex);if(installQueue.empty())break;request=installQueue.front();installQueue.pop_front();}
            InstallHere(*request);SetEvent(request->done);
        }
    }
    static void StopInstaller() {
        std::scoped_lock lock(installerMutex);installerStopped=true;installerThread=0;
        for(auto request:installQueue){request->error=ERROR_OPERATION_ABORTED;SetEvent(request->done);}installQueue.clear();
    }
    bool Matches(WINEVENTPROC dispatch,HWINEVENTHOOK policy) const {return route_&&route_->dispatch==dispatch&&route_->policy==policy;}
    // The wait callback owns no route/context and performs no USER32 work.
    // Its event lives for this pinned experimental module's process lifetime.
    static HANDLE CleanupEvent() {
        static const HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);return event;
    }
    static VOID CALLBACK ThreadExited(void *event,BOOLEAN) {SetEvent(static_cast<HANDLE>(event));}
    ULONGLONG HoldShow(HWND window) {
        if(!Ready()||!route_->WatchExit())return 0;
        const auto ticket=++nextTicket;
        std::scoped_lock lock(pendingMutex);
        Deferred().emplace(PendingKey{reinterpret_cast<UINT_PTR>(window),ticket},Pending{window,route_});return ticket;
    }
    static void CancelShow(HWND window,ULONGLONG ticket) {
        PendingMap::node_type retired;
        {std::scoped_lock lock(pendingMutex);retired=Deferred().extract({reinterpret_cast<UINT_PTR>(window),ticket});}
    }
    static void CompleteDeferred(HWND window) {
        // Route destruction unregisters waits and unhooks; extract every
        // completed lease before leaving the lock and destroying it.
        PendingMap retired;
        {std::scoped_lock lock(pendingMutex);
         auto &pending=Deferred();auto item=pending.lower_bound({reinterpret_cast<UINT_PTR>(window),0});
         while(item!=pending.end()&&item->second.window==window){
             if(item->second.route->thread==GetCurrentThreadId()){auto node=pending.extract(item++);retired.insert(std::move(node));}
             else ++item;
         }}
    }
    static void ReapExitedThreads() {
        PendingMap retired;
        {std::scoped_lock lock(pendingMutex);
         auto &pending=Deferred();
         for(auto item=pending.begin();item!=pending.end();){
             if(WaitForSingleObject(item->second.route->threadHandle,0)==WAIT_OBJECT_0){auto node=pending.extract(item++);retired.insert(std::move(node));}
             else ++item;
         }}
    }
    static void ClearDeferred() {PendingMap retired;{std::scoped_lock lock(pendingMutex);retired.swap(Deferred());}}
    static DWORD PendingShows() {std::scoped_lock lock(pendingMutex);return static_cast<DWORD>(Deferred().size());}
    bool Ready() const { return route_ && route_->before && route_->after; }
    DWORD Error() const { return error_; }
    // Verify completed public title updates as well as message-hook delivery.
    // Eligibility is based on the actual HWND title, regardless of API result.
    static void TitleChanged(HWND window) noexcept {
        const auto prior = GetLastError();
        try { Forward(window, EVENT_OBJECT_NAMECHANGE); } catch (...) {}
        SetLastError(prior);
    }
    // Public Show/Position entry is earlier than any host show callback, even
    // when the application exposes its HWND from inside WM_CREATE. Prepare
    // there as well as from messages; a successful lease makes later forwards
    // cheap no-ops. Preserve the caller's API error state.
    static void PrepareShow(HWND window) noexcept {
        const auto prior = GetLastError();
        try { Forward(window, EVENT_OBJECT_CREATE); } catch (...) {}
        SetLastError(prior);
    }
    static ULONGLONG DispatchMs() {return dispatchMs;}
    static DWORD ActiveRoutes() { std::scoped_lock lock(mutex); return static_cast<DWORD>(routes.size()); }
    static DWORD Diagnostics() { return (beforeCalls.load() & 255) | ((afterCalls.load() & 255) << 8) | ((forwardCalls.load() & 255) << 16); }
};
inline LocalThreadRoute::Route::~Route() {
    LocalThreadRoute::Retire(this);
    if(after)UnhookWindowsHookEx(after);
    if(before)UnhookWindowsHookEx(before);
    if(exitWait)UnregisterWaitEx(exitWait,INVALID_HANDLE_VALUE);
    if(threadHandle)CloseHandle(threadHandle);
}
inline bool LocalThreadRoute::Route::WatchExit() {
    std::scoped_lock lock(waitMutex);
    if(exitWait)return true;
    const auto event=LocalThreadRoute::CleanupEvent();if(!event)return false;
    threadHandle=OpenThread(SYNCHRONIZE|THREAD_QUERY_LIMITED_INFORMATION,FALSE,thread);
    if(!threadHandle)return false;
    if(GetProcessIdOfThread(threadHandle)!=GetCurrentProcessId()||WaitForSingleObject(threadHandle,0)!=WAIT_TIMEOUT||
       !RegisterWaitForSingleObject(&exitWait,threadHandle,LocalThreadRoute::ThreadExited,event,INFINITE,WT_EXECUTEONLYONCE|WT_EXECUTEINWAITTHREAD)){
        CloseHandle(threadHandle);threadHandle=nullptr;exitWait=nullptr;return false;
    }
    return true;
}
} // namespace styler::startup_bridge
