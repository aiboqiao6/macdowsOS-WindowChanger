// Direct draws are limited to the fixture's own ActiveX site. The checks use
// the installed color map for test clicks. Lamp placement is rebar-owned.
struct Sheet {
    static constexpr int width=256, height=130;
    std::vector<DWORD> pixels = std::vector<DWORD>(width*height);
    bool load(const fs::path &file) {
        CComPtr<IWICImagingFactory> factory;
        CComPtr<IWICBitmapDecoder> decoder;
        CComPtr<IWICBitmapFrameDecode> source;
        CComPtr<IWICFormatConverter> image;
        if (FAILED(factory.CoCreateInstance(CLSID_WICImagingFactory)) ||
            FAILED(factory->CreateDecoderFromFilename(file.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,&decoder)) ||
            FAILED(decoder->GetFrame(0,&source)) || FAILED(factory->CreateFormatConverter(&image)) ||
            FAILED(image->Initialize(source,GUID_WICPixelFormat32bppBGR,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)) ||
            FAILED(image->CopyPixels(nullptr,width*4,UINT(pixels.size()*4),reinterpret_cast<BYTE *>(pixels.data())))) return false;
        for(auto &p:pixels) p &= 0xffffff;
        return true;
    }
    bool draw(IViewObject *control) {
        BITMAPINFO fmt{};
        fmt.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};
        void *bits{};
        auto dc=CreateCompatibleDC(nullptr);
        auto bmp=CreateDIBSection(dc,&fmt,DIB_RGB_COLORS,&bits,nullptr,0);
        if (!bmp) { DeleteDC(dc); return false; }
        auto old=SelectObject(dc,bmp);
        RECTL area{0,0,width,height};
        const auto hr=control->Draw(DVASPECT_CONTENT,-1,nullptr,nullptr,nullptr,dc,&area,nullptr,nullptr,0);
        GdiFlush();
        for(size_t i=0;i<pixels.size();++i) pixels[i]=static_cast<DWORD *>(bits)[i]&0xffffff;
        SelectObject(dc,old);
        DeleteObject(bmp);
        DeleteDC(dc);
        return SUCCEEDED(hr);
    }
    bool click(HWND hwnd, DWORD color) const {
        LONG x{},y{},n{};
        for (size_t i=0;i<pixels.size();++i) if (pixels[i]==color) {
            x+=LONG(i%width); y+=LONG(i/width); ++n;
        }
        if (!n || pixels[(y/n)*width+x/n]!=color) return false;
        LPARAM pt=MAKELPARAM(x/n,y/n);
        SendMessageW(hwnd,WM_MOUSEMOVE,0,pt);
        SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,pt);
        SendMessageW(hwnd,WM_LBUTTONUP,0,pt);
        SendMessageW(hwnd,WM_MOUSELEAVE,0,0);
        pump(35);
        return true;
    }
};
#define EXPECT_SHARED(expr) do { if(!(expr)) { std::cout<<"FAIL "<<#expr<<std::endl; return false; } } while(false)
static bool checkShared(HWND frame, HWND bands, HWND view, Site *site, IWMPPlayer *player,
                        IViewObject *drawable, const fs::path &folder, bool mainView) {
    using namespace macdows;
    Sheet map, original, clean, current;
    const DWORD red=0xde5c2f, yellow=mainView?0x13920d:WmsMappedArt::absent;
    const DWORD other=mainView?0x00ccff:0x0000ff;
    auto art=std::make_shared<WmsMappedArt>();
    EXPECT_SHARED(art->prepare(folder,mainView?L"player_map.bmp":L"eq_colormap.bmp",
                               mainView?L"player_up.bmp":L"eq_up.bmp",0xff00ff,red,yellow));
    EXPECT_SHARED(map.load(folder/art->oldMap) && clean.load(folder/art->cleanArt));
    EXPECT_SHARED(original.draw(drawable));
    Access prior(player,L"SampleClose","before");
    EXPECT_SHARED(prior.usable==1 && prior.savedObject);
    WmsSubviewTitle title;
    EXPECT_SHARED(SetWindowSubclass(frame,route,1,DWORD_PTR(&title)));
    struct Remove { HWND root; ~Remove(){ RemoveWindowSubclass(root,route,1); } } release{frame};
    WmsMappedKey close{17,L"Close",site->button,site->closeAction};
    WmsMappedKey minimize{};
    if(mainView) minimize={18,L"Minimize",site->minButton,site->minAction};
    auto mount=[&] { return title.attachMapped(bands, site->part, site->group,art,close,minimize); };
    const auto save=close.element;
    CComVariant idx(0L),first;
    CComDispatchDriver group(site->group);
    EXPECT_SHARED(SUCCEEDED(group.Invoke1(L"getButton",&idx,&first)) && first.vt==VT_DISPATCH);
    close.element=first.pdispVal;
    EXPECT_SHARED(!mount() && !title.toolbar());
    close.element=save;
    EXPECT_SHARED(mount());
    auto bar=title.toolbar();
    EXPECT_SHARED(bar && SendMessageW(bar,TB_BUTTONCOUNT,0,0)==(mainView?2:1));
    auto checkArt=[&](bool hidden,const char *phase,bool clicked=false) {
        if(!current.draw(drawable)) return false;
        unsigned wrong{},mask{},changed{},outside{},businessHover{};
        for(size_t i=0;i<map.pixels.size();++i) {
            auto old=original.pixels[i],now=current.pixels[i];
            if(map.pixels[i]==red || map.pixels[i]==yellow){
                ++mask;
                wrong+=now!=(hidden?clean.pixels[i]:old);
                changed+=now!=old;
            } else if (now!=old) {
                ++outside;
                businessHover+=map.pixels[i]==other;
            }
        }
        std::cout<<phase<<" role-pixels="<<mask<<" changed="<<changed<<" wrong="<<wrong
                 <<" outside-changed="<<outside<<" hover="<<businessHover<<std::endl;
        // Flat parts of a key can already match the neighboring strip color.
        // Compare the entire mask with the clean surface including equal pixels.
        return mask==(mainView?384u:169u) && !wrong && outside==(clicked?businessHover:0) && (hidden ? changed!=0 : !changed);
    };
    EXPECT_SHARED(checkArt(true,"before-show"));
    ShowWindow(frame,SW_SHOWNOACTIVATE);
    pump(80);
    RECT lamp{},root{},body{},toolbar{};
    GetWindowRect(view,&body); GetWindowRect(frame,&root); GetWindowRect(bar,&toolbar);
    EXPECT_SHARED(SendMessageW(bar,TB_GETITEMRECT,0,LPARAM(&lamp)));
    MapWindowPoints(bar,nullptr,reinterpret_cast<POINT*>(&lamp),2);
    std::cout<<"edge="<<lamp.left-root.left<<" body-gap="<<body.top-toolbar.bottom
             <<" body-size="<<body.right-body.left<<"x"<<body.bottom-body.top<<std::endl;
    EXPECT_SHARED(root.left==lamp.left && body.top>=toolbar.bottom && root.bottom>=body.bottom);
    EXPECT_SHARED(checkArt(true,"shown"));
    Access retired(player,L"SampleClose","hidden");
    EXPECT_SHARED(!retired.usable && !retired.failed);
    prior.savedObject->accDoDefaultAction(prior.savedId);
    CComVariant active(mainView?3L:2L);
    group.Invoke1(L"click",&active);
    EXPECT_SHARED(map.click(view,red) && (!mainView || map.click(view,yellow)));
    EXPECT_SHARED(map.click(view,other));
    std::cout<<"retired-input close="<<site->closes<<" min="<<site->minimizes<<" business="<<site->business<<std::endl;
    EXPECT_SHARED(!site->saves && !site->closes && !site->minimizes && site->business==1);
    EXPECT_SHARED(checkArt(true,"after-input",true));
    auto lampPoint=[&](int index){
        RECT r{};
        if(!SendMessageW(bar,TB_GETITEMRECT,index,LPARAM(&r))) return LPARAM(-1);
        return LPARAM(MAKELPARAM((r.left+r.right)/2,(r.top+r.bottom)/2));
    };
    auto press=[&](LPARAM p){
        SendMessageW(bar,WM_MOUSEMOVE,0,p);
        SendMessageW(bar,WM_LBUTTONDOWN,MK_LBUTTON,p);
    };
    auto up=[&](LPARAM p){
        SendMessageW(bar,WM_LBUTTONUP,0,p);
        pump(35);
    };
    if (mainView) {
        // The red lamp alone fits. Never leave the yellow lamp clipped or
        // transfer its in-flight press to a newly created toolbar.
        SIZE minimum{};
        RECT firstKey{};
        EXPECT_SHARED(SendMessageW(bar, TB_GETMAXSIZE, 0, LPARAM(&minimum)) &&
                      SendMessageW(bar, TB_GETITEMRECT, 0, LPARAM(&firstKey)) && firstKey.right < minimum.cx);
        const auto dpi = GetDpiForWindow(bar);
        const auto slot = MulDiv(20, dpi, 96);
        std::cout << "mapped-dpi=" << dpi << " slot=" << firstKey.right - firstKey.left
                  << " height=" << firstKey.bottom - firstKey.top << " pair=" << minimum.cx << std::endl;
        EXPECT_SHARED(dpi && firstKey.right - firstKey.left == slot && minimum.cx == slot * 2);
        for (UINT which : {TB_GETIMAGELIST, TB_GETDISABLEDIMAGELIST}) {
            auto list = HIMAGELIST(SendMessageW(bar, which, 0, 0));
            int x{}, y{};
            EXPECT_SHARED(list && ImageList_GetIconSize(list, &x, &y) && x == MulDiv(12, dpi, 96) && x == y);
        }
        const auto previous = bar;
        const auto held = lampPoint(1);
        EXPECT_SHARED(held != -1);
        press(held);
        EXPECT_SHARED(GetCapture() == bar);
        const UINT flags = SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;
        EXPECT_SHARED(SetWindowPos(frame, nullptr, 0, 0, firstKey.right, root.bottom-root.top, flags));
        EXPECT_SHARED(!title.toolbar() && !IsWindow(previous) && !GetCapture() &&
                      SendMessageW(bands, RB_GETBANDCOUNT, 0, 0) == 1);
        auto restored = [](IDispatch *item) {
            CComVariant enabled;
            return SUCCEEDED(CComDispatchDriver(item).GetPropertyByName(L"enabled", &enabled)) &&
                   enabled.vt == VT_BOOL && enabled.boolVal == VARIANT_TRUE;
        };
        EXPECT_SHARED(restored(site->button) && restored(site->minButton) &&
                      checkArt(false, "narrow-return", true));
        EXPECT_SHARED(SetWindowPos(frame, nullptr, 0, 0, root.right-root.left, root.bottom-root.top, flags));
        bar = title.toolbar();
        EXPECT_SHARED(bar && bar != previous && !restored(site->button) && !restored(site->minButton));
        up(held);
        EXPECT_SHARED(!site->minimizes && !site->closes && site->business == 1 &&
                      checkArt(true, "roomy-return", true));
        // Explicit skin refresh may run before the posted band notification.
        press(lampPoint(1));
        EXPECT_SHARED(GetCapture() == bar && SendMessageW(bands, RB_SHOWBAND, 0, FALSE));
        EXPECT_SHARED(!title.refresh() && !title.toolbar() && !GetCapture() &&
                      restored(site->button) && restored(site->minButton) &&
                      checkArt(false, "band-hidden", true));
        EXPECT_SHARED(SendMessageW(bands, RB_SHOWBAND, 0, TRUE) && title.refresh() &&
                      title.toolbar() == bar && !restored(site->button) && !restored(site->minButton));
        up(held);
        EXPECT_SHARED(!site->minimizes && !site->closes && site->business == 1 &&
                      checkArt(true, "band-return", true));
        std::cout << "pair width=" << minimum.cx << " compact=" << firstKey.right
                  << " stale-minimize=0 business=1" << std::endl;
    }
    auto point=lampPoint(0);
    EXPECT_SHARED(point!=-1);
    press(point);
    if (!mainView) {
        EXPECT_SHARED(GetCapture()==bar && SendMessageW(bar,TB_DELETEBUTTON,0,0) &&
                      !GetCapture() && title.refresh() && title.toolbar()==bar &&
                      SendMessageW(bar,TB_BUTTONCOUNT,0,0)==1 && SendMessageW(bar,TB_ISBUTTONENABLED,17,0));
        up(point);
        EXPECT_SHARED(!site->saves && !site->closes);
        std::cout<<"single-reset refresh=1 stale-save=0 stale-close=0"<<std::endl;
        press(point);
    }
    CComVariant yes(true), oldMap(art->oldMap.c_str()), oldFace(art->oldArt.c_str());
    EXPECT_SHARED(SUCCEEDED(group.PutPropertyByName(L"mappingImage",&oldMap)) &&
                  SUCCEEDED(CComDispatchDriver(site->part).PutPropertyByName(L"backgroundImage",&oldFace)) &&
                  SUCCEEDED(CComDispatchDriver(site->button).PutPropertyByName(L"enabled",&yes)));
    EXPECT_SHARED(title.refresh() && title.toolbar()==bar);
    up(point);
    EXPECT_SHARED(!site->closes && !GetCapture());
    press(point); up(point);
    if(mainView) {
        auto minPoint=lampPoint(1);
        EXPECT_SHARED(minPoint!=-1);
        press(minPoint); up(minPoint);
    }
    std::cout<<"lamps close="<<site->closes<<" preference="<<site->saves<<" min="<<site->minimizes<<" business="<<site->business<<std::endl;
    EXPECT_SHARED(site->closes==1 && site->saves==unsigned(!mainView) && site->minimizes==unsigned(mainView) && !site->invalid);
    title.detach();
    EXPECT_SHARED(!IsWindow(bar) && SendMessageW(bands,RB_GETBANDCOUNT,0,0)==1);
    RedrawWindow(view,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
    EXPECT_SHARED(checkArt(false,"restored",true));
    Access restored(player,L"SampleClose","restored");
    EXPECT_SHARED(restored.usable==1 && map.click(view,red) && (!mainView || map.click(view,yellow)) && map.click(view,other));
    std::cout<<"restored close="<<site->closes<<" preference="<<site->saves<<" min="<<site->minimizes<<" business="<<site->business<<std::endl;
    EXPECT_SHARED(site->closes==2 && site->saves==2*unsigned(!mainView) && site->minimizes==2*unsigned(mainView) &&
                  site->business==2 && !site->invalid);
    if (mainView) {
        SetWindowLongW(bands,GWL_EXSTYLE,GetWindowLongW(bands,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
        EXPECT_SHARED(mount());
        bar=title.toolbar();
        RECT firstLamp{},nextLamp{};
        EXPECT_SHARED(SendMessageW(bar,TB_GETITEMRECT,0,LPARAM(&firstLamp)) &&
                      SendMessageW(bar,TB_GETITEMRECT,1,LPARAM(&nextLamp)));
        MapWindowPoints(bar,nullptr,reinterpret_cast<POINT*>(&firstLamp),2);
        MapWindowPoints(bar,nullptr,reinterpret_cast<POINT*>(&nextLamp),2);
        EXPECT_SHARED(firstLamp.left==root.left && nextLamp.left>=firstLamp.right);
        const auto held=lampPoint(1);
        press(held);
        EXPECT_SHARED(GetCapture()==bar);
        const auto style=GetWindowLongW(frame,GWL_STYLE);
        SetWindowLongW(frame,GWL_STYLE,style | WS_CAPTION);
        EXPECT_SHARED(!title.toolbar() && !GetCapture() && !IsWindow(bar));
        SetWindowLongW(frame,GWL_STYLE,style);
        bar=title.toolbar();
        EXPECT_SHARED(bar);
        up(held);
        EXPECT_SHARED(site->minimizes==2 && site->closes==2);
        std::cout<<"mirror-edge="<<firstLamp.left-root.left<<" system-caption-return=1 stale-minimize=0"<<std::endl;
        PaintCount writes(bar);
        EXPECT_SHARED(writes.window && title.refresh() && title.toolbar()==bar);
        std::cout<<"ordinary refresh enable-writes="<<writes.enableWrites<<std::endl;
        const auto yellowPoint=lampPoint(1);
        EXPECT_SHARED(yellowPoint!=-1 && SendMessageW(bar,TB_ENABLEBUTTON,17,FALSE));
        EXPECT_SHARED(title.refresh() && !SendMessageW(bar,TB_ISBUTTONENABLED,17,0));
        press(yellowPoint); up(yellowPoint);
        std::cout<<"independent minimize="<<(site->minimizes-2)<<std::endl;
        EXPECT_SHARED(SendMessageW(bar,TB_ENABLEBUTTON,17,TRUE));
        const auto priorMin=site->minimizes;
        press(yellowPoint);
        EXPECT_SHARED(GetCapture()==bar && SendMessageW(bar,TB_ENABLEBUTTON,18,FALSE) &&
                      SendMessageW(bar,TB_ENABLEBUTTON,18,TRUE));
        const bool released=GetCapture()!=bar;
        up(yellowPoint);
        std::cout<<"revoked stale="<<(site->minimizes-priorMin)<<" released="<<released<<std::endl;
        EXPECT_SHARED(priorMin==3 && site->minimizes==priorMin && site->closes==2 &&
                      site->business==2 && released && writes.enableWrites==4);
        TBBUTTONINFOW state{sizeof(state), TBIF_STATE | TBIF_BYINDEX};
        press(yellowPoint);
        EXPECT_SHARED(GetCapture()==bar && SendMessageW(bar,TB_SETBUTTONINFOW,1,LPARAM(&state)));
        state.fsState=TBSTATE_ENABLED;
        EXPECT_SHARED(SendMessageW(bar,TB_SETBUTTONINFOW,1,LPARAM(&state)) && GetCapture()!=bar);
        up(yellowPoint);
        EXPECT_SHARED(site->minimizes==priorMin);
        press(yellowPoint);
        EXPECT_SHARED(SendMessageW(bar,TB_ENABLEBUTTON,17,FALSE) && GetCapture()==bar);
        up(yellowPoint);
        EXPECT_SHARED(site->minimizes==priorMin+1 && site->closes==2 && site->business==2);
        std::cout<<"bulk revoked stale=0 sibling-changed minimize=1"<<std::endl;
        // A toolbar reset may repeatedly delete index zero. The first
        // removal must cancel the active press even on the other button.
        press(yellowPoint);
        EXPECT_SHARED(GetCapture()==bar && SendMessageW(bar,TB_DELETEBUTTON,0,0) &&
                      GetCapture()!=bar && SendMessageW(bar,TB_DELETEBUTTON,0,0) &&
                      SendMessageW(bar,TB_BUTTONCOUNT,0,0)==0);
        RedrawWindow(bar,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
        EXPECT_SHARED(title.toolbar()==bar && SendMessageW(bar,TB_BUTTONCOUNT,0,0)==2 &&
                      SendMessageW(bar,TB_COMMANDTOINDEX,17,0)==0 &&
                      SendMessageW(bar,TB_COMMANDTOINDEX,18,0)==1 &&
                      !SendMessageW(bar,TB_ISBUTTONENABLED,17,0) && SendMessageW(bar,TB_ISBUTTONENABLED,18,0));
        up(yellowPoint);
        EXPECT_SHARED(site->minimizes==priorMin+1 && site->closes==2);
        EXPECT_SHARED(SendMessageW(bar,TB_DELETEBUTTON,1,0));
        pump(35);
        EXPECT_SHARED(title.toolbar()==bar && SendMessageW(bar,TB_BUTTONCOUNT,0,0)==2 &&
                      !SendMessageW(bar,TB_ISBUTTONENABLED,17,0) && title.refresh());
        press(lampPoint(1)); up(lampPoint(1));
        EXPECT_SHARED(site->minimizes==priorMin+2 && site->closes==2 && site->business==2);
        for (int i : {0, 1}) {
            RECT restoredKey{};
            EXPECT_SHARED(SendMessageW(bar, TB_GETITEMRECT, i, LPARAM(&restoredKey)) &&
                          restoredKey.right - restoredKey.left == MulDiv(20, GetDpiForWindow(bar), 96));
        }
        std::cout<<"toolbar-reset paint=1 queued=1 disabled-close=1 stale=0 minimize=1"<<std::endl;
        title.detach();
    }
    return true;
}
#undef EXPECT_SHARED
