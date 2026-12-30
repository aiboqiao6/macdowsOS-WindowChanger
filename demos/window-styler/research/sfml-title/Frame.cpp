#include "../../adapter-api.h"
#include <dwmapi.h>
#include <SFML/Graphics.hpp>
#include <cstdio>
#include "LampsFromMenuFrame.h"
using namespace styler;

int failures{}, checks{};
void check(bool condition, const char *label) {
    ++checks;
    if (!condition) { ++failures; printf("FAIL %s\n",label); }
    fflush(stdout);
}
RECT body(HWND h) {
    RECT r{};
    GetClientRect(h,&r);
    MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&r),2);
    return r;
}
bool render(sf::RenderWindow &window, sf::Color color) {
    window.clear(color);
    sf::Texture screen;
    const auto size=window.getSize();
    if (!screen.create(size.x,size.y)) return false;
    screen.update(window);
    auto image=screen.copyToImage();
    window.display();
    return image.getPixel(0,0)==color && image.getPixel(size.x-1,size.y-1)==color &&
           image.getPixel(size.x/2,size.y/2)==color;
}
int wmain(int argc,wchar_t **argv) {
    if (argc!=2) return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto dll=LoadLibraryW(argv[1]);
    auto probe=reinterpret_cast<AdapterProbeV1>(GetProcAddress(dll,"MacdowsTitleLayoutProbeV1"));
    auto attach=reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"MacdowsTitleLayoutAttachV1"));
    if (!probe || !attach) return 3;
    auto owner=CreateWindowW(L"STATIC",L"",0,0,0,0,0,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    for (unsigned style : {unsigned(sf::Style::None),unsigned(sf::Style::Default),
                           unsigned(sf::Style::Titlebar|sf::Style::Close)}) {
        sf::RenderWindow window(sf::VideoMode(640,360),"Drawing surface",style);
        if (!window.isOpen()) return 4;
        auto h=window.getSystemHandle();
        auto previous=body(h);
        auto original=GetWindowLongW(h,GWL_STYLE);
        AdapterContextV1 ctx{};
        ctx.window=h; ctx.owner=owner; ctx.adapterId=301;
        SetPropW(h,RequestProperty,owner);
        const auto result=probe(&ctx);
        printf("style=%u flags=%lx ex=%lx probe=%lu dpi=%u\n",style,original,GetWindowLongW(h,GWL_EXSTYLE),result,GetDpiForWindow(h));
        check(!GetMenu(h) && original==GetWindowLongW(h,GWL_STYLE),"probe did not change decoration");
        check(render(window,sf::Color(19,39,127)),"initial OpenGL frame");
        if (style==sf::Style::None) {
            check(result && attach(&ctx) && !GetMenu(h) && original==GetWindowLongW(h,GWL_STYLE),"undecorated canvas unchanged");
            continue;
        }
        check(result==0,"decorated surface recognized");
        if (result) continue;
        const auto status=attach(&ctx);
        check(!status,"attach");
        if (status) continue;
        window.setTitle("Drawing surface - updated");
        RedrawWindow(h,nullptr,nullptr,RDW_FRAME|RDW_INVALIDATE|RDW_UPDATENOW);
        auto managed=body(h);
        printf("client %ld,%ld,%ld,%ld -> %ld,%ld,%ld,%ld\n",previous.left,previous.top,previous.right,previous.bottom,
               managed.left,managed.top,managed.right,managed.bottom);
        check(EqualRect(&previous,&managed),"preserve original client");
        const bool resize=style & sf::Style::Resize;
        auto bar=GetMenu(h);
        check(bar && GetMenuItemCount(bar)==4 && !(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME),"single row with three slots");
        check(PaintedLamps(h,{redDot,yellowDot,resize?greenDot:RGB(150,150,150)}),"lamp ink and visible edge");
        check(render(window,sf::Color(8,90,47)),"managed OpenGL frame");
        RECT drag{};
        check(GetMenuItemRect(h,bar,3,&drag) && SendMessageW(h,WM_NCHITTEST,0,
              MAKELPARAM((drag.left+drag.right)/2,(drag.top+drag.bottom)/2))==HTCAPTION,"drag hit");
        TITLEBARINFOEX info{sizeof(info)};
        SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&info));
        for (int i : {2,3,5}) check(IsRectEmpty(&info.rgrect[i]) && (info.rgstate[i]&0x8001)==0x8001,"retired system role");
        window.setSize({704,392});
        auto requested=body(h);
        printf("setSize actual=%ldx%ld api=%ux%u\n",requested.right-requested.left,requested.bottom-requested.top,
               window.getSize().x,window.getSize().y);
        check(requested.right-requested.left==704 && requested.bottom-requested.top==392 &&
              window.getSize()==sf::Vector2u(704,392) && render(window,sf::Color(107,31,9)),"resized OpenGL frame");
        window.setSize({640,360});
        if (resize) {
            // The rendering toolkit can keep the sizing frame while the
            // application withdraws only the maximize command.
            const auto decorated=GetWindowLongW(h,GWL_STYLE);
            auto change=[&](LONG mask) {
                SetWindowLongW(h,GWL_STYLE,mask);
                SetWindowPos(h,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
                sf::Event ev{};
                while (window.pollEvent(ev)) {}
                RedrawWindow(h,nullptr,nullptr,RDW_FRAME|RDW_INVALIDATE|RDW_UPDATENOW);
                bar=GetMenu(h);
            };
            change(decorated&~WS_MAXIMIZEBOX);
            auto limited=body(h);
            auto inactive=GetMenuState(bar,0xefa2,MF_BYCOMMAND);
            printf("restricted menu=%d zoom=%x flags=%lx\n",GetMenuItemCount(bar),inactive,GetWindowLongW(h,GWL_STYLE));
            check(bar && GetMenuItemCount(bar)==4 && inactive!=UINT(-1) && (inactive&(MF_DISABLED|MF_GRAYED)),
                  "disabled third slot remains");
            check(PaintedLamps(h,{redDot,yellowDot,RGB(150,150,150)}),"disabled zoom has neutral ink");
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            SendMessageW(h,WM_MENUSELECT,0x8000efa2,LPARAM(bar));
            SendMessageW(h,WM_MENUSELECT,0xffff0000,0);
            SendMessageW(h,WM_EXITMENULOOP,0,0);
            SendMessageW(h,WM_COMMAND,0xefa2,0);
            sf::Event event{};
            while (window.pollEvent(event)) {}
            check(!IsZoomed(h) && !IsIconic(h) && EqualRect(&limited,&previous) &&
                  render(window,sf::Color(47,91,132)),"disabled command inert and OpenGL intact");
            change(decorated);
            auto resumed=body(h);
            check(EqualRect(&previous,&resumed) && PaintedLamps(h,{redDot,yellowDot,greenDot}) &&
                  !(GetMenuState(bar,0xefa2,MF_BYCOMMAND)&(MF_DISABLED|MF_GRAYED)),"restored zoom and body");
            RECT before{},after{};
            GetWindowRect(h,&before);
            SendMessageW(h,WM_ENTERSIZEMOVE,0,0);
            SetWindowPos(h,nullptr,0,0,before.right-before.left+36,before.bottom-before.top+12,SWP_NOMOVE|SWP_NOZORDER);
            GetWindowRect(h,&after);
            check(after.right==before.right+36 && after.bottom==before.bottom+12,"interactive sizing keeps outer bounds");
            SetWindowPos(h,nullptr,0,0,before.right-before.left,before.bottom-before.top,SWP_NOMOVE|SWP_NOZORDER);
            SendMessageW(h,WM_EXITSIZEMOVE,0,0);
            ShowWindow(h,SW_MAXIMIZE);
            check(IsZoomed(h) && GetMenu(h)==bar,"maximized native surface");
            ShowWindow(h,SW_RESTORE);
            auto normal=body(h);
            check(EqualRect(&normal,&previous),"restored client after maximize");
        }
        SendMessageW(h,WM_ENTERMENULOOP,0,0);
        SendMessageW(h,WM_MENUSELECT,0x8000efa0,LPARAM(bar));
        SendMessageW(h,WM_MENUSELECT,0xffff0000,0);
        SendMessageW(h,WM_EXITMENULOOP,0,0);
        SendMessageW(h,WM_COMMAND,0xefa0,0);
        bool closed=false;
        sf::Event e{};
        while (window.pollEvent(e)) if (e.type==sf::Event::Closed) closed=true;
        check(closed && window.isOpen(),"close event delivered and vetoed");
        check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(h) &&
              (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"restore native title");
        auto restored=body(h);
        check(EqualRect(&previous,&restored) && render(window,sf::Color(22,88,145)),"restore frame and OpenGL");
    }
    DestroyWindow(owner);
    printf("SFML checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
