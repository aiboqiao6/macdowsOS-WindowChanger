void checkNavigation(Controller& controller,styler::dui::Kit& api,HWND main,LPCWSTR path) {
    using namespace styler;
    controller.verify(main);
    auto h=CreateWindowExW(0,L"DuiSharedLayoutTest",L"Local navigation",WS_POPUP,
        100,100,extent(1024),extent(640),main,nullptr,GetModuleHandleW(nullptr),nullptr);
    check(h && GetWindow(h,GW_OWNER)==main,"navigation owner");
    auto manager=makeManager(h,L"LocalNavigation");
    auto m=manager->storage;
    auto root=buildTree(m,load(path));
    auto nav=api.child(root,0),body=api.child(root,1),cover=api.child(root,2);
    auto head=api.child(nav,0),menu=api.child(api.child(nav,1),0);
    P pages[2],slots[2],keys[2],actions[2];
    for (int i=0;i<2;++i) {
        pages[i]=api.child(body,i);
        slots[i]=api.child(pages[i],0);
        keys[i]=api.child(slots[i],0);
        actions[i]=api.child(pages[i],1);
    }
    auto point=[&](P item){
        auto r=api.bounds(item);
        return POINT{(r.left+r.right)/2,(r.top+r.bottom)/2};
    };
    auto hit=[&](P item){return api.enabled(item) && api.visible(item) && api.hit(m,point(item))==item;};
    auto active=[&](int i,bool rtl=false){
        if (api.count(nav)!=(rtl?2:3) || api.count(slots[i])!=(rtl?2:1) ||
            api.visible(keys[i]) || api.enabled(keys[i]) || !api.enabled(keys[1-i])) return false;
        auto light=rtl?api.child(slots[i],1):api.child(nav,0);
        auto delta=screenBox(h,api.bounds(light)).left-screenBox(h,api.bounds(root)).left;
        return delta>=-1 && delta<=1 && hit(light) && hit(menu) && hit(actions[i]) &&
            api.bounds(head).top==extent(48);
    };
    ShowWindow(h,SW_SHOWNOACTIVATE);
    UpdateWindow(h);
    controller.verify(h);
    check(until([&]{return active(0);}),"left lamp, unchanged header, menu and body");
    auto press=point(api.child(nav,0));
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(press.x,press.y));
    check(GetCapture()==h,"navigation lamp captured");
    auto showPage=symbol<void(*)(P,bool)>("?SetVisible@CContainerUI@DuiLib@@UEAAX_N@Z");
    auto showCover=symbol<void(*)(P,bool)>("?SetVisible@CControlUI@DuiLib@@UEAAX_N@Z");
    auto select=[&](int i){
        showPage(pages[1-i],false);
        showPage(pages[i],true);
        SendMessageW(h,WM_THEMECHANGED,0,0);
    };
    select(1);
    bool switched=until([&]{return !GetCapture() && active(1);});
    if (!switched) std::printf("capture=%p nav=%d keys=%d,%d / %d,%d pages=%d,%d y=%ld hit=%d,%d,%d role=%d\n",
        GetCapture(),api.count(nav),api.visible(keys[0]),api.enabled(keys[0]),api.visible(keys[1]),api.enabled(keys[1]),
        api.visible(pages[0]),api.visible(pages[1]),api.bounds(head).top,hit(api.child(nav,0)),hit(menu),hit(actions[1]),
        api.findUnder(m,slots[0],L"btn_account_close")==keys[0]);
    check(switched,"new page owns close and cancels press");
    struct Listener {
        unsigned notices{};
        virtual void Notify(void*) { ++notices; }
    } listener;
    check(symbol<bool(*)(P,P)>("?AddNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener),
          "observe navigation input");
    SendMessageW(h,WM_LBUTTONUP,0,MAKELPARAM(press.x,press.y));
    check(!listener.notices,"stale release ignored");
    auto click=[&](P item){
        auto p=point(item);
        auto before=listener.notices;
        SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x,p.y));
        SendMessageW(h,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
        return listener.notices-before;
    };
    check(click(api.child(nav,0))==1 && click(menu)>0 && click(actions[1])>0,"single close, menu and body actions");
    auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    check(until([&]{return active(1,true);}),"mirrored physical left");
    const auto pageWidth=api.width(pages[0]),pageMin=api.minWidth(pages[0]);
    check(pageWidth==extent(824) && pageMin==pageWidth,"native XML declares fixed and minimum width");
    auto resize=[&](int span,int i) {
        check(SetWindowPos(h,nullptr,0,0,extent(span),extent(640),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE),
              "resize mirrored window");
        RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
        pump();
        auto light=api.child(slots[i],1);
        check(light && api.bounds(root).right==extent(span),"mirrored layout updated");
        std::printf("span=%d edge delta=%ld\n",span,
            screenBox(h,api.bounds(light)).left-screenBox(h,api.bounds(root)).left);
        check(active(i,true) && !GetCapture(),"resize keeps physical left and releases capture");
    };
    auto beforeResize=point(api.child(slots[1],1));
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(beforeResize.x,beforeResize.y));
    check(GetCapture()==h,"mirrored lamp captured before resize");
    resize(1160,1);
    auto notices=listener.notices;
    SendMessageW(h,WM_LBUTTONUP,0,MAKELPARAM(beforeResize.x,beforeResize.y));
    check(listener.notices==notices && click(api.child(slots[1],1))==1,"resize rejects old release and accepts fresh click");
    check(symbol<bool(*)(P,P)>("?RemoveNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(m,&listener),
          "remove listener");
    select(0);
    check(until([&]{return active(0,true) && api.count(slots[1])==1;}),"return to first page");
    check(api.width(pages[1])==pageWidth && api.minWidth(pages[1])==pageMin,"inactive page width restored");
    resize(940,0);
    resize(1024,0);
    api.setMinWidth(pages[0],720);
    api.setColumnWidth(pages[0],760);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    check(api.minWidth(pages[0])==extent(720) && api.width(pages[0])==extent(760) && api.count(slots[0])==1 && api.enabled(keys[0]) &&
          api.visible(keys[0]),"skin override survives withdrawal");
    api.setColumnWidth(pages[0],824);
    api.setMinWidth(pages[0],824);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    check(until([&]{return active(0,true);}),"remount when skin restores page");
    SetWindowLongW(h,GWL_EXSTYLE,ex);
    check(api.width(pages[0])==pageWidth && api.minWidth(pages[0])==pageMin,"original page width restored on direction change");
    check(until([&]{return active(0);}),"native direction restored");
    showCover(cover,true);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    check(until([&]{return api.count(nav)==2 && api.enabled(keys[0]) && api.visible(keys[0]);}),"yield to cover");
    showCover(cover,false);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    check(until([&]{return active(0);}),"resume after cover");
    controller.stop();
    check(until([&]{return !GetPropW(h,OwnerProperty) && api.count(nav)==2 && api.child(nav,0)==head &&
        api.bounds(head).top==extent(48) && hit(keys[0]) && hit(menu) && hit(actions[0]);}),"native layout restored");
    DestroyWindow(h);
}
