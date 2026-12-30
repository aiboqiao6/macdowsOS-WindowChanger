// Real system templates, synthetic values and callbacks. Never connect to a device.
const wchar_t *wiaIds[] = {
    L"6b551957602abd94f2b84275c31e1872c5dd994835212b4e48720fc3ae787229",
    L"57f65f09accef81cbcba2ade7ec11f1c59db48637e0d1d7901fed08fb4f95c7e",
    L"2c19a543a8fe09618a4652dafcc1704d5eec9991784c838d11b41558eb41c52c",
    L"2f382f9476bdd397735fe2037aae1f80195b852522b0281a989e6ce58cd0d7b0",
    L"4cbb8db25a775c84a13548a21009f3cf321942b3426b29aa679bbcd56d6db646",
    L"b17b298ef8520f903f1ea02b7d1fdb673532856b784a8c58d9659405d01d75f5",
    L"942c2419f54d892e6e89f3dfc0f2a7849d5f2f48c83d4e31090aeb6e1587b7e8",
    L"d807d4d2f780e7c6a007ee15febd2fa972b014df6d730ed2e72b6c24a514e398",
    L"1b83654d70cb38c0d3aae886586e081830a7ad5f17cd29ec6370059016c3ee10",
    L"eb2155cd808f90bcaf4112d0382b4d7dc2fb3c5762c64f977606eb13d075181f",
    L"e29a6fca0561be61439d224a2d2578a4a096b329d0d7469cad199e7aac3aa4b5"
};
std::vector<char> wiaBytes[ARRAYSIZE(wiaIds)];
int helpCalls{};
void WiaPaint(HWND h,UINT msg,bool help=false) {
    const auto key=L"Macdows.WindowStyler.Sample.FirstVisiblePaint";
    if (msg==WM_PAINT && IsWindowVisible(h) && !GetPropW(h,key))
        SetPropW(h,key,HANDLE(UINT_PTR(Row(h,false,false,help) ? 2 : 3)));
}
LRESULT CALLBACK WiaSheetProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    WiaPaint(h,msg,true);
    if (msg==WM_SYSCOMMAND && (w&0xfff0)==SC_CONTEXTHELP) { ++helpCalls; return 0; }
    if (msg==WM_CLOSE && finished) {
        Check(!GetMenu(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
              (GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_CONTEXTHELP),"sheet caption and help restored");
        printf("sheet restored failures=%d\n",failures);
        PropSheet_PressButton(h,PSBTN_CANCEL);
        if (IsWindow(h)) DestroyWindow(h);
        return 0;
    }
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(h,WiaSheetProc,1);
    return DefSubclassProc(h,msg,w,l);
}
int CALLBACK WiaSheetStart(HWND h,UINT msg,LPARAM) {
    if (msg==PSCB_INITIALIZED) Check(SetWindowSubclass(h,WiaSheetProc,1,0)!=0,"sheet observer");
    return 0;
}
INT_PTR CALLBACK WiaPage(HWND,UINT msg,WPARAM,LPARAM) { return msg==WM_INITDIALOG; }
INT_PTR CALLBACK WiaForm(HWND h,UINT msg,WPARAM w,LPARAM l) {
    WiaPaint(h,msg);
    if (msg==WM_INITDIALOG) return TRUE;
    if (msg==WM_COMMAND && l && HIWORD(w)==BN_CLICKED) { ++actions; return TRUE; }
    if (msg==WM_CLOSE) {
        if (!finished && GetMenu(h)) { ++veto; return TRUE; }
        bool restored=!GetMenu(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION;
        auto list=GetDlgItem(h,1000);
        Check(restored && (list ? ListView_GetNextItem(list,-1,LVNI_SELECTED)==0 :
            GetWindowTextLengthW(GetDlgItem(h,1033))==6),"restored form content");
        printf("restored form=%s ok=%d failures=%d\n",list?"selector":"text",restored,failures);
        DestroyWindow(h);
        if (list) PostQuitMessage(0);
        return TRUE;
    }
    return FALSE;
}
int WiaDialogs(const wchar_t* dir,const wchar_t* output) {
    FILE *log{};
    if (_wfreopen_s(&log,output,L"w",stdout)) return 3;
    setvbuf(stdout,nullptr,_IONBF,0);
    INITCOMMONCONTROLSEX ic{sizeof(ic),ICC_WIN95_CLASSES|ICC_USEREX_CLASSES};
    if (!InitCommonControlsEx(&ic)) return 7;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    for (unsigned i=0;i<ARRAYSIZE(wiaIds);++i) {
        std::wstring path=std::wstring(dir)+L"/"+wiaIds[i]+L".dlg";
        std::ifstream f(path.c_str(),std::ios::binary|std::ios::ate);
        auto size=f.tellg();
        if (!f || size<64 || size>65536) return 4;
        auto& bytes=wiaBytes[i];
        bytes.resize(size_t(size));
        UCHAR digest[32]{};
        if (!f.seekg(0).read(bytes.data(),size) ||
            BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,reinterpret_cast<PUCHAR>(bytes.data()),
                       ULONG(bytes.size()),digest,32)) return 5;
        wchar_t id[65]{};
        for (unsigned j=0;j<32;++j) swprintf_s(id+2*j,3,L"%02x",unsigned(digest[j]));
        if (wcscmp(id,wiaIds[i])) return 6;
    }
    auto instance=GetModuleHandleW(nullptr);
    auto form=[&](int i,HWND owner) {
        auto h=CreateDialogIndirectParamW(instance,reinterpret_cast<DLGTEMPLATE*>(wiaBytes[i].data()),owner,WiaForm,0);
        if (h) { ShowWindow(h,SW_SHOWNORMAL); UpdateWindow(h); }
        return h;
    };
    HWND main=form(0,nullptr);
    if (!main) return 8;
    HWND list=GetDlgItem(main,1000);
    LVITEMW item{};
    item.mask=LVIF_TEXT;
    wchar_t sample[]=L"Sample";
    item.pszText=sample;
    Check(SendMessageW(list,LVM_INSERTITEMW,0,LPARAM(&item))==0,"list insertion");
    ListView_SetItemState(list,0,LVIS_SELECTED,LVIS_SELECTED);
    for (int id : {1002,1005}) {
        auto field=GetDlgItem(main,id);
        Check((GetWindowLongW(field,GWL_STYLE)&ES_READONLY) && SetWindowTextW(field,sample),"read-only field");
    }
    Check(Row(main,false,false),"selector left");
    PROPSHEETPAGEW pages[ARRAYSIZE(wiaIds)-2]{};
    for (unsigned i=0;i<ARRAYSIZE(pages);++i) {
        auto& p=pages[i];
        p.dwSize=sizeof(p);
        p.dwFlags=PSP_DLGINDIRECT;
        p.hInstance=instance;
        p.pResource=reinterpret_cast<DLGTEMPLATE*>(wiaBytes[i+2].data());
        p.pfnDlgProc=WiaPage;
    }
    PROPSHEETHEADERW hdr{};
    hdr.dwSize=sizeof(hdr);
    hdr.hwndParent=main;
    hdr.dwFlags=PSH_MODELESS|PSH_PROPSHEETPAGE|PSH_USECALLBACK;
    hdr.pszCaption=L"Device properties";
    hdr.nPages=ARRAYSIZE(pages);
    hdr.ppsp=pages;
    hdr.pfnCallback=WiaSheetStart;
    auto sheet=HWND(PropertySheetW(&hdr));
    if (!IsWindow(sheet)) return 9;
    UpdateWindow(sheet);
    auto menu=GetMenu(sheet);
    for (unsigned i=0;i<ARRAYSIZE(pages);++i) {
        Check(PropSheet_SetCurSel(sheet,nullptr,i),"select page");
        HWND child=PropSheet_GetCurrentPageHwnd(sheet);
        SendMessageW(sheet,WM_THEMECHANGED,0,0);
        Check(child && IsWindowVisible(child) && GetParent(child)==sheet && !GetMenu(child) &&
            !GetPropW(child,L"Macdows.WindowStyler.Adapter.v1") && GetWindow(child,GW_CHILD) &&
            TabCtrl_GetCurSel(PropSheet_GetTabControl(sheet))==int(i) &&
            Row(sheet,false,false,true) && GetMenu(sheet)==menu,"page, controls and single parent title");
    }
    printf("pages=%u sheet=%d selector=%d failures=%d\n",unsigned(ARRAYSIZE(pages)),Row(sheet,false,false,true),Row(main,false,false),failures);
    if (menu) { Select(sheet,0xefa4); SendMessageW(sheet,WM_COMMAND,0xefa4,0); }
    printf("help=%d items=%d\n",helpCalls,GetMenuItemCount(menu));
    Check(helpCalls==1,"sheet help dispatch");
    HWND text=form(1,main);
    if (!text) return 10;
    SetDlgItemTextW(text,1033,sample);
    for (auto h : {main,text}) {
        auto ex=GetWindowLongW(h,GWL_EXSTYLE);
        SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
        SendMessageW(h,WM_THEMECHANGED,0,0);
        Check(Row(h,false,true),"mirror and theme");
        SetWindowLongW(h,GWL_EXSTYLE,ex);
        SendMessageW(GetDlgItem(h,IDOK),BM_CLICK,0,0);
        if (GetMenu(h)) { Select(h,0xefa0); SendMessageW(h,WM_COMMAND,0xefa0,0); }
    }
    Check(actions==2 && veto==2 && Row(main,false,false) && Row(text,false,false),"body buttons and close veto");
    printf("text=%d actions=%d veto=%d failures=%d\n",Row(text,false,false),actions,veto,failures);
    finished=true;
    MSG msg{};
    while (GetMessageW(&msg,nullptr,0,0)>0) {
        if (!IsDialogMessageW(main,&msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    return failures?1:0;
}
