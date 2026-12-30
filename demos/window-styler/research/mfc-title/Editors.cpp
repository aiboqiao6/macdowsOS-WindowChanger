#include <afxwin.h>
#include <afxcontrolbars.h>
#include <afxtoolbarbuttoncustomizedialog.h>
#include <afximageeditordialog.h>
#include "../../adapter-api.h"
#include <cstdio>
#include <cstdlib>

using namespace styler;
CWinApp app;
static void check(bool ok, const char* what) {
    printf("%s %s\n",ok?"PASS":"FAIL",what);
    fflush(stdout);
    if (!ok) std::_Exit(1);
}
static bool row(HWND h, bool mirror=false) {
    const auto bar=GetMenu(h);
    RECT lamp{}, title{};
    TITLEBARINFOEX info{sizeof(info)};
    SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&info));
    constexpr DWORD hidden=STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_UNAVAILABLE;
    return bar && GetMenuItemCount(bar)==2 && GetMenuItemID(bar,mirror?1:0)==0xefa0 &&
        GetMenuItemRect(h,bar,mirror?1:0,&lamp) && GetMenuItemRect(h,bar,mirror?0:1,&title) &&
        lamp.left<lamp.right && lamp.right<=title.left && (info.rgstate[5]&hidden)==hidden &&
        (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_BORDER;
}
template<class T> struct Editor : T {
    using T::T;
    int veto{};
    void OnCancel() override { ++veto; }
    LRESULT WindowProc(UINT msg, WPARAM w, LPARAM l) override {
        constexpr auto key=L"Macdows.WindowStyler.Sample.FirstVisiblePaint";
        if (msg==WM_PAINT && this->IsWindowVisible() && !GetPropW(this->m_hWnd,key))
            SetPropW(this->m_hWnd,key,reinterpret_cast<HANDLE>(UINT_PTR(row(this->m_hWnd) ? 2 : 3)));
        if (msg==WM_NCDESTROY) RemovePropW(this->m_hWnd,key);
        return T::WindowProc(msg,w,l);
    }
};
struct Paint : Editor<CMFCImageEditorDialog> {
    using Editor::Editor;
    bool line() const { return GetMode()==CMFCImagePaintArea::IMAGE_EDIT_MODE_LINE; }
};
int wmain(int argc,wchar_t** argv) {
    check(argc==2 && AfxWinInit(GetModuleHandle(nullptr),nullptr,GetCommandLine(),SW_SHOWNORMAL),"initialize");
    const bool controller=!wcscmp(argv[1],L"--controller");
    const auto dll=controller ? nullptr : LoadLibraryW(argv[1]);
    auto probe=controller ? nullptr : reinterpret_cast<AdapterProbeV1>(GetProcAddress(dll,"MacdowsTitleLayoutProbeV1"));
    auto attach=controller ? nullptr : reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"MacdowsTitleLayoutAttachV1"));
#ifdef _M_IX86
    if (!controller && !probe) probe=reinterpret_cast<AdapterProbeV1>(GetProcAddress(dll,"_MacdowsTitleLayoutProbeV1@4"));
    if (!controller && !attach) attach=reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"_MacdowsTitleLayoutAttachV1@4"));
