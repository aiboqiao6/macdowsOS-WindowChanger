// Exercise the actual skin's volume panel without changing the audio level,
// opening any media, or using an external player session.
static bool checkComplete(HWND frame, HWND bands, HWND view, Site *site, IWMPPlayer *player,
                          IViewObject *drawable, const fs::path &folder) {
    using namespace macdows;
#define VERIFY_SKIN(expr) do { if (!(expr)) { std::cout<<"FAIL "<<#expr<<std::endl; return false; } } while(false)
    const DWORD red=0xde5c2f, yellow=0x13920d, volume=0xff9933;
    Sheet map, initial, patched, clean;
    auto art=std::make_shared<WmsMappedArt>();
    VERIFY_SKIN(site->volume && site->minButton && site->minAction);
    VERIFY_SKIN(art->prepare(folder,L"player_map.bmp",L"player_up.bmp",0xff00ff,red,yellow));
    VERIFY_SKIN(map.load(folder/art->oldMap) && clean.load(folder/art->cleanArt) && initial.draw(drawable));
    auto visible=[&] {
        CComVariant v;
        if (FAILED(CComDispatchDriver(site->volume).GetPropertyByName(L"visible",&v)) ||
            FAILED(v.ChangeType(VT_BOOL))) return -1;
        return v.boolVal==VARIANT_TRUE ? 1 : 0;
    };
    auto enabled=[](IDispatch *object) {
        CComVariant v;
        if (FAILED(CComDispatchDriver(object).GetPropertyByName(L"enabled",&v)) ||
            FAILED(v.ChangeType(VT_BOOL))) return -1;
        return v.boolVal==VARIANT_TRUE ? 1 : 0;
    };
    WmsSubviewTitle title;
    VERIFY_SKIN(SetWindowSubclass(frame,route,1,DWORD_PTR(&title)));
    struct Remove { HWND root; ~Remove(){ RemoveWindowSubclass(root,route,1); } } release{frame};
    WmsMappedKey close{17,L"Close",site->button,site->closeAction};
    WmsMappedKey minimize{18,L"Minimize",site->minButton,site->minAction};
    VERIFY_SKIN(visible()==0 && enabled(site->button)==1 && enabled(site->minButton)==1);
    VERIFY_SKIN(title.attachMapped(bands, site->part, site->group,art,close,minimize));
    auto bar=title.toolbar();
    VERIFY_SKIN(bar && SendMessageW(bar,TB_BUTTONCOUNT,0,0)==2);
    auto checkPaint=[&](bool hidden) {
        if (!patched.draw(drawable)) return false;
        unsigned count{},wrong{};
        for(size_t i=0;i<map.pixels.size();++i) {
            if(map.pixels[i]!=red && map.pixels[i]!=yellow) continue;
            ++count;
            wrong+=patched.pixels[i]!=(hidden?clean.pixels[i]:initial.pixels[i]);
        }
        std::cout<<"hidden="<<hidden<<" mask="<<count<<" mismatches="<<wrong<<std::endl;
        return count && !wrong;
    };
    VERIFY_SKIN(checkPaint(true));
    ShowWindow(frame,SW_SHOWNOACTIVATE);
    pump(90);
    RECT lamp{},root{},body{},toolbar{};
    GetWindowRect(view,&body); GetWindowRect(frame,&root); GetWindowRect(bar,&toolbar);
    VERIFY_SKIN(SendMessageW(bar,TB_GETITEMRECT,0,LPARAM(&lamp)));
    const UINT dpi = GetDpiForWindow(bar);
    std::cout << "slot=" << lamp.right - lamp.left << " dpi=" << dpi << std::endl;
    VERIFY_SKIN(lamp.right - lamp.left == MulDiv(20, dpi, 96));
    for (UINT listMsg : {TB_GETIMAGELIST, TB_GETDISABLEDIMAGELIST}) {
        auto list = HIMAGELIST(SendMessageW(bar, listMsg, 0, 0));
        int cx{}, cy{};
        VERIFY_SKIN(list && ImageList_GetIconSize(list, &cx, &cy) && cx == MulDiv(12, dpi, 96) && cy == cx);
    }
    MapWindowPoints(bar,nullptr,reinterpret_cast<POINT*>(&lamp),2);
    std::cout<<"edge="<<lamp.left-root.left<<" gap="<<body.top-toolbar.bottom<<std::endl;
    VERIFY_SKIN(root.left==lamp.left && body.top>=toolbar.bottom && root.bottom>=body.bottom);
    VERIFY_SKIN(enabled(site->button)==0 && enabled(site->minButton)==0 && checkPaint(true));
    VERIFY_SKIN(map.click(view,red) && map.click(view,yellow) && !site->closes && !site->minimizes);
    VERIFY_SKIN(map.click(view,volume) && visible()==1);
    VERIFY_SKIN(map.click(view,volume) && visible()==0);
    std::cout<<"original volume panel opened and closed"<<std::endl;
    auto windows=[] {
        unsigned count{};
        EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM data) -> BOOL {
            if (IsWindowVisible(w)) ++*reinterpret_cast<unsigned *>(data);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&count));
        return count;
    };
    VERIFY_SKIN(site->toggles==2 && site->opened==2 && site->eq.opening(site->eqTicket) &&
                site->playlist.opening(site->playlistTicket) && !site->eq.current(site->playlistTicket));
    std::cout<<"restored-pair=1"<<std::endl;
    for(auto color : {0xa36209u,0xaba000u}) {
        const auto before=windows();
        const bool playlist=color==0xaba000u;
        auto &slot=playlist?site->playlist:site->eq;
        auto &ticket=playlist?site->playlistTicket:site->eqTicket;
        for (bool restored : {false,true}) {
            if (restored) {
                const auto previous=site->toggles;
                VERIFY_SKIN(map.click(view,color));
                pump(90);
                VERIFY_SKIN(site->toggles==previous+1 && site->requestedPlaylist==playlist);
            }
            VERIFY_SKIN(slot.opening(ticket) && !site->views && windows()==before);
            const auto pending=ticket;
            const auto child=CreateWindowW(L"WindowChanger.LocalSkinTest",L"Owned skin view",
                WS_POPUP|WS_CLIPCHILDREN,0,0,Sheet::width,playlist?320:190,frame,nullptr,GetModuleHandleW(nullptr),nullptr);
            VERIFY_SKIN(child);
            testRestoredClose=restored;
            const int result=check(child,folder/(playlist?L"vwPL.wms":L"vwEQ.wms"),false,false,true);
            DestroyWindow(child);
            VERIFY_SKIN(!result && windows()==before && IsWindowVisible(frame) && title.toolbar()==bar &&
                        enabled(site->button)==0 && enabled(site->minButton)==0);
            VERIFY_SKIN(slot.closed(pending)==S_OK && slot.closed(pending)==S_FALSE && pending.expired());
            if(!playlist) VERIFY_SKIN(site->playlist.opening(site->playlistTicket));
            std::cout<<"owned-cycle="<<(playlist?"playlist":"eq")<<" native-close="<<restored
                     <<" parent-retained=1"<<std::endl;
        }
    }
    VERIFY_SKIN(site->toggles==4 && site->opened==4 && !site->invalid);
    // Two opposite requests can arrive before the host consumes either.
    // The final false state must revoke the pending open callback.
    const auto baseline=windows();
    VERIFY_SKIN(map.click(view,0xa36209u) && site->eq.opening(site->eqTicket));
    const auto stale=site->eqTicket;
    VERIFY_SKIN(map.click(view,0xa36209u) && site->eq.current(site->eqTicket) && !site->eq.opening(site->eqTicket));
    VERIFY_SKIN(site->toggles==6 && site->opened==5 && !site->views && windows()==baseline);
    VERIFY_SKIN(stale.expired() && site->eq.closed(stale)==S_FALSE);
    const auto cancelled=site->eqTicket;
    VERIFY_SKIN(map.click(view,0xa36209u) && site->eq.opening(site->eqTicket));
    VERIFY_SKIN(site->eq.closed(cancelled)==S_FALSE);
    const auto obsolete=site->eqTicket;
    site->eq.reset();
    VERIFY_SKIN(obsolete.expired() && site->eq.closed(obsolete)==S_FALSE);
    VERIFY_SKIN(map.click(view,0xa36209u) && !site->eq.opening(site->eqTicket));
    VERIFY_SKIN(map.click(view,0xa36209u) && site->eq.opening(site->eqTicket));
    VERIFY_SKIN(site->eq.closed(obsolete)==S_FALSE && site->eq.opening(site->eqTicket));
    VERIFY_SKIN(site->eq.closed(site->eqTicket)==S_OK);
    std::cout<<"pending-open-cancelled=1 stale-after-rebind=0"<<std::endl;
    VERIFY_SKIN(map.click(view,volume) && visible()==1 && map.click(view,volume) && visible()==0);
    auto clickLamp=[&](int index) {
        RECT rect{};
        if(!SendMessageW(bar,TB_GETITEMRECT,index,LPARAM(&rect))) return false;
        auto point=MAKELPARAM((rect.left+rect.right)/2,(rect.top+rect.bottom)/2);
        SendMessageW(bar,WM_LBUTTONDOWN,MK_LBUTTON,point);
        SendMessageW(bar,WM_LBUTTONUP,0,point);
        pump(35);
        return true;
    };
    VERIFY_SKIN(clickLamp(1) && site->minimizes==1);
    VERIFY_SKIN(clickLamp(0) && site->closes==1);
    title.detach();
    VERIFY_SKIN(!IsWindow(bar) && enabled(site->button)==1 && enabled(site->minButton)==1);
    VERIFY_SKIN(checkPaint(false));
    VERIFY_SKIN(map.click(view,yellow) && map.click(view,red) && site->minimizes==2 && site->closes==2);
    std::cout<<"complete-skin=1 close="<<site->closes<<" minimize="<<site->minimizes<<std::endl;
    return true;
