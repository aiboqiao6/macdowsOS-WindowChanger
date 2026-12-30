#include <afxwin.h>
#include <afxcontrolbars.h>
#include "../../adapter-api.h"
#include <cstdio>
#include <cstdlib>

CWinApp app;
static void check(bool ok, const char* what) {
    printf("%s %s\n",ok?"PASS":"FAIL",what);
    fflush(stdout);
    if (!ok) std::_Exit(1);
}
struct Keys : CMFCKeyMapDialog {
    Keys(CFrameWnd* parent, BOOL print) : CMFCKeyMapDialog(parent,print) {}
    int copies{}, prints{}, veto{};
    bool row(bool mirror) const {
        const auto bar=::GetMenu(m_hWnd);
        RECT lamp{}, title{};
        TITLEBARINFOEX info{sizeof(info)};
        ::SendMessageW(m_hWnd,WM_GETTITLEBARINFOEX,0,LPARAM(&info));
        constexpr DWORD hidden=STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_UNAVAILABLE;
        return bar && GetMenuItemCount(bar)==2 && GetMenuItemID(bar,mirror?1:0)==0xefa0 &&
            GetMenuItemRect(m_hWnd,bar,mirror?1:0,&lamp) && GetMenuItemRect(m_hWnd,bar,mirror?0:1,&title) &&
            lamp.left<lamp.right && lamp.right<=title.left && (info.rgstate[5]&hidden)==hidden &&
            (GetStyle()&(WS_THICKFRAME|WS_CAPTION))==(WS_THICKFRAME|WS_BORDER);
    }
    LRESULT WindowProc(UINT msg, WPARAM w, LPARAM l) override {
        constexpr auto key=L"Macdows.WindowStyler.Sample.FirstVisiblePaint";
        if (msg==WM_PAINT && IsWindowVisible() && !GetPropW(m_hWnd,key))
            SetPropW(m_hWnd,key,reinterpret_cast<HANDLE>(UINT_PTR(row(false) ? 2 : 3)));
        if (msg==WM_NCDESTROY) RemovePropW(m_hWnd,key);
        return CMFCKeyMapDialog::WindowProc(msg,w,l);
    }
    void CopyKeyMap() override { ++copies; }
    void PrintKeyMap() override { ++prints; }
    void OnCancel() override { ++veto; }
};
int wmain(int argc, wchar_t** argv) {
    using namespace styler;
    check(argc==2 && AfxWinInit(GetModuleHandle(nullptr),nullptr,GetCommandLine(),SW_SHOWNORMAL),"initialize");
    const bool controller=!wcscmp(argv[1],L"--controller");
    auto dll=controller ? nullptr : LoadLibraryW(argv[1]);
    auto probe=controller ? nullptr : reinterpret_cast<AdapterProbeV1>(GetProcAddress(dll,"MacdowsTitleLayoutProbeV1"));
    auto attach=controller ? nullptr : reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"MacdowsTitleLayoutAttachV1"));
#ifdef _M_IX86
    if (!controller && !probe) probe=reinterpret_cast<AdapterProbeV1>(GetProcAddress(dll,"_MacdowsTitleLayoutProbeV1@4"));
    if (!controller && !attach) attach=reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"_MacdowsTitleLayoutAttachV1@4"));
