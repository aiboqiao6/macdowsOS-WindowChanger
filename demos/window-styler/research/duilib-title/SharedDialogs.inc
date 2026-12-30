// The application assets and services never run. Keep the original XML
// caption and exercise the installed manager, button factory and input path.
void checkDialogs(Controller& controller,styler::dui::Kit& api,HWND main,wchar_t** argv) {
    using namespace styler;
    controller.verify(main);
    check(GetPropW(main,PopupTitleLeaseProperty) &&
          GetPropW(main,PopupTitleLeaseProperty)==GetPropW(main,OwnerLeaseProperty),
          "owner opts in only for its active lease");
    auto xml=load(argv[4]);
    auto size=xml.find(L"size=\"");
    int w{},h{};
    check(size!=std::wstring::npos && swscanf_s(xml.c_str()+size+6,L"%d,%d",&w,&h)==2 &&
          w>0 && h>0,"dialog size declared by skin");
    auto window=CreateWindowExW(0,L"DuiSharedLayoutTest",L"",WS_POPUP,
        100,100,extent(w),extent(h),main,nullptr,GetModuleHandleW(nullptr),nullptr);
    check(window && GetWindow(window,GW_OWNER)==main && !GetWindowTextLengthW(window),"untitled owned popup");
    const auto popup=GetWindowLongW(window,GWL_STYLE);
    check(HasPopupTitleOwner(window,popup,0) && !HasPopupTitleOwner(main,popup,0) &&
          !HasPopupTitleOwner(window,popup,WS_EX_TRANSPARENT) &&
          !HasPopupTitleOwner(window,popup,WS_EX_TOOLWINDOW) &&
          !HasPopupTitleOwner(window,popup,WS_EX_NOACTIVATE),"no standalone, transparent, tool or inactive exception");
    auto manager=makeManager(window,L"LocalDialog");
    auto m=manager->storage;
    auto point=[&](P item){
        const auto& r=api.bounds(item);
        return POINT{(r.left+r.right)/2,(r.top+r.bottom)/2};
    };
    auto hit=[&](P item){
        return item && api.visible(item) && api.enabled(item) &&
            !IsRectEmpty(&api.bounds(item)) && api.hit(m,point(item))==item;
    };
    auto send=[&](UINT msg,POINT p){
        SendMessageW(window,msg,msg==WM_LBUTTONDOWN?MK_LBUTTON:0,MAKELPARAM(p.x,p.y));
    };
    auto live=[&](P slot,P key,int index,bool mirror=false,bool spaced=false)->P{
        const int count=spaced?4:2;
        if (api.count(slot)!=count || api.enabled(key) || api.visible(key)) return nullptr;
        auto lamp=api.child(slot,mirror?count-1:0);
        if (!api.is(lamp,api.button) || !hit(lamp) ||
            screenBox(window,api.bounds(lamp)).left!=screenBox(window,api.bounds(api.root(m))).left ||
            SendMessageW(window,DiagnosticMessage(),WPARAM(Metric::InlineKind),0)!=299 ||
            !hit(api.find(m,index?L"field1":L"field0")) || !hit(api.find(m,index?L"footer1":L"footer0")))
            return nullptr;
        return lamp;
    };
    auto tree=buildTree(m,xml);
    auto slot=api.child(api.child(tree,0),0);
    auto key=api.child(slot,0);
    auto gap=api.gap(slot);
    struct FirstPaint {
        styler::dui::Kit& api;
        P slot,key;
        bool seen{},ready{};
    } first{api,slot,key};
    const SUBCLASSPROC inspect=[](HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data)->LRESULT {
        auto& state=*reinterpret_cast<FirstPaint*>(data);
        if (msg==WM_PAINT && !state.seen) {
            state.seen=true;
            state.ready=GetPropW(hwnd,OwnerProperty) && state.api.count(state.slot)==2 &&
                !state.api.visible(state.key) && !state.api.enabled(state.key);
        }
        return DefSubclassProc(hwnd,msg,wp,lp);
    };
    check(SetWindowSubclass(window,inspect,1,DWORD_PTR(&first)),"inspect the dialog first paint");
    ShowWindow(window,SW_SHOWNOACTIVATE);
    UpdateWindow(window);
    controller.verify(window);
    check(first.seen && first.ready && RemoveWindowSubclass(window,inspect,1),
          "first paint sees the native lamp and no active original");
    check(until([&]{return live(slot,key,0);}),"nested slot at physical left, original suppressed, footer and input intact");
    const auto style=GetWindowLongW(window,GWL_STYLE);
    SetWindowLongW(window,GWL_STYLE,style|WS_CAPTION);
    check(until([&]{
        auto after=api.gap(slot);
        return api.count(slot)==1 && hit(key) && EqualRect(&gap,&after);
    }),"system caption returns original key and slot margins");
    SetWindowLongW(window,GWL_STYLE,style);
    check(until([&]{return live(slot,key,0);}),"custom title restored");
    auto pair=buildTree(m,load(argv[6]));
    P pages[2]{},slots[2]{},keys[2]{};
    for (int i=0;i<2;++i) {
        pages[i]=api.child(pair,i);
        slots[i]=api.child(api.child(pages[i],0),0);
        keys[i]=api.child(slots[i],0);
    }
    SendMessageW(window,WM_THEMECHANGED,0,0);
    auto current=[&](int i,bool mirror=false){
        return api.count(slots[1-i])==1 && api.enabled(keys[1-i]) && live(slots[i],keys[i],i,mirror);
    };
    check(until([&]{return current(1);}),"only the second visible page owns its nested title");
    auto press=point(api.child(slots[1],0));
    send(WM_LBUTTONDOWN,press);
    check(GetCapture()==window,"captured current red lamp");
    auto showPage=symbol<void(*)(P,bool)>("?SetVisible@CContainerUI@DuiLib@@UEAAX_N@Z");
    showPage(pages[1],false);
    showPage(pages[0],true);
    check(until([&]{return current(0) && !GetCapture();}),"visibility change rebinds duplicate role before input");
    struct Listener {
        unsigned notices{};
        virtual void Notify(void*) { ++notices; }
    } listener;
    check(symbol<bool(*)(P,P)>("?AddNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener),
          "register native dialog listener");
    send(WM_LBUTTONUP,press);
    check(listener.notices==0,"no notification from the old page");
    auto p=point(api.child(slots[0],0));
    send(WM_LBUTTONDOWN,p);
    send(WM_LBUTTONUP,p);
    check(listener.notices==1 && current(0),"fresh close notifies the current page once");
    p=point(api.find(m,L"footer0"));
    send(WM_LBUTTONDOWN,p);
    send(WM_LBUTTONUP,p);
    check(listener.notices>1 && current(0),"original footer action still receives input");
    check(symbol<bool(*)(P,P)>("?RemoveNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener),
          "remove native dialog listener");
    showPage(pages[1],true);
    check(until([&]{
        return api.count(slots[0])==1 && api.count(slots[1])==1 &&
               api.enabled(keys[0]) && api.enabled(keys[1]) && api.visible(keys[0]) && api.visible(keys[1]);
    }),"ambiguous pages release both original keys");
    showPage(pages[0],false);
    auto ex=GetWindowLongW(window,GWL_EXSTYLE);
    SetWindowLongW(window,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    check(until([&]{return current(1,true);}),"mirrored page returns its padded lamp to the physical left");
    auto spaced=buildTree(m,load(argv[7]));
    auto line=api.child(spaced,0);
    auto leading=api.child(line,0),original=api.child(line,1),tail=api.child(line,2);
    SendMessageW(window,WM_THEMECHANGED,0,0);
    check(until([&]{return live(line,original,0,true,true);}),"mirrored spacer row after skin change");
    SetWindowLongW(window,GWL_EXSTYLE,ex);
    check(until([&]{return live(line,original,0,false,true);}),"spacer row retains its input and footer");
    controller.stop();
    check(until([&]{return !GetPropW(main,OwnerProperty) && !GetPropW(window,OwnerProperty) &&
          !GetPropW(main,PopupTitleLeaseProperty) && !GetPropW(window,PopupTitleLeaseProperty) &&
          api.count(line)==3 && api.child(line,0)==leading && api.child(line,1)==original &&
          api.child(line,2)==tail && hit(original) && hit(api.find(m,L"footer0"));}),
          "detach restores original row order, close and business action");
    DestroyWindow(window);
}

void checkPrompt(Controller& controller,styler::dui::Kit& api,HWND main,LPCWSTR path) {
    using namespace styler;
    controller.verify(main);
    auto xml=load(path);
    int w{},h{};
    auto size=xml.find(L"size=\"");
    check(size!=std::wstring::npos && swscanf_s(xml.c_str()+size+6,L"%d,%d",&w,&h)==2 &&
          w>0 && h>0,"prompt size from skin");
    auto hwnd=CreateWindowExW(0,L"DuiSharedLayoutTest",L"",WS_POPUP,100,100,extent(w),extent(h),
                              main,nullptr,GetModuleHandleW(nullptr),nullptr);
    auto manager=makeManager(hwnd,L"Prompt");
    auto m=manager->storage;
    auto tree=buildTree(m,xml);
    auto line=api.child(tree,0),key=api.child(line,0);
    auto footer=api.child(tree,2),ok=api.child(footer,1),cancel=api.child(footer,2);
    auto pad=api.gap(line);
    auto point=[&](P item) {
        auto r=api.bounds(item);
        return POINT{(r.left+r.right)/2,(r.top+r.bottom)/2};
    };
    auto hit=[&](P item){return item && api.visible(item) && api.enabled(item) && api.hit(m,point(item))==item;};
    auto send=[&](UINT msg,POINT pt) {
        SendMessageW(hwnd,msg,msg==WM_LBUTTONDOWN?MK_LBUTTON:0,MAKELPARAM(pt.x,pt.y));
    };
    auto live=[&](bool rtl) {
        if (api.count(line)!=(rtl?3:2) || api.visible(key) || api.enabled(key)) return false;
        if (rtl && (!api.is(api.child(line,0),api.spacer) || api.mouse(api.child(line,0)))) return false;
        auto lamp=api.child(line,rtl?2:0);
        return hit(lamp) && hit(ok) && hit(cancel) &&
               screenBox(hwnd,api.bounds(lamp)).left==screenBox(hwnd,api.bounds(tree)).left &&
               SendMessageW(hwnd,DiagnosticMessage(),WPARAM(Metric::InlineKind),0)==299;
    };
    ShowWindow(hwnd,SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd);
    check(until([&]{return api.count(line)==1 && !api.visible(key) && hit(ok) && hit(cancel);}),
          "no lamp before the host offers close, both actions remain usable");
    api.enable(key,false);
    api.show(key,true);
    SendMessageW(hwnd,WM_THEMECHANGED,0,0);
    check(api.count(line)==1 && !api.enabled(key),"disabled close stays native");
    api.enable(key,true);
    InvalidateRect(hwnd,nullptr,FALSE);
    check(until([&]{return live(false);}),"first enabled layout retires original and places red at physical left");
    controller.verify(hwnd);
    auto press=point(api.child(line,0));
    send(WM_LBUTTONDOWN,press);
    auto ex=GetWindowLongW(hwnd,GWL_EXSTYLE);
    SetWindowLongW(hwnd,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    const bool mirrored=until([&]{return live(true) && !GetCapture();});
    if (!mirrored) {
        auto rootBox=screenBox(hwnd,api.bounds(tree)),band=screenBox(hwnd,api.bounds(line));
        std::printf("children=%d frame=%ld..%ld row=%ld..%ld align=%u old=%d/%d capture=%p footer=%d/%d\n",
                    api.count(line),rootBox.left,rootBox.right,band.left,band.right,api.align(line),
                    api.visible(key),api.enabled(key),GetCapture(),hit(ok),hit(cancel));
        for (int i=0;i<api.count(line);++i) {
            auto item=api.child(line,i);
            auto r=screenBox(hwnd,api.bounds(item));
            std::printf("item=%d old=%d span=%ld..%ld hit=%d\n",i,item==key,r.left,r.right,hit(item));
        }
    }
    check(mirrored,"mirror keeps left edge and releases capture");
    struct Listener {
        unsigned notices{};
        virtual void Notify(void*) { ++notices; }
    } listener;
    check(symbol<bool(*)(P,P)>("?AddNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener),
          "native prompt listener");
    send(WM_LBUTTONUP,press);
    check(!listener.notices,"stale release ignored");
    auto click=[&](P item) {
        auto before=listener.notices;
        auto pt=point(item);
        send(WM_LBUTTONDOWN,pt);
        send(WM_LBUTTONUP,pt);
        return listener.notices-before;
    };
    check(click(api.child(line,2))==1 && click(ok) && click(cancel),"new close and both footer actions notify");
    symbol<bool(*)(P,P)>("?RemoveNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener);
    press=point(api.child(line,2));
    send(WM_LBUTTONDOWN,press);
    check(GetCapture()==hwnd,"capture before skin replacement");
    tree=buildTree(m,xml);
    line=api.child(tree,0);
    key=api.child(line,0);
    footer=api.child(tree,2);
    ok=api.child(footer,1);
    cancel=api.child(footer,2);
    SendMessageW(hwnd,WM_THEMECHANGED,0,0);
    send(WM_LBUTTONUP,press);
    check(until([&]{return !GetCapture() && api.count(line)==1 && !api.visible(key) &&
                          api.enabled(key) && hit(ok) && hit(cancel);}),
          "new hidden title remains untouched after skin replacement");
    api.show(key,true);
    InvalidateRect(hwnd,nullptr,FALSE);
    check(until([&]{return live(true);}),"revealed replacement command attaches in mirror");
    SetWindowLongW(hwnd,GWL_EXSTYLE,ex);
    check(until([&]{return live(false);}),"return to forward layout removes the flexible spacer");
    SetWindowLongW(hwnd,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    check(until([&]{return live(true);}),"mirrored row can be mounted again");
    controller.stop();
    check(until([&]{
        auto now=api.gap(line);
        return !GetPropW(hwnd,OwnerProperty) && api.count(line)==1 && hit(key) && hit(ok) && hit(cancel) &&
               EqualRect(&now,&pad);
    }),"restore original right inset, key and both actions");
    DestroyWindow(hwnd);
}

// A single flexible title above a fixed-size embedded body. Only the title
// comes from the original skin. Exercise a local command in the body.
void checkFlexible(Controller& controller,styler::dui::Kit& api,HWND main,LPCWSTR path) {
    using namespace styler;
    controller.verify(main);
    auto xml=load(path);
    auto pos=xml.find(L"size=\"");
    int w{},h{};
    check(pos!=std::wstring::npos && swscanf_s(xml.c_str()+pos+6,L"%d,%d",&w,&h)==2 && w>0 && h>0,
          "skin provides popup dimensions");
    auto window=CreateWindowExW(WS_EX_LAYERED,L"DuiSharedLayoutTest",L"",WS_POPUP,
        100,100,extent(w),extent(h),main,nullptr,GetModuleHandleW(nullptr),nullptr);
    check(window && GetWindow(window,GW_OWNER)==main,"layered flexible title on owned window");
    auto manager=makeManager(window,L"FlexibleTitle");
    auto m=manager->storage;
    P tree{},line{},key{},body{};
    auto build=[&] {
        tree=buildTree(m,xml);
        line=api.child(tree,0);
        key=api.child(line,0);
        body=api.child(tree,1);
        check(key && api.find(m,L"btn_close")==key && body && api.find(m,L"bodyAction")==body,
              "original title and local body built separately");
    };
    auto point=[&](P item) {
        auto r=api.bounds(item);
        return POINT{(r.left+r.right)/2,(r.top+r.bottom)/2};
    };
    auto send=[&](UINT msg,POINT pt) {
        SendMessageW(window,msg,msg==WM_LBUTTONDOWN?MK_LBUTTON:0,MAKELPARAM(pt.x,pt.y));
    };
    auto active=[&](bool mirror) {
        if (api.count(line)!=(mirror?3:2) || api.visible(key) || api.enabled(key)) return false;
        auto lamp=api.child(line,mirror?2:0);
        auto r=screenBox(window,api.bounds(lamp));
        return r.left==screenBox(window,api.bounds(tree)).left && r.bottom<=screenBox(window,api.bounds(body)).top &&
            api.hit(m,point(lamp))==lamp && api.hit(m,point(body))==body &&
            SendMessageW(window,DiagnosticMessage(),WPARAM(Metric::InlineKind),0)==299;
    };
    build();
    auto pad=api.gap(key);
    printf("row height=%d fixed body=%dx%d key=%dx%d caption=%ld\n",api.height(line),api.width(body),
           api.height(body),api.width(key),api.height(key),api.caption(m).bottom);
    ShowWindow(window,SW_SHOWNOACTIVATE);
    UpdateWindow(window);
    controller.verify(window);
    check(until([&]{return active(false);}),"flexible row owns first lamp and fixed body retains input");
    auto press=point(api.child(line,0));
    send(WM_LBUTTONDOWN,press);
    check(GetCapture()==window,"capture on first title");
    build();
    SendMessageW(window,WM_THEMECHANGED,0,0);
    check(until([&]{return active(false) && !GetCapture();}),"skin rebuild retires old press and restores title");
    struct Listener {
        unsigned notices{};
        virtual void Notify(void*) { ++notices; }
    } listener;
    check(symbol<bool(*)(P,P)>("?AddNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener),
          "observe independent body and close notifications");
    send(WM_LBUTTONUP,press);
    check(!listener.notices,"obsolete close ignored");
    const auto fh=api.height(body);
    api.setHeight(body,h);
    SendMessageW(window,WM_THEMECHANGED,0,0);
    check(until([&]{return api.count(line)==1 && api.visible(key) && api.enabled(key) && api.hit(m,point(body))==body;}),
          "full-height body gives title back to framework");
    api.setHeight(body,MulDiv(fh,96,fixtureDpi));
    SendMessageW(window,WM_THEMECHANGED,0,0);
    check(until([&]{return active(false);}),"flexible title returns with available height");
    SetWindowLongW(window,GWL_EXSTYLE,GetWindowLongW(window,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    check(until([&]{return active(true);}),"mirrored flexible title reaches physical left");
    auto click=[&](P item) {
        auto pt=point(item);
        auto before=listener.notices;
        send(WM_LBUTTONDOWN,pt);
        send(WM_LBUTTONUP,pt);
        return listener.notices-before;
    };
    check(click(body)>0 && active(true),"body action remains live");
    check(click(api.child(line,2))==1,"new lamp sends one original command");
    check(symbol<bool(*)(P,P)>("?RemoveNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener),
          "remove test listener");
    controller.stop();
    check(until([&]{
        auto restored=api.gap(key);
        return !GetPropW(window,OwnerProperty) && api.count(line)==1 && api.child(line,0)==key &&
            api.visible(key) && api.enabled(key) && EqualRect(&pad,&restored) && api.hit(m,point(body))==body;
    }),"native key, spacing and body restored without spacer");
    DestroyWindow(window);
}
