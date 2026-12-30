// All input goes to the isolated fixture control, never to the desktop.
static bool checkInline(HWND frame, HWND view, Site *site, IViewObject *control,
                        const fs::path &folder, bool main, bool list) {
#define INLINE_CHECK(x) do { if(!(x)){std::cout<<"FAIL "<<#x<<std::endl;return false;} } while(false)
    Sheet surface;
    auto draw=[&](const char *phase,LONG w=Sheet::width, bool inactive=false) {
        const LONG h=list?260:Sheet::height;
        BITMAPINFO format{};
        format.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
        void *bits{};
        auto dc=CreateCompatibleDC(nullptr);
        auto bitmap=CreateDIBSection(dc,&format,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!bitmap) { DeleteDC(dc); return false; }
        auto old=SelectObject(dc,bitmap);
        RECTL area{0,0,w,h};
        HRESULT hr=control->Draw(DVASPECT_CONTENT,-1,nullptr,nullptr,nullptr,dc,&area,nullptr,nullptr,0);
        GdiFlush();
        DWORD offset=sizeof(BITMAPFILEHEADER)+sizeof(BITMAPINFOHEADER);
        BITMAPFILEHEADER file{0x4d42,offset+DWORD(w*h*4),0,0,offset};
        std::ofstream out(folder/(std::string(phase)+".bmp"),std::ios::binary);
        out.write(reinterpret_cast<const char *>(&file),sizeof file);
        out.write(reinterpret_cast<const char *>(&format.bmiHeader),sizeof format.bmiHeader);
        out.write(reinterpret_cast<const char *>(bits),w*h*4);
        out.close();
        unsigned red=0,yellow=0,rx=0,yx=0,gray=0;
        for(size_t i=0;i<size_t(w*h);i++) {
            DWORD p=static_cast<DWORD*>(bits)[i]&0xffffff;
            if(w==Sheet::width && i<surface.pixels.size()) surface.pixels[i]=p;
            if(p==0xff5f57 || p==0xffbd2e) {
                if(i%w<8 || i%w>=48 || i/w>=14) hr=E_FAIL;
                if(p==0xff5f57) rx+=unsigned(i%w);
                else yx+=unsigned(i%w);
            }
            gray+=p==0xb5b5b5 && i/w<14 && i%w>=8 && i%w<(main?48:28);
            red+=p==0xff5f57;
            yellow+=p==0xffbd2e;
        }
        SelectObject(dc,old);
        DeleteObject(bitmap);
        DeleteDC(dc);
        std::cout<<phase<<" red="<<red<<" yellow="<<yellow<<" gray="<<gray<<std::endl;
        if(inactive) return out && SUCCEEDED(hr) && !red && !yellow && gray>=80*(main?2:1);
        if(red) std::cout<<"centers="<<double(rx)/red+.5<<","<<(yellow?double(yx)/yellow+.5:0)<<std::endl;
        if(!red || std::abs(double(rx)/red+.5-18)>.75 ||
           (main && (!yellow || std::abs(double(yx)/yellow+.5-38)>.75))) return false;
        return out && SUCCEEDED(hr) && red>=80 && red<=130 && (main?(yellow>=80 && yellow<=130):!yellow);
    };
    bool first=draw("initial");
    ShowWindow(frame,SW_SHOWNOACTIVATE);
    pump(60);
    bool shown=draw("shown");
    macdows::WmsViewActivation activation;
    INLINE_CHECK(activation.attach(frame, site->closeAction));
    auto report=[&](bool active) {
        CComVariant value;
        if (FAILED(CComDispatchDriver(site->group).GetPropertyByName(L"image",&value)) ||
            FAILED(value.ChangeType(VT_BSTR))) return false;
        std::wcout << L"active=" << active << L" image=" << value.bstrVal << std::endl;
        return std::wstring_view(value.bstrVal).ends_with(active ? L"_normal.bmp" : L"_gray.bmp");
    };
    HWND peer=CreateWindowExW(0,L"STATIC",L"Second document",WS_OVERLAPPEDWINDOW|WS_VISIBLE,
                              340,50,320,200,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    INLINE_CHECK(peer);
    SetActiveWindow(frame);
    SetFocus(view);
    pump(100);
    INLINE_CHECK(report(true) && draw("focused"));
    SetActiveWindow(peer);
    SetFocus(peer);
    INLINE_CHECK(GetFocus()==peer && GetActiveWindow()==peer);
    pump(100);
    INLINE_CHECK(report(false) && draw("blurred", Sheet::width, true));
    SetActiveWindow(frame);
    SetFocus(view);
    DestroyWindow(peer);
    pump(100);
    INLINE_CHECK(report(true));
    SendMessageW(view,WM_THEMECHANGED,0,0);
    RedrawWindow(frame,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
    pump(60);
    INLINE_CHECK(draw("refresh") && shown && first);
    if(list) {
        RECT rc{};
        INLINE_CHECK(GetClientRect(view,&rc));
        INLINE_CHECK(SetWindowPos(view,nullptr,0,0,384,rc.bottom,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE));
        pump(50);
        INLINE_CHECK(draw("wide",384));
        INLINE_CHECK(SetWindowPos(view,nullptr,0,0,rc.right,rc.bottom,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE));
        pump(50);
        INLINE_CHECK(draw("restored"));
    } else {
        Sheet before,after;
        INLINE_CHECK(before.load(folder/(main?L"original_player_map.bmp":L"original_eq_colormap.bmp")));
        INLINE_CHECK(after.load(folder/(main?L"player_map.bmp":L"eq_colormap.bmp")));
        unsigned retired=0;
        for(size_t i=0;i<before.pixels.size();i++) {
            const auto p=before.pixels[i];
            bool old=p==0xde5c2f || (main && p==0x13920d);
            INLINE_CHECK(after.pixels[i]==(old?0xff00ff:p));
            retired+=old;
        }
        INLINE_CHECK(retired && before.click(view,0xde5c2f) && (!main || before.click(view,0x13920d)));
        INLINE_CHECK(!site->closes && !site->minimizes && !site->saves);
        std::cout<<"retired="<<retired<<" business-map-preserved=1"<<std::endl;
    }
    if(main) {
        Sheet map;
        auto visible=[&] {
            CComVariant v;
            if (!site->volume || FAILED(CComDispatchDriver(site->volume).GetPropertyByName(L"visible",&v)) ||
                FAILED(v.ChangeType(VT_BOOL))) return -1;
            return v.boolVal==VARIANT_TRUE ? 1 : 0;
        };
        INLINE_CHECK(map.load(folder/L"player_map.bmp") && visible()==0);
        INLINE_CHECK(map.click(view,0xff9933) && visible()==1);
        INLINE_CHECK(map.click(view,0xff9933) && visible()==0);
        INLINE_CHECK(surface.click(view,0xffbd2e) && site->minimizes==1 && !site->closes);
    }
    INLINE_CHECK(surface.click(view,0xff5f57));
    std::cout<<"close="<<site->closes<<" saves="<<site->saves<<" minimize="<<site->minimizes
             <<" invalid="<<site->invalid<<" preference="<<site->toggles<<std::endl;
    INLINE_CHECK(site->closes==1 && !site->invalid && site->saves==!main && site->toggles==!main);
    return true;
#undef INLINE_CHECK
}