#endif
    if (!controller) check(dll && probe && attach,"module");
    auto frame=new CFrameWnd;
    app.m_pMainWnd=frame;
    check(frame->Create(nullptr,L"Keyboard",WS_OVERLAPPEDWINDOW),"frame");
    auto menu=CreateMenu(), file=CreatePopupMenu();
    AppendMenuW(file,MF_STRING,ID_FILE_NEW,L"New");
    AppendMenuW(menu,MF_POPUP,UINT_PTR(file),L"File");
    SetMenu(frame->m_hWnd,menu);
    ACCEL a{FVIRTKEY|FCONTROL,'N',ID_FILE_NEW};
    frame->m_hAccelTable=CreateAcceleratorTableW(&a,1);
    AdapterContextV1 ctx{};
    ctx.owner=CreateWindowW(L"Static",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    ctx.adapterId=301;
    for (BOOL print : {TRUE,FALSE}) {
        Keys dialog(frame,print);
        check(dialog.Create(Keys::IDD,frame),"stock MFC key map");
        HWND h=ctx.window=dialog.m_hWnd;
        printf("style=%lx ex=%lx owner=%d\n",GetWindowLongW(h,GWL_STYLE),GetWindowLongW(h,GWL_EXSTYLE),GetWindow(h,GW_OWNER)==frame->m_hWnd);
        for (auto c=GetWindow(h,GW_CHILD);c;c=GetWindow(c,GW_HWNDNEXT)) {
            wchar_t name[64]{};
            GetClassNameW(c,name,64);
            printf("child=%d %ls %lx\n",GetDlgCtrlID(c),name,GetWindowLongW(c,GWL_STYLE));
        }
        if (controller) {
            dialog.ShowWindow(SW_SHOWNOACTIVATE);
            dialog.UpdateWindow();
            MSG msg{};
            while (!dialog.veto && GetMessageW(&msg,nullptr,0,0)>0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            check(!GetMenu(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"controller restore");
            dialog.DestroyWindow();
            break;
        }
        SetPropW(h,RequestProperty,ctx.owner);
        SetPropW(h,PendingShowProperty,ctx.owner);
        auto copy=dialog.m_ButtonCopy.m_hWnd;
        const auto copyId=SetWindowLongPtrW(copy,GWLP_ID,800);
        check(probe(&ctx)==ERROR_NOT_SUPPORTED,"exclude unrelated owner-drawn controls");
        SetWindowLongPtrW(copy,GWLP_ID,copyId);
        check(!probe(&ctx) && !attach(&ctx),"pre-show attach");
        RemovePropW(h,PendingShowProperty);
        RemovePropW(h,RequestProperty);
        dialog.ShowWindow(SW_SHOWNOACTIVATE);
        dialog.UpdateWindow();
        check(dialog.row(false),"resizable single red left");
        check(!!dialog.m_ButtonPrint.IsWindowVisible()==!!print,"print visibility");
        dialog.m_ButtonCopy.SendMessage(BM_CLICK);
        if (print) dialog.m_ButtonPrint.SendMessage(BM_CLICK);
        check(dialog.copies==1 && dialog.prints==print,"copy and print callbacks");
        dialog.SendMessage(WM_COMMAND,MAKEWPARAM(IDC_AFXBARRES_CATEGORY,CBN_SELCHANGE),LPARAM(dialog.m_wndCategoryList.m_hWnd));
        dialog.SetWindowPos(nullptr,0,0,650,440,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        dialog.SendMessage(WM_THEMECHANGED);
        dialog.ModifyStyleEx(0,WS_EX_LAYOUTRTL,SWP_FRAMECHANGED);
        check(dialog.row(true) && dialog.m_wndViewTypeList.GetCurSel()==0 && dialog.m_wndCategoryList.GetCurSel()!=CB_ERR,"mirror, filters and resize");
        dialog.SendMessage(WM_ENTERMENULOOP);
        dialog.SendMessage(WM_MENUSELECT,0xefa0,LPARAM(GetMenu(h)));
        dialog.SendMessage(WM_EXITMENULOOP);
        dialog.SendMessage(WM_COMMAND,0xefa0);
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        printf("veto=%d alive=%d close=%x\n",dialog.veto,IsWindow(h),GetMenuState(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND));
        check(dialog.veto==1 && IsWindow(h),"original cancel veto");
        check(dialog.SendMessage(DetachMessage(),WPARAM(ctx.owner))==Acknowledged && !GetMenu(h) &&
              (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION && GetMenu(frame->m_hWnd)==menu,"restore");
        dialog.DestroyWindow();
    }
    DestroyAcceleratorTable(frame->m_hAccelTable);
    frame->m_hAccelTable=nullptr;
    frame->DestroyWindow();
    DestroyWindow(ctx.owner);
}
