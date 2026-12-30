#include <afxwin.h>
#include <afxext.h>
#include <afxcview.h>
#include "../../adapter-api.h"
#include <cstdio>
#include <cstdlib>
using namespace styler;
CWinApp app;
static unsigned checks{};
static void check(bool ok,const char* name) {
    printf("%s %s\n",ok?"PASS":"FAIL",name);
    fflush(stdout);
    ++checks;
    if (!ok) std::_Exit(1);
}
struct Tree : CTreeView { DECLARE_DYNCREATE(Tree) };
IMPLEMENT_DYNCREATE(Tree,CTreeView)
struct Doc : CMDIChildWnd {
    unsigned closed{};
    CSplitterWnd split;
    bool divided{};
    BOOL OnCreateClient(LPCREATESTRUCT create, CCreateContext* context) override {
        if (!divided) return CMDIChildWnd::OnCreateClient(create,context);
        return split.CreateStatic(this,1,2) &&
            split.CreateView(0,0,RUNTIME_CLASS(Tree),CSize(200,180),context) &&
            split.CreateView(0,1,RUNTIME_CLASS(Tree),CSize(350,180),context);
    }
    LRESULT WindowProc(UINT msg,WPARAM w,LPARAM l) override {
        if (msg==WM_CLOSE) { ++closed; return 0; }
        return CMDIChildWnd::WindowProc(msg,w,l);
    }
};
void pump() {
    MSG msg{};
    while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}
