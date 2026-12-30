// Isolated shared-MFC frame with a real CSplitterWnd, CTreeView and CFormView.
#include <afxwin.h>
#include <afxext.h>
#include <afxcview.h>
#include "../../adapter-api.h"
#include <cstdio>
#include <cstdlib>

using namespace styler;
CWinApp app;
static unsigned checks{};
static void check(bool good, const char* what) {
    ++checks;
    printf("%s %s\n", good ? "PASS" : "FAIL", what);
    fflush(stdout);
    if (!good) std::_Exit(1);
}
struct Tree : CTreeView {
    DECLARE_DYNCREATE(Tree)
};
IMPLEMENT_DYNCREATE(Tree, CTreeView)
struct Form : CFormView {
    DECLARE_DYNCREATE(Form)
    Form() : CFormView(102) {}
    int actions{};
    void Apply() { ++actions; }
    DECLARE_MESSAGE_MAP()
};
IMPLEMENT_DYNCREATE(Form, CFormView)
BEGIN_MESSAGE_MAP(Form,CFormView)
    ON_BN_CLICKED(711, &Form::Apply)
END_MESSAGE_MAP()
struct Frame : CFrameWnd {
    CSplitterWnd split;
    CToolBar tools;
    CStatusBar status;
    int refresh{}, veto{}, popup{-1};
    bool OnCreated() {
        UINT indicator = ID_SEPARATOR;
        return tools.Create(this) && status.Create(this) && status.SetIndicators(&indicator,1);
    }
    BOOL OnCreateClient(LPCREATESTRUCT, CCreateContext* ctx) override {
        return split.CreateStatic(this,1,2) &&
            split.CreateView(0,0,RUNTIME_CLASS(Tree),CSize(220,180),ctx) &&
            split.CreateView(0,1,RUNTIME_CLASS(Form),CSize(350,180),ctx);
    }
    void Refresh() { ++refresh; }
    DECLARE_MESSAGE_MAP()
public:
    LRESULT WindowProc(UINT m, WPARAM w, LPARAM l) override {
        if (m==WM_CLOSE) { ++veto; return 0; }
        if (m==WM_INITMENUPOPUP && !HIWORD(l)) popup=LOWORD(l);
        return CFrameWnd::WindowProc(m,w,l);
    }
};
BEGIN_MESSAGE_MAP(Frame,CFrameWnd)
    ON_COMMAND(712, &Frame::Refresh)
END_MESSAGE_MAP()
static void pump() {
    MSG msg{};
    while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}
