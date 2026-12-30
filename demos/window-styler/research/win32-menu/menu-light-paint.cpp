#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "../../native-menu-paint.h"
#include "../../native-toolbar-lights.h"
#include <cstring>
#include <cstdio>

// Exercise the production owner-draw path in memory. No actual window or
// screen sampling is needed. The supplied test rectangles are menu slots.
static bool check(styler::win32_mdi::Lights &lights, UINT dpi) {
    using namespace styler;
    if (!lights.Prepare(dpi)) return false;
    const auto cached = lights.disabledDot;
    if (!cached || !lights.Prepare(dpi) || cached != lights.disabledDot) return false;
    if (lights.Prepare(0) || cached != lights.disabledDot || lights.dpi != dpi) return false;
    const int width = win32_mdi::LampWidth(dpi);
    const int height = MulDiv(26,dpi,96);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = width;
    bi.bmiHeader.biHeight = -height;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void *buffer{};
    HDC dc = CreateCompatibleDC(nullptr);
    auto canvas = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &buffer, nullptr, 0);
    if (!dc || !canvas) return false;
    auto old = SelectObject(dc, canvas);
    bool ok = old != nullptr;
    constexpr DWORD expected[]{0xff5f57,0xffbd2e,0x28c840};
    constexpr UINT base = 42;
    DRAWITEMSTRUCT item{};
    item.CtlType = ODT_MENU;
    item.hDC = dc;
    item.rcItem = {0,0,width,height};
    for (bool rtl : {false,true}) {
        for (UINT mask : {1u,3u,5u,7u}) {
            NativeMenuPaint painter{GetForegroundWindow(),lights,base,base+3,UINT((mask&1)+((mask>>1)&1)+(mask>>2)),3*width,width,rtl,false};
            for (UINT i=0;i<3;++i) {
                if (!(mask & (1u << i))) continue;
                item.itemID = base+i;
                MEASUREITEMSTRUCT size{};
                size.itemID = item.itemID;
                painter.Measure(size);
                ok &= size.itemWidth == UINT(MulDiv(20,dpi,96));
                for (UINT state : {0u,UINT(ODS_GRAYED),UINT(ODS_DISABLED|ODS_SELECTED),UINT(ODS_HOTLIGHT),0u}) {
                    item.itemState = state;
                    ok &= painter.Draw(item);
                    GdiFlush();
                    const auto pixels = static_cast<DWORD *>(buffer);
                    const DWORD rgb = (state & (ODS_GRAYED|ODS_DISABLED)) ? 0x969696 : expected[i];
                    const auto center = pixels[(height/2)*width + width/2] & 0xffffff;
                    if (state & ODS_HOTLIGHT) {
                        const auto side = win32_mdi::LampHeight(dpi);
                        const auto mark = light::Face{i, true, true, true, false}.ink(
                            width/2 + .5 - width*.5, height/2 - (height-side)/2 + .5 - side*.5, 6.*dpi/96);
                        ok &= center == mark && center != rgb;
                        ok &= (pixels[(height/2 + MulDiv(4,dpi,96))*width + width/2 + MulDiv(2,dpi,96)] & 0xffffff) == rgb;
                    } else ok &= center == rgb;
                    ok &= pixels[0] == pixels[width*height-1];
                    BITMAP dib{};
                    HBITMAP dot = (state & (ODS_GRAYED|ODS_DISABLED)) ? lights.disabledDot : lights.dots[i];
                    ok &= GetObjectW(dot,sizeof(dib),&dib) != 0 && dib.bmBits && dib.bmWidth == width;
                    if (!ok) break;
                    const auto src = static_cast<DWORD *>(dib.bmBits);
                    double area{};
                    for (int j=0;j<width*dib.bmHeight;++j) area += (src[j]>>24)/255.;
                    const auto radius = 6.*dpi/96.;
                    ok &= std::abs(area - 3.14159265*radius*radius) < radius;
                    ok &= !src[0] && !src[width*dib.bmHeight-1];
                }
            }
        }
    }
    NativeMenuPaint inactive{HWND_MESSAGE, lights, base, base+3, 3, 3*width, width, false, false};
    for (UINT i=0; i<3; ++i) {
        item.itemID=base+i;
        item.itemState=0;
        ok &= inactive.Draw(item);
        GdiFlush();
        ok &= (static_cast<DWORD *>(buffer)[(height/2)*width + width/2] & 0xffffff) == 0xb5b5b5;
    }
    // Inspect the actual raster, including a mirrored destination DC.
    // An asymmetric menu gutter must not move any adjacent hit target.
    auto ink = CreateSolidBrush(RGB(0,0,0));
    NativeMenuPaint rtlPaint{nullptr,lights,base,base+3,3,5*width,width,true,false,ink};
    for (DWORD layout : {DWORD(0), DWORD(LAYOUT_RTL)}) {
        ok &= SetLayout(dc,layout)!=GDI_ERROR;
        for (int dx : {-1,0,1}) {
            rtlPaint.faceShift = dx;
            for (UINT i=0; i<3; ++i) {
                item.itemID=base+i;
                for (UINT state : {0u,UINT(ODS_DISABLED)}) {
                    item.itemState=state;
                    ok &= ink && rtlPaint.Draw(item);
                    GdiFlush();
                    const auto pixels = static_cast<const DWORD *>(buffer);
                    int left=width,right=-1;
                    for (int col=0; col<width; ++col)
                        if (pixels[(height/2)*width+col]&0xffffff) {
                            left=std::min(left,col);
                            right=std::max(right,col);
                        }
                    if (left<=0 || right>=width-1 || left+right+1!=width+2*dx) {
                        std::printf("FAIL raster dpi=%u layout=%lu shift=%d bounds=%d..%d width=%d\n",
                                    dpi,layout,dx,left,right,width);
                        ok=false;
                    }
                }
            }
        }
    }
    SetLayout(dc,0);
    DeleteObject(ink);
    for (COLORREF color : {RGB(0,120,212), RGB(32,32,32)}) {
        auto brush = CreateSolidBrush(color);
        NativeMenuPaint tinted{nullptr,lights,base,base+3,3,4*width,width,false,false,brush,RGB(255,255,255)};
        for (UINT i=0; i<4; ++i) {
            item.itemID = base+i;
            item.itemState = 0;
            ok &= brush && tinted.Draw(item) && GetPixel(dc,0,0)==color;
        }
        DeleteObject(brush);
    }
    const int inset = MulDiv(8,dpi,96);
    ok &= lights.Prepare(dpi,inset);
    NativeMenuPaint padded{GetForegroundWindow(),lights,base,base+3,3,10*width,width,false,false,nullptr,CLR_INVALID,inset};
    for (UINT i=0; i<3; ++i) {
        MEASUREITEMSTRUCT measure{};
        measure.itemID=base+i;
        padded.Measure(measure);
        BITMAP bitmap{};
        const int pad = i ? 0 : inset;
        ok &= GetObjectW(lights.dots[i],sizeof(bitmap),&bitmap)!=0 &&
              bitmap.bmWidth==width+pad && measure.itemWidth==UINT(bitmap.bmWidth);
        if (!ok) break;
        const auto src=static_cast<DWORD*>(bitmap.bmBits);
        ok &= src[(bitmap.bmHeight/2)*bitmap.bmWidth+pad+width/2]==(0xff000000u|expected[i]);
        item.itemID=base+i;
        item.rcItem={-pad,0,width,height};
        for (UINT state : {0u,UINT(ODS_DISABLED)}) {
            item.itemState=state;
            ok &= padded.Draw(item);
            const auto center=static_cast<DWORD*>(buffer)[(height/2)*width+width/2];
            ok &= (center&0xffffff)==(state?0x969696:expected[i]);
        }
    }
    ok &= lights.Prepare(dpi) && lights.firstInset==0;
    SelectObject(dc, old);
    DeleteObject(canvas);
    DeleteDC(dc);
    return ok;
}