#endif
    check(controller || (dll && probe && attach),"module");
    auto frame=new CFrameWnd;
    app.m_pMainWnd=frame;
    check(frame->Create(nullptr,L"Tools",WS_OVERLAPPEDWINDOW),"frame");
    AdapterContextV1 ctx{};
    ctx.owner=CreateWindowW(L"Static",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    ctx.adapterId=301;
    CMFCToolBarButton button(ID_FILE_NEW,-1,L"Sample");
    button.m_bText=TRUE;
    button.m_bImage=FALSE;
    CMFCToolBarImages images;
    Editor<CMFCToolBarButtonCustomizeDialog> settings(&button,&images,frame);
    check(settings.Create(settings.IDD,frame),"button settings");
    CBitmap bitmap;
    check(bitmap.CreateBitmap(16,16,1,32,nullptr),"local bitmap");
    Paint paint(&bitmap,&settings,32);
    check(paint.Create(paint.IDD,&settings),"owned image editor");
    auto parent=settings.m_hWnd, child=paint.m_hWnd;
    check(GetWindow(child,GW_OWNER)==parent,"real owner");
    bool attached=true;
    for (auto h : {parent,child}) {
        ctx.window=h;
        printf("style=%lx ex=%lx\n",GetWindowLongW(h,GWL_STYLE),GetWindowLongW(h,GWL_EXSTYLE));
        for (auto c=GetWindow(h,GW_CHILD);c;c=GetWindow(c,GW_HWNDNEXT)) {
            wchar_t name[64]{};
            GetClassNameW(c,name,64);
            printf("child=%d %ls %lx\n",GetDlgCtrlID(c),name,GetWindowLongW(c,GWL_STYLE));
        }
        if (!controller) {
            SetPropW(h,RequestProperty,ctx.owner);
            SetPropW(h,PendingShowProperty,ctx.owner);
            const auto result=probe(&ctx);
            printf("probe=%lu\n",result);
            attached &= !result && !attach(&ctx);
            RemovePropW(h,PendingShowProperty);
            RemovePropW(h,RequestProperty);
        }
        ShowWindow(h,SW_SHOWNOACTIVATE);
        UpdateWindow(h);
    }
    check(attached && row(parent) && row(child),"both titles");
    if (controller) {
        MSG msg{};
        while (!settings.veto && GetMessageW(&msg,nullptr,0,0)>0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (paint.veto && IsWindow(child)) {
                check(!GetMenu(child) && (paint.GetStyle()&WS_CAPTION)==WS_CAPTION,"child restored");
                paint.DestroyWindow();
            }
        }
        check(!GetMenu(parent) && (settings.GetStyle()&WS_CAPTION)==WS_CAPTION,"parent restored");
    } else {
        settings.SendDlgItemMessage(IDC_AFXBARRES_IMAGE,BM_CLICK);
        check(!settings.m_wndButtonText.IsWindowEnabled(),"image only");
        settings.SendDlgItemMessage(IDC_AFXBARRES_TEXT,BM_CLICK);
        check(settings.m_wndButtonText.IsWindowEnabled(),"text enabled");
        paint.SendMessage(WM_COMMAND,ID_AFX_TOOL_LINE);
        check(paint.line(),"line tool");
        settings.EnableWindow(FALSE);
        paint.SendMessage(WM_THEMECHANGED);
        paint.ModifyStyleEx(0,WS_EX_LAYOUTRTL,SWP_FRAMECHANGED);
        check(row(child,true) && row(parent) && paint.line(),"mirror and theme keep tool");
        paint.SendMessage(WM_ENTERMENULOOP);
        paint.SendMessage(WM_MENUSELECT,0xefa0,LPARAM(GetMenu(child)));
        paint.SendMessage(WM_EXITMENULOOP);
        paint.SendMessage(WM_COMMAND,0xefa0);
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        check(paint.veto==1 && !settings.veto,"red routed to child only");
        check(paint.SendMessage(DetachMessage(),WPARAM(ctx.owner))==Acknowledged && !GetMenu(child) &&
              (paint.GetStyle()&WS_CAPTION)==WS_CAPTION,"child restored");
        paint.DestroyWindow();
        settings.EnableWindow(TRUE);
        check(row(parent) && settings.m_wndButtonText.IsWindowEnabled(),"parent remains active");
        settings.SendDlgItemMessage(IDCANCEL,BM_CLICK);
        check(settings.veto==1,"original cancel");
        check(settings.SendMessage(DetachMessage(),WPARAM(ctx.owner))==Acknowledged && !GetMenu(parent) &&
              (settings.GetStyle()&WS_CAPTION)==WS_CAPTION,"parent restored");
    }
    settings.DestroyWindow();
    frame->DestroyWindow();
    DestroyWindow(ctx.owner);
}
