// Use lamps.xml with UICC. See check-maximized.ps1.
#include "windows-ribbon-title.h"
#include <cstdio>
#include <cstring>
#include <clocale>
#include <UIAutomation.h>
#include <thread>
#include "layout.h"
using namespace Microsoft::WRL;
using styler::windows_ribbon::MaximizedTitle;
#pragma comment(lib,"oleaut32")
#define REQUIRE(x) do { if (!(x)) { printf("FAIL line %d %s\n",__LINE__,#x); return 1; } } while (0)
unsigned veto{}, nativeReturns{};
HWND lastClose{};
bool watchStyle{}, reserveSidebar{}, allowCloseOnMenu{}, repairMenu{};
unsigned menuRepairs{};
bool handlePosition{};
unsigned handledPositions{}, derivedMoves{};
void Drain() {
    MSG msg;
    while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
}
LRESULT CALLBACK Window(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if (handlePosition && msg==WM_WINDOWPOSCHANGED && l &&
        !(reinterpret_cast<const WINDOWPOS*>(l)->flags & SWP_NOMOVE)) {
        ++handledPositions;
        return 0; // Host owns position changes. DefWindowProc never synthesizes WM_MOVE.
    }
    if (handlePosition && msg==WM_MOVE) ++derivedMoves;
    if (reserveSidebar && msg==WM_GETMINMAXINFO) {
        // Test host only. Simulate an application reserving a panel while zoomed.
        auto result=DefWindowProcW(h,msg,w,l);
        auto *limits=reinterpret_cast<MINMAXINFO *>(l);
        const auto width=GetSystemMetrics(SM_CXMINTRACK);
        limits->ptMaxPosition.x+=width;
        limits->ptMaxSize.x-=width;
        return result;
    }
    // A host may normalize a complete caption after all outer subclasses
    // have processed the request, even when its caller saved a menu-less style.
    if (repairMenu && msg==WM_STYLECHANGING && w==WPARAM(GWL_STYLE)) {
        auto& next=reinterpret_cast<STYLESTRUCT*>(l)->styleNew;
        if ((next&(WS_BORDER|WS_SYSMENU))==(WS_BORDER|WS_SYSMENU) && !(next&WS_DLGFRAME)) {
            next|=WS_DLGFRAME;
            ++menuRepairs;
        }
    }
    if (watchStyle && msg==WM_STYLECHANGED && w==WPARAM(GWL_STYLE) &&
        (reinterpret_cast<STYLESTRUCT*>(l)->styleNew & WS_DLGFRAME)) ++nativeReturns;
    if (msg==WM_INITMENUPOPUP && allowCloseOnMenu && HMENU(w)==GetSystemMenu(h,FALSE)) {
        EnableMenuItem(HMENU(w),SC_CLOSE,MF_BYCOMMAND|MF_ENABLED);
        return 0;
    }
    if (msg==WM_CLOSE) { lastClose=h; ++veto; return 0; }
    return DefWindowProcW(h,msg,w,l);
}
struct Handler final : RuntimeClass<RuntimeClassFlags<ClassicCom>, IUIApplication, IUICommandHandler> {
    HWND window{};
    MaximizedTitle lights;
    unsigned business{},images{};
    HRESULT STDMETHODCALLTYPE OnViewChanged(UINT, UI_VIEWTYPE, IUnknown*, UI_VIEWVERB verb, INT) override {
        lights.ViewChanged(verb);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnCreateUICommand(UINT id, UI_COMMANDTYPE type, IUICommandHandler** h) override {
        return QueryInterface(IID_PPV_ARGS(h));
    }
    HRESULT STDMETHODCALLTYPE OnDestroyUICommand(UINT, UI_COMMANDTYPE, IUICommandHandler*) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Execute(UINT id, UI_EXECUTIONVERB verb, const PROPERTYKEY*, const PROPVARIANT*,
                                      IUISimplePropertySet*) override {
        if (id>=RedLight && id<=GreenLight) return lights.Execute(id,verb);
        if (id==Keep && verb==UI_EXECUTIONVERB_EXECUTE) ++business;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE UpdateProperty(UINT id, REFPROPERTYKEY key, const PROPVARIANT*,
                                             PROPVARIANT* out) override {
        if (id<RedLight || id>GreenLight) return E_NOTIMPL;
        auto hr=lights.CommandImage(window,id-RedLight,key,out);
        if (SUCCEEDED(hr)) images|=1u<<(id-RedLight);
        return hr;
    }
};

#define CHECK(call) do { HRESULT hr = (call); if (FAILED(hr)) { printf(#call " failed %08lx\n", hr); return 1; } } while (0)
// Bounds are read only after the framework has laid out the toolbar.
int Inspect(HWND window,int action) {
    ComPtr<IUIAutomation> uia;
    CHECK(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia)));
    ComPtr<IUIAutomationElement> root;
    CHECK(uia->ElementFromHandle(window, &root));
    ComPtr<IUIAutomationCondition> all;
    CHECK(uia->CreateTrueCondition(&all));
    ComPtr<IUIAutomationElementArray> nodes;
    CHECK(root->FindAll(TreeScope_Descendants, all.Get(), &nodes));
    int n;
    CHECK(nodes->get_Length(&n));
    RECT tools{};
    const wchar_t* names[]={L"Close window",L"Minimize window",L"Maximize or restore window",L"Original action"};
    const bool minimize = (GetWindowLongW(window,GWL_STYLE)&WS_MINIMIZEBOX)!=0;
    const bool maximize = (GetWindowLongW(window,GWL_STYLE)&(WS_MAXIMIZEBOX|WS_MAXIMIZE))!=0;
    const bool stock=action==4;
    int found=stock?3:0;
    LONG last{};
    ComPtr<IUIAutomationElement> target;
    for (int i=0; i<n; ++i) {
        ComPtr<IUIAutomationElement> node;
        CHECK(nodes->GetElement(i, &node));
        CONTROLTYPEID kind{};
        node->get_CurrentControlType(&kind);
        if (kind != UIA_ButtonControlTypeId && kind != UIA_MenuBarControlTypeId &&
            kind != UIA_ToolBarControlTypeId && kind != UIA_TitleBarControlTypeId) continue;
        RECT r{};
        node->get_CurrentBoundingRectangle(&r);
        BOOL off{};
        node->get_CurrentIsOffscreen(&off);
        if (kind==UIA_ToolBarControlTypeId && IsRectEmpty(&tools)) REQUIRE(!off && !IsRectEmpty(&r));
        if (IsRectEmpty(&r)) continue;
        if (!stock && kind==UIA_MenuBarControlTypeId) { puts("unexpected system menu");return 1; }
        if (kind==UIA_ToolBarControlTypeId && IsRectEmpty(&tools)) {
            tools=r;
            RECT host{};
            GetWindowRect(window,&host);
            auto hit=SendMessageW(window,WM_NCHITTEST,0,MAKELPARAM((host.left+host.right)/2,(r.top+r.bottom)/2));
            printf("caption hit=%ld\n",long(hit));
            if (!stock) REQUIRE(hit==HTCAPTION);
        }
        if (kind!=UIA_ButtonControlTypeId || found==4 || r.top>=tools.bottom || r.bottom<=tools.top) continue;
        BSTR name{};
        CHECK(node->get_CurrentName(&name));
        printf("slot %d left=%ld %ls\n",found,r.left,name?name:L"");
        bool ok=name && !wcscmp(name,names[found]) && (found?r.left>=last:r.left==tools.left);
        SysFreeString(name);
        REQUIRE(ok);
        if (found==0 && action==5) {
            BOOL enabled=TRUE;
            CHECK(node->get_CurrentIsEnabled(&enabled));
            REQUIRE(!enabled);
            puts("UIA red disabled");
        }
        if ((action==6 && found==3) || (action==7 && found==0)) {
            POINT p{(r.left+r.right)/2,(r.top+r.bottom)/2};
            REQUIRE(SendMessageW(window,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y))==HTCLIENT);
            REQUIRE(ScreenToClient(window,&p));
            SendMessageW(window,WM_MOUSEMOVE,0,MAKELPARAM(p.x,p.y));
            SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x,p.y));
            SendMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
            Sleep(180);
        }
        if (stock || found==action || (action==5 && found==3)) target=node;
        last=r.right;
        ++found;
        if (!minimize && found==1) ++found;
        if (!maximize && found==2) ++found;
    }
    REQUIRE(found==4);
    if (target) {
        ComPtr<IUIAutomationInvokePattern> invoke;
        CHECK(target->GetCurrentPatternAs(UIA_InvokePatternId,IID_PPV_ARGS(&invoke)));
        REQUIRE(invoke);
        CHECK(invoke->Invoke());
    }
    return 0;
}
int Snapshot(HWND window,int action) {
    // Allow one deferred Ribbon layout pass before reading the native tree.
    UINT_PTR tick = SetTimer(nullptr, 0, 120, nullptr);
    if (!tick) return 1;
    MSG pending;
    while (GetMessageW(&pending, nullptr, 0, 0) > 0) {
        if (!pending.hwnd && pending.message == WM_TIMER && pending.wParam == tick) break;
        DispatchMessageW(&pending);
    }
    KillTimer(nullptr, tick);
    auto desktop = GetThreadDesktop(GetCurrentThreadId());
    int result = 1;
    std::thread worker([&] {
        if (!SetThreadDesktop(desktop) || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
        result = Inspect(window,action);
        CoUninitialize();
    });
    HANDLE done = worker.native_handle();
    while (MsgWaitForMultipleObjects(1, &done, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0+1) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    worker.join();
    return result;
}
int Probe(bool placement, bool edge, bool fixed, bool ownedFixed, bool caption, bool policy, bool restoreOnly) {
    WNDCLASSW wc{};
    wc.lpfnWndProc=Window;
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=L"RibbonMaxTest";
    REQUIRE(RegisterClassW(&wc));
    HWND owner{};
    if (ownedFixed) {
        owner=CreateWindowW(wc.lpszClassName,L"Owner",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,
                            CW_USEDEFAULT,CW_USEDEFAULT,nullptr,nullptr,wc.hInstance,nullptr);
        REQUIRE(owner);
        ShowWindow(owner,SW_SHOWNORMAL);
        EnableWindow(owner,FALSE);
    }
    HWND h=CreateWindowExW(ownedFixed ? WS_EX_DLGMODALFRAME : 0,wc.lpszClassName,L"Ribbon lamps",
                         fixed ? WS_CAPTION|WS_SYSMENU : WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,
                         CW_USEDEFAULT,CW_USEDEFAULT,owner,nullptr,wc.hInstance,nullptr);
    REQUIRE(h && GetWindow(h,GW_OWNER)==owner);
    auto host=Make<Handler>();
    host->window=h;
    ComPtr<IUIFramework> frame;
    CHECK(CoCreateInstance(CLSID_UIRibbonFramework,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&frame)));
    CHECK(frame->Initialize(h,host.Get()));
    CHECK(frame->LoadUI(wc.hInstance,L"APPLICATION_RIBBON"));
    CHECK(frame->FlushPendingInvalidations());
    PROPVARIANT v{};
    CHECK(frame->GetUICommandProperty(Tools,UI_PKEY_ItemsSource,&v));
    REQUIRE(v.vt==VT_UNKNOWN && v.punkVal);
    ComPtr<IUICollection> items;
    CHECK(v.punkVal->QueryInterface(IID_PPV_ARGS(&items)));
    PropVariantClear(&v);
    ComPtr<IUnknown> keep;
    CHECK(items->GetItem(0,&keep));
    auto& lights=host->lights;
    ComPtr<IUIRibbon> ribbon;
    CHECK(frame->GetView(0,IID_PPV_ARGS(&ribbon)));
    ComPtr<IStream> plain, customized;
    CHECK(CreateStreamOnHGlobal(nullptr,TRUE,&plain));
    CHECK(CreateStreamOnHGlobal(nullptr,TRUE,&customized));
    CHECK(ribbon->SaveSettingsToStream(plain.Get()));
    auto load=[&](IStream* stream) {
        CHECK(stream->Seek({},STREAM_SEEK_SET,nullptr));
        CHECK(ribbon->LoadSettingsFromStream(stream));
        UINT count{};
        CHECK(items->GetCount(&count));
        REQUIRE(count==(stream==plain.Get()?1u:4u));
        // Capture the new business object before the queued layout pass.
        CHECK(items->GetItem(count-1,keep.ReleaseAndGetAddressOf()));
        ComPtr<IUISimplePropertySet> props;
        CHECK(keep.As(&props));
        PROPVARIANT id{};
        CHECK(props->GetValue(UI_PKEY_CommandId,&id));
        REQUIRE(id.vt==VT_UI4 && id.ulVal==Keep);
        PropVariantClear(&id);
        return 0;
    };
    auto row=[&](bool active) {
        UINT count{};
        ComPtr<IUnknown> item;
        TITLEBARINFOEX t{sizeof(t)};
        SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&t));
        REQUIRE(SUCCEEDED(items->GetCount(&count)));
        printf("active=%d count=%u states=%lx,%lx,%lx style=%lx\n",lights.Active(),count,
               t.rgstate[2],t.rgstate[3],t.rgstate[5],GetWindowLongW(h,GWL_STYLE));
        const auto style=GetWindowLongW(h,GWL_STYLE);
        const UINT expected=2u+!!(style&WS_MINIMIZEBOX)+!!(style&(WS_MAXIMIZEBOX|WS_MAXIMIZE));
        REQUIRE(lights.Active()==active && count==(active?expected:1u));
        REQUIRE(SUCCEEDED(items->GetItem(count-1,&item)) && item.Get()==keep.Get());
        REQUIRE((style&WS_SYSMENU) && !!(style&WS_DLGFRAME)!=active);
        if (active) for (int id:{2,3,5}) REQUIRE(t.rgstate[id]&STATE_SYSTEM_INVISIBLE);
        return 0;
    };
    HMENU savedMenu=policy ? GetSystemMenu(h,FALSE) : nullptr;
    if (policy && ownedFixed) REQUIRE(EnableMenuItem(savedMenu,SC_CLOSE,MF_BYCOMMAND|MF_GRAYED)!=UINT(-1));
    REQUIRE(!lights.Attach(h,frame.Get(),Tools,GreenLight+10));
    repairMenu=caption && ownedFixed;
    REQUIRE(lights.Attach(h,frame.Get(),Tools,RedLight));
    if (restoreOnly) {
        ShowWindow(h,SW_MAXIMIZE);
        Drain();
        REQUIRE(IsZoomed(h) && !row(true));
        ComPtr<IUnknown> red, green;
        CHECK(items->GetItem(0,&red));
        CHECK(items->GetItem(2,&green));
        watchStyle=true;
        for (bool minimize : {true,false}) {
            auto style=GetWindowLongW(h,GWL_STYLE) & ~WS_MAXIMIZEBOX;
            if (!minimize) style &= ~WS_MINIMIZEBOX;
            SetWindowLongW(h,GWL_STYLE,style | WS_CAPTION);
            SendMessageW(h,WM_THEMECHANGED,0,0);
            REQUIRE(!load(plain.Get()));
            Drain();
            REQUIRE(IsZoomed(h) && !row(true) && !nativeReturns);
            ComPtr<IUnknown> same;
            CHECK(items->GetItem(minimize?2:1,&same));
            REQUIRE(same.Get()==green.Get());
            REQUIRE(!Snapshot(h,3) && host->business==(minimize?1u:2u));
            REQUIRE(!Snapshot(h,2) && !IsZoomed(h) && !row(true));
            REQUIRE(!(GetWindowLongW(h,GWL_STYLE)&WS_MAXIMIZEBOX));
            REQUIRE(lights.Execute(GreenLight,UI_EXECUTIONVERB_EXECUTE)==S_FALSE && !IsZoomed(h));
            CHECK(items->GetItem(0,same.ReleaseAndGetAddressOf()));
            REQUIRE(same.Get()==red.Get() && !nativeReturns);
            REQUIRE(!Snapshot(h,0) && lastClose==h && veto==(minimize?1u:2u));
            if (owner) REQUIRE(!IsWindowEnabled(owner) && GetWindow(h,GW_OWNER)==owner);
            SetWindowLongW(h,GWL_STYLE,GetWindowLongW(h,GWL_STYLE)|WS_MAXIMIZEBOX);
            REQUIRE(!row(true) && !Snapshot(h,2) && IsZoomed(h));
        }
        REQUIRE(!nativeReturns);
        watchStyle=false;
        lights.Detach();
        REQUIRE(!row(false));
        CHECK(frame->Destroy());
        DestroyWindow(h);
        if (owner) { EnableWindow(owner,TRUE); DestroyWindow(owner); }
        puts("PASS restore-only green, compact row, regrant, reload, theme, veto and handback");
        return 0;
    }
    if (policy) {
        RECT work{};
        REQUIRE(SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0));
        REQUIRE(SetWindowPos(h,nullptr,work.left,work.top,(work.right-work.left)/2,(work.bottom-work.top)/2,
                             SWP_NOZORDER|SWP_NOACTIVATE));
        ShowWindow(h,SW_SHOWNORMAL);
        Drain();
        REQUIRE(!row(true) && IsMenu(savedMenu));
        ComPtr<IUnknown> firstRed;
        CHECK(items->GetItem(0,&firstRed));
        watchStyle=true;
        if (ownedFixed) {
            REQUIRE(!Snapshot(h,5) && host->business==1);
            REQUIRE(EnableMenuItem(savedMenu,SC_CLOSE,MF_BYCOMMAND|MF_ENABLED)!=UINT(-1));
            REQUIRE(lights.Refresh());
        }
        REQUIRE(EnableMenuItem(savedMenu,SC_CLOSE,MF_BYCOMMAND|MF_GRAYED)!=UINT(-1));
        auto attempted=lights.Execute(RedLight,UI_EXECUTIONVERB_EXECUTE);
        printf("saved=%p current=%p state=%x execute=%08lx close=%u\n",savedMenu,GetSystemMenu(h,FALSE),
               GetMenuState(savedMenu,SC_CLOSE,MF_BYCOMMAND),attempted,veto);
        REQUIRE(attempted==S_FALSE && !veto);
        auto enabled=[&](bool expected) {
            PROPVARIANT state{};
            CHECK(frame->GetUICommandProperty(RedLight,UI_PKEY_Enabled,&state));
            bool ok=state.vt==VT_BOOL && !!state.boolVal==expected;
            PropVariantClear(&state);
            REQUIRE(ok);
            return 0;
        };
        REQUIRE(lights.Refresh() && !enabled(false) && !row(true));
        SendMessageW(h,WM_THEMECHANGED,0,0);
        Drain();
        REQUIRE(!Snapshot(h,5) && host->business==(ownedFixed?2u:1u) && !enabled(false) && !veto);
        allowCloseOnMenu=true;
        SendMessageW(h,WM_INITMENUPOPUP,WPARAM(savedMenu),MAKELPARAM(0,TRUE));
        allowCloseOnMenu=false;
        REQUIRE(!enabled(true) && !row(true));
        ComPtr<IUnknown> now;
        CHECK(items->GetItem(0,&now));
        REQUIRE(now.Get()==firstRed.Get() && !nativeReturns);
        REQUIRE(!Snapshot(h,0) && veto==1 && lastClose==h);
        if (owner) REQUIRE(IsWindow(owner) && !IsWindowEnabled(owner));
        watchStyle=false;
        REQUIRE(EnableMenuItem(savedMenu,SC_CLOSE,MF_BYCOMMAND|MF_GRAYED)!=UINT(-1));
        REQUIRE(lights.Refresh() && !enabled(false));
        lights.Detach();
        REQUIRE(!row(false) && !enabled(true) && (GetMenuState(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND)&MF_GRAYED));
        CHECK(frame->Destroy());
        DestroyWindow(h);
        if (owner) { EnableWindow(owner,TRUE); DestroyWindow(owner); }
        puts("PASS close policy, live action, theme, business, red identity and disabled handback");
        return 0;
    }
    if (caption) {
        // On the owned dialog the host also normalizes the first handoff.
        repairMenu=ownedFixed;
        RECT work{};
        REQUIRE(SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0));
        REQUIRE(SetWindowPos(h,nullptr,work.left,work.top,(work.right-work.left)/2,(work.bottom-work.top)/2,
                             SWP_NOZORDER|SWP_NOACTIVATE));
        ShowWindow(h,SW_SHOWNORMAL);
        REQUIRE(!row(true));
        REQUIRE(!ownedFixed || menuRepairs);
        ComPtr<IUnknown> firstRed;
        CHECK(items->GetItem(0,&firstRed));
        const DWORD original=GetWindowLongW(h,GWL_STYLE);
        const auto change=[&](DWORD style) {
            SetWindowLongW(h,GWL_STYLE,style);
            REQUIRE(SetWindowPos(h,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED));
            Drain();
            return 0;
        };
        watchStyle=repairMenu=true;
        REQUIRE(!change(original ^ WS_CLIPCHILDREN));
        REQUIRE(menuRepairs && !row(true) && !nativeReturns);
        REQUIRE((GetWindowLongW(h,GWL_STYLE)&WS_CLIPCHILDREN)!=(original&WS_CLIPCHILDREN));
        ComPtr<IUnknown> sameRed;
        CHECK(items->GetItem(0,&sameRed));
        REQUIRE(sameRed.Get()==firstRed.Get());
        printf("PASS host style normalization preserved row and sibling flags, repairs=%u\n",menuRepairs);
        REQUIRE(!change((original & ~WS_OVERLAPPEDWINDOW)|WS_POPUP));
        SendMessageW(h,WM_THEMECHANGED,0,0);
        Drain();
        UINT count{};
        ComPtr<IUnknown> retained;
        REQUIRE(!lights.Active() && !GetMenu(h) && !(GetWindowLongW(h,GWL_STYLE)&(WS_SYSMENU|WS_CAPTION)));
        CHECK(items->GetCount(&count));
        REQUIRE(count==1 && SUCCEEDED(items->GetItem(0,&retained)) && retained.Get()==keep.Get());
        REQUIRE(lights.Execute(RedLight,UI_EXECUTIONVERB_EXECUTE)==S_FALSE && !veto);
        REQUIRE(!change(original) && !row(true) && !nativeReturns);
        ComPtr<IUnknown> restoredRed;
        CHECK(items->GetItem(0,&restoredRed));
        REQUIRE(firstRed.Get()==restoredRed.Get());
        REQUIRE(!Snapshot(h,6));
        printf("mouse business=%u\n",host->business);
        REQUIRE(host->business==1 && !Snapshot(h,7) && veto==1 && lastClose==h);
        if (owner) REQUIRE(IsWindow(owner) && !IsWindowEnabled(owner));
        watchStyle=repairMenu=false;
        // Some themes drop the dialog frame first, leaving WS_BORDER.
        REQUIRE(!change(original & ~WS_BORDER) && !lights.Active());
        REQUIRE(!change(original) && !row(true));
        CHECK(items->GetItem(0,restoredRed.ReleaseAndGetAddressOf()));
        REQUIRE(firstRed.Get()==restoredRed.Get());
        puts("PASS border-only transition retains red identity");
        // A restored frame with no room for the QAT must get its system menu back.
        REQUIRE(!change((original & ~WS_OVERLAPPEDWINDOW)|WS_POPUP));
        REQUIRE(SetWindowPos(h,nullptr,work.left+GetSystemMetrics(SM_CXMINTRACK),work.top,0,0,
                             SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE));
        REQUIRE(!change(original) && !row(true));
        REQUIRE(!Snapshot(h,-1));
        REQUIRE(SetWindowPos(h,nullptr,work.left,work.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE));
        REQUIRE(!row(true));
        lights.Detach();
        REQUIRE(!row(false) && !Snapshot(h,4) && host->business==2);
        CHECK(frame->Destroy());
        DestroyWindow(h);
        if (owner) { EnableWindow(owner,TRUE); DestroyWindow(owner); }
        puts("PASS caption suspension, theme, saved style, veto, resume away from edge and detach");
        return 0;
    }
    if (fixed) {
        RECT work{};
        REQUIRE(SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0));
        REQUIRE(SetWindowPos(h,nullptr,work.left,work.top,(work.right-work.left)/2,(work.bottom-work.top)/2,
                             SWP_NOZORDER|SWP_NOACTIVATE));
        ShowWindow(h,SW_SHOWNORMAL);
        REQUIRE(!row(true) && !Snapshot(h,3) && host->business==1);
        if (ownedFixed) {
            const auto ex=GetWindowLongW(h,GWL_EXSTYLE)|WS_EX_DLGMODALFRAME;
            REQUIRE(!(GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_DLGMODALFRAME));
            ComPtr<IUnknown> originalRed;
            CHECK(items->GetItem(0,&originalRed));
            watchStyle=true;
            for (auto next:{DWORD(ex&~WS_EX_DLGMODALFRAME),DWORD(ex)}) {
                SetWindowLongW(h,GWL_EXSTYLE,next);
                REQUIRE(SetWindowPos(h,nullptr,0,0,0,0,SWP_NOZORDER|SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_FRAMECHANGED));
                REQUIRE(!row(true) && !Snapshot(h,-1) && !nativeReturns && !IsWindowEnabled(owner));
                ComPtr<IUnknown> current;
                CHECK(items->GetItem(0,&current));
                REQUIRE(originalRed.Get()==current.Get());
            }
            watchStyle=false;
            puts("PASS dialog border toggle preserves first item and disabled owner");
            SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_CONTEXTHELP);
            REQUIRE(!row(false) && (GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_CONTEXTHELP));
            REQUIRE(lights.Execute(RedLight,UI_EXECUTIONVERB_EXECUTE)==S_FALSE && !veto);
            SetWindowLongW(h,GWL_EXSTYLE,ex);
            REQUIRE(!row(true) && !Snapshot(h,0) && veto==1 && lastClose==h && !IsWindowEnabled(owner));
            puts("PASS owned context help handback and red close isolation");
        }
        ComPtr<IUnknown> red;
        CHECK(items->GetItem(0,&red));
        auto update=[&](DWORD style) {
            SetWindowLongW(h,GWL_STYLE,style);
            REQUIRE(SetWindowPos(h,nullptr,0,0,0,0,SWP_NOZORDER|SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_FRAMECHANGED));
            Drain();
            REQUIRE(!row(true));
            ComPtr<IUnknown> current;
            CHECK(items->GetItem(0,&current));
            REQUIRE(current.Get()==red.Get() && !nativeReturns);
            return 0;
        };
        const auto base=GetWindowLongW(h,GWL_STYLE);
        watchStyle=true;
        REQUIRE(!update(base|WS_SYSMENU|WS_MINIMIZEBOX));
        REQUIRE(!Snapshot(h,3) && host->business==2);
        REQUIRE(lights.Execute(GreenLight,UI_EXECUTIONVERB_EXECUTE)==S_FALSE && !IsZoomed(h));
        REQUIRE(!update(base|WS_THICKFRAME|WS_MAXIMIZEBOX|WS_MINIMIZEBOX));
        REQUIRE(!Snapshot(h,-1));
        CHECK(ribbon->SaveSettingsToStream(customized.Get()));
        REQUIRE(!update(base|WS_THICKFRAME|WS_MINIMIZEBOX));
        REQUIRE(!Snapshot(h,3) && host->business==3);
        REQUIRE(lights.Execute(GreenLight,UI_EXECUTIONVERB_EXECUTE)==S_FALSE && !IsZoomed(h));
        REQUIRE(!update(base));
        REQUIRE(!load(customized.Get()));
        Drain();
        SendMessageW(h,WM_THEMECHANGED,0,0);
        REQUIRE(!row(true) && !Snapshot(h,0) && veto==(ownedFixed?2u:1u) && lastClose==h && !nativeReturns);
        REQUIRE(lights.Execute(YellowLight,UI_EXECUTIONVERB_EXECUTE)==S_FALSE && !IsIconic(h));
        REQUIRE(lights.Execute(GreenLight,UI_EXECUTIONVERB_EXECUTE)==S_FALSE && !IsZoomed(h));
        watchStyle=false;
        REQUIRE(!update(base|WS_MINIMIZEBOX));
        REQUIRE(!Snapshot(h,1) && IsIconic(h));
        ShowWindow(h,SW_RESTORE);
        REQUIRE(!row(true) && !Snapshot(h,3) && host->business==4);
        if (ownedFixed) {
            ShowWindow(h,SW_MINIMIZE);
            REQUIRE(IsIconic(h) && !row(true) && !IsWindowEnabled(owner));
            lights.Detach();
            REQUIRE(!row(false) && !IsWindowEnabled(owner) && (GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_DLGMODALFRAME));
            ShowWindow(h,SW_RESTORE);
            REQUIRE(!IsIconic(h) && !IsWindowEnabled(owner));
            puts("PASS iconic owned detach restores native controls and leaves owner disabled");
        } else lights.Detach();
        REQUIRE(!row(false) && !Snapshot(h,4) && host->business==5);
        constexpr DWORD caps=WS_SYSMENU|WS_THICKFRAME|WS_MINIMIZEBOX|WS_MAXIMIZEBOX;
        REQUIRE((GetWindowLongW(h,GWL_STYLE)&caps)==(WS_SYSMENU|WS_MINIMIZEBOX));
        CHECK(frame->Destroy());
        DestroyWindow(h);
        if (ownedFixed) {
            REQUIRE(IsWindow(owner) && !IsWindowEnabled(owner));
            EnableWindow(owner,TRUE);
            DestroyWindow(owner);
        }
        puts("PASS fixed close, optional minimize, style rewrite, retired commands, reload and handback");
        return 0;
    }
    if (edge) {
        // Only the test host moves. Exercise ordinary and snapped borders
        // independently of the lamp layout.
        RECT work{};
        REQUIRE(SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0));
        const auto width=(work.right-work.left)/2;
        const auto height=(work.bottom-work.top)/2;
        REQUIRE(SetWindowPos(h,nullptr,work.left,work.top,width,height,SWP_NOZORDER|SWP_NOACTIVATE));
        ShowWindow(h,SW_SHOWNORMAL);
        REQUIRE(!IsZoomed(h) && !row(true) && !Snapshot(h,3) && host->business==1);
        const auto resize=[&](int cx) {
            REQUIRE(SetWindowPos(h,nullptr,0,0,cx,height,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE));
            Drain();
            UINT32 actual{};
            CHECK(ribbon->GetHeight(&actual));
            printf("resized width=%d ribbon-height=%u\n",cx,actual);
            return 0;
        };
        REQUIRE(!resize(GetSystemMetrics(SM_CXMINTRACK)) && !row(false));
        TITLEBARINFOEX original{sizeof(original)};
        SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&original));
        for (int i:{2,3,5}) REQUIRE(!(original.rgstate[i] & (STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_UNAVAILABLE)));
        REQUIRE(lights.Execute(RedLight,UI_EXECUTIONVERB_EXECUTE)==S_FALSE && !veto);
        REQUIRE(!resize(width) && !row(true) && !Snapshot(h,-1));
        puts("PASS collapsed ribbon returns native buttons, expansion restores QAT");
        WINDOWINFO info{sizeof(info)};
        REQUIRE(GetWindowInfo(h,&info));
        auto move=[&](LONG left) {
            return SetWindowPos(h,nullptr,left,info.rcWindow.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        };
        handlePosition=true;
        REQUIRE(move(work.left+GetSystemMetrics(SM_CXMINTRACK)) && !row(true));
        REQUIRE(!Snapshot(h,-1));
        REQUIRE(!Snapshot(h,3) && host->business==2);
        REQUIRE(move(work.left-(info.rcClient.left-info.rcWindow.left)) && !row(true));
        handlePosition=false;
        printf("host position events=%u derived moves=%u\n",handledPositions,derivedMoves);
        REQUIRE(handledPositions>=2 && !derivedMoves);
        REQUIRE(!Snapshot(h,-1));
        puts("PASS host-managed positioning preserves QAT across handoff");
        watchStyle=true;
        SendMessageW(h,WM_THEMECHANGED,0,0);
        REQUIRE(!Snapshot(h,0) && veto==1 && !row(true));
        REQUIRE(!Snapshot(h,2) && IsZoomed(h) && !row(true));
        REQUIRE(!Snapshot(h,2) && !IsZoomed(h) && !row(true));
        REQUIRE(!Snapshot(h,3) && host->business==3 && !nativeReturns);
        ComPtr<IUnknown> originalRed, restoredRed;
        CHECK(items->GetItem(0,&originalRed));
        REQUIRE(!Snapshot(h,1) && IsIconic(h) && !row(true));
        REQUIRE(lights.Execute(RedLight,UI_EXECUTIONVERB_EXECUTE)==S_FALSE && veto==1);
        SendMessageW(h,WM_THEMECHANGED,0,0);
        Drain();
        ShowWindow(h,SW_RESTORE);
        REQUIRE(!IsZoomed(h) && !row(true) && !Snapshot(h,0) && veto==2);
        CHECK(items->GetItem(0,&restoredRed));
        REQUIRE(restoredRed.Get()==originalRed.Get() && !nativeReturns);
        watchStyle=false;
        puts("PASS minimize keeps original row through theme and refuses old commands");
        lights.Detach();
        REQUIRE(!row(false) && !Snapshot(h,4) && host->business==4);
        CHECK(frame->Destroy());
        DestroyWindow(h);
        puts("PASS left edge, move, theme, zoom round trip, minimize, veto and original action");
        return 0;
    }
    if (placement) {
        reserveSidebar=true;
        ShowWindow(h,SW_MAXIMIZE);
        REQUIRE(IsZoomed(h) && !row(true));
        TITLEBARINFOEX native{sizeof(native)};
        SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&native));
        for(int i:{2,3,5}) REQUIRE((native.rgstate[i] & (STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_UNAVAILABLE)));
        REQUIRE(!Snapshot(h,3) && host->business==1);
        REQUIRE(!Snapshot(h,-1));
        SendMessageW(h,WM_THEMECHANGED,0,0);
        REQUIRE(!row(true));
        ShowWindow(h,SW_RESTORE);
        reserveSidebar=false;
        ShowWindow(h,SW_MAXIMIZE);
        REQUIRE(!row(true) && !Snapshot(h,3) && host->business==2);
        RECT normal{};
        REQUIRE(GetWindowRect(h,&normal));
        constexpr UINT flags=SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER;
        REQUIRE(SetWindowPos(h,nullptr,normal.left+GetSystemMetrics(SM_CXMINTRACK),normal.top,0,0,flags));
        REQUIRE(IsZoomed(h) && !row(true) && !Snapshot(h,3) && host->business==3);
        REQUIRE(SetWindowPos(h,nullptr,normal.left,normal.top,0,0,flags));
        REQUIRE(!row(true) && !Snapshot(h,0) && veto==1);
        lights.Detach();
        REQUIRE(!row(false));
        CHECK(frame->Destroy());
        DestroyWindow(h);
        puts("PASS reserved sidebar, continuous QAT while moving and veto");
        return 0;
    }
    ShowWindow(h,SW_MAXIMIZE);
    REQUIRE(!row(true) && host->images==7);
    REQUIRE(!Snapshot(h,3) && host->business==1);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    REQUIRE(!Snapshot(h,0) && veto==1 && !row(true));
    REQUIRE(!Snapshot(h,2) && !IsZoomed(h) && !row(true));
        REQUIRE(!Snapshot(h,-1));
    ShowWindow(h,SW_MAXIMIZE);
    watchStyle=true;
    REQUIRE(!Snapshot(h,1) && IsIconic(h) && !row(true));
    REQUIRE(lights.Execute(GreenLight,UI_EXECUTIONVERB_EXECUTE)==S_FALSE && IsIconic(h));
    REQUIRE(!load(plain.Get()));
    Drain();
    ShowWindow(h,SW_RESTORE);
    REQUIRE(IsZoomed(h) && !row(true));
    Drain();
    REQUIRE(!nativeReturns && !Snapshot(h,-1));
    puts("PASS iconic settings reload, restored commands and no native rebound");
    ComPtr<IUnknown> saved[3];
    for (UINT i=0;i<3;++i) CHECK(items->GetItem(i,&saved[i]));
    CHECK(items->RemoveAt(1));
    REQUIRE(lights.Execute(RedLight,UI_EXECUTIONVERB_EXECUTE)==S_FALSE && veto==1);
    Drain();
    REQUIRE(!row(true));
    CHECK(items->RemoveAt(0));
    CHECK(items->RemoveAt(0));
    CHECK(items->RemoveAt(0));
    Drain();
    REQUIRE(!row(true));
    for (UINT i=0;i<3;++i) {
        ComPtr<IUnknown> now;
        CHECK(items->GetItem(i,&now));
        REQUIRE(saved[i].Get()==now.Get());
    }
    CHECK(ribbon->SaveSettingsToStream(customized.Get()));
    const auto fullStyle=GetWindowLongW(h,GWL_STYLE);
    SetWindowLongW(h,GWL_STYLE,fullStyle & ~WS_MINIMIZEBOX);
    REQUIRE(!row(true) && !Snapshot(h,3) && host->business==2);
    REQUIRE(lights.Execute(YellowLight,UI_EXECUTIONVERB_EXECUTE)==S_FALSE && !IsIconic(h));
    REQUIRE(!load(customized.Get()));
    Drain();
    REQUIRE(!row(true) && !Snapshot(h,0) && veto==2);
    SetWindowLongW(h,GWL_STYLE,fullStyle);
    REQUIRE(!row(true) && !Snapshot(h,-1) && !nativeReturns);
    puts("PASS compact row, retired minimize, settings reload and capability return");
    for (auto stream:{plain.Get(),customized.Get()}) {
        REQUIRE(!load(stream));
        Drain();
        REQUIRE(!row(true));
    }
    REQUIRE(!nativeReturns);
    puts("PASS settings reload, one set of lights and original business object");
    watchStyle=false;
    puts("PASS collection notifications, old command rejected, native controls stayed retired");
    ComPtr<IPropertyStore> props;
    CHECK(ribbon.As(&props));
    for (auto dock:{UI_CONTROLDOCK_BOTTOM,UI_CONTROLDOCK_TOP}) {
        v.vt=VT_UI4;v.ulVal=dock;
        CHECK(props->SetValue(UI_PKEY_QuickAccessToolbarDock,v));
        CHECK(props->Commit());
        Drain();
        REQUIRE(!row(dock==UI_CONTROLDOCK_TOP));
    }
    REQUIRE(!Snapshot(h,3) && host->business==3);
    ShowWindow(h,SW_RESTORE);
    REQUIRE(!load(customized.Get()));
    Drain();
    REQUIRE(!row(true));
    ShowWindow(h,SW_MAXIMIZE);
    REQUIRE(!row(true));
    REQUIRE(!load(customized.Get()));
    lights.Detach();
    Drain();
    REQUIRE(!row(false));
    puts("PASS normal reload and detach with queued layout");
    TITLEBARINFOEX stock{sizeof(stock)};
    SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&stock));
    REQUIRE(lights.Attach(h,frame.Get(),Tools,RedLight) && !row(true));
    for (int i:{2,3,5}) {
        const auto& r=stock.rgrect[i];
        REQUIRE(!IsRectEmpty(&r));
        auto hit=SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM((r.left+r.right)/2,(r.top+r.bottom)/2));
        printf("old button %d hit=%ld\n",i,long(hit));
        REQUIRE(hit!=HTMINBUTTON && hit!=HTMAXBUTTON && hit!=HTCLOSE);
    }
    auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    REQUIRE(!row(false));
    SetWindowLongW(h,GWL_EXSTYLE,ex);
    REQUIRE(!row(true));
    lights.Detach();
    REQUIRE(!row(false));
    REQUIRE(lights.Attach(h,frame.Get(),Tools,RedLight) && !row(true));
    HWND owned=CreateWindowW(wc.lpszClassName,L"Owned ribbon",WS_OVERLAPPEDWINDOW & ~WS_MINIMIZEBOX,
                             CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,h,nullptr,wc.hInstance,nullptr);
    REQUIRE(owned && GetWindow(owned,GW_OWNER)==h);
    auto childHost=Make<Handler>();
    childHost->window=owned;
    ComPtr<IUIFramework> childFrame;
    CHECK(CoCreateInstance(CLSID_UIRibbonFramework,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&childFrame)));
    CHECK(childFrame->Initialize(owned,childHost.Get()));
    CHECK(childFrame->LoadUI(wc.hInstance,L"APPLICATION_RIBBON"));
    CHECK(childFrame->FlushPendingInvalidations());
    REQUIRE(childHost->lights.Attach(owned,childFrame.Get(),Tools,RedLight));
    EnableWindow(h,FALSE);
    ShowWindow(owned,SW_MAXIMIZE);
    REQUIRE(childHost->lights.Active() && !(GetWindowLongW(owned,GWL_STYLE)&WS_DLGFRAME));
    REQUIRE(lights.Execute(RedLight,UI_EXECUTIONVERB_EXECUTE)==S_FALSE);
    REQUIRE(!Snapshot(owned,3) && childHost->business==1 && host->business==3);
    SendMessageW(owned,WM_THEMECHANGED,0,0);
    REQUIRE(!Snapshot(owned,0) && lastClose==owned && veto==3 && !IsWindowEnabled(h));
    REQUIRE(!row(true) && !IsIconic(h));
    childHost->lights.Detach();
    REQUIRE((GetWindowLongW(owned,GWL_STYLE)&(WS_MINIMIZEBOX|WS_SYSMENU))==WS_SYSMENU);
    CHECK(childFrame->Destroy());
    EnableWindow(h,TRUE);
    DestroyWindow(owned);
    REQUIRE(!row(true) && !IsWindow(owned));
    lights.Detach();
    puts("PASS owned two-action ribbon, disabled owner, business action, theme and close isolation");
    SetWindowLongW(h,GWL_STYLE,GetWindowLongW(h,GWL_STYLE)&~WS_MINIMIZEBOX);
    REQUIRE(lights.Attach(h,frame.Get(),Tools,RedLight) && !row(true));
    REQUIRE(!Snapshot(h,2) && !IsZoomed(h) && !row(true));
    REQUIRE(!(GetWindowLongW(h,GWL_STYLE)&WS_MINIMIZEBOX));
    lights.Detach();
    puts("PASS two-action attach, restore and detach without minimize");
    CHECK(frame->Destroy());
    DestroyWindow(h);
    puts("PASS original action, theme, close veto, restore, minimize, remount, docking and detach");
    return 0;
}
int main(int argc,char **argv) {
    setvbuf(stdout,nullptr,_IONBF,0);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    setlocale(LC_ALL, ".UTF8");
    wchar_t name[64];
    swprintf_s(name, L"RibbonProbe%lu", GetCurrentProcessId());
    auto desk = CreateDesktopW(name, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) return 2;
    CHECK(OleInitialize(nullptr));
    const bool captionOwned=argc==2 && !std::strcmp(argv[1],"--caption-owned");
    const bool policyOwned=argc==2 && !std::strcmp(argv[1],"--policy-owned");
    const bool restoreOwned=argc==2 && !std::strcmp(argv[1],"--restore-owned");
    const bool ownedFixed=policyOwned || captionOwned || (argc==2 && !std::strcmp(argv[1],"--fixed-owned"));
    int status=Probe(argc==2 && !std::strcmp(argv[1],"--placement"),argc==2 && !std::strcmp(argv[1],"--edge"),
                     ownedFixed || (argc==2 && !std::strcmp(argv[1],"--fixed")),ownedFixed || restoreOwned,
                     captionOwned || (argc==2 && !std::strcmp(argv[1],"--caption")),
                     policyOwned || (argc==2 && !std::strcmp(argv[1],"--policy")),
                     restoreOwned || (argc==2 && !std::strcmp(argv[1],"--restore-only")));
    OleUninitialize();
    return status;
}