static bool toolbar() {
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_BAR_CLASSES};
    if (!InitCommonControlsEx(&init)) return false;
    const auto host=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,500,128,nullptr,nullptr,nullptr,nullptr);
    if (!host) return false;
    const auto bar=CreateWindowW(TOOLBARCLASSNAMEW,nullptr,WS_CHILD | CCS_TOP | CCS_NODIVIDER |
        TBSTYLE_FLAT | TBSTYLE_TRANSPARENT,0,0,0,0,host,nullptr,nullptr,nullptr);
    if (!bar) { DestroyWindow(host); return false; }
    SendMessageW(bar,TB_BUTTONSTRUCTSIZE,sizeof(TBBUTTON),0);
    constexpr UINT first=0xefa0;
    styler::NativeToolbarLights lamps;
    bool ok = lamps.Install(bar,96);
    SendMessageW(bar,TB_SETMAXTEXTROWS,0,0);
    const auto labels=SendMessageW(bar,TB_ADDSTRINGW,0,LPARAM(L"Close\0Minimize\0Restore\0"));
    TBBUTTON buttons[3]{};
    for (int i=0;i<3;++i) {
        buttons[i].iBitmap=i;
        buttons[i].idCommand=first+i;
        buttons[i].fsState=TBSTATE_ENABLED;
        buttons[i].iString=labels+i;
    }
    ok &= labels >= 0 && SendMessageW(bar,TB_ADDBUTTONS,3,LPARAM(buttons));
    ShowWindow(bar,SW_SHOWNOACTIVATE);
    for (UINT dpi : {96u,120u,144u,168u,192u,288u,96u}) {
        ok &= lamps.Install(bar,dpi);
        const int width=MulDiv(20,dpi,96);
        const int height=MulDiv(32,dpi,96);
        const auto live=HIMAGELIST(SendMessageW(bar,TB_GETIMAGELIST,0,0));
        const auto muted=HIMAGELIST(SendMessageW(bar,TB_GETDISABLEDIMAGELIST,0,0));
        ok &= live && muted && live!=muted && ImageList_GetImageCount(live)==3 && ImageList_GetImageCount(muted)==3;
        for (UINT msg : {0u,UINT(WM_THEMECHANGED),UINT(WM_SYSCOLORCHANGE),UINT(WM_SETTINGCHANGE)}) {
            if (msg) SendMessageW(bar,msg,msg==WM_SETTINGCHANGE ? SPI_SETNONCLIENTMETRICS : 0,0);
            ok &= lamps.Install(bar,dpi) && live==HIMAGELIST(SendMessageW(bar,TB_GETIMAGELIST,0,0)) &&
                  muted==HIMAGELIST(SendMessageW(bar,TB_GETDISABLEDIMAGELIST,0,0));
            lamps.Layout(bar,first,height);
            for (int i=0;i<3;++i) {
                RECT cell{};
                ok &= SendMessageW(bar,TB_GETRECT,first+i,LPARAM(&cell))!=0;
                ok &= cell.left==i*width && cell.right==(i+1)*width && cell.bottom-cell.top==height;
                SendMessageW(bar,TB_ENABLEBUTTON,first+i,FALSE);
                ok &= !SendMessageW(bar,TB_ISBUTTONENABLED,first+i,0);
                SendMessageW(bar,TB_ENABLEBUTTON,first+i,TRUE);
                ok &= SendMessageW(bar,TB_ISBUTTONENABLED,first+i,0)!=0;
                if (!ok) {
                    std::printf("FAIL dpi=%u msg=%x item=%d rect=%ld,%ld,%ld,%ld expected=%dx%d\n",
                        dpi,msg,i,cell.left,cell.top,cell.right,cell.bottom,width,height);
                    break;
                }
            }
            if (!ok) break;
        }
        if (!ok) break;
        std::printf("PASS toolbar dpi=%u width=%d height=%d theme + palette + metrics + command state\n",dpi,width,height);
    }
    DestroyWindow(host);
    lamps.Clear();
    return ok;
}

int main(int argc,char** argv) {
    if (argc==2 && !std::strcmp(argv[1],"--toolbar")) return toolbar() ? 0 : 1;
    styler::win32_mdi::Lights lights;
    for (UINT dpi : {96u,120u,144u,168u,192u,240u,288u,96u}) {
        const bool ok = check(lights,dpi);
        std::printf("%s dpi=%u LTR+RTL close/min/max/full disabled+hot+restore\n",ok?"PASS":"FAIL",dpi);
        if (!ok) return 1;
    }
    lights.Clear();
    return lights.dpi || lights.disabledDot || lights.dots[0] || lights.dots[1] || lights.dots[2];
}
