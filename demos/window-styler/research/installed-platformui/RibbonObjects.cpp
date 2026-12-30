// Object discovery and opt-in handoff only in the dedicated layout lab's UI thread. Never create
// temporary CWnd wrappers or change a framework DLL's active module state.
#include <afxwin.h>
#include <afxcontrolbars.h>
#include <cstdio>
#include "../../mfc-ribbon-live.h"
#pragma comment(lib,"oleacc.lib")
#pragma comment(lib,"oleaut32.lib")
#pragma comment(lib,"runtimeobject.lib")
#pragma comment(lib,"comctl32.lib")

static const char* typeOf(CObject* object) {
    return object ? object->GetRuntimeClass()->m_lpszClassName : "(unavailable)";
}

extern "C" __declspec(dllexport) int __stdcall DescribeRibbon(
    HWND main, HWND ribbon, int action, wchar_t* report, int count) {
    HWND preview = ::GetParent(ribbon);
    DWORD pid{};
    if (!preview || !main || !report || count < 512 ||
        ::GetWindow(preview,GW_OWNER) != main || !::IsWindowVisible(preview) ||
        ::IsWindowEnabled(main) || ::GetWindowThreadProcessId(ribbon,&pid) != ::GetCurrentThreadId() ||
        pid != ::GetCurrentProcessId() || ::GetWindowThreadProcessId(preview,nullptr) != ::GetCurrentThreadId())
        return 0;
    try {
        auto* parent = CWnd::FromHandlePermanent(preview);
        auto* child = CWnd::FromHandlePermanent(ribbon);
        auto* bar = DYNAMIC_DOWNCAST(CMFCRibbonBar,child);
        if (!bar || !parent || !parent->IsKindOf(RUNTIME_CLASS(CFrameWndEx))) {
            swprintf_s(report,count,L"permanent frame=%hs ribbon=%hs",typeOf(parent),typeOf(child));
            return 1;
        }
        const auto menu = bar->GetApplicationButton();
        if (action && menu) {
            static styler::mfc::ExistingRibbonTitle title;
            static CRect original, quick, native;
            static CMFCRibbonApplicationButton* saved;
            static HWND current{};
            auto hit = [](HWND w,CPoint p) { return ::SendMessageW(w,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y)); };
            if (action==1 && !title.HasTitleLight()) {
                TITLEBARINFOEX before{sizeof(before)};
                ::SendMessageW(preview,WM_GETTITLEBARINFOEX,0,LPARAM(&before));
                native=before.rgrect[5];
                saved=menu;
                original=menu->GetRect();
                quick=bar->GetQuickAccessToolbarLocation();
                current=ribbon;
                bool attached=title.Attach(*bar);
                bar->RedrawWindow(nullptr,nullptr,RDW_INVALIDATE | RDW_UPDATENOW);
                const auto red=title.CloseSlot(), after=menu->GetRect(), tools=bar->GetQuickAccessToolbarLocation();
                CRect client;
                bar->GetClientRect(client);
                TITLEBARINFOEX state{sizeof(state)};
                ::SendMessageW(preview,WM_GETTITLEBARINFOEX,0,LPARAM(&state));
                auto retired=hit(preview,native.CenterPoint());
                swprintf_s(report,count,L"attach=%d red=%ld..%ld menu=%ld..%ld tools=%ld..%ld old=%ld..%ld original=%d nativeHit=%d nativeState=%lX",
                    attached,red.left,red.right,after.left,after.right,tools.left,tools.right,original.left,
                    original.right,menu==bar->GetApplicationButton(),int(retired),state.rgstate[5]);
                if (attached && title.HasTitleLight() && red.left==client.left && !red.IsRectEmpty() &&
                    red.right<=after.left && after.Size()==original.Size() && after.right<=tools.left &&
                    menu==bar->GetApplicationButton() && bar->HitTest(after.CenterPoint())==menu &&
                    !native.IsRectEmpty() && retired!=HTCLOSE && (state.rgstate[5]&0x8001)==0x8001) return 11;
                title.Detach();
                return 0;
            }
            if (current!=ribbon || menu!=saved || !title.HasTitleLight()) return 0;
            if (action==2) {
                title.Detach();
                auto restored=hit(preview,native.CenterPoint());
                swprintf_s(report,count,L"release menu=%d tools=%d hit=%d",menu->GetRect()==original,
                    bar->GetQuickAccessToolbarLocation()==quick,int(restored));
                return menu->GetRect()==original && bar->GetQuickAccessToolbarLocation()==quick &&
                    restored==HTCLOSE && bar->GetApplicationButton()==saved ? 12 : 0;
            }
            if (action==3) {
                auto p=title.CloseSlot().CenterPoint();
                auto screen=p;
                bar->ClientToScreen(&screen);
                auto f=hit(preview,screen), b=hit(ribbon,screen);
                swprintf_s(report,count,L"red client frame=%d ribbon=%d",int(f),int(b));
                if (f!=HTCLIENT || b!=HTCLIENT) return 0;
                auto pt=MAKELPARAM(p.x,p.y);
                bar->SendMessage(WM_MOUSEMOVE,0,pt);
                bar->SendMessage(WM_LBUTTONDOWN,MK_LBUTTON,pt);
                bar->SendMessage(WM_LBUTTONUP,0,pt);
                return 13;
            }
            return 0;
        }
        const auto size = menu ? menu->GetRect().Size() : CSize(0,0);
        swprintf_s(report,count,L"permanent frame=%hs ribbon=%hs menu=%hs size=%dx%d replace=%d glass=%d win7=%d top=%d caption=%d mainCategory=%d",
            typeOf(parent),typeOf(bar),typeOf(menu),size.cx,size.cy,bar->IsReplaceFrameCaption(),
            bar->IsTransparentCaption(),bar->IsWindows7Look(),bar->IsQuickAccessToolbarOnTop(),
            bar->GetCaptionHeight(),bar->GetMainCategory()!=nullptr);
        return 2;
    } catch (CException* exception) { exception->Delete(); }
    return 0;
}