HWND title(HWND h) { return FindWindowExW(h,nullptr,TOOLBARCLASSNAME,nullptr); }
// Capture only the owned toolbar. Exercise the real NM_CUSTOMDRAW path,
// not a font-dependent glyph or a separately constructed test image.
void inspectPaint(HWND bar,bool disabled=false) {
    RECT client{};
    GetClientRect(bar,&client);
    const auto dpi=GetDpiForWindow(bar);
    const int slot=MulDiv(20,dpi,96);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth=client.right;
    bi.bmiHeader.biHeight=-client.bottom;
    bi.bmiHeader.biPlanes=1;
    bi.bmiHeader.biBitCount=32;
    void* data{};
    auto dc=CreateCompatibleDC(nullptr);
    auto canvas=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&data,nullptr,0);
    check(canvas && dc && data,"toolbar capture");
    auto old=SelectObject(dc,canvas);
    SendMessageW(bar,WM_PRINTCLIENT,WPARAM(dc),PRF_CLIENT|PRF_ERASEBKGND);
    GdiFlush();
    const DWORD colors[]{disabled ? 0x969696u : 0xff5f57u,0xffbd2eu,0x28c840u};
    for (int i=0;i<3;++i) {
        RECT cell{};
        check(SendMessageW(bar,TB_GETRECT,0xefa0+i,LPARAM(&cell)) &&
              cell.left==MulDiv(8,dpi,96)+i*slot && cell.right==cell.left+slot && cell.right<=client.right,
              "20 DIP command slot");
        int hits{};
        for (int y=0;y<client.bottom;++y)
            for (int x=cell.left;x<cell.right;++x)
                hits+=(static_cast<DWORD*>(data)[y*client.right+x]&0xffffff)==colors[i];
        const double radius=6.*dpi/96.;
        printf("cell=%d color=%06lx pixels=%d dpi=%u\n",i,colors[i],hits,dpi);
        check(hits>2*radius*radius && hits<3.5*radius*radius,"circle core and color");
    }
    SelectObject(dc,old);
    DeleteObject(canvas);
    DeleteDC(dc);
}
void inspect(HWND h, HWND pane) {
    auto bar=title(h);
    RECT b{},body{},red{},green{},label{};
    GetWindowRect(pane,&body);
    GetWindowRect(bar,&b);
    auto count=SendMessageW(bar,TB_BUTTONCOUNT,0,0);
    SendMessageW(bar,TB_GETRECT,0xefa0,LPARAM(&red));
    SendMessageW(bar,TB_GETRECT,0xefa2,LPARAM(&green));
    SendMessageW(bar,TB_GETRECT,0xefa3,LPARAM(&label));
    printf("style=%lx count=%Id bar=%ld,%ld,%ld,%ld pane=%ld,%ld,%ld,%ld red=%ld..%ld green=%ld..%ld label=%ld..%ld\n",
        GetWindowLongW(h,GWL_STYLE),count,b.left,b.top,b.right,b.bottom,body.left,body.top,body.right,body.bottom,
        red.left,red.right,green.left,green.right,label.left,label.right);
    check(bar && IsWindowVisible(bar) && count==4 && red.left==MulDiv(8,GetDpiForWindow(bar),96) && red.right>0 && red.right<=green.left &&
          green.right<=label.left && b.left==body.left && b.right==body.right && b.bottom==body.top &&
          body.bottom>body.top && GetDlgItem(h,AFX_IDW_PANE_FIRST)==pane,"leading lights, caption and unchanged MFC view");
    inspectPaint(bar);
    TITLEBARINFOEX info{sizeof(info)};
    SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&info));
    DWORD mask=STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_UNAVAILABLE;
    check((GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_BORDER && (info.rgstate[2]&mask)==mask &&
          (info.rgstate[3]&mask)==mask && (info.rgstate[5]&mask)==mask,"stock controls retired");
}
int wmain(int argc,wchar_t** argv) {
#ifdef _WIN64
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
    check(argc==2 && AfxWinInit(GetModuleHandleW(nullptr),nullptr,GetCommandLineW(),SW_SHOWNORMAL),"MFC init");
    InitCommonControls();
    auto dll=LoadLibraryW(argv[1]);
    auto attach=reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"MacdowsTitleLayoutAttachV1"));
    if (!attach) attach=reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"_MacdowsTitleLayoutAttachV1@4"));
    check(attach!=nullptr,"MDI adapter");
    auto* frame=new CMDIFrameWnd;
    app.m_pMainWnd=frame;
    check(frame->Create(nullptr,L"MDI",WS_OVERLAPPEDWINDOW,CFrameWnd::rectDefault,nullptr,MAKEINTRESOURCE(101)),"frame");
    auto root=frame->m_hWnd;
    auto create=[&](bool divided=false) {
        CCreateContext context{};
        context.m_pNewViewClass=RUNTIME_CLASS(Tree);
        auto* doc=new Doc;
        doc->divided=divided;
        check(doc->Create(nullptr,L"Document",WS_VISIBLE|WS_CHILD|WS_OVERLAPPEDWINDOW,
                          CFrameWnd::rectDefault,frame,&context),"document");
        doc->RecalcLayout();
        return doc;
    };
    auto* doc=create();
    auto h=doc->m_hWnd;
    auto pane=GetDlgItem(h,AFX_IDW_PANE_FIRST);
    const auto id=GetDlgCtrlID(h);
    AdapterContextV1 ctx{};
    ctx.window=root;
    ctx.adapterId=295;
    ctx.owner=CreateWindowW(L"Static",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    SetPropW(root,RequestProperty,ctx.owner);
    SetPropW(root,PendingShowProperty,ctx.owner);
    check(!attach(&ctx),"attached before first show");
    RemovePropW(root,PendingShowProperty);
    frame->ShowWindow(SW_SHOWNORMAL);
    frame->RecalcLayout();
    frame->UpdateWindow();
    pump();
    inspect(h,pane);
    auto bar=title(h);
    auto cmd=[&](UINT i){ SendMessageW(h,WM_COMMAND,0xefa0+i,LPARAM(bar)); pump(); };
    auto click=[&](UINT i,UINT change=0) {
        RECT item{};
        check(SendMessageW(bar,TB_GETRECT,0xefa0+i,LPARAM(&item))!=0,"toolbar cell");
        const auto point=MAKELPARAM((item.left+item.right)/2,(item.top+item.bottom)/2);
        SendMessageW(bar,WM_LBUTTONDOWN,MK_LBUTTON,point);
        if (change) SendMessageW(h,change,change==WM_KEYDOWN ? VK_ESCAPE : 0,0);
        SendMessageW(bar,WM_LBUTTONUP,0,point);
        pump();
    };
    auto widthLog=[&](UINT msg) {
        RECT cell{};
        const auto result=SendMessageW(bar,TB_GETRECT,0xefa0,LPARAM(&cell));
        printf("event=0x%x current=%d valid=%Id first=%ld..%ld\n",msg,title(h)==bar,result,cell.left,cell.right);
        check(title(h)==bar && result && cell.left==MulDiv(8,GetDpiForWindow(bar),96) && cell.right-cell.left==MulDiv(20,GetDpiForWindow(bar),96),
              "refresh preserves the first 20 DIP slot");
    };
    click(0);
    widthLog(WM_LBUTTONUP);
    wchar_t name[128]{};
    check(SendMessageW(bar,TB_GETBUTTONTEXTW,0xefa0,LPARAM(name))>0 && *name,
          "command label remains available without sizing the slot");
    check(doc->closed==1,"document vetoes close");
    click(0,WM_KEYDOWN);
    check(doc->closed==1,"Escape in document cancels held red");
    for (auto target : {root,GetParent(h),h,bar}) {
        SendMessageW(h,WM_COMMAND,0xefa0,LPARAM(bar));
        SendMessageW(target,WM_SYSKEYDOWN,VK_ESCAPE,1);
        pump();
        check(doc->closed==1,"Escape cancels queued document red");
    }
    for (auto target : {root,h}) {
        RECT old{};
        GetWindowRect(target,&old);
        if (target==h) MapWindowPoints(nullptr,GetParent(h),reinterpret_cast<POINT*>(&old),2);
        constexpr auto flags=SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER;
        SendMessageW(h,WM_COMMAND,0xefa0,LPARAM(bar));
        SetWindowPos(target,nullptr,old.left+23,old.top,0,0,flags);
        SetWindowPos(target,nullptr,old.left,old.top,0,0,flags);
        pump();
        check(doc->closed==1,"moving without resize retires queued red");
    }
    widthLog(WM_WINDOWPOSCHANGED);
    click(0,WM_THEMECHANGED);
    widthLog(WM_THEMECHANGED);
    check(doc->closed==1,"theme invalidates pressed light");
    click(0,WM_SYSCOLORCHANGE);
    widthLog(WM_SYSCOLORCHANGE);
    check(doc->closed==1,"document palette cancels held red");
    for (UINT event : {WM_DISPLAYCHANGE, WM_DWMCOLORIZATIONCOLORCHANGED, WM_DWMCOMPOSITIONCHANGED}) {
        click(0,event);
        check(doc->closed==1,"display switch cancels held document red");
        SendMessageW(h,WM_COMMAND,0xefa0,LPARAM(bar));
        SendMessageW(root,event,0,0);
        pump();
        widthLog(event);
        check(doc->closed==1,"display switch cancels queued document red");
    }
    for (UINT setting : {SPI_SETNONCLIENTMETRICS,SPI_SETHIGHCONTRAST}) {
        SendMessageW(h,WM_COMMAND,0xefa0,LPARAM(bar));
        SendMessageW(root,WM_SETTINGCHANGE,setting,0);
        pump();
        widthLog(setting);
        check(doc->closed==1,"frame settings invalidate queued document red");
    }
    EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|MF_GRAYED);
    cmd(0);
    widthLog(SC_CLOSE);
    check(doc->closed==1,"disabled close");
    inspectPaint(bar,true);
    EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|MF_ENABLED);
    SendMessageW(h,WM_COMMAND,0xefa0,LPARAM(bar));
    EnableWindow(h,FALSE);
    EnableWindow(h,TRUE);
    pump();
    check(doc->closed==1,"queued close expires across disable and re-enable");
    SetWindowTextW(h,L"Changed");
    SendMessageW(h,WM_THEMECHANGED,0,0);
    wchar_t label[128]{};
    SendMessageW(bar,TB_GETBUTTONTEXTW,0xefa3,LPARAM(label));
    check(!wcscmp(label,L"Changed") && bar==title(h),"reuse on theme and text change");
    check(IsWindowVisible(pane) && IsWindowEnabled(pane) && !doc->IsZoomed(),"view remains interactive");
    inspectPaint(bar);
    SendMessageW(h,WM_DPICHANGED_AFTERPARENT,0,0);
    check(bar==title(h),"DPI refresh keeps the same bar");
    inspectPaint(bar);
    click(2);
    printf("zoomed=%d menu=%d style=%lx\n",IsZoomed(h),GetMenuItemCount(GetMenu(root)),GetWindowLongW(h,GWL_STYLE));
    check(IsZoomed(h) && !IsWindowVisible(bar) && GetMenuItemCount(GetMenu(root))>6,"maximized document handed to merged menu");
    frame->MDIRestore(doc);
    pump();
    inspect(h,pane);
    click(1);
    check(IsIconic(h) && !IsWindowVisible(bar),"minimize document");
    frame->MDIRestore(doc);
    pump();
    inspect(h,pane);
    auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    frame->RecalcLayout();
    pump();
    check(!(GetWindowLongW(bar,GWL_EXSTYLE)&WS_EX_LAYOUTRTL),"toolbar stays physically left in mirrored frame");
    inspect(h,pane);
    SetWindowLongW(h,GWL_EXSTYLE,ex);
    auto original=GetWindowLongW(h,GWL_STYLE);
    SetWindowLongW(h,GWL_STYLE,original|WS_CAPTION);
    check((GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_BORDER && bar==title(h),"caption rewrite does not bring back old controls");
    SetWindowLongW(h,GWL_STYLE,original&~WS_CAPTION);
    check(!IsWindowVisible(bar) && !(GetWindowLongW(h,GWL_STYLE)&WS_CAPTION),"frameless mode");
    SetWindowLongW(h,GWL_STYLE,original|WS_CAPTION);
    inspect(h,pane);
    auto* second=create(true);
    pump();
    inspect(second->m_hWnd,GetDlgItem(second->m_hWnd,AFX_IDW_PANE_FIRST));
    auto& split=second->split;
    auto* left=split.GetPane(0,0);
    auto* right=split.GetPane(0,1);
    SendMessageW(second->m_hWnd,WM_THEMECHANGED,0,0);
    second->RecalcLayout();
    check(left!=right && left->IsWindowVisible() && right->IsWindowVisible() &&
          split.GetPane(0,0)==left && split.GetPane(0,1)==right,"split document retains both views");
    second->DestroyWindow();
    pump();
    check(GetDlgCtrlID(h)==id && title(h)==bar,"other document closed, control ID intact");
    auto lease=LPARAM(GetPropW(root,OwnerLeaseProperty));
    check(SendMessageW(root,DetachMessage(),WPARAM(ctx.owner),lease)==Acknowledged && !title(h) &&
        (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION && GetDlgItem(h,AFX_IDW_PANE_FIRST)==pane,"restore document title and pane");
    DestroyWindow(ctx.owner);
    frame->DestroyWindow();
    app.m_pMainWnd=nullptr;
    printf("checks=%u failures=0\n",checks);
}
