// Isolated test host for the installed x64 shared DuiLib. No vendor app,
// application scripts, remote resources, accounts or system settings.
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <filesystem>
#include <memory>
#include <vector>
#include <iterator>
#include "../../duilib-shared.h"
#include "../../adapter-api.h"
#include "../../adapter-window-role.h"

namespace {
using P=void*;
void check(bool ok,const char* name) {
    std::printf("%s %s\n",ok?"PASS":"FAIL",name);
    std::fflush(stdout);
    if (!ok) std::_Exit(1);
}
HMODULE kit;
UINT fixtureDpi=96;
int extent(int size) { return MulDiv(size,fixtureDpi,96); }
template<class F> F symbol(const char* name) {
    auto p=GetProcAddress(kit,name);
    if (!p) check(false,name);
    return reinterpret_cast<F>(p);
}
// Only the test constructs a manager and builder. The runtime uses public
// factories and the already initialized manager registered for the HWND.
struct Object {
    alignas(64) unsigned char storage[65536]{};
    void (*destroy)(P);
    Object(const char* init,const char* term):destroy(symbol<void(*)(P)>(term)) {
        symbol<P(*)(P)>(init)(storage);
    }
    ~Object(){destroy(storage);}
    Object(const Object&)=delete;
    Object& operator=(const Object&)=delete;
};
HWND interruptRelease{}, hideOnRelease{}, moveOnRelease{}, pageOnRelease{};
P releaseTabs{};
unsigned *noticeCount{}, atSwitch{};
void cyclePosition(HWND h) {
    RECT frame{};
    constexpr UINT flags=SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE;
    check(GetWindowRect(h,&frame) && SetWindowPos(h,nullptr,frame.left+32,frame.top,0,0,flags) &&
          SetWindowPos(h,nullptr,frame.left,frame.top,0,0,flags),"move and return without a move loop");
}
HWND consumePosition{}, resizeOnRelease{};
void cycleSize(HWND h) {
    RECT frame{};
    check(GetWindowRect(h,&frame)!=FALSE,"window size before host resize");
    consumePosition=h;
    for (int delta : {64,0})
        check(SetWindowPos(h,nullptr,0,0,frame.right-frame.left+delta,frame.bottom-frame.top,
                           SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE)!=FALSE,"host changes width without WM_SIZE");
    consumePosition=nullptr;
}
unsigned escapeKeys{};
void cycleVisibility(HWND h) {
    constexpr UINT keep=SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE;
    check(SetWindowPos(h,nullptr,0,0,0,0,keep|SWP_HIDEWINDOW) && !IsWindowVisible(h) &&
          SetWindowPos(h,nullptr,0,0,0,0,keep|SWP_SHOWWINDOW) && IsWindowVisible(h),
          "window hidden and shown without activation");
}
LRESULT CALLBACK Window(HWND h,UINT m,WPARAM w,LPARAM l) {
    if ((m==WM_KEYDOWN || m==WM_SYSKEYDOWN) && w==VK_ESCAPE) ++escapeKeys;
    if (m==WM_WINDOWPOSCHANGED && consumePosition==h) return 0;
    if (m==WM_CAPTURECHANGED && pageOnRelease==h) {
        pageOnRelease=nullptr;
        check(symbol<bool(*)(P,int)>("?SelectItem@CTabLayoutUI@DuiLib@@UEAA_NH@Z")(releaseTabs,1),
              "switch body page during capture release");
        atSwitch=*noticeCount;
    }
    if (m==WM_CAPTURECHANGED && resizeOnRelease==h) {
        resizeOnRelease=nullptr;
        cycleSize(h);
    }
    if (m==WM_CAPTURECHANGED && moveOnRelease==h) {
        moveOnRelease=nullptr;
        cyclePosition(h);
    }
    if (m==WM_CAPTURECHANGED && hideOnRelease==h) {
        hideOnRelease=nullptr;
        cycleVisibility(h);
    }
    if (m==WM_CAPTURECHANGED && interruptRelease==h) {
        interruptRelease=nullptr;
        EnableWindow(h,FALSE);
        EnableWindow(h,TRUE);
    }
    auto manager=P(GetWindowLongPtrW(h,GWLP_USERDATA));
    if (manager) {
        static auto message=symbol<bool(*)(P,UINT,WPARAM,LPARAM,LRESULT&)>("?MessageHandler@CPaintManagerUI@DuiLib@@QEAA_NI_K_JAEA_J@Z");
        LRESULT result{};
        if (message(manager,m,w,l,result)) return result;
    }
    return DefWindowProcW(h,m,w,l);
}
void pump() {
    MSG msg{};
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}
std::wstring load(const wchar_t* path) {
    std::ifstream input(std::filesystem::path(path),std::ios::binary);
    std::string xml((std::istreambuf_iterator<char>(input)),{});
    check(xml.starts_with("<Window") && xml.size()<16384,"local fixture");
    return std::wstring(xml.begin(),xml.end());
}
template<class Predicate> bool until(Predicate ready) {
    auto end=GetTickCount64()+4500;
    do {
        pump();
        if (ready()) return true;
        MsgWaitForMultipleObjects(0,nullptr,FALSE,30,QS_ALLINPUT);
    } while (GetTickCount64()<end);
    return false;
}
struct Controller {
    PROCESS_INFORMATION process{};
    HWND primary{};
    const UINT test=RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
    void start(LPCWSTR exe) {
        auto pid=std::to_wstring(GetCurrentProcessId());
        auto command=std::wstring(L"\"")+exe+L"\" --background --verify-startup --scope-pid "+pid+
            L" --test-mode dui-shared-"+pid+L"-"+std::to_wstring(GetTickCount64());
        STARTUPINFOW si{sizeof(si)};
        check(CreateProcessW(exe,command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&process)!=FALSE,
            "start controller scoped to fixture");
        CloseHandle(process.hThread);
        const bool ready=until([&]{
            EnumWindows([](HWND h,LPARAM data)->BOOL {
                auto& self=*reinterpret_cast<Controller*>(data);
                DWORD id{};
                GetWindowThreadProcessId(h,&id);
                if (id!=self.process.dwProcessId || !GetPropW(h,L"Macdows.WindowChanger.Primary.v3")) return TRUE;
                self.primary=h;
                return FALSE;
            },LPARAM(this));
            return primary && SendMessageW(primary,test,22,0) && SendMessageW(primary,test,14,0)==GetCurrentProcessId();
        });
        if (!ready) std::printf("controller=%p startupError=%lu\n",primary,
            primary?DWORD(SendMessageW(primary,test,25,0)):GetLastError());
        check(ready,"startup watch ready");
    }
    void verify(HWND h) {
        using namespace styler;
        bool claimed=until([&]{
            auto owner=HWND(GetPropW(h,OwnerProperty));
            return owner && GetPropW(owner,HostParentProperty)==primary && UINT_PTR(GetPropW(h,AdapterProperty))==299;
        });
        std::printf("owned=%d adapter=%llu timing=%llu synchronous=%llu style=%lx extended=%lx\n",
            GetWindow(h,GW_OWNER)!=nullptr,UINT_PTR(GetPropW(h,AdapterProperty)),UINT_PTR(GetPropW(h,AttachTimingProperty)),
            UINT_PTR(GetPropW(h,SynchronousStartupProperty)),GetWindowLongW(h,GWL_STYLE),GetWindowLongW(h,GWL_EXSTYLE));
        check(claimed && UINT_PTR(GetPropW(h,AttachTimingProperty))==1 && GetPropW(h,SynchronousStartupProperty),
              "controller selected shared DuiLib synchronously before show");
    }
    void stop() {
        PostMessageW(primary,test,9,0);
        check(until([&]{return WaitForSingleObject(process.hProcess,0)==WAIT_OBJECT_0;}),"controller exited");
        CloseHandle(process.hProcess);
    }
};
auto makeManager(HWND h,LPCWSTR name) {
    auto host=std::make_unique<Object>("??0CPaintManagerUI@DuiLib@@QEAA@XZ","??1CPaintManagerUI@DuiLib@@UEAA@XZ");
    symbol<void(*)(P,HWND,LPCWSTR,LPCWSTR)>("?Init@CPaintManagerUI@DuiLib@@QEAAXPEAUHWND__@@PEB_W1@Z")(host->storage,h,name,L"Fixture");
    if (fixtureDpi!=96) {
        auto res=symbol<P(*)()>("?GetInstance@CResourceManager@DuiLib@@SAPEAV12@XZ")();
        symbol<void(*)(P,P,UINT)>("?SetScale@CResourceManager@DuiLib@@QEAAXAEBVCPaintManagerUI@2@I@Z")(
            res,host->storage,fixtureDpi);
    }
    SetWindowLongPtrW(h,GWLP_USERDATA,LONG_PTR(host->storage));
    return host;
}
P buildTree(P manager,const std::wstring& xml) {
    Object builder("??0CDialogBuilder@DuiLib@@QEAA@XZ","??1CDialogBuilder@DuiLib@@QEAA@XZ");
    auto create=symbol<P(*)(P,LPCWSTR,LPCWSTR,P,P,P)>("?Create@CDialogBuilder@DuiLib@@QEAAPEAVCControlUI@2@VSTRINGorID@2@PEB_WPEAVIDialogBuilderCallback@2@PEAVCPaintManagerUI@2@PEAV32@@Z");
    P root=create(builder.storage,xml.c_str(),nullptr,nullptr,manager,nullptr);
    check(root!=nullptr,"native XML factory");
    check(symbol<bool(*)(P,P)>("?AttachDialog@CPaintManagerUI@DuiLib@@QEAA_NPEAVCControlUI@2@@Z")(manager,root),"attach native tree");
    return root;
}
// Diagnostics only. Use Windows' own mirror mapping to compare physical edges.
RECT screenBox(HWND h, RECT r) {
    MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&r),2);
    return r;
}
void automatic(Controller& controller,styler::dui::Kit& api,HWND h,P manager,LPCWSTR path,bool mirror,LPCWSTR replacement) {
    using namespace styler;
    controller.verify(h);
    auto line=api.child(api.child(api.root(manager),0),0);
    auto close=api.find(manager,L"btnClose");
    auto mainLight=mirror?api.child(api.parent(close),1):api.child(line,0);
    check(line && close && api.count(line)==(mirror?2:3) && mainLight &&
        screenBox(h,api.bounds(mainLight)).left==screenBox(h,api.bounds(api.root(manager))).left &&
        !api.visible(close) && !api.enabled(close),"main title inline at physical left");
    auto instance=GetModuleHandleW(nullptr);
    auto owned=CreateWindowExW(WS_EX_LAYERED|(mirror?WS_EX_LAYOUTRTL:0),L"DuiSharedLayoutTest",L"Layered notice",WS_POPUP,
        150,150,extent(840),extent(668),h,nullptr,instance,nullptr);
    check(owned && GetWindow(owned,GW_OWNER)==h,"owned dialog created");
    auto other=makeManager(owned,L"SharedNotice");
    auto m=other->storage;
    auto tree=buildTree(m,load(path));
    auto page=api.child(tree,0),slot=api.child(page,0);
    auto original=replacement?api.child(slot,0):api.find(m,L"btnClose"),action=api.find(m,L"btnOk");
    if (replacement)
        SetWindowPos(owned,nullptr,0,0,api.width(tree),api.height(tree),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    check(slot && original && action && api.lookup(owned)==m,"notice native roles");
    const auto nativeGap=api.gap(page);
    const int nativeWidth=api.width(page),nativeMinimum=api.minWidth(page);
    auto gap=api.gap(slot);
    auto keyGap=api.gap(original);
    const auto cap=api.caption(m);
    std::printf("notice caption=%ld,%ld,%ld,%ld margin=%ld page=%d slot=%d\n",cap.left,cap.top,cap.right,
        cap.bottom,gap.left,api.count(page),api.count(slot));
    ShowWindow(owned,SW_SHOWNOACTIVATE);
    UpdateWindow(owned);
    controller.verify(owned);
    auto lamp=api.child(slot,mirror?1:0);
    check(api.count(slot)==2 && api.child(slot,mirror?0:1)==original && api.is(lamp,api.button),"original notice row");
    check(until([&]{return !IsRectEmpty(&api.bounds(lamp));}),"native notice layout without a forced paint");
    auto box=api.bounds(lamp);
    auto body=api.bounds(action);
    POINT center{(box.left+box.right)/2,(box.top+box.bottom)/2};
    std::printf("notice lamp=%ld,%ld,%ld,%ld page=%ld action=%ld,%ld,%ld,%ld\n",box.left,box.top,box.right,box.bottom,
        api.bounds(page).left,body.left,body.top,body.right,body.bottom);
    POINT footer{(body.left+body.right)/2,(body.top+body.bottom)/2};
    POINT physical=center;
    MapWindowPoints(owned,nullptr,&physical,1);
    check(SendMessageW(owned,WM_NCHITTEST,0,MAKELPARAM(physical.x,physical.y))==HTCLIENT &&
        api.hit(m,footer)==action && screenBox(owned,box).left==screenBox(owned,api.bounds(page)).left &&
        api.hit(m,center)==lamp && !api.visible(original) &&
        !api.enabled(original) && api.visible(action) && api.enabled(action) && !IsRectEmpty(&body),
        "notice uses inner left edge, footer remains available");
    check(SendMessageW(h,DiagnosticMessage(),WPARAM(Metric::InlineKind),0)==299 &&
          SendMessageW(owned,DiagnosticMessage(),WPARAM(Metric::InlineKind),0)==299,
          "native layout metrics identify the left edge on both windows");
    check(!api.enabled(close) && api.count(line)==(mirror?2:3) && GetPropW(h,OwnerLeaseProperty)!=GetPropW(owned,OwnerLeaseProperty),
        "main and owned dialog use separate bindings");
    if (mirror) {
        check(!api.width(page) && !api.minWidth(page),"notice page uses available width");
        const auto windowWidth=api.width(tree),windowHeight=api.height(tree);
        auto resizeNotice=[&](int span) {
            check(SetWindowPos(owned,nullptr,0,0,span,windowHeight,
                SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE)!=FALSE,"resize mirrored notice");
            check(until([&]{
                auto light=api.child(slot,1);
                if (light!=lamp || api.visible(original) || api.enabled(original)) return false;
                auto r=api.bounds(light);
                auto edge=screenBox(owned,api.bounds(tree)).left+nativeGap.left;
                return api.bounds(tree).right==span && std::abs(screenBox(owned,r).left-edge)<=1 &&
                    api.hit(m,POINT{(r.left+r.right)/2,(r.top+r.bottom)/2})==light &&
                    api.hit(m,footer)==action && api.enabled(action) && !GetCapture();
            }),"leading light and footer hit after resize");
        };
        SendMessageW(owned,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(center.x,center.y));
        check(GetCapture()==owned,"capture before notice resize");
        resizeNotice(windowWidth+extent(48));
        SendMessageW(owned,WM_LBUTTONUP,0,MAKELPARAM(center.x,center.y));
        resizeNotice(windowWidth-extent(48));
        resizeNotice(windowWidth);
    }
    if (mirror) {
        auto keys=escapeKeys;
        SendMessageW(owned,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(center.x,center.y));
        check(GetCapture()==owned,"notice press before Escape");
        SendMessageW(owned,WM_SYSKEYDOWN,VK_ESCAPE,1);
        check(!GetCapture() && escapeKeys==keys+1,"notice releases capture and forwards system Escape");
        SendMessageW(owned,WM_LBUTTONUP,0,MAKELPARAM(center.x,center.y));
        SendMessageW(owned,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(center.x,center.y));
        check(GetCapture()==owned,"mirrored notice captured");
        auto ex=GetWindowLongW(owned,GWL_EXSTYLE);
        SetWindowLongW(owned,GWL_EXSTYLE,ex & ~WS_EX_LAYOUTRTL);
        check(until([&]{return api.count(slot)==2 && api.child(slot,1)==original &&
            api.bounds(api.child(slot,0)).left==api.bounds(page).left && !api.visible(original) &&
            !api.enabled(original) && !GetCapture();}),"notice switched to LTR with no old press");
        check(api.width(page)==nativeWidth && api.minWidth(page)==nativeMinimum &&
              api.gap(page).right==nativeGap.right,"page width, minimum and shadow restored on direction change");
        SendMessageW(owned,WM_LBUTTONUP,0,MAKELPARAM(center.x,center.y));
        SetWindowLongW(owned,GWL_EXSTYLE,ex);
        check(until([&]{return api.count(slot)==2 && api.child(slot,0)==original &&
            api.bounds(api.child(slot,1)).right==api.bounds(page).right && !api.visible(original) &&
            !api.enabled(original) && EqualRect(&body,&api.bounds(action));}),"notice mirrored back with unchanged footer");
    }
    if (replacement) {
        auto field=api.find(m,L"formField");
        check(field && api.visible(field) && api.enabled(field),"form input retained");
        if (api.count(tree)==2) {
            auto hint=api.child(tree,1);
            auto current=api.child(slot,1);
            check(api.is(hint,api.label) && api.floating(hint) && !api.visible(hint),"floating body hint");
            for (bool shown : {true,false}) {
                api.show(hint,shown);
                SendMessageW(owned,WM_THEMECHANGED,0,0);
                pump();
                check(api.visible(hint)==shown && api.child(slot,1)==current && api.hit(m,center)==current &&
                    !api.enabled(original) && !api.visible(original) && api.hit(m,footer)==action,
                    "body hint toggles independently of title and footer");
            }
        }
        SendMessageW(owned,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(center.x,center.y));
        check(GetCapture()==owned,"form captures current light only");
        tree=buildTree(m,load(replacement));
        page=api.child(tree,0);
        slot=api.child(page,0);
        original=api.child(slot,0);
        action=api.find(m,L"btnOk");
        field=api.find(m,L"formField");
        gap=api.gap(slot);
        keyGap=api.gap(original);
        SetWindowPos(owned,nullptr,0,0,api.width(tree),api.height(tree),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        SendMessageW(owned,WM_THEMECHANGED,0,0);
        check(until([&]{return !GetCapture() && api.count(slot)==2 && api.child(slot,0)==original &&
            !api.visible(original) && !api.enabled(original) && !IsRectEmpty(&api.bounds(api.child(slot,1))) &&
            api.bounds(api.child(slot,1)).right==api.bounds(page).right;}),
            "replacement form is mirrored before input");
        lamp=api.child(slot,1);
        box=api.bounds(lamp);
        body=api.bounds(action);
        auto point=[](RECT r){return POINT{(r.left+r.right)/2,(r.top+r.bottom)/2};};
        check(field && api.hit(m,point(api.bounds(field)))==field && api.hit(m,point(body))==action &&
            api.hit(m,point(box))==lamp && !IsRectEmpty(&body) && !api.enabled(close),
            "reloaded input and footer keep independent hits");
        struct Listener {
            unsigned notices{};
            virtual void Notify(void*) { ++notices; }
        } listener;
        check(symbol<bool(*)(P,P)>("?AddNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener),
              "register native form listener");
        SendMessageW(owned,WM_LBUTTONUP,0,MAKELPARAM(center.x,center.y));
        check(listener.notices==0,"previous layout cannot close the new form");
        auto current=point(box);
        auto hit=MAKELPARAM(current.x,current.y);
        SendMessageW(owned,WM_LBUTTONDOWN,MK_LBUTTON,hit);
        interruptRelease=owned;
        SendMessageW(owned,WM_LBUTTONUP,0,hit);
        check(!interruptRelease && listener.notices==0 && !GetCapture() && !api.enabled(close) &&
              !api.enabled(original) && api.hit(m,point(body))==action && api.hit(m,current)==lamp,
              "mirrored owned form cancels nested disable and preserves owner and footer");
        SendMessageW(owned,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(current.x,current.y));
        SendMessageW(owned,WM_LBUTTONUP,0,MAKELPARAM(current.x,current.y));
        check(listener.notices==1 && !GetCapture(),"current light sends a single form notification");
        check(symbol<bool(*)(P,P)>("?RemoveNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener),
            "remove native form listener");
    }
    controller.stop();
    check(until([&]{return !GetPropW(h,OwnerProperty) && !GetPropW(owned,OwnerProperty) &&
        api.count(slot)==1 && api.count(line)==2 && api.enabled(original) && api.visible(original) &&
        (replacement || (api.width(page)==nativeWidth && api.minWidth(page)==nativeMinimum)) &&
        api.enabled(close) && api.visible(close) && api.gap(slot).left==gap.left &&
        !IsRectEmpty(&api.bounds(original)) && api.align(slot)==DT_LEFT &&
        // A flush original button and the mirrored light can share an edge.
        api.gap(original).left==keyGap.left &&
        (keyGap.left ? api.bounds(original).left==api.bounds(slot).left+keyGap.left :
            api.bounds(original).right==api.bounds(page).right-gap.right) &&
        EqualRect(&body,&api.bounds(action));}),
        "controller exit restores both rows and both close buttons");
    DestroyWindow(owned);
}
#include "SharedRows.inc"
#include "SharedNavigation.inc"
void checkChoice(Controller& controller,styler::dui::Kit& api,HWND main,LPCWSTR path) {
    using namespace styler;
    controller.verify(main);
    auto xml=load(path);
    auto h=CreateWindowExW(WS_EX_LAYERED,L"DuiSharedLayoutTest",L"",WS_POPUP,
        100,100,extent(750),extent(430),main,nullptr,GetModuleHandleW(nullptr),nullptr);
    check(h && GetWindow(h,GW_OWNER)==main,"untitled layered choice dialog");
    auto manager=makeManager(h,L"LayeredChoice");
    auto m=manager->storage;
    P body{},line{},key{},footer{},first{},second{};
    auto build=[&]{
        auto root=buildTree(m,xml);
        body=api.child(root,0);
        line=api.child(body,0);
        key=api.child(line,1);
        footer=api.child(body,6);
        first=api.child(footer,0);
        second=api.child(footer,1);
        check(key==api.find(m,L"oobe_dlg_close") && second==api.find(m,L"oobe_btn_cancel"),
              "separate close and cancel roles");
    };
    auto point=[&](P item){
        auto r=api.bounds(item);
        return POINT{(r.left+r.right)/2,(r.top+r.bottom)/2};
    };
    auto hit=[&](P item){return api.enabled(item) && api.visible(item) && api.hit(m,point(item))==item;};
    auto active=[&](bool mirror){
        if (api.count(line)!=3 || api.visible(key) || api.enabled(key)) return false;
        auto light=api.child(line,mirror?2:0);
        auto delta=screenBox(h,api.bounds(light)).left-screenBox(h,api.bounds(body)).left;
        return delta>=-1 && delta<=1 && hit(light) && hit(first) && hit(second) &&
            api.child(footer,0)==first && api.child(footer,1)==second;
    };
    build();
    ShowWindow(h,SW_SHOWNOACTIVATE);
    UpdateWindow(h);
    controller.verify(h);
    check(until([&]{return active(false);}),"lamp at inner left, original retired, both choices intact");
    auto press=point(api.child(line,0));
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(press.x,press.y));
    check(GetCapture()==h,"choice lamp captured");
    build();
    SendMessageW(h,WM_THEMECHANGED,0,0);
    check(until([&]{return !GetCapture() && active(false);}),"new skin owns lamp, capture released");
    auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    check(until([&]{return active(true);}),"mirrored lamp at physical left, footer intact");
    struct Listener {
        unsigned notices{};
        virtual void Notify(void*) { ++notices; }
    } listener;
    check(symbol<bool(*)(P,P)>("?AddNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener),
          "observe close and choices");
    SendMessageW(h,WM_LBUTTONUP,0,MAKELPARAM(press.x,press.y));
    check(!listener.notices,"stale release ignored");
    auto click=[&](P item){
        auto p=point(item);
        auto before=listener.notices;
        SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x,p.y));
        SendMessageW(h,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
        return listener.notices-before;
    };
    check(click(api.child(line,2))==1,"new close dispatches once");
    check(click(first)>0 && click(second)>0 && active(true),"both native choices deliver notifications");
    check(symbol<bool(*)(P,P)>("?RemoveNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener),
          "remove choice listener");
    controller.stop();
    check(until([&]{return !GetPropW(h,OwnerProperty) && api.count(line)==2 && api.child(line,1)==key &&
          hit(key) && hit(first) && hit(second);}),"original row restored with both choices");
    DestroyWindow(h);
}

void checkPaired(Controller& controller,styler::dui::Kit& api,HWND main,LPCWSTR path) {
    using namespace styler;
    controller.verify(main);
    auto h=CreateWindowExW(WS_EX_LAYERED,L"DuiSharedLayoutTest",L"Status",WS_POPUP,
        100,100,extent(430),extent(510),main,nullptr,GetModuleHandleW(nullptr),nullptr);
    auto manager=makeManager(h,L"PairedStatus");
    auto m=manager->storage;
    auto tree=buildTree(m,load(path)),body=api.child(tree,0);
    P pages[]{api.child(body,0),api.child(body,3)};
    P rows[]{api.child(pages[0],0),api.child(pages[1],0)};
    P keys[]{api.child(rows[0],2),api.child(rows[1],1)};
    auto show=symbol<void(*)(P,bool)>("?SetVisible@CContainerUI@DuiLib@@UEAAX_N@Z");
    auto point=[&](P item){
        auto r=api.bounds(item);
        return POINT{(r.left+r.right)/2,(r.top+r.bottom)/2};
    };
    auto hit=[&](P item){return item && api.enabled(item) && api.visible(item) && api.hit(m,point(item))==item;};
    auto active=[&](int i,bool mirror=false){
        if (api.count(rows[i])!=4-i || api.count(rows[1-i])!=2+i ||
            !api.enabled(keys[1-i]) || api.enabled(keys[i]) || api.visible(keys[i])) return false;
        auto lamp=api.child(rows[i],mirror?3-i:0);
        const auto delta=screenBox(h,api.bounds(lamp)).left-screenBox(h,api.bounds(body)).left;
        static int last=-1;
        if (last!=2*i+mirror) {
            last=2*i+mirror;
            std::printf("paired page=%d rtl=%d physical delta=%ld hit=%d\n",i,mirror,delta,hit(lamp));
        }
        return hit(lamp) && delta>=-1 && delta<=1 &&
            hit(api.findUnder(m,pages[i],L"btn_cancel")) &&
            hit(api.findUnder(m,pages[i],i?L"btn_dialog_reload":L"btn_ok"));
    };
    ShowWindow(h,SW_SHOWNOACTIVATE);
    UpdateWindow(h);
    controller.verify(h);
    check(until([&]{return active(0);}),"first title at shadow inner edge, OK and Cancel intact");
    auto p=point(api.child(rows[0],0));
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x,p.y));
    check(GetCapture()==h,"initial lamp armed");
    show(pages[0],false);
    show(pages[1],true);
    check(until([&]{return !GetCapture() && active(1);}),"duplicate close transfers, retry and cancel still hit");
    struct Listener {
        unsigned notices{};
        virtual void Notify(void*) { ++notices; }
    } listener;
    check(symbol<bool(*)(P,P)>("?AddNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener),
          "observe paired notifications");
    SendMessageW(h,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
    check(!listener.notices,"stale release ignored");
    p=point(api.child(rows[1],0));
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x,p.y));
    SendMessageW(h,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
    check(listener.notices==1,"fresh click dispatches once");
    auto reorder=symbol<bool(*)(P,P,int)>("?SetItemIndex@CContainerUI@DuiLib@@UEAA_NPEAVCControlUI@2@H@Z");
    auto move=[&](P container,P part,int index){
        auto list=api.items(container);
        return list && reorder(list,part,index) && api.child(container,index)==part;
    };
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x,p.y));
    check(GetCapture()==h && move(pages[1],rows[1],1),"move title below content during press");
    SendMessageW(h,WM_THEMECHANGED,0,0);
    check(until([&]{return !GetCapture() && api.count(rows[1])==2 && api.child(rows[1],1)==keys[1] &&
          api.visible(keys[1]) && api.enabled(keys[1]);}),"moved row returns its native close and drops lamp");
    check(move(pages[1],rows[1],0) && until([&]{return active(1);}),"restored title receives one lamp");
    SendMessageW(h,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
    check(listener.notices==1,"old release cannot click restored title");
    check(symbol<bool(*)(P,P)>("?RemoveNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener),
          "stop observing paired notifications");
    auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    check(until([&]{return active(1,true);}),"mirrored text row retains physical left");
    check(move(tree,body,1),"reorder outer body while mirrored");
    SendMessageW(h,WM_THEMECHANGED,0,0);
    check(until([&]{return api.count(rows[1])==2 && api.align(rows[1])==DT_LEFT &&
          api.visible(keys[1]) && api.enabled(keys[1]);}),"moved body returns alignment and close");
    check(move(tree,body,0) && until([&]{return active(1,true);}),"restored body reacquires mirrored title");
    show(pages[1],false);
    show(api.child(body,1),true);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    check(until([&]{return api.count(rows[1])==2 && api.enabled(keys[1]) &&
          hit(api.find(m,L"download_cancel"));}),"progress page keeps its own cancel without a lamp");
    show(api.child(body,1),false);
    show(pages[0],true);
    check(until([&]{return active(0,true);}),"mirrored spacer row returns after progress");
    controller.stop();
    check(until([&]{return !GetPropW(h,OwnerProperty) && api.count(rows[0])==3 &&
          hit(keys[0]) && api.enabled(keys[1]);}),"detach restores both close roles");
    DestroyWindow(h);
}
#include "SharedDialogs.inc"
}
int wmain(int argc,wchar_t** argv) {
    if (argc>=6 && !wcscmp(argv[argc-2],L"--dpi")) {
        fixtureDpi=wcstoul(argv[argc-1],nullptr,10);
        check(fixtureDpi>=96 && fixtureDpi<=384,"test DPI");
        argc-=2;
    }
    bool navigation=argc==6 && !wcscmp(argv[5],L"--navigation");
    bool flexible=argc==6 && !wcscmp(argv[5],L"--flexible");
    bool choice=argc==6 && !wcscmp(argv[5],L"--choice");
    bool paired=argc==6 && !wcscmp(argv[5],L"--paired");
    bool prompt=argc==6 && !wcscmp(argv[5],L"--prompt");
    bool dialogs=argc==8 && !wcscmp(argv[5],L"--dialogs");
    bool rows=argc>=7 && !wcscmp(argv[5],L"--rows");
    bool forms=argc==7 && !wcscmp(argv[5],L"--forms");
    bool mirror=forms || (argc==6 && !wcscmp(argv[5],L"--mirror"));
    check((argc==4 || argc==5 || mirror || rows || flexible || prompt || dialogs || paired || choice || navigation) && SUCCEEDED(OleInitialize(nullptr)),"initialize STA");
    kit=LoadLibraryExW(argv[1],nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!kit) std::printf("load error %lu\n",GetLastError());
    check(kit!=nullptr,"installed shared DuiLib");
    const auto instance=GetModuleHandleW(nullptr);
    symbol<void(*)(HINSTANCE)>("?SetInstance@CPaintManagerUI@DuiLib@@SAXPEAUHINSTANCE__@@@Z")(instance);
    if (fixtureDpi!=96) {
        auto res=symbol<P(*)()>("?GetInstance@CResourceManager@DuiLib@@SAPEAV12@XZ")();
        check(symbol<int(*)(P,int)>("?SetDPIAwareness@CResourceManager@DuiLib@@QEAAHW4PROCESS_DPI_AWARENESS@@@Z")(
            res,2)==0,"fixture per-monitor awareness");
    }
    WNDCLASSW wc{};
    wc.hInstance=instance;
    wc.lpfnWndProc=Window;
    wc.lpszClassName=L"DuiSharedLayoutTest";
    check(RegisterClassW(&wc)!=0,"register window");
    Controller controller;
    if (argc>=5) controller.start(argv[3]);
    auto h=CreateWindowExW(mirror?WS_EX_LAYOUTRTL:0,wc.lpszClassName,L"Shared layout",WS_POPUP,120,130,extent(1024),extent(640),nullptr,nullptr,instance,nullptr);
    check(h!=nullptr,"create window");
    {
        auto host=makeManager(h,L"SharedTitle");
        auto manager=host->storage;
        auto build=[&](const std::wstring& xml){return buildTree(manager,xml);};
        styler::dui::Kit api{};
        check(api.load(),"public runtime ABI");
        check(api.lookup(h)==manager,"matched existing manager");
        auto xml=load(argv[2]);
        auto root=build(xml);
        if (fixtureDpi!=96) {
            auto logo=api.find(manager,L"icon");
            check(logo && api.gap(logo).left==extent(30) && api.gap(logo).top==extent(24),
                  "native scaled skin loaded");
            std::printf("fixture DPI=%u native leading margin=%ld\n",fixtureDpi,api.gap(logo).left);
        }
        ShowWindow(h,SW_SHOWNOACTIVATE);
        UpdateWindow(h);
        pump();
        check(api.is(root,api.horizontal) && api.root(manager)==root,"original horizontal root");
        if (navigation) checkNavigation(controller,api,h,argv[4]);
        else if (flexible) checkFlexible(controller,api,h,argv[4]);
        else if (choice) checkChoice(controller,api,h,argv[4]);
        else if (paired) checkPaired(controller,api,h,argv[4]);
        else if (prompt) checkPrompt(controller,api,h,argv[4]);
        else if (dialogs) checkDialogs(controller,api,h,argv);
        else if (rows) checkRows(controller,api,h,argc,argv);
        else if (argc>=5) {
            automatic(controller,api,h,manager,argv[4],mirror,forms?argv[6]:nullptr);
        } else {
            std::printf("caption=%ld align=%u owned=%d\n",api.caption(manager).bottom,api.align(root),api.owned(root));
            auto find=symbol<P(*)(P,LPCWSTR)>("?FindControl@CPaintManagerUI@DuiLib@@QEBAPEAVCControlUI@2@PEB_W@Z");
            auto rect=symbol<const RECT&(*)(P)>("?GetPos@CControlUI@DuiLib@@UEBAAEBUtagRECT@@XZ");
            auto pad=symbol<RECT*(*)(P,RECT*)>("?GetPadding@CControlUI@DuiLib@@UEBA?AUtagRECT@@XZ");
            for(auto name : {L"icon",L"caption",L"btnClose",L"navigation",L"editor"}) {
                auto control=find(manager,name);
                check(control!=nullptr,"found skin element");
                auto r=rect(control);
                RECT gap{};
                pad(control,&gap);
                std::printf("%ls rect=%ld,%ld,%ld,%ld padding=%ld,%ld,%ld,%ld\n",name,r.left,r.top,r.right,r.bottom,gap.left,gap.top,gap.right,gap.bottom);
            }
            using namespace styler;
            HMODULE dll=LoadLibraryW(argv[3]);
            auto probe=reinterpret_cast<AdapterProbeV1>(GetProcAddress(dll,"MacdowsTitleLayoutProbeV1"));
            auto attach=reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"MacdowsTitleLayoutAttachV1"));
            check(dll && probe && attach,"release adapter contract");
            AdapterContextV1 context;
            context.window=h;
            context.owner=CreateWindowExW(0,L"Static",L"Test Owner",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
            context.adapterId=299;
            auto get=[&](LPCWSTR name){return find(manager,name);};
            auto line=[&](){return api.child(api.child(api.root(manager),0),0);};
            auto light=[&](){return api.child(line(),0);};
            auto refresh=[&](){
                RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
                pump();
            };
            auto point=[&](P item){
                auto r=rect(item);
                return POINT{(r.left+r.right)/2,(r.top+r.bottom)/2};
            };
            auto down=[&](POINT pt){SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(pt.x,pt.y));};
            auto up=[&](POINT pt){SendMessageW(h,WM_LBUTTONUP,0,MAKELPARAM(pt.x,pt.y));};
            auto equal=[&](LPCWSTR name,const RECT& before){return EqualRect(&before,&rect(get(name)))!=FALSE;};
            auto icon=rect(get(L"icon")),title=rect(get(L"caption")),nav=rect(get(L"navigation")),
                editor=rect(get(L"editor")),close=rect(get(L"btnClose"));
            auto intact=[&](){
                return equal(L"icon",icon) && equal(L"caption",title) && equal(L"navigation",nav) && equal(L"editor",editor);
            };
            auto active=[&](){
                auto orig=get(L"btnClose");
                return api.count(line())==3 && api.is(light(),api.button) && api.child(line(),1)==get(L"icon") &&
                    api.parent(light())==line() && api.hit(manager,point(light()))==light() &&
                    rect(light()).left==rect(root).left && !IsRectEmpty(&rect(light())) &&
                    !api.enabled(orig) && !api.visible(orig) && intact() &&
                    SendMessageW(h,DiagnosticMessage(),WPARAM(Metric::InlineKind),0)==299;
            };
            auto restored=[&](){
                auto orig=get(L"btnClose");
                return api.count(line())==2 && light()==get(L"icon") && api.enabled(orig) &&
                    api.visible(orig) && equal(L"btnClose",close) && intact();
            };
            struct Listener {
                unsigned notices{};
                virtual void Notify(void*) { ++notices; }
            } listener;
            check(symbol<bool(*)(P,P)>("?AddNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(manager,&listener),
                  "register native notification listener");
            api.notify(manager,get(L"btnClose"),L"click",0,0,false);
            check(listener.notices==1,"one original synchronous notification");
            check(context.owner && restored(),"baseline original controls");
            check(probe(&context)==ERROR_SUCCESS && restored(),"probe leaves native controls intact");
            SetPropW(h,RequestProperty,context.owner);
            auto code=attach(&context);
            RemovePropW(h,RequestProperty);
            check(code==ERROR_SUCCESS && GetPropW(h,OwnerProperty)==context.owner,"attach existing manager");
            refresh();
            auto r=rect(light());
            std::printf("lamp rect=%ld,%ld,%ld,%ld icon=%ld title=%ld\n",r.left,r.top,r.right,r.bottom,
                        rect(get(L"icon")).left,rect(get(L"caption")).left);
            check(active(),"native first item, original hidden and disabled, icon, title, navigation and editor unchanged");
            auto click=point(light());
            auto before=listener.notices;
            down(click);
            check(GetCapture()==h,"native lamp press");
            up(click);
            check(listener.notices==before+1 && !GetCapture() && active(),"one synchronous notification from lamp");
            before=listener.notices;
            auto bodyTabs=get(L"tabList");
            auto selectBody=symbol<bool(*)(P,int)>("?SelectItem@CTabLayoutUI@DuiLib@@UEAA_NH@Z");
            auto firstLamp=light();
            check(bodyTabs && api.selected(bodyTabs)==0 && api.count(bodyTabs)==2,"two body pages under shared title");
            down(click);
            check(GetCapture()==h && selectBody(bodyTabs,1) && api.selected(bodyTabs)==1,"body tab switch during red press");
            before=listener.notices;
            up(click); // no paint between the tab change and the release
            const bool stale=listener.notices!=before;
            refresh();
            auto details=get(L"details");
            check(!stale,"unpainted body tab switch retires old close");
            check(!GetCapture() && light()==firstLamp && api.hit(manager,point(details))==details,
                  "shared title and details remain interactive");
            before=listener.notices;
            down(point(details));
            up(point(details));
            check(listener.notices>before && light()==firstLamp,"second body page receives its own click");
            down(click);
            refresh();
            before=listener.notices;
            up(click);
            check(listener.notices==before+1 && light()==firstLamp,"shared title survives ordinary repaint on second page");
            down(click);
            check(selectBody(bodyTabs,0),"split tab return");
            refresh();
            const bool released=!GetCapture();
            before=listener.notices;
            up(click);
            check(released && before==listener.notices && active() && light()==firstLamp,
                  "painted body tab return releases capture without replacing title");
            down(click);
            releaseTabs=bodyTabs;
            noticeCount=&listener.notices;
            pageOnRelease=h;
            up(click);
            check(!pageOnRelease && listener.notices==atSwitch && !GetCapture() && api.selected(bodyTabs)==1,
                  "body page changed inside capture release blocks previous close");
            noticeCount=nullptr;
            releaseTabs=nullptr;
            check(selectBody(bodyTabs,0),"restore first body page");
            refresh();
            before=listener.notices;
            auto keys=escapeKeys;
            down(click);
            SendMessageW(h,WM_KEYDOWN,VK_ESCAPE,1);
            bool cancelled=!GetCapture();
            up(click);
            check(cancelled && escapeKeys==keys+1 && listener.notices==before && active(),
                  "Escape reaches host and cancels close before mouse up");
            down(click);
            interruptRelease=h;
            up(click);
            check(!interruptRelease && listener.notices==before && !GetCapture() && IsWindowEnabled(h) && active(),
                  "temporary disable during synchronous capture release cancels close");
            down(click);
            cycleVisibility(h);
            check(!GetCapture(),"hidden popup releases capture before mouse up");
            up(click);
            check(listener.notices==before && !GetCapture() && active(),
                  "hide and show through window position cancels old press");
            down(click);
            cyclePosition(h);
            check(!GetCapture(),"programmatic move releases capture immediately");
            up(click);
            check(listener.notices==before && active(),"moving back cannot revive the old press");
            down(click);
            cycleSize(h);
            const bool sizeCancelled=!GetCapture();
            up(click);
            const auto afterResize=listener.notices;
            down(click);
            resizeOnRelease=h;
            up(click);
            std::printf("resize held=%u release=%u cancelled=%d\n",afterResize-before,
                        listener.notices-afterResize,sizeCancelled);
            check(!resizeOnRelease && sizeCancelled && listener.notices==before && !GetCapture() && active(),
                  "host-handled resize cancels both held and releasing clicks");
            down(click);
            moveOnRelease=h;
            up(click);
            check(!moveOnRelease && listener.notices==before && !GetCapture() && active(),
                  "nested move during release cancels close");
            down(click);
            hideOnRelease=h;
            up(click);
            check(!hideOnRelease && listener.notices==before && !GetCapture() && active(),
                  "nested visibility change during release cancels close");
            down(click);
            SendMessageW(h,WM_ACTIVATE,WA_INACTIVE,0);
            up(click);
            check(listener.notices==before && !GetCapture() && active(),
                  "deactivation inside the same application cancels close");
            SendMessageW(h,WM_ACTIVATE,WA_ACTIVE,0);
            down(click);
            up(click);
            check(listener.notices==before+1 && !GetCapture() && active(),"fresh press after cancellation closes once");
            auto other=point(get(L"navigation"));
            before=listener.notices;
            down(other);
            up(other);
            check(listener.notices>before && api.hit(manager,other)==get(L"navigation"),"ordinary navigation receives input");
            down(click);
            auto original=get(L"btnClose");
            api.enable(original,true);
            api.show(original,true);
            refresh();
            before=listener.notices;
            up(click);
            std::printf("reset active=%d capture=%p notices=%u count=%d icon=%ld visible=%d enabled=%d\n",
                active(),GetCapture(),listener.notices-before,api.count(line()),rect(get(L"icon")).left,api.visible(original),api.enabled(original));
            check(active() && !GetCapture() && listener.notices==before,"native skin reset cancels old press and rebinds");
            down(click);
            root=build(xml);
            refresh();
            before=listener.notices;
            up(click);
            check(active() && !GetCapture() && listener.notices==before,"replaced root cancels old press and rebinds");
            auto style=GetWindowLongW(h,GWL_STYLE);
            SetWindowLongW(h,GWL_STYLE,style|WS_MINIMIZEBOX);
            refresh();
            check(restored(),"changed capability yields original controls");
            SetWindowLongW(h,GWL_STYLE,style);
            refresh();
            check(active(),"original style reattaches");
            // Mirror during a press. The dedicated close row and the title
            // icon are in different columns, with a floating editor below.
            auto ex=GetWindowLongW(h,GWL_EXSTYLE);
            auto side=api.child(root,1),page=api.child(side,0),slot=api.child(page,0);
            auto sideWidth=api.width(side),pageWidth=api.width(page);
            auto sideMin=api.minWidth(side),pageMin=api.minWidth(page);
            std::printf("native widths column=%d/%d page=%d/%d\n",sideWidth,sideMin,pageWidth,pageMin);
            const auto padBefore=api.gap(slot);
            auto mirrorCurrent=[&](){
                auto key=get(L"btnClose");
                auto lamp=api.child(slot,1);
                if (api.count(slot)!=2 || !lamp || api.child(slot,0)!=key || !api.is(lamp,api.button)) return false;
                auto lampBox=screenBox(h,rect(lamp)),rootBox=screenBox(h,rect(root));
                std::printf("mirror lamp=%ld..%ld frame=%ld..%ld title=%ld editor=%ld..%ld align=%u\n",
                    lampBox.left,lampBox.right,rootBox.left,rootBox.right,rect(get(L"caption")).left,
                    rect(get(L"editor")).left,rect(get(L"editor")).right,api.align(slot));
                std::printf("mirror hit=%d hidden=%d disabled=%d logoCount=%d intact=%d cap=%p events=%u icon=%ld,%ld title=%ld,%ld\n",
                    api.hit(manager,point(lamp))==lamp,!api.visible(key),!api.enabled(key),api.count(line()),intact(),GetCapture(),
                    listener.notices-before,rect(get(L"icon")).left,rect(get(L"icon")).right,rect(get(L"caption")).left,rect(get(L"caption")).right);
                return lampBox.left==rootBox.left && lampBox.right>lampBox.left && !api.enabled(key) &&
                    !api.visible(key) && api.hit(manager,point(lamp))==lamp && api.count(line())==2 && intact();
            };
            before=listener.notices;
            down(point(light()));
            SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
            refresh();
            // Relayout can send a manager notification of its own. Only
            // attribute events inside the synchronous release to that input.
            check(!GetCapture(),"capture cancelled by direction switch");
            before=listener.notices;
            up(click);
            check(mirrorCurrent() && !GetCapture() && listener.notices==before,"mirror switches title without dispatching stale press");
            auto mirrorClick=point(api.child(slot,1)),screen=mirrorClick;
            MapWindowPoints(h,nullptr,&screen,1);
            check(SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(screen.x,screen.y))==HTCLIENT,"mirrored native mouse hit");
            down(mirrorClick);
            up(mirrorClick);
            check(listener.notices==before+1 && !GetCapture(),"mirrored command exactly once");
            auto mirroredTabs=get(L"tabList");
            down(mirrorClick);
            check(selectBody(mirroredTabs,1),"mirrored body tab switch");
            before=listener.notices;
            up(mirrorClick);
            check(listener.notices==before && !GetCapture() && selectBody(mirroredTabs,0),
                  "mirrored body page keeps its own title");
            refresh();
            SetWindowPos(h,nullptr,0,0,extent(1160),extent(640),SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOMOVE);
            refresh();
            check(mirrorCurrent(),"larger window keeps title at physical left and editor fixed");
            down(point(api.child(slot,1)));
            SetWindowPos(h,nullptr,0,0,extent(940),extent(640),SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOMOVE);
            refresh();
            before=listener.notices;
            up(mirrorClick);
            check(mirrorCurrent() && !GetCapture() && listener.notices==before,
                  "narrow mirrored title stays left without moving the editor or replaying close");
            const auto narrowClick=point(api.child(slot,1));
            down(narrowClick);
            up(narrowClick);
            check(listener.notices==before+1 && !GetCapture(),"narrow mirrored close exactly once");
            api.setMinWidth(page,720);
            api.setColumnWidth(page,760);
            SendMessageW(h,WM_THEMECHANGED,0,0);
            refresh();
            check(api.minWidth(page)==extent(720) && api.width(page)==extent(760) &&
                  api.minWidth(side)==sideMin && api.width(side)==sideWidth &&
                  api.enabled(get(L"btnClose")) && api.visible(get(L"btnClose")) && api.count(slot)==1,
                  "skin minimum and width survive withdrawal");
            api.setColumnWidth(page,840);
            api.setMinWidth(page,840);
            SendMessageW(h,WM_THEMECHANGED,0,0);
            refresh();
            check(mirrorCurrent(),"narrow mirrored title returns with original skin");
            SetWindowPos(h,nullptr,0,0,extent(1024),extent(640),SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOMOVE);
            SetWindowLongW(h,GWL_EXSTYLE,ex);
            refresh();
            auto padAfter=api.gap(slot);
            check(active() && api.count(slot)==1 && api.align(slot)==DT_LEFT && EqualRect(&padBefore,&padAfter) &&
                api.width(side)==sideWidth && api.width(page)==pageWidth && api.minWidth(side)==sideMin &&
                api.minWidth(page)==pageMin,"unmirror restores slot and column sizes and minima");
            SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
            refresh();
            auto lease=GetPropW(h,OwnerLeaseProperty);
            check(lease && SendMessageW(h,DetachMessage(),WPARAM(context.owner),LPARAM(lease))==Acknowledged,"release matching owner");
            refresh();
            check(!GetPropW(h,OwnerProperty) && !GetPropW(h,OwnerLeaseProperty) && restored(),"detach restores all original items");
            check(symbol<bool(*)(P,P)>("?RemoveNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(manager,&listener),
                  "remove listener");
            DestroyWindow(context.owner);
        }
        DestroyWindow(h);
    }
    OleUninitialize();
    check(!IsWindow(h),"clean exit");
}
