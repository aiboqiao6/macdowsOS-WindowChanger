// Original DuiLib rows, simplified bodies. All coordinates in this file
// are observations of native layout or input to the isolated test window.
void checkRows(Controller& controller,styler::dui::Kit& api,HWND main,int argc,wchar_t** argv) {
    using namespace styler;
    controller.verify(main);
    auto dialog=[&]{
        auto h=CreateWindowExW(WS_EX_LAYERED,L"DuiSharedLayoutTest",L"Local row",WS_POPUP,
            100,100,extent(430),extent(462),main,nullptr,GetModuleHandleW(nullptr),nullptr);
        check(h && GetWindow(h,GW_OWNER)==main,"owned layered form");
        return h;
    };
    auto center=[&](P item){
        const auto r=api.bounds(item);
        return POINT{(r.left+r.right)/2,(r.top+r.bottom)/2};
    };
    auto hit=[&](P m,P item){
        return item && api.enabled(item) && api.visible(item) && !IsRectEmpty(&api.bounds(item)) &&
            api.hit(m,center(item))==item;
    };
    auto edge=[&](HWND h,P m,P page,P line,P key,int size,bool mirror) -> P {
        if (api.count(line)!=size+1 || api.enabled(key) || api.visible(key)) return nullptr;
        auto light=api.child(line,mirror?size:0);
        auto shell=api.parent(page);
        // A form body may extend through the trailing shadow. The title
        // always belongs at the inside edge of the outer shadow.
        auto leading=screenBox(h,api.bounds(shell)).left+api.gap(page).left;
        if (!api.is(light,api.button) || !hit(m,light)) return nullptr;
        const auto delta=screenBox(h,api.bounds(light)).left-leading;
        if (delta < -1 || delta > 1 ||
            SendMessageW(h,DiagnosticMessage(),WPARAM(Metric::InlineKind),0)!=299) return nullptr;
        if (delta) std::printf("native shadow rounding=%ld pixel\n",delta);
        return light;
    };
    auto report=[&](P m,P page,P line,P key){
        auto r=api.bounds(page),s=api.bounds(line);
        std::printf("page=%ld..%ld row=%ld..%ld count=%d original=%d/%d scoped=%d\n",
            r.left,r.right,s.left,s.right,api.count(line),api.enabled(key),api.visible(key),
            api.findUnder(m,line,L"account_close_button")==key);
        for (int i=0;i<api.count(line);++i) {
            auto item=api.child(line,i);
            auto b=api.bounds(item);
            std::printf("  item=%d x=%ld..%ld visible=%d hit=%d\n",i,b.left,b.right,api.visible(item),hit(m,item));
        }
    };
    // Compare against the window's original shadow, not an inner
    // container that might still be stuck at the skin's design width.
    int misplaced=0;
    auto resize=[&](HWND window,P manager,P page,P line,int size,int span,int height,auto&& usable) {
        check(SetWindowPos(window,nullptr,0,0,extent(span),extent(height),
              SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE)!=FALSE,"resize layered form");
        RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
        pump();
        auto light=api.child(line,size);
        RECT client{};
        GetClientRect(window,&client);
        const auto edge=screenBox(window,client).left+api.gap(page).right;
        const auto delta=light?screenBox(window,api.bounds(light)).left-edge:LONG_MAX;
        bool ok=light && delta>=-1 && delta<=1 && !GetCapture() && usable();
        std::printf("span=%d delta=%ld page=%d row=%d first=%d result=%d\n",span,delta,
            api.width(page),api.width(line),api.width(api.child(line,0)),ok);
        if (!ok) { ++misplaced; report(manager,page,line,api.child(line,size-1)); }
    };
    HWND h=dialog();
    auto form=makeManager(h,L"LocalForm");
    auto m=form->storage;
    P lastLine{},lastKey{};
    int lastSize{};
    RECT lastPad{};
    for (int i=6;i<argc;++i) {
        std::printf("template=%ls\n",std::filesystem::path(argv[i]).filename().c_str());
        auto xml=load(argv[i]);
        int frameWidth{},frameHeight{};
        auto sizeAttribute=xml.find(L"size=\"");
        check(sizeAttribute!=std::wstring::npos &&
            swscanf_s(xml.c_str()+sizeAttribute+6,L"%d,%d",&frameWidth,&frameHeight)==2 &&
            frameWidth>0 && frameHeight>0,"use skin window size");
        if (i!=6) {
            // Finish any native edit session before the test manager
            // destroys and replaces its entire synthetic form.
            SetFocus(main);
            pump();
            check(!IsChild(h,GetFocus()),"editor focus returned before form replacement");
        }
        auto root=buildTree(m,xml);
        auto page=api.child(root,0),line=api.child(page,0);
        int size=api.count(line);
        auto key=api.child(line,size-1),first=api.child(line,0);
        auto pad=api.gap(line);
        const auto pageWidth=api.width(page),pageMin=api.minWidth(page);
        const auto lineWidth=api.width(line),lineMin=api.minWidth(line);
        const auto firstWidth=api.width(first),firstMin=api.minWidth(first);
        SetWindowPos(h,nullptr,0,0,extent(frameWidth),extent(frameHeight),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        if (i==6) {
            api.enable(key,false);
            ShowWindow(h,SW_SHOWNOACTIVATE);
            UpdateWindow(h);
            controller.verify(h);
            bool dormant=until([&]{return api.count(line)==size && !api.enabled(key) && api.visible(key) &&
                hit(m,api.find(m,L"field0")) && hit(m,api.find(m,L"footer0"));});
            if (!dormant) report(m,page,line,key);
            check(dormant,"disabled first command stays native while the form is usable");
            api.enable(key,true);
            InvalidateRect(h,nullptr,FALSE);
        } else SendMessageW(h,WM_THEMECHANGED,0,0);
        auto valid=[&](bool mirror){
            auto light=edge(h,m,page,line,key,size,mirror);
            if (!light || !hit(m,api.find(m,L"field0")) || !hit(m,api.find(m,L"footer0"))) return false;
            if (first!=key && (api.child(line,mirror?0:1)!=first || !api.visible(first))) return false;
            if (api.is(first,api.label) || api.is(first,api.text)) {
                auto a=api.bounds(first),b=api.bounds(light);
                if (IsRectEmpty(&a) || !(a.right<=b.left || b.right<=a.left)) return false;
            }
            return true;
        };
        bool ok=until([&]{return valid(false);});
        if (!ok) report(m,page,line,key);
        check(ok,"first light on original row, title, field and footer intact");
        auto ex=GetWindowLongW(h,GWL_EXSTYLE);
        SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
        ok=until([&]{return valid(true);});
        if (!ok) report(m,page,line,key);
        check(ok,"mirror keeps the native title and physical leading edge");
        for (int span : {frameWidth+64,frameWidth-64,frameWidth})
            resize(h,m,page,line,size,span,frameHeight,[&]{return valid(true);});
        if (i==6) {
            api.setMinWidth(page,172);
            SendMessageW(h,WM_THEMECHANGED,0,0);
            check(until([&]{return api.minWidth(page)==extent(172) && api.count(line)==size &&
                api.enabled(key) && api.visible(key) && api.width(first)==firstWidth;}),
                "independent skin minimum retained while original command returns");
            api.setMinWidth(page,0);
            SendMessageW(h,WM_THEMECHANGED,0,0);
            check(until([&]{return valid(true);}),"resume mirrored layout after constraint removed");
        }
        SetWindowLongW(h,GWL_EXSTYLE,ex);
        check(until([&]{return valid(false);}),"original direction restored");
        check(api.width(page)==pageWidth && api.minWidth(page)==pageMin &&
              api.width(line)==lineWidth && api.minWidth(line)==lineMin &&
              api.width(first)==firstWidth && api.minWidth(first)==firstMin,
              "skin widths restored after mirroring");
        // A new action at the trailing edge makes the original role ambiguous.
        if (i==6) {
            auto extra=api.factory();
            check(extra!=nullptr,"new native action");
            api.setWidth(extra,api.width(key));
            api.setHeight(extra,api.height(key));
            check(api.insert(line,extra,api.count(line)),"host appends another action");
            SendMessageW(h,WM_THEMECHANGED,0,0);
            check(until([&]{return api.count(line)==size+1 && api.visible(key) && api.enabled(key) &&
                api.visible(extra) && api.enabled(extra) && api.child(line,0)==first;}),
                "mixed actions keep original controls");
            check(api.remove(line,extra),"remove the extra action");
            SendMessageW(h,WM_THEMECHANGED,0,0);
            check(until([&]{return valid(false);}),"original role restored after change");
        }
        lastLine=line; lastKey=key; lastSize=size; lastPad=pad;
    }
    HWND tabWindow=dialog();
    auto tabHost=makeManager(tabWindow,L"LocalPages");
    auto tm=tabHost->storage;
    auto tabs=buildTree(tm,load(argv[4]));
    auto select=symbol<bool(*)(P,int)>("?SelectItem@CTabLayoutUI@DuiLib@@UEAA_NH@Z");
    const int tabWidth=api.width(api.child(tabs,0)),tabMin=api.minWidth(api.child(tabs,0));
    auto originalTab=[&](int index) {
        auto shell=api.child(tabs,index);
        return api.width(shell)==tabWidth && api.minWidth(shell)==tabMin;
    };
    check(api.is(tabs,api.tabs) && api.count(tabs)==2,"original tab container with two pages");
    if (api.selected(tabs)!=0) check(select(tabs,0),"select first tab");
    P pages[2]{},lines[2]{},keys[2]{},actions[2]{};
    for (int i=0;i<2;++i) {
        pages[i]=api.child(api.child(tabs,i),0);
        lines[i]=api.child(pages[i],0);
        keys[i]=api.child(lines[i],2);
        actions[i]=api.child(lines[i],0);
        check(keys[i] && api.findUnder(tm,lines[i],L"account_close_button")==keys[i],
              "identical name resolved inside its own title");
    }
    api.show(keys[0],false);
    ShowWindow(tabWindow,SW_SHOWNOACTIVATE);
    UpdateWindow(tabWindow);
    controller.verify(tabWindow);
    check(until([&]{return api.count(lines[0])==3 && !api.visible(keys[0]) &&
        api.count(lines[1])==3 && api.enabled(keys[1]) && hit(tm,actions[0]);}),
        "hidden first-page command never borrows the other page's close");
    check(select(tabs,1) && until([&]{return edge(tabWindow,tm,pages[1],lines[1],keys[1],3,false) &&
          api.count(lines[0])==3 && hit(tm,actions[1]);}),"switch directly to a page offering close");
    check(select(tabs,0) && until([&]{return !api.visible(keys[0]) && api.count(lines[0])==3 &&
          api.count(lines[1])==3 && api.enabled(keys[1]) && hit(tm,actions[0]);}),
          "return to the dormant page restores the other command");
    api.show(keys[0],true);
    InvalidateRect(tabWindow,nullptr,FALSE);
    auto live=[&](int i,bool mirror=false) {
        return api.selected(tabs)==i && edge(tabWindow,tm,pages[i],lines[i],keys[i],3,mirror) &&
            api.count(lines[1-i])==3 && api.enabled(keys[1-i]) && hit(tm,actions[i]) &&
            api.parent(actions[i])==lines[i] && hit(tm,api.find(tm,i?L"field1":L"field0")) &&
            hit(tm,api.find(tm,i?L"footer1":L"footer0"));
    };
    auto ready=until([&]{return live(0);});
    if (!ready) report(tm,pages[0],lines[0],keys[0]);
    check(ready,"only selected page owns a lamp, leading action still receives input");
    auto down=[&](POINT p){SendMessageW(tabWindow,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x,p.y));};
    auto up=[&](POINT p){SendMessageW(tabWindow,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));};
    auto press=center(api.child(lines[0],0));
    down(press);
    check(GetCapture()==tabWindow && select(tabs,1),"switch tab during press");
    ready=until([&]{return live(1) && !GetCapture();});
    if (!ready) report(tm,pages[1],lines[1],keys[1]);
    check(ready,"page change transfers the lamp and releases capture");
    struct Listener {
        unsigned count{};
        virtual void Notify(void*) { ++count; }
    } listener;
    check(symbol<bool(*)(P,P)>("?AddNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(tm,&listener),
          "listen for local input");
    up(press);
    check(!listener.count,"old release ignored");
    auto point=center(api.child(lines[1],0));
    down(point);
    up(point);
    check(listener.count==1 && live(1),"current lamp sends one notification");
    auto before=listener.count;
    point=center(actions[1]);
    down(point);
    up(point);
    check(listener.count>before && live(1),"original action receives its own notification");
    check(symbol<bool(*)(P,P)>("?RemoveNotifier@CPaintManagerUI@DuiLib@@QEAA_NPEAVINotifyUI@2@@Z")(tm,&listener),
          "stop local input listener");
    SetWindowLongW(tabWindow,GWL_EXSTYLE,GetWindowLongW(tabWindow,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    check(until([&]{return live(1,true);}) && select(tabs,0) &&
          until([&]{return live(0,true);}),"mirrored tab return retains action and editor");
    check(originalTab(1),"inactive page recovers original widths");
    down(center(api.child(lines[0],3)));
    check(GetCapture()==tabWindow,"capture before mirrored page resize");
    for (int span : {494,366,430})
        resize(tabWindow,tm,pages[0],lines[0],3,span,462,[&]{return live(0,true);});
    up(center(api.child(lines[0],3)));
    check(!misplaced,"all mirrored forms and tab pages keep the light at the window edge");
    controller.stop();
    check(until([&]{
        auto pad=api.gap(lastLine);
        return !GetPropW(h,OwnerProperty) && !GetPropW(tabWindow,OwnerProperty) && !GetPropW(main,OwnerProperty) &&
            api.count(lastLine)==lastSize && api.visible(lastKey) && api.enabled(lastKey) &&
            EqualRect(&pad,&lastPad) && api.count(lines[0])==3 && api.count(lines[1])==3 &&
            originalTab(0) && originalTab(1) &&
            api.enabled(keys[0]) && api.enabled(keys[1]) && hit(tm,keys[0]) && hit(tm,actions[0]);
    }),"detach restores the live form and both page titles");
    DestroyWindow(tabWindow);
    DestroyWindow(h);
}
