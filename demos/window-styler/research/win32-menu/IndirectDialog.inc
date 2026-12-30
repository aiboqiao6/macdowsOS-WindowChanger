// Compiled only in a fixture built against WTL. All child positions here
// are dialog units in the application's own in-memory template.
class IndirectForm : public WTL::CIndirectDialogImpl<IndirectForm> {
public:
    bool extended{}, explicitCaption{}, custom{}, help{};
    int actions{}, vetoes{};
    bool startup{};
    void DoInitTemplate() {
        DWORD style = WS_POPUP | WS_BORDER | WS_SYSMENU;
        if (explicitCaption) style |= WS_CAPTION;
        if (help) style |= DS_CENTER;
        m_Template.Create(extended, L"Indirect form", 0,0,230,90,style,
                          help ? WS_EX_CONTEXTHELP : 0,help ? L"Segoe UI" : nullptr,9);
    }
    BEGIN_CONTROLS_MAP()
        CONTROL_EDITTEXT(72, 10,10,190,14,ES_AUTOHSCROLL,0)
        CONTROL_DEFPUSHBUTTON(L"Apply",IDOK,10,40,65,16,0,0)
        CONTROL_PUSHBUTTON(L"Cancel",IDCANCEL,90,40,65,16,custom ? BS_OWNERDRAW : 0,0)
    END_CONTROLS_MAP()
    BEGIN_MSG_MAP(IndirectForm)
        MESSAGE_HANDLER(WM_PAINT, OnPaint)
        MESSAGE_HANDLER(WM_CLOSE, OnClose)
        COMMAND_ID_HANDLER(IDOK, OnApply)
    END_MSG_MAP()
    LRESULT OnPaint(UINT, WPARAM, LPARAM, BOOL& handled) {
        handled=FALSE;
        if (startup && IsWindowVisible() && !::GetPropW(m_hWnd,SamplePaintStateProperty)) {
            auto bar=::GetMenu(m_hWnd);
            RECT lamp{},caption{};
            bool ready=::GetPropW(m_hWnd,InlineProperty) && !(GetStyle()&WS_DLGFRAME) &&
                GetMenuItemCount(bar)==(help ? 5 : 4) && GetMenuItemID(bar,0)==0xefa0 &&
                GetMenuItemID(bar,1)==0xefa1 && GetMenuItemID(bar,2)==0xefa2 &&
                (GetMenuState(bar,1,MF_BYPOSITION)&MFS_DISABLED) &&
                (GetMenuState(bar,2,MF_BYPOSITION)&MFS_DISABLED) &&
                GetMenuItemID(bar,3)==0xefa3 && (!help || GetMenuItemID(bar,4)==0xefa4) &&
                GetMenuItemRect(m_hWnd,bar,0,&lamp) && GetMenuItemRect(m_hWnd,bar,3,&caption) &&
                lamp.right<=caption.left && GetDlgItem(IDOK) && GetDlgItem(72);
            ::SetPropW(m_hWnd,SamplePaintStateProperty,HANDLE(UINT_PTR(ready ? 2 : 3)));
        }
        return 0;
    }
    LRESULT OnClose(UINT, WPARAM, LPARAM, BOOL&) {
        if (!startup) ++vetoes;
        else if (extended) EndDialog(IDCANCEL);
        else DestroyWindow();
        return 0;
    }
    LRESULT OnApply(WORD, WORD, HWND, BOOL&) { ++actions; return 0; }
};
// The external controller must discover both handles without an explicit request.
int IndirectStartup() {
    if (FAILED(_Module.Init(nullptr,GetModuleHandleW(nullptr)))) return 73;
    IndirectForm main, child;
    main.startup=main.explicitCaption=true;
    child.startup=child.explicitCaption=child.extended=child.help=true;
    if (!main.Create(nullptr)) return 74;
    main.ShowWindow(SW_SHOWNORMAL);
    main.UpdateWindow();
    if (child.DoModal(main.m_hWnd)!=IDCANCEL) return 75;
    MSG msg{};
    while (main.IsWindow() && GetMessageW(&msg,nullptr,0,0)>0) {
        if (!main.IsDialogMessage(&msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    _Module.Term();
    return 0;
}
int IndirectForms(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    if (FAILED(_Module.Init(nullptr,GetModuleHandleW(nullptr)))) return 71;
    for (int kind=0; kind<5; ++kind) {
        IndirectForm form;
        form.extended=kind>=2;
        form.explicitCaption=kind!=0;
        form.custom=kind==3;
        form.help=kind==4;
        const auto parent=form.extended ? owner : nullptr;
        auto root=form.Create(parent);
        if (!root) return 72;
        AdapterContextV1 ctx{};
        ctx.adapterId=301;
        ctx.window=root;
        ctx.owner=owner;
        SetPropW(root,RequestProperty,owner);
        SetPropW(root,PendingShowProperty,owner);
        const DWORD style=GetWindowLongW(root,GWL_STYLE);
        auto result=probe(&ctx);
        printf("template=%d style=%08lx ex=%08lx probe=%lu\n",kind,style,DWORD(GetWindowLongW(root,GWL_EXSTYLE)),result);
        Check(GetWindow(root,GW_OWNER)==parent && GetDlgItem(root,72) && !GetMenu(root),"template ready, original menu absent");
        if ((style&WS_CAPTION)!=WS_CAPTION || form.custom) {
            Check(result==ERROR_NOT_SUPPORTED && !GetPropW(root,InlineProperty),"leave undecorated or owner-drawn form alone");
            form.DestroyWindow();
            continue;
        }
        Check(!result && !attach(&ctx) && !IsWindowVisible(root),"attach before WTL show");
        if (!GetPropW(root,InlineProperty)) { form.DestroyWindow(); continue; }
        RemovePropW(root,PendingShowProperty);
        form.startup=true;
        form.ShowWindow(SW_SHOWNORMAL);
        form.UpdateWindow();
        form.startup=false;
        Check(RemovePropW(root,SamplePaintStateProperty)==HANDLE(2),"WTL first paint with disabled pair");
        auto edit=GetDlgItem(root,72), apply=GetDlgItem(root,IDOK);
        SetWindowTextW(edit,L"Example");
        SendMessageW(edit,EM_SETSEL,1,4);
        Check(!(GetWindowLongW(root,GWL_STYLE)&WS_DLGFRAME) && (form.help ? HelpRow(root,false,true) : GetMenuItemCount(GetMenu(root))==4) &&
              PaintedLamps(root,{redDot,RGB(150,150,150),RGB(150,150,150)}),"one active red lamp, original title retired");
        SendMessageW(apply,BM_CLICK,0,0);
        KeyboardLamp(root,0);
        Check(form.actions==1 && form.vetoes==1 && IsWindow(root),"independent action and close veto");
        SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
        SendMessageW(root,WM_THEMECHANGED,0,0);
        RECT red{},title{};
        Check(GetMenuItemRect(root,GetMenu(root),form.help ? 4 : 3,&red) &&
              GetMenuItemRect(root,GetMenu(root),form.help ? 1 : 0,&title) && (!form.help || HelpRow(root,true,true)) &&
              red.right<=title.left && GetDlgItem(root,IDOK)==apply && GetDlgItem(root,72)==edit &&
              SendMessageW(edit,EM_GETSEL,0,0)==MAKELRESULT(1,4),"mirror title and retain edit selection");
        Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root) &&
              (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION && IsWindowEnabled(apply),
              "return title and controls");
        form.DestroyWindow();
    }
    _Module.Term();
    printf("WTL indirect checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
