// Only open the stock file wizard and pooling editor. No provider, Next,
// Finish, property submission or data source selection is involved.
bool advancedSeen{}, poolSeen{};
const UINT inspectFilePage = RegisterWindowMessageW(L"WindowChanger.Test.OdbcFilePage.v1");

LRESULT CALLBACK VisitFilePage(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
    if (msg != inspectFilePage) return DefSubclassProc(h,msg,w,l);
    RemoveWindowSubclass(h,VisitFilePage,id);
    const auto page = PropSheet_GetCurrentPageHwnd(h);
    const auto advanced = GetDlgItem(page,1572), drivers = GetDlgItem(page,1855);
    const auto bar = GetMenu(h);
    printf("driver page=%d advanced=%d list=%d\n", !!page, IsWindowEnabled(advanced), !!drivers);
    fflush(stdout);
    if (drivers && IsWindowVisible(advanced) && IsWindowEnabled(advanced))
        SendMessageW(advanced,BM_CLICK,0,0);
    Check(advancedSeen && IsWindowEnabled(h) && GetMenu(h)==bar &&
          PropSheet_GetCurrentPageHwnd(h)==page && GetDlgItem(page,1855)==drivers,
          "file wizard page restored after advanced settings");
    PostMessageW(h,WM_CLOSE,0,0);
    return 0;
}

bool InspectOdbcDetail(HWND h) {
    auto owner = GetWindow(h,GW_OWNER);
    if (!databaseSheet || !owner || IsWindowEnabled(owner) ||
        (owner!=databaseSheet && owner!=fileWizard)) return false;
    auto page = GetDlgItem(h,12320) ? PropSheet_GetCurrentPageHwnd(h) : nullptr;
    if (page && GetDlgItem(page,1855) && GetDlgItem(page,1572)) {
        fileWizard=h;
        Inspect(h,"file-wizard");
        if (inspectFilePage && SetWindowSubclass(h,VisitFilePage,1,0) &&
            PostMessageW(h,inspectFilePage,0,0)) return true;
        Check(false,"schedule file wizard visit");
    }
    auto edit = GetDlgItem(h,1666);
    if (!edit) edit = GetDlgItem(h,8811);
    if (!edit) return false;
    const bool advanced = GetDlgCtrlID(edit)==1666;
    const auto bar = GetMenu(h);
    const auto cancel = GetDlgItem(h,IDCANCEL);
    Inspect(h,advanced ? "advanced-file" : "pool-editor");
    SendMessageW(h,WM_THEMECHANGED,0,0);
    Check(GetMenu(h)==bar && bar!=GetMenu(owner) && IsWindowVisible(edit) &&
          GetDlgItem(h,GetDlgCtrlID(edit))==edit && IsWindowEnabled(cancel) &&
          GetDlgItem(h,IDCANCEL)==cancel && IsWindowEnabled(h), "editor and cancel after theme");
    if (advanced) advancedSeen = owner==fileWizard;
    else poolSeen = owner==databaseSheet;
    fflush(stdout);
    if (!SetTimer(h,reinterpret_cast<UINT_PTR>(CancelNotice),400,CancelNotice))
        PostMessageW(h,WM_CLOSE,0,0);
    return true;
}

void CheckOdbcDetails(HWND h) {
    databaseSheet=h;
    const auto bar=GetMenu(h);
    const auto tab=PropSheet_GetTabControl(h);
    if (!tab || TabCtrl_GetItemCount(tab)!=7) {
        Check(false,"driver manager pages");
        return;
    }
    Check(PropSheet_SetCurSel(h,nullptr,1)!=FALSE,"system page");
    auto page=PropSheet_GetCurrentPageHwnd(h);
    const auto style=GetWindowLongW(page,GWL_STYLE);
    printf("system page style=%08lx parent=%d list=%d menu=%d\n",DWORD(style),GetParent(page)==h,
           !!GetDlgItem(page,1872),!!GetMenu(page));
    Check((style & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) == WS_CHILD && GetParent(page)==h && GetDlgItem(page,1872) &&
          GetDlgItem(page,1840) && GetDlgItem(page,1870) && GetDlgItem(page,1881) &&
          !GetMenu(page) && GetMenu(h)==bar,"system DSN list is an embedded page");
    Check(PropSheet_SetCurSel(h,nullptr,2)!=FALSE,"file page");
    page=PropSheet_GetCurrentPageHwnd(h);
    auto add=GetDlgItem(page,1852);
    if (GetDlgItem(page,1884) && GetDlgItem(page,1887) && IsWindowEnabled(add) && IsWindowVisible(add))
        SendMessageW(add,BM_CLICK,0,0);
    Check(fileWizard && !IsWindow(fileWizard) && advancedSeen && IsWindowEnabled(h),"file wizard cancelled");
    fileWizard=nullptr;
    Check(PropSheet_SetCurSel(h,nullptr,5)!=FALSE,"pooling page");
    page=PropSheet_GetCurrentPageHwnd(h);
    auto list=GetDlgItem(page,1440);
    printf("pool list=%d enabled=%d rows=%d\n",!!list,IsWindowEnabled(list),list ? ListView_GetItemCount(list) : 0);
    fflush(stdout);
    if (list && GetDlgItem(page,1443) && IsWindowVisible(list) && IsWindowEnabled(list) && ListView_GetItemCount(list)>0) {
        ListView_SetItemState(list,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
        NMITEMACTIVATE activate{};
        activate.hdr={list,1440,NM_DBLCLK};
        activate.iItem=0;
        SendMessageW(page,WM_NOTIFY,1440,LPARAM(&activate));
    }
    Check(poolSeen && IsWindowEnabled(h) && GetMenu(h)==bar && PropSheet_GetCurrentPageHwnd(h)==page &&
          IsWindowEnabled(GetDlgItem(h,IDCANCEL)), "pool editor cancelled and sheet preserved");
    printf("advanced=%d pool=%d\n",advancedSeen,poolSeen);
}