static void select(HWND frame, wchar_t key) {
    SetActiveWindow(frame);
    // Alt starts on the first business popup. Move back through the title
    // items, then accept without queueing Escape before the posted command.
    if (!key) {
        HMENU menu=GetMenu(frame);
        for (int i=0; i<GetMenuItemCount(menu) && GetMenuItemID(menu,i)>=0xefa0 &&
             GetMenuItemID(menu,i)<=0xefa4; ++i) PostMessageW(frame,WM_KEYDOWN,VK_LEFT,0);
    }
    PostMessageW(frame,WM_KEYDOWN,VK_RETURN,0);

    SendMessageW(frame,WM_SYSCOMMAND,SC_KEYMENU,key);
    pump();
}
static void inspect(HWND root, HWND split, HMENU original, bool mirror) {
    const auto bar=GetMenu(root);
    const int pos=mirror ? 3 : 0;
    RECT dot{},label{},file{};
    check(bar!=original && GetMenuItemCount(bar)==6 && GetMenuItemID(bar,pos)==0xefa0 &&
          GetMenuItemID(bar,mirror ? 1 : 2)==0xefa2 &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_BORDER,"original caption retired");
    check(GetMenuItemRect(root,bar,pos,&dot) && GetMenuItemRect(root,bar,3-pos,&label) &&
          GetMenuItemRect(root,bar,4,&file) && dot.right<=label.left && dot.bottom==file.top &&
          SendMessageW(root,WM_NCHITTEST,0,MAKELPARAM(label.left+2,label.top+2))==HTCAPTION,
          "physical leading red, draggable title and adjacent menu");
    check(GetParent(split)==root && GetSubMenu(bar,4)==GetSubMenu(original,0) &&
          GetSubMenu(bar,5)==GetSubMenu(original,1),"splitter and original popup handles retained");
}
int wmain(int argc,wchar_t** argv) {
    check(argc==2 && AfxWinInit(GetModuleHandleW(nullptr),nullptr,GetCommandLineW(),SW_SHOWNORMAL),"MFC init");
    InitCommonControls();
    auto dll=LoadLibraryW(argv[1]);
    auto probe=reinterpret_cast<AdapterProbeV1>(GetProcAddress(dll,"MacdowsTitleLayoutProbeV1"));
    auto attach=reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"MacdowsTitleLayoutAttachV1"));
    check(probe && attach,"menu module");
    auto frame=new Frame;
    app.m_pMainWnd=frame;
    check(frame->Create(nullptr,L"Tree and form",WS_OVERLAPPEDWINDOW,CFrameWnd::rectDefault,
                        nullptr,MAKEINTRESOURCE(101)) && frame->OnCreated(),"split frame");
    auto root=frame->m_hWnd;
    auto split=frame->split.m_hWnd;
    auto tree=static_cast<Tree*>(frame->split.GetPane(0,0));
    auto form=static_cast<Form*>(frame->split.GetPane(0,1));
    auto edit=form->GetDlgItem(713)->m_hWnd;
    auto apply=form->GetDlgItem(711)->m_hWnd;
    auto node=tree->GetTreeCtrl().InsertItem(L"Sample");
    tree->GetTreeCtrl().SelectItem(node);
    SetWindowTextW(edit,L"Example");
    SendMessageW(edit,EM_SETSEL,1,4);
    SendMessageW(apply,BM_CLICK,0,0);
    check(form->actions==1,"stock button notification reaches the form");
    auto original=GetMenu(root);
    AdapterContextV1 ctx{};
    ctx.window=root;
    ctx.adapterId=301;
    ctx.owner=CreateWindowW(L"Static",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    SetPropW(root,RequestProperty,ctx.owner);
    SetPropW(root,PendingShowProperty,ctx.owner);
    for (const auto h : {root,split,tree->m_hWnd,form->m_hWnd,frame->tools.m_hWnd,frame->status.m_hWnd}) {
        char name[160]{};
        GetClassNameA(h,name,160);
        printf("class=%s id=%x style=%lx module=%p\n",name,GetDlgCtrlID(h),GetWindowLongW(h,GWL_STYLE),
               reinterpret_cast<void*>(GetClassLongPtrW(h,GCLP_HMODULE)));
    }
    auto other=CreateWindowW(L"Button",L"Extra",WS_CHILD,0,0,30,20,root,HMENU(819),nullptr,nullptr);
    check(other && probe(&ctx)==ERROR_NOT_SUPPORTED,"unknown sibling excluded");
    DestroyWindow(other);
    const int pane=form->SetDlgCtrlID(822);
    check(probe(&ctx)==ERROR_NOT_SUPPORTED,"unrelated pane excluded");
    form->SetDlgCtrlID(pane);
    auto result=probe(&ctx);
    printf("probe=%lu\n",result);
    check(!result && !attach(&ctx) && !IsWindowVisible(root),"attached before first show");
    RemovePropW(root,PendingShowProperty);
    frame->ShowWindow(SW_SHOWNORMAL);
    frame->RecalcLayout();
    frame->UpdateWindow();
    pump();
    inspect(root,split,original,false);
    SendMessageW(apply,BM_CLICK,0,0);
    check(form->actions==2 && !frame->veto,"same button notification reaches the form");
    select(root,L'v');
    printf("View index=%d callbacks=%d state=%x\n",frame->popup,frame->refresh,GetMenuState(GetSubMenu(original,1),712,MF_BYCOMMAND));
    check(frame->popup==1 && frame->refresh==1,"View mnemonic and original popup index");
    select(root,0);
    check(frame->veto==1 && IsWindow(root),"original close veto");
    frame->ShowControlBar(&frame->tools,FALSE,FALSE);
    frame->ShowControlBar(&frame->tools,TRUE,FALSE);
    frame->split.SetColumnInfo(0,180,80);
    frame->split.RecalcLayout();
    auto ex=GetWindowLongW(root,GWL_EXSTYLE);
    SetWindowLongW(root,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    inspect(root,split,original,true);
    check(tree->GetTreeCtrl().GetSelectedItem()==node && SendMessageW(edit,EM_GETSEL,0,0)==MAKELONG(1,4) &&
          GetParent(apply)==form->m_hWnd && IsWindowVisible(frame->tools.m_hWnd) &&
          IsWindowVisible(frame->status.m_hWnd),"toolbar, status, tree and edit selection survived");
    SetWindowLongW(root,GWL_EXSTYLE,ex);
    check(SendMessageW(root,DetachMessage(),WPARAM(ctx.owner),0)==Acknowledged &&
          GetMenu(root)==original && GetMenuItemCount(original)==2 &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"restore original frame");
    DestroyWindow(ctx.owner);
    frame->DestroyWindow();
    app.m_pMainWnd=nullptr;
    printf("MFC split checks=%u failures=0\n",checks);
}
