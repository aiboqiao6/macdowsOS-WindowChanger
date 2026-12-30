#include "../caption-surface.h"
#include <cstdio>

#define CHECK(v) do { if (!(v)) { std::printf("FAIL %u (%lu) %s\n", __LINE__, GetLastError(), #v); return 1; } } while (0)
int main() {
    using namespace styler::light;
    setvbuf(stdout, nullptr, _IONBF, 0);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW cls{};
    cls.lpszClassName=L"WindowChanger.SlotFixture";
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpfnWndProc=DefWindowProcW;
    CHECK(RegisterClassW(&cls));
    for (DWORD ex : {DWORD(0), DWORD(WS_EX_LAYERED), DWORD(WS_EX_LAYOUTRTL), DWORD(WS_EX_LAYERED | WS_EX_LAYOUTRTL)}) {
        auto frame=CreateWindowExW(ex,cls.lpszClassName,L"Slot fixture",WS_POPUP,200,200,460,250,
                                   nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        CHECK(frame);
        if (ex & WS_EX_LAYERED) {
            Surface parent(460,250);
            CHECK(parent.old);
            std::fill_n(parent.pixels,460*250,0xff102030);
            CHECK(parent.show(frame,{200,200}));
        }
        ShowWindow(frame,SW_SHOWNOACTIVATE);
        UpdateWindow(frame);
        CHECK(WindowFromPoint({218,218})==frame);
        const auto resources=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
        for (int n : {12,15,18,24,36}) {
            SlotImage image;
            CHECK(image.create(frame));
            HWND child=GetWindow(frame,GW_CHILD);
            CHECK(child && !IsWindowVisible(child) && !IsWindowEnabled(child));
            RECT slot{0,0,3*n,3*n};
            for (unsigned flags=0;flags<8;++flags) {
                const Face face{0,true,!!(flags&1),!!(flags&2),!!(flags&4)};
                CHECK(image.update(slot,n,face));
                RECT rc{};
                CHECK(IsWindowVisible(child) && GetWindowRect(child,&rc));
                CHECK(rc.right-rc.left == n && rc.bottom-rc.top == n);
                POINT center{slot.left+n+n/2,slot.top+n+n/2};
                MapWindowPoints(frame,nullptr,&center,1);
                std::printf("ex=%lx side=%d rc=%ld,%ld center=%ld,%ld\n",ex,n,rc.left,rc.top,center.x,center.y);
                CHECK(PtInRect(&rc,center));
                CHECK(WindowFromPoint(center)==frame);
                CHECK(ChildWindowFromPointEx(frame,{slot.left+n,slot.top+n},
                    CWP_SKIPDISABLED|CWP_SKIPTRANSPARENT|CWP_SKIPINVISIBLE)==frame);
                OffsetRect(&slot,2,1);
            }
            CHECK(image.update({},n,{0,true,true,false,false}) && !IsWindowVisible(child));
            CHECK(image.update({2,0,12,8},n,{0,true,false,true,false}) && IsWindowVisible(child));
            RECT narrowRect{};
            CHECK(GetWindowRect(child,&narrowRect) && narrowRect.right-narrowRect.left==8 && narrowRect.bottom-narrowRect.top==8);
            image.clear();
            CHECK(!IsWindow(child));
        }
        CHECK(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS) <= resources+1);
        SlotImage orphan;
        CHECK(orphan.create(frame));
        CHECK(DestroyWindow(frame));
        CHECK(!orphan.update({0,0,20,20},12,{0,true,true,false,false}));
        std::printf("PASS bounds, input and cleanup ex=%lx\n",ex);
    }
    return 0;
}