#undef VERIFY_SKIN
}

static bool checkCompleteChild(HWND frame, HWND bands, HWND view, Site *site,
                               const fs::path &folder, bool playlist) {
    using namespace macdows;
#define CHECK_CHILD(expr) do { if (!(expr)) { std::cout<<"FAIL "<<#expr<<std::endl; return false; } } while(false)
    const auto owner = GetWindow(frame,GW_OWNER);
    auto enabled = [&] {
        CComVariant value;
        if (FAILED(CComDispatchDriver(site->button).GetPropertyByName(L"enabled",&value)) ||
            FAILED(value.ChangeType(VT_BOOL))) return -1;
        return value.boolVal == VARIANT_TRUE ? 1 : 0;
    };
    CHECK_CHILD(owner && IsWindowVisible(owner) && enabled()==1);
    struct Host {
        unsigned requests{};
        static LRESULT CALLBACK receive(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
            if (msg == WM_CLOSE) {
                ++reinterpret_cast<Host*>(data)->requests;
                ShowWindow(h, SW_HIDE);
                return 0;
            }
            return DefSubclassProc(h,msg,w,l);
        }
        ~Host() { RemoveWindowSubclass(frame,receive,1); }
        HWND frame;
    } host{0,frame};
    CHECK_CHILD(SetWindowSubclass(frame,Host::receive,1,DWORD_PTR(&host)));
    site->subwindow = frame;
    WmsSubviewTitle title;
    CHECK_CHILD(SetWindowSubclass(frame,route,1,DWORD_PTR(&title)));
    struct Remove { HWND root; ~Remove(){ RemoveWindowSubclass(root,route,1); } } release{frame};
    auto art=std::make_shared<WmsMappedArt>();
    if (playlist) {
        CHECK_CHILD(title.attach(bands,17,L"Close",site->part,site->group,site->button,site->closeAction));
    } else {
        CHECK_CHILD(art->prepare(folder,L"eq_colormap.bmp",L"eq_up.bmp",0xff00ff,0xde5c2f,WmsMappedArt::absent));
        WmsMappedKey close{17,L"Close",site->button,site->closeAction};
        CHECK_CHILD(title.attachMapped(bands,site->part,site->group,art,close));
    }
    auto bar=title.toolbar();
    CHECK_CHILD(bar && enabled()==0 && SendMessageW(bar,TB_BUTTONCOUNT,0,0)==1);
    ShowWindow(frame,SW_SHOWNOACTIVATE);
    pump(70);
    RECT lamp{},root{},body{},toolbar{};
    GetWindowRect(view,&body); GetWindowRect(frame,&root); GetWindowRect(bar,&toolbar);
    CHECK_CHILD(SendMessageW(bar,TB_GETITEMRECT,0,LPARAM(&lamp)));
    const auto point=MAKELPARAM((lamp.left+lamp.right)/2,(lamp.top+lamp.bottom)/2);
    const UINT dpi = GetDpiForWindow(bar);
    std::cout << "slot=" << lamp.right - lamp.left << " dpi=" << dpi << std::endl;
    CHECK_CHILD(lamp.right - lamp.left == MulDiv(20, dpi, 96));
    for (UINT listMsg : {TB_GETIMAGELIST, TB_GETDISABLEDIMAGELIST}) {
        auto list = HIMAGELIST(SendMessageW(bar, listMsg, 0, 0));
        int cx{}, cy{};
        CHECK_CHILD(list && ImageList_GetIconSize(list, &cx, &cy) && cx == MulDiv(12, dpi, 96) && cy == cx);
    }
    MapWindowPoints(bar,nullptr,reinterpret_cast<POINT*>(&lamp),2);
    std::cout<<"owned-view="<<(playlist?"playlist":"eq")<<" edge="<<lamp.left-root.left
             <<" gap="<<body.top-toolbar.bottom<<std::endl;
    CHECK_CHILD(lamp.left==root.left && body.top>=toolbar.bottom && body.bottom<=root.bottom);
    SendMessageW(bar,WM_LBUTTONDOWN,MK_LBUTTON,point);
    CHECK_CHILD(GetCapture()==bar && title.refresh());
    SendMessageW(bar,WM_LBUTTONUP,0,point);
    CHECK_CHILD(!site->closes && !site->toggles && !GetCapture() && title.toolbar()==bar && enabled()==0);
    if (testRestoredClose) {
        title.detach();
        CHECK_CHILD(!IsWindow(bar) && enabled()==1);
        CComVariant index(playlist ? 0L : 2L);
        CHECK_CHILD(SUCCEEDED(CComDispatchDriver(site->group).Invoke1(L"click",&index)));
    } else {
        SendMessageW(bar,WM_LBUTTONDOWN,MK_LBUTTON,point);
        SendMessageW(bar,WM_LBUTTONUP,0,point);
    }
    pump(35);
    site->subwindow = nullptr;
    CHECK_CHILD(host.requests==1 && !IsWindowVisible(frame) && IsWindowVisible(owner));
    CHECK_CHILD(site->closes==1 && site->saves==1 && !site->invalid && site->toggles==1 && !site->opened);
    title.detach();
    CHECK_CHILD(!IsWindow(bar) && enabled()==1 && IsWindowVisible(owner));
    std::cout<<"stale=0 close=1 restored=1 owner=1"<<std::endl;
    return true;
#undef CHECK_CHILD
}
