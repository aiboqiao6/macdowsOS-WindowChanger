// Replay an inert, validated outer resource on an inactive desktop.
// All callbacks and child pages belong to this fixture, never the installer.
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#pragma comment(lib,"shell32.lib")
#include <bcrypt.h>
#pragma comment(lib,"bcrypt.lib")
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#include <cwchar>
#include <cstdio>
#include <fstream>
#include <vector>

namespace {
int failures{}, next{}, back{}, cancelled{}, veto{}, mixed{};
HWND page{};
int optionActions{};
int commandLinks{};
bool linkNotice{}, richNotice{}, messageMode{}, selectionMode{}, scrollMode{}, fieldMode{}, statusMode{}, finished{}, registeredMode{}, outputMode{}, dualReport{};

void Check(bool result, const char *what) {
    if (!result) { printf("FAIL %s\n",what); ++failures; }
}
bool helpInspector{}, framedText{}, linkedReport{}, bitmapStatus{}, queryTabs{}, emptyZoom{};
HWND picture{};
bool RegisterStatusClasses() {
    // The source program is not loaded. Only its class contracts are
    // reproduced; the picture remains a passive native child.
    WNDCLASSW cls{};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpfnWndProc=DefDlgProcW;
    cls.cbWndExtra=DLGWINDOWEXTRA;
    cls.hbrBackground=GetSysColorBrush(COLOR_BTNFACE);
    cls.lpszClassName=L"IConnMgr Class";
    if (!RegisterClassW(&cls)) return false;
    cls.lpfnWndProc=DefWindowProcW;
    cls.cbWndExtra=0;
    cls.lpszClassName=L"IConnMgr Bitmap Class";
    return RegisterClassW(&cls)!=0;
}
int inspectorHelpCalls{};
HMENU sourceMenu{}, reportPopup{};
UINT reportCommand{};
int reportCalls{};
bool deferredEditor{};
std::vector<HMENU> reportMenus;
bool SameReportMenus(HMENU bar,int offset) {
    if (!bar || GetMenuItemCount(bar)!=int(reportMenus.size())+offset) return false;
    for (auto menu : reportMenus) if (GetSubMenu(bar,offset++)!=menu) return false;
    return true;
}
bool Row(HWND h, bool minimize, bool mirror, bool help=false) {
    help |= helpInspector;
    auto menu=GetMenu(h);
    const bool full=registeredMode || queryTabs || (emptyZoom && minimize) || (statusMode && (GetWindowLongW(h,GWL_STYLE)&WS_MAXIMIZEBOX));
    minimize |= queryTabs || (statusMode && (GetWindowLongW(h,GWL_STYLE)&WS_MINIMIZEBOX));
    int last=full ? 3 : (minimize || outputMode || emptyZoom) ? 2 : 1;
    const int redIndex=mirror ? last+int(help) : 0;
    const int titleIndex=mirror ? int(help) : last;
    RECT red{}, label{}, client{};
    if (!GetClientRect(h,&client)) return false;
    MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&client),2);
    // A mirrored vertical scroll bar moves the client edge, not the menu.
    MENUBARINFO bar{sizeof(bar)};
    if (!GetMenuBarInfo(h,OBJID_MENU,0,&bar) || bar.hMenu!=menu) return false;
    TITLEBARINFOEX info{sizeof(info)};
    SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&info));
    constexpr DWORD hidden=STATE_SYSTEM_UNAVAILABLE|STATE_SYSTEM_INVISIBLE;
    return GetMenuItemCount(menu)==last+1+int(help)+int(reportMenus.size()) &&
        (!sourceMenu || (SameReportMenus(menu,last+1) && GetMenuItemID(reportPopup,0)==reportCommand)) &&
        (!help || GetMenuItemID(menu,mirror ? 0 : last+1)==0xefa4) &&
        GetMenuItemID(menu,redIndex)==0xefa0 &&
        (!minimize || GetMenuItemID(menu,mirror ? last-1 : 1)==0xefa1) &&
        (!(full || outputMode || emptyZoom) || (GetMenuItemID(menu,mirror ? 1 : last-1)==0xefa2 && (info.rgstate[3]&hidden)==hidden)) && GetMenuItemID(menu,titleIndex)==0xefa3 &&
        GetMenuItemRect(h,menu,redIndex,&red) && GetMenuItemRect(h,menu,titleIndex,&label) &&
        // USER32 reserves a menu-font margin on a mirrored row before
        // a second business row. The lamp must still be its first item.
        red.left>=bar.rcBar.left && red.left-bar.rcBar.left<=
            (sourceMenu && mirror ? GetSystemMetricsForDpi(SM_CXMENUSIZE,GetDpiForWindow(h))/2 : 1) &&
        red.left<red.right &&
        red.right<=label.left && red.top==label.top && red.bottom<=client.top &&
        (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_BORDER &&
        (info.rgstate[2]&hidden)==hidden && (info.rgstate[5]&hidden)==hidden;
}
void Select(HWND h, UINT id) {
    SendMessageW(h,WM_ENTERMENULOOP,0,0);
    SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(id,MF_MOUSESELECT),LPARAM(GetMenu(h)));
    SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
    SendMessageW(h,WM_EXITMENULOOP,0,0);
}
void Exercise(HWND h) {
    const auto menu=GetMenu(h);
    const auto action=GetDlgItem(h,IDOK), cancel=GetDlgItem(h,IDCANCEL), previous=GetDlgItem(h,3);
    if (!menu || !action || !cancel || !previous) { Check(false,"wizard not attached"); return; }
    Check(Row(h,true,false),"red and yellow before page change");
    Select(h,0xefa0);
    SendMessageW(action,BM_CLICK,0,0);
    Check(next==1 && !IsWindowEnabled(cancel) && (GetMenuState(menu,0,MF_BYPOSITION)&MFS_DISABLED) &&
          page && IsWindowVisible(page) && !GetMenu(page),"new page denies close");
    SendMessageW(previous,BM_CLICK,0,0);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    Check(back==1 && !page && IsWindowEnabled(cancel) && !(GetMenuState(menu,0,MF_BYPOSITION)&MFS_DISABLED) &&
          veto==0 && cancelled==0,"expired close after Back");
    SendMessageW(cancel,BM_CLICK,0,0);
    Check(cancelled==1,"original cancel");
    Select(h,0xefa1);
    SendMessageW(h,WM_COMMAND,0xefa1,0);
    Check(IsIconic(h),"minimize");
    ShowWindow(h,SW_RESTORE);
    SetWindowLongW(h,GWL_STYLE,(GetWindowLongW(h,GWL_STYLE)|WS_CAPTION)&~WS_MINIMIZEBOX);
    Check(Row(h,false,false),"temporarily remove yellow");
    SetWindowLongW(h,GWL_STYLE,GetWindowLongW(h,GWL_STYLE)|WS_MINIMIZEBOX);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    const auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    Check(Row(h,true,true),"physical left after mirror");
    Select(h,0xefa0);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    SetWindowLongW(h,GWL_EXSTYLE,ex);
    Check(veto==1 && Row(h,true,false) && GetDlgItem(h,IDOK)==action && GetDlgItem(h,IDCANCEL)==cancel &&
          GetDlgItem(h,3)==previous && mixed==0,"red veto, original controls and frame");
    printf("next=%d back=%d cancel=%d veto=%d mixed=%d failures=%d\n",next,back,cancelled,veto,mixed,failures);
    fflush(stdout);
    finished=true;
}
INT_PTR CALLBACK Content(HWND,UINT,WPARAM,LPARAM) { return FALSE; }
int pageChanges{}, actions{};
HWND tab{}, choices{};
bool sizingTabs{}, minProgress{}, stripProgress{}, linkedProgress{}, imagingMode{}, progressMode{}, noticeMode{}, detailsMode{}, choiceMode{}, emptyMode{}, earlyAction{}, emptyMin{}, filtersMode{};
HWND imagingPreview{}, imagingText{}, imagingList{}, imagingRadio{}, imagingCombo{};
bool ImagingIntact(HWND h) {
    return GetDlgItem(h,IDCANCEL)==choices && IsWindowEnabled(choices) &&
        imagingText && GetParent(imagingText)==h &&
        (!imagingPreview || (GetParent(imagingPreview)==h && IsWindowVisible(imagingPreview))) &&
        (!imagingList || !IsWindowVisible(imagingList)) &&
        (!imagingRadio || SendMessageW(imagingRadio,BM_GETCHECK,0,0)==BST_CHECKED) &&
        (!imagingCombo || SendMessageW(imagingCombo,CB_GETCURSEL,0,0)==1);
}
void ExerciseImaging(HWND h) {
    const auto menu=GetMenu(h);
    choices=GetDlgItem(h,IDCANCEL);
    imagingText=FindWindowExW(h,nullptr,L"WiaTextControl",nullptr);
    imagingPreview=FindWindowExW(h,nullptr,L"WiaPreviewControlFrame",nullptr);
    imagingList=FindWindowExW(h,nullptr,WC_LISTVIEWW,nullptr);
    imagingRadio=GetDlgItem(h,213);
    imagingCombo=FindWindowExW(h,nullptr,L"ComboBox",nullptr);
    const bool sizing=!!(GetWindowLongW(h,GWL_STYLE)&WS_THICKFRAME);
    Check(choices && imagingText && (sizing==!!imagingPreview) && Row(h,false,false),"imaging title");
    if (!menu || !choices) { finished=true; return; }
    if (imagingList) {
        Check(IsWindowVisible(imagingList) && !IsWindowVisible(imagingPreview),"initial list and hidden preview");
        ShowWindow(imagingList,SW_HIDE);
        ShowWindow(imagingPreview,SW_SHOWNOACTIVATE);
    }
    // An initially focused auto-radio may already have notified its owner.
    const int initial=actions;
    if (imagingRadio) SendMessageW(imagingRadio,BM_CLICK,0,0);
    Check(actions==initial+int(!!imagingRadio),"radio selection sent once");
    if (imagingCombo) {
        SendMessageW(imagingCombo,CB_ADDSTRING,0,LPARAM(L"A"));
        SendMessageW(imagingCombo,CB_ADDSTRING,0,LPARAM(L"B"));
        SendMessageW(imagingCombo,CB_SETCURSEL,1,0);
        SendMessageW(h,WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(imagingCombo),CBN_SELCHANGE),LPARAM(imagingCombo));
    }
    SetWindowTextW(h,L"Updated");
    const auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    Check(Row(h,false,true) && GetMenu(h)==menu && ImagingIntact(h),"imaging state after mirror and theme");
    SetWindowLongW(h,GWL_EXSTYLE,ex);
    for (auto button=FindWindowExW(h,nullptr,L"Button",nullptr); button;
         button=FindWindowExW(h,button,L"Button",nullptr))
        if ((GetWindowLongW(button,GWL_STYLE)&BS_TYPEMASK)<=BS_DEFPUSHBUTTON)
            SendMessageW(button,BM_CLICK,0,0);
    Select(h,0xefa0);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    Check(actions-initial==(imagingList ? 2 : sizing ? 4 : 3) && veto==1 && !mixed &&
          Row(h,false,false) && ImagingIntact(h) && sizing==!!(GetWindowLongW(h,GWL_STYLE)&WS_THICKFRAME),
          "business clicks, red veto and sizing policy");
    printf("preview=%d list=%d radio=%d combo=%d initial=%d actions=%d veto=%d mixed=%d failures=%d\n",
           !!imagingPreview,!!imagingList,!!imagingRadio,!!imagingCombo,initial,actions-initial,veto,mixed,failures);
    fflush(stdout);
    finished=true;
}
bool ProgressIntact(HWND h) {
    return choices && GetDlgItem(h,stripProgress ? 708 : IDCANCEL)==choices && IsWindowEnabled(choices) &&
        (stripProgress || FindWindowExW(h,nullptr,ANIMATE_CLASSW,nullptr)) &&
        (!linkedProgress || (IsWindowEnabled(GetDlgItem(h,3646)) && IsWindowVisible(GetDlgItem(h,3646)) &&
            GetDlgItem(h,1024) && GetDlgItem(h,3647))) &&
        SendMessageW(FindWindowExW(h,nullptr,PROGRESS_CLASSW,nullptr),PBM_GETPOS,0,0)==73;
}
void ExerciseProgress(HWND h, const std::vector<char>& bare) {
    const auto menu=GetMenu(h);
    auto bar=FindWindowExW(h,nullptr,PROGRESS_CLASSW,nullptr);
    choices=GetDlgItem(h,stripProgress ? 708 : IDCANCEL);
    Check(choices && bar && Row(h,minProgress,false),"progress title and cancel");
    if (!menu || !bar || !choices) { finished=true; return; }
    SendMessageW(bar,PBM_SETPOS,24,0);
    if (!minProgress) {
        auto child=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),
            reinterpret_cast<const DLGTEMPLATE*>(bare.data()),h,Content,0);
        if (child) {
            ShowWindow(child,SW_SHOWNOACTIVATE);
            UpdateWindow(child);
            Check(!GetMenu(child) && !(GetWindowLongW(child,GWL_STYLE)&WS_CAPTION) &&
                  GetDlgItem(child,IDCANCEL) && GetMenu(h)==menu,"captionless companion stays bare");
            DestroyWindow(child);
        } else Check(false,"create companion");
    }
    SetWindowTextW(FindWindowExW(h,nullptr,L"Static",nullptr),L"Processing");
    SendMessageW(bar,PBM_SETPOS,73,0);
    const auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    Check(Row(h,minProgress,true) && GetMenu(h)==menu && ProgressIntact(h),"progress after mirror and theme");
    SetWindowLongW(h,GWL_EXSTYLE,ex);
    SendMessageW(choices,BM_CLICK,0,0);
    if (linkedProgress) {
        SendMessageW(GetDlgItem(h,1024),BM_CLICK,0,0);
        SendMessageW(GetDlgItem(h,3647),BM_CLICK,0,0);
    }
    Select(h,0xefa0);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    Check(actions==(linkedProgress ? 3 : 1) && veto==1 && !mixed && Row(h,minProgress,false),"actions separate from red veto");
    printf("progress=%lld actions=%d veto=%d mixed=%d failures=%d\n",
           static_cast<long long>(SendMessageW(bar,PBM_GETPOS,0,0)),actions,veto,mixed,failures);
    fflush(stdout);
    finished=true;
}
HWND AddBodyAction(HWND h) {
    return CreateWindowW(L"BUTTON",L"Action",WS_CHILD|WS_VISIBLE|WS_TABSTOP,
                         8,8,100,28,h,HMENU(73),GetModuleHandleW(nullptr),nullptr);
}

void ExerciseEmpty(HWND h) {
    const auto menu=GetMenu(h);
    printf("style=%08lx ex=%08lx extra=%lu proc=%d min=%d\n",GetWindowLongW(h,GWL_STYLE),
           GetWindowLongW(h,GWL_EXSTYLE),GetClassLongW(h,GCL_CBWNDEXTRA),
           !!GetWindowLongPtrW(h,DWLP_DLGPROC),emptyMin);
    Check((earlyAction ? choices && GetWindow(h,GW_CHILD)==choices : !GetWindow(h,GW_CHILD)) &&
          Row(h,emptyMin,false),"initial dialog left edge");
    if (!menu) { finished=true; return; }
    const auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    for (int i=0;i<2;++i) {
        if (!earlyAction || i) choices=AddBodyAction(h);
        SetWindowTextW(h,i ? L"Updated" : L"Ready");
        SetWindowLongW(h,GWL_EXSTYLE,i ? ex : ex|WS_EX_LAYOUTRTL);
        SendMessageW(h,WM_THEMECHANGED,0,0);
        Check(choices && IsWindowEnabled(choices) && Row(h,emptyMin,!i) && GetMenu(h)==menu,"body and theme");
        SendMessageW(choices,BM_CLICK,0,0);
        if (!i) DestroyWindow(choices);
    }
    if (emptyZoom) {
        Select(h,0xefa2);
        SendMessageW(h,WM_COMMAND,0xefa2,0);
        Check(IsZoomed(h) && Row(h,emptyMin,false),"maximize rebuilt body");
        Select(h,0xefa2);
        SendMessageW(h,WM_COMMAND,0xefa2,0);
        Check(!IsZoomed(h) && GetDlgItem(h,73)==choices,"restore rebuilt body");
    }
    if (emptyMin) {
        Select(h,0xefa1);
        SendMessageW(h,WM_COMMAND,0xefa1,0);
        Check(IsIconic(h),"minimize with rebuilt client");
        ShowWindow(h,SW_RESTORE);
        Check(!IsIconic(h) && GetMenu(h)==menu && Row(h,true,false),"restore with original row");
    }
    Select(h,0xefa0);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    Check(actions==2 && veto==1 && !mixed && Row(h,emptyMin,false),"rebuilt command and close veto");
    printf("actions=%d veto=%d mixed=%d failures=%d\n",actions,veto,mixed,failures);
    fflush(stdout);
    finished=true;
}
bool RegisterTemplate(std::vector<char>& bytes) {
    // Pin the audited resource before asking USER32 to instantiate any classes.
    constexpr UCHAR expected[]={0xb3,0x14,0xfd,0x5e,0xca,0x96,0xe2,0x69,0x7d,0xbb,0x4f,0x23,0x80,0x11,0xe0,0xb8,
                                0x46,0x57,0xdb,0xd0,0x87,0xbc,0x6e,0x8f,0x3a,0x16,0xb7,0x0d,0xcc,0x0f,0x81,0xf3};
    UCHAR digest[32]{};
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,reinterpret_cast<PUCHAR>(bytes.data()),
                   ULONG(bytes.size()),digest,sizeof(digest)) || memcmp(expected,digest,sizeof(expected))) return false;
    constexpr wchar_t name[]=L"TestFormMain";
    memcpy(bytes.data()+28,name,sizeof(name));
    WNDCLASSW cls{};
    cls.lpfnWndProc=DefDlgProcW;
    cls.cbWndExtra=DLGWINDOWEXTRA;
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.hbrBackground=GetSysColorBrush(COLOR_BTNFACE);
    cls.lpszClassName=name;
    return RegisterClassW(&cls)!=0;
}
void ExerciseRegistered(HWND h) {
    printf("style=%lx ex=%lx extra=%lu proc=%d\n",GetWindowLongW(h,GWL_STYLE),GetWindowLongW(h,GWL_EXSTYLE),
           GetClassLongW(h,GCL_CBWNDEXTRA),!!GetWindowLongPtrW(h,DWLP_DLGPROC));
    Check(choices && Row(h,true,false),"registered frame");
    if (!choices || !GetMenu(h)) { finished=true; return; }
    SendMessageW(choices,CB_ADDSTRING,0,LPARAM(L"Selection"));
    SendMessageW(choices,CB_ADDSTRING,0,LPARAM(L"Other"));
    auto change=[&](int index) {
        SendMessageW(choices,CB_SETCURSEL,index,0);
        SendMessageW(h,WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(choices),CBN_SELCHANGE),LPARAM(choices));
        Check(bool(GetMenuState(GetMenu(h),2,MF_BYPOSITION)&MFS_DISABLED)==(index==1),"combo maximize policy");
    };
    Select(h,0xefa2);
    change(1);
    change(0);
    SendMessageW(h,WM_COMMAND,0xefa2,0);
    Check(!IsZoomed(h),"combo revoked pending maximize");
    for (HWND b=nullptr; (b=FindWindowExW(h,b,L"Button",nullptr))!=nullptr;)
        if ((GetWindowLongW(b,GWL_STYLE)&BS_TYPEMASK)<=BS_DEFPUSHBUTTON) SendMessageW(b,BM_CLICK,0,0);
    Check(actions==6,"original push buttons");
    auto press=[&](UINT id){ Select(h,id); SendMessageW(h,WM_COMMAND,id,0); };
    press(0xefa2);
    Check(IsZoomed(h),"maximize");
    press(0xefa2);
    Check(!IsZoomed(h),"restore");
    auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    Check(Row(h,true,true),"mirror and theme");
    press(0xefa0);
    SetWindowLongW(h,GWL_EXSTYLE,ex);
    Check(veto==1 && !mixed && Row(h,true,false),"close veto and frame");
    printf("actions=%d veto=%d mixed=%d failures=%d\n",actions,veto,mixed,failures);
    finished=true;
}
std::vector<HWND> fields, toggles, commands;
struct InactiveAction { HWND window; bool enabled; };
std::vector<InactiveAction> inactiveActions;
HWND detailList{}, detailTree{};
HTREEITEM readyNode{}, busyNode{};
int treeChanges{};
int listChanges{}, rangeChanges{}, checkChanges{};
HWND virtualList{};
bool listPolicyMode{};
bool DetailsIntact(HWND h) {
    if (detailTree && (GetParent(detailTree)!=h || TreeView_GetSelection(detailTree)!=readyNode ||
                       TreeView_GetCount(detailTree)!=2)) return false;
    if (detailList && (GetParent(detailList)!=h || ListView_GetSelectedCount(detailList)!=1)) return false;
    for (auto item: fields)
        if (GetParent(item)!=h || GetWindowTextLengthW(item)!=6) return false;
    for (auto item: toggles)
        if (GetParent(item)!=h || SendMessageW(item,BM_GETCHECK,0,0)!=BST_CHECKED) return false;
    for (auto item: commands)
        if (GetParent(item)!=h || !IsWindowEnabled(item)) return false;
    for (auto item: inactiveActions)
        if (GetParent(item.window)!=h || IsWindowVisible(item.window) ||
            bool(IsWindowEnabled(item.window))!=item.enabled) return false;
    return !commands.empty();
}
void ExerciseDetails(HWND h) {
    const auto menu=GetMenu(h);
    printf("style=%08lx ex=%08lx\n",GetWindowLongW(h,GWL_STYLE),GetWindowLongW(h,GWL_EXSTYLE));
    Check(Row(h,false,false),"details red at left");
    detailTree=FindWindowExW(h,nullptr,WC_TREEVIEWW,nullptr);
    if (detailTree && menu) {
        TVINSERTSTRUCTW insert{};
        insert.hInsertAfter=TVI_LAST;
        insert.item.mask=TVIF_TEXT;
        wchar_t ready[]=L"Ready", busy[]=L"Busy";
        insert.item.pszText=ready;
        readyNode=TreeView_InsertItem(detailTree,&insert);
        insert.item.pszText=busy;
        busyNode=TreeView_InsertItem(detailTree,&insert);
        Check(readyNode && busyNode && TreeView_SelectItem(detailTree,readyNode),"tree fixture");
        treeChanges=0;
        for (bool queued : {false,true}) {
            TreeView_SetUnicodeFormat(detailTree,!queued);
            auto red=[&] { SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(menu)); };
            if (queued) Select(h,0xefa0);
            else { SendMessageW(h,WM_ENTERMENULOOP,0,0); red(); }
            for (auto node : {busyNode,readyNode}) {
                Check(TreeView_SelectItem(detailTree,node),"select tree item");
                Check(bool(GetMenuState(menu,0,MF_BYPOSITION)&MFS_DISABLED)==(node==busyNode),"tree close policy");
            }
            if (!queued) { red(); SendMessageW(h,WM_EXITMENULOOP,0,0); }
            SendMessageW(h,WM_COMMAND,0xefa0,0);
        }
        printf("treeChanges=%d stale=%d\n",treeChanges,veto);
        Check(treeChanges==4 && !veto,"old close crossed tree permission change");
    }
    detailList=FindWindowExW(h,nullptr,WC_LISTVIEWW,nullptr);
    if (detailList && menu) {
        LVITEMW item{};
        item.mask=LVIF_PARAM;
        Check(ListView_InsertItem(detailList,&item)==0,"insert local row");
        for (bool queued : {false,true}) {
            auto red=[&] { SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(menu)); };
            if (queued) Select(h,0xefa0);
            else { SendMessageW(h,WM_ENTERMENULOOP,0,0); red(); }
            for (bool selected : {true,false}) {
                ListView_SetItemState(detailList,0,selected ? LVIS_SELECTED : 0,LVIS_SELECTED);
                Check(bool(GetMenuState(menu,0,MF_BYPOSITION)&MFS_DISABLED)==selected,"list close policy");
            }
            if (!queued) { red(); SendMessageW(h,WM_EXITMENULOOP,0,0); }
            SendMessageW(h,WM_COMMAND,0xefa0,0);
        }
        printf("listChanges=%d stale=%d\n",listChanges,veto);
        Check(listChanges==4 && !veto,"old close crossed list permission change");
        ListView_SetItemState(detailList,0,LVIS_SELECTED,LVIS_SELECTED);
        if (listPolicyMode) {
            // A local virtual list supplies range notifications. No source
            // program or real report data is used by this test.
            virtualList=CreateWindowExW(0,WC_LISTVIEWW,L"",WS_CHILD|LVS_OWNERDATA|LVS_REPORT,
                                        0,0,0,0,h,nullptr,GetModuleHandleW(nullptr),nullptr);
            Check(virtualList && ListView_SetItemCountEx(virtualList,64,0),"virtual rows");
            ListView_SetExtendedListViewStyleEx(detailList,LVS_EX_CHECKBOXES,LVS_EX_CHECKBOXES);
            for (bool range : {true,false}) {
                Select(h,0xefa0);
                for (bool on : {true,false}) {
                    if (range) {
                        NMLVODSTATECHANGE change{};
                        change.hdr.hwndFrom=virtualList;
                        change.hdr.code=LVN_ODSTATECHANGED;
                        change.iTo=63;
                        change.uOldState=on ? 0 : LVIS_SELECTED;
                        change.uNewState=on ? LVIS_SELECTED : 0;
                        SendMessageW(h,WM_NOTIFY,0,LPARAM(&change));
                    } else ListView_SetCheckState(detailList,0,on);
                    Check(bool(GetMenuState(menu,0,MF_BYPOSITION)&MFS_DISABLED)==on,"range or check permission");
                }
                SendMessageW(h,WM_COMMAND,0xefa0,0);
            }
            printf("ranges=%d checks=%d stale=%d\n",rangeChanges,checkChanges,veto);
            Check(rangeChanges==2 && checkChanges>=2 && !veto,"range and check stale commands");
            DestroyWindow(virtualList);
            virtualList=nullptr;
        }
    }
    for (auto item=GetWindow(h,GW_CHILD);item;item=GetWindow(item,GW_HWNDNEXT)) {
        wchar_t name[32]{};
        GetClassNameW(item,name,32);
        if (!_wcsicmp(name,L"Edit")) {
            fields.push_back(item);
            SetWindowTextW(item,L"sample");
        } else if (!_wcsicmp(name,L"Button")) {
            const auto kind=GetWindowLongW(item,GWL_STYLE)&BS_TYPEMASK;
            if (kind==BS_GROUPBOX) continue;
            if (!IsWindowVisible(item) && FindWindowExW(h,nullptr,WC_SCROLLBARW,nullptr)) {
                inactiveActions.push_back({item,bool(IsWindowEnabled(item))});
                continue;
            }
            if (kind==BS_AUTOCHECKBOX) toggles.push_back(item);
            else commands.push_back(item);
            SendMessageW(item,BM_CLICK,0,0);
        }
    }
    if (menu) {
        auto ex=GetWindowLongW(h,GWL_EXSTYLE);
        SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
        SendMessageW(h,WM_THEMECHANGED,0,0);
        Check(GetMenu(h)==menu && Row(h,false,true),"details mirror and theme");
        SetWindowLongW(h,GWL_EXSTYLE,ex);
        Select(h,0xefa0);
        SendMessageW(h,WM_COMMAND,0xefa0,0);
        Check(Row(h,false,false) && veto==1 && !mixed,"details veto");
    }
    Check(DetailsIntact(h) && actions==int(commands.size()+toggles.size()),"details controls");
    if (!inactiveActions.empty()) printf("inactive=%zu ",inactiveActions.size());
    printf("edits=%zu toggles=%zu actions=%d veto=%d mixed=%d failures=%d\n",
           fields.size(),toggles.size(),actions,veto,mixed,failures);
    fflush(stdout);
    finished=true;
}
// Track only the original controls, never their screen position.
struct Field { HWND window; UINT read; HWND buddy; };
std::vector<Field> settingsFields;
void SetFields(HWND h) {
    for (auto field=GetWindow(h,GW_CHILD); field; field=GetWindow(field,GW_HWNDNEXT)) {
        wchar_t cls[64]{};
        GetClassNameW(field,cls,ARRAYSIZE(cls));
        if (!_wcsicmp(cls,WC_IPADDRESSW)) {
            SendMessageW(field,IPM_SETADDRESS,0,MAKEIPADDRESS(192,0,2,37));
            settingsFields.push_back({field,IPM_GETADDRESS});
        } else if (!_wcsicmp(cls,WC_NETADDRESS)) {
            SetWindowTextW(field,L"2001:db8::37");
            settingsFields.push_back({field,WM_GETTEXT});
        } else if (!_wcsicmp(cls,DATETIMEPICK_CLASSW)) {
            SYSTEMTIME time{2024,4,0,15,14,37,0,0};
            Check(DateTime_SetSystemtime(field,GDT_VALID,&time),"set date and time");
            settingsFields.push_back({field,DTM_GETSYSTEMTIME});
        } else if (!_wcsicmp(cls,UPDOWN_CLASSW)) {
            SendMessageW(field,UDM_SETRANGE32,0,100);
            SendMessageW(field,UDM_SETPOS32,0,37);
            settingsFields.push_back({field,UDM_GETPOS32,HWND(SendMessageW(field,UDM_GETBUDDY,0,0))});
        } else if (!_wcsicmp(cls,TRACKBAR_CLASSW)) {
            SendMessageW(field,TBM_SETPOS,TRUE,37);
            settingsFields.push_back({field,TBM_GETPOS});
        }
    }
    printf("fields=%zu ",settingsFields.size());
}
bool pauseClose{};
void ExerciseFieldPermissions(HWND h) {
    if (settingsFields.empty()) return;
    const auto& field=settingsFields.front();
    const auto id=UINT_PTR(GetDlgCtrlID(field.window));
    auto change=[&](bool pause) {
        pauseClose=pause;
        if (field.read==IPM_GETADDRESS) {
            NMIPADDRESS change{{field.window,id,IPN_FIELDCHANGED},3,37};
            SendMessageW(h,WM_NOTIFY,id,LPARAM(&change));
        } else if (field.read==WM_GETTEXT) {
            SendMessageW(h,WM_COMMAND,MAKEWPARAM(id,EN_CHANGE),LPARAM(field.window));
        } else if (field.read==TBM_GETPOS) {
            SendMessageW(h,WM_HSCROLL,MAKEWPARAM(TB_THUMBTRACK,37),LPARAM(field.window));
        } else if (field.read==UDM_GETPOS32) {
            NMUPDOWN step{{field.window,id,UDN_DELTAPOS},37,1};
            SendMessageW(h,WM_NOTIFY,id,LPARAM(&step));
        } else {
            NMDATETIMECHANGE date{{field.window,id,DTN_DATETIMECHANGE}};
            date.dwFlags=DateTime_GetSystemtime(field.window,&date.st);
            SendMessageW(h,WM_NOTIFY,id,LPARAM(&date));
        }
    };
    Select(h,0xefa0);
    change(true);
    Check(GetMenuState(GetMenu(h),0,MF_BYPOSITION)&MFS_DISABLED,"field locks system close");
    change(false);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    Check(!veto && !(GetMenuState(GetMenu(h),0,MF_BYPOSITION)&MFS_DISABLED),"expired close after field changes");
}
bool FieldsIntact(HWND h) {
    for (const auto& field : settingsFields) {
        auto item=field.window;
        if (GetParent(item)!=h) return false;
        if (field.read==IPM_GETADDRESS) {
            DWORD address{};
            if (SendMessageW(item,IPM_GETADDRESS,0,LPARAM(&address))!=4 || address!=MAKEIPADDRESS(192,0,2,37)) return false;
        } else if (field.read==WM_GETTEXT) {
            wchar_t text[32]{};
            if (!GetWindowTextW(item,text,ARRAYSIZE(text)) || wcscmp(text,L"2001:db8::37")) return false;
        } else if (field.read==DTM_GETSYSTEMTIME) {
            SYSTEMTIME time{};
            if (DateTime_GetSystemtime(item,&time)!=GDT_VALID || time.wMonth!=4 ||
                time.wDay!=15 || time.wHour!=14 || time.wMinute!=37) return false;
        } else {
            if (SendMessageW(item,field.read,0,0)!=37) return false;
            if (field.read==UDM_GETPOS32 && (!field.buddy ||
                HWND(SendMessageW(item,UDM_GETBUDDY,0,0))!=field.buddy)) return false;
        }
    }
    return !settingsFields.empty();
}
std::vector<HWND> scrollFields;
bool ScrollIntact(HWND h) {
    for (auto c : scrollFields)
        if (GetParent(c)!=h || !IsWindowVisible(c) || GetWindowTextLengthW(c)!=7) return false;
    return !scrollFields.empty();
}
bool StatusIntact(HWND h) {
    if (deferredEditor && (!IsWindowVisible(GetDlgItem(h,1013)) ||
                           IsDlgButtonChecked(h,1012)!=BST_CHECKED)) return false;
    if (bitmapStatus && (!picture || GetParent(picture)!=h || !IsWindowVisible(picture) ||
                         !(GetWindowLongW(choices,GWL_STYLE)&ES_READONLY))) return false;
    if (!choices || GetParent(choices)!=h || !IsWindowVisible(choices)) return false;
    if (auto spin=FindWindowExW(h,nullptr,UPDOWN_CLASSW,nullptr)) {
        if (HWND(SendMessageW(spin,UDM_GETBUDDY,0,0))!=FindWindowExW(h,nullptr,WC_EDITW,nullptr) ||
            SendMessageW(spin,UDM_GETPOS32,0,0)!=17) return false;
    }
    if (linkedReport) {
        const auto link=FindWindowExW(h,nullptr,WC_LINK,nullptr);
        LITEM item{};
        item.mask=LIF_ITEMINDEX|LIF_STATE;
        item.stateMask=LIS_ENABLED;
        if (!link || !IsWindowVisible(link) || !IsWindowEnabled(link) ||
            !SendMessageW(link,LM_GETITEM,0,LPARAM(&item)) || !(item.state&LIS_ENABLED)) return false;
    }
    if (auto list=FindWindowExW(h,nullptr,WC_LISTVIEWW,nullptr)) {
        const auto bar=FindWindowExW(h,nullptr,PROGRESS_CLASSW,nullptr);
        return ListView_GetSelectedCount(list)==1 && (!bar || SendMessageW(bar,PBM_GETPOS,0,0)==45);
    }
    if (richNotice) return GetWindowTextLengthW(choices)==12;
    if (choices==FindWindowExW(h,nullptr,WC_BUTTONW,nullptr))
        return IsWindowEnabled(choices) && (GetWindowLongW(choices,GWL_STYLE)&BS_TYPEMASK)<=BS_DEFPUSHBUTTON;
    if (auto bar=FindWindowExW(h,nullptr,PROGRESS_CLASSW,nullptr)) {
        if (GetWindowLongW(bar,GWL_STYLE)&PBS_MARQUEE)
            return SendMessageW(bar,PBM_GETRANGE,FALSE,0)==137 && IsWindowEnabled(bar);
        return SendMessageW(bar,PBM_GETPOS,0,0)==45;
    }
    if (auto list=FindWindowExW(h,nullptr,WC_LISTBOXW,nullptr))
        return SendMessageW(list,LB_GETCURSEL,0,0)==0 && GetWindowTextLengthW(choices)==7;
    return GetWindowTextLengthW(choices)==7;
}
HWND calendarField{};
int calendarOpens{};
bool queuedCalendar{};
void ExerciseCalendar(HWND h) {
    for (const auto& field : settingsFields) {
        if (field.read!=DTM_GETSYSTEMTIME || (GetWindowLongW(field.window,GWL_STYLE)&DTS_UPDOWN)) continue;
        calendarField=field.window;
        SetFocus(calendarField);
        for (bool queued : {false,true}) {
            queuedCalendar=queued;
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(GetMenu(h)));
            if (queued) {
                SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
                SendMessageW(h,WM_EXITMENULOOP,0,0);
            }
            SendMessageW(calendarField,WM_KEYDOWN,VK_F4,1);
            SendMessageW(calendarField,WM_KEYUP,VK_F4,0xc0000001);
            SendMessageW(calendarField,DTM_CLOSEMONTHCAL,0,0);
            Check(!veto && FieldsIntact(h),"calendar preserves fields and cancels old close");
        }
        calendarField=nullptr;
        printf("calendarOpens=%d stale=%d\n",calendarOpens,veto);
        Check(calendarOpens==2,"calendar opened twice");
        break;
    }
}
bool NoticeSelection() {
    DWORD start{},end{};
    SendMessageW(choices,EM_GETSEL,WPARAM(&start),LPARAM(&end));
    return start==2 && end==6 && GetWindowTextLengthW(choices)==12 &&
           (GetWindowLongW(choices,GWL_STYLE)&ES_READONLY);
}
void ExerciseNotice(HWND h) {
    const auto menu=GetMenu(h);
    auto ok=(helpInspector || framedText) ? nullptr : (statusMode || messageMode) ? FindWindowExW(h,nullptr,L"Button",nullptr) : GetDlgItem(h,(outputMode || fieldMode) ? IDCANCEL : IDOK);
    const bool radio = statusMode && ok && (GetWindowLongW(ok,GWL_STYLE)&BS_TYPEMASK)==BS_AUTORADIOBUTTON;
    if (radio) {
        auto alternate=FindWindowExW(h,ok,WC_BUTTONW,nullptr);
        SendMessageW(alternate,BM_CLICK,0,0);
        Check(SendMessageW(alternate,BM_GETCHECK,0,0)==BST_CHECKED,"original radio selection");
        ok=GetDlgItem(h,IDCANCEL);
        if (!ok) ok=FindWindowExW(h,alternate,WC_BUTTONW,nullptr);
    }
    if (deferredEditor) {
        const auto toggle=ok;
        ok=FindWindowExW(h,toggle,WC_BUTTONW,nullptr);
        Check(choices && toggle && ok && !IsWindowVisible(choices) && !IsWindowVisible(toggle) &&
              !IsWindowVisible(ok),"initially hidden editor");
        ShowWindow(choices,SW_SHOWNA);
        ShowWindow(toggle,SW_SHOWNA);
        ShowWindow(ok,SW_SHOWNA);
        SendMessageW(toggle,BM_SETCHECK,BST_CHECKED,0);
        Check(GetMenu(h)==menu && Row(h,false,false),"reveal without caption rebuild");
    }
    if (statusMode && ok && (GetWindowLongW(ok,GWL_STYLE)&BS_TYPEMASK)==BS_GROUPBOX)
        ok=FindWindowExW(h,ok,WC_BUTTONW,nullptr);
    if (richNotice) {
        SetWindowTextW(choices,L"Report field");
        SendMessageW(choices,EM_SETSEL,2,6);
        Check(NoticeSelection(),"read-only Rich Edit selection");
    }
    const auto link=linkNotice ? FindWindowExW(h,nullptr,WC_LINK,nullptr) : nullptr;
    if (linkNotice) {
        // Empty resource links can be disabled until the host supplies the markup.
        if (link) SetWindowTextW(link,L"<a>Details</a>");
        Check(link && IsWindowEnabled(link) && (GetWindowLongW(link,GWL_STYLE)&WS_TABSTOP),"body keyboard link");
    }
    if (helpInspector) {
        Select(h,0xefa4);
        SendMessageW(h,WM_COMMAND,0xefa4,0);
        Check(inspectorHelpCalls==1,"original context help");
    }
    if (linkedReport) SetWindowTextW(FindWindowExW(h,nullptr,WC_LINK,nullptr),L"<a>Details</a>");
    if (fieldMode) SetFields(h);
    if (scrollMode) {
        for (auto c : scrollFields) SetWindowTextW(c,L"Updated");
        printf("scrollFields=%zu ",scrollFields.size());
    }
    if (statusMode) {
        if (auto box=FindWindowExW(h,nullptr,WC_LISTBOXW,nullptr)) {
            Check(SendMessageW(box,LB_ADDSTRING,0,LPARAM(L"Probe"))==0,"populate diagnostic list");
            SendMessageW(box,LB_SETCURSEL,0,0);
        }
        if (auto spin=FindWindowExW(h,nullptr,UPDOWN_CLASSW,nullptr)) {
            SendMessageW(spin,UDM_SETRANGE32,0,100);
            SendMessageW(spin,UDM_SETPOS32,0,17);
        }
        if (auto list=FindWindowExW(h,nullptr,WC_LISTVIEWW,nullptr)) {
            LVITEMW item{};
            item.mask=LVIF_PARAM;
            Check(ListView_InsertItem(list,&item)==0,"add list entry");
            ListView_SetItemState(list,0,LVIS_SELECTED,LVIS_SELECTED);
            if (const auto bar=FindWindowExW(h,nullptr,PROGRESS_CLASSW,nullptr)) SendMessageW(bar,PBM_SETPOS,45,0);
        } else if (auto bar=FindWindowExW(h,nullptr,PROGRESS_CLASSW,nullptr)) {
            if (GetWindowLongW(bar,GWL_STYLE)&PBS_MARQUEE) SendMessageW(bar,PBM_SETRANGE32,0,137);
            else SendMessageW(bar,PBM_SETPOS,45,0);
        }
        else if (!richNotice && choices!=FindWindowExW(h,nullptr,WC_BUTTONW,nullptr)) SetWindowTextW(choices,(GetWindowLongW(choices,GWL_STYLE)&ES_NUMBER) ? L"1234567" : L"Updated");
    }
    Check(choices && menu && Row(h,false,false),"notice red at left");
    if (statusMode && menu && (GetWindowLongW(h,GWL_STYLE)&WS_MINIMIZEBOX)) {
        Select(h,0xefa1);
        SendMessageW(h,WM_COMMAND,0xefa1,0);
        Check(IsIconic(h),"minimize command");
        ShowWindow(h,SW_RESTORE);
        if (GetWindowLongW(h,GWL_STYLE)&WS_MAXIMIZEBOX) {
            Select(h,0xefa2);
            SendMessageW(h,WM_COMMAND,0xefa2,0);
            Check(IsZoomed(h) && Row(h,false,false),"maximize fixed command form");
            Select(h,0xefa2);
            SendMessageW(h,WM_COMMAND,0xefa2,0);
        }
        Check(!IsZoomed(h) && !IsIconic(h) && Row(h,false,false),"restore fixed command form");
    }
    if (!choices || !menu) { finished=true; return; }
    const auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    if (fieldMode) {
        ExerciseFieldPermissions(h);
        ExerciseCalendar(h);
    }
    if (outputMode) {
        if (dualReport) {
            for (int id : {1156,1159}) {
                auto list=GetDlgItem(h,id);
                LVITEMW item{};
                item.mask=LVIF_PARAM;
                item.lParam=id;
                Check(ListView_InsertItem(list,&item)==0,"add report entry");
                ListView_SetItemState(list,0,LVIS_SELECTED,LVIS_SELECTED);
            }
            SendDlgItemMessageW(h,1167,BM_CLICK,0,0);
            SendDlgItemMessageW(h,523,BM_CLICK,0,0);
        }
        SetWindowTextW(choices,L"Report");
        Select(h,0xefa2);
        SendMessageW(h,WM_COMMAND,0xefa2,0);
        Check(IsZoomed(h) && Row(h,false,false),"maximize report");
        SendMessageW(h,WM_THEMECHANGED,0,0);
        Select(h,0xefa2);
        SendMessageW(h,WM_COMMAND,0xefa2,0);
        Check(!IsZoomed(h) && GetWindowTextLengthW(choices)==6,"restore report");
    }
    if (optionActions) SendDlgItemMessageW(h,283,BM_CLICK,0,0);
    SetWindowTextW(h,L"Updated notice");
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    if (sourceMenu) {
        RECT red{}, business{};
        MENUBARINFO bi{sizeof(bi)};
        Check(GetMenuBarInfo(h,OBJID_MENU,0,&bi) && GetMenuItemRect(h,GetMenu(h),1,&red) &&
              GetMenuItemRect(h,GetMenu(h),2,&business) && business.top>=red.bottom &&
              business.right>=bi.rcBar.right-1,"mirror retains separate business row at leading edge");
        printf("redInset=%ld menuInset=%ld ",red.left-bi.rcBar.left,bi.rcBar.right-business.right);
    }
    Check(Row(h,false,true) && GetMenu(h)==menu,"notice mirror and theme");
    if (helpInspector) {
        Select(h,0xefa4);
        SendMessageW(h,WM_COMMAND,0xefa4,0);
        Check(inspectorHelpCalls==2,"mirrored context help");
        printf("help=%d ",inspectorHelpCalls);
    }
    if (sourceMenu) {
        SendMessageW(h,WM_COMMAND,reportCommand,0);
        Check(reportCalls==1,"business menu dispatch");
    }
    if (ok) SendMessageW(ok,BM_CLICK,0,0);
    const auto second=messageMode && ok ? FindWindowExW(h,ok,L"Button",nullptr) : nullptr;
    if (second) SendMessageW(second,BM_CLICK,0,0);
    if (commandLinks==3 && second) {
        auto third=FindWindowExW(h,second,L"Button",nullptr);
        Check(third && IsWindowEnabled(third) && IsWindowVisible(third),"third body command");
        if (third) SendMessageW(third,BM_CLICK,0,0);
    }
    for (int i=0;i<optionActions;++i) SendDlgItemMessageW(h,280-i,BM_CLICK,0,0);
    SetWindowLongW(h,GWL_EXSTYLE,ex);
    Select(h,0xefa0);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    if (dualReport) {
        for (int id : {1156,1159})
            Check(ListView_GetSelectedCount(GetDlgItem(h,id))==1,"report selection preserved");
        Check(IsDlgButtonChecked(h,1167)==BST_CHECKED,"report options preserved");
    }
    if (linkNotice) Check(link && GetParent(link)==h && IsWindowVisible(link) &&
        IsWindowEnabled(link) && GetNextDlgTabItem(h,ok,FALSE)==link &&
        GetWindowTextLengthW(link)==14,"link retained in tab order after theme and veto");
    if (richNotice) Check(NoticeSelection(),"Rich Edit selection after theme and veto");
    if (scrollMode) Check(ScrollIntact(h),"scroll fields after theme and veto");
    if (fieldMode) Check(FieldsIntact(h),"settings fields after theme and veto");
    if (optionActions) Check(IsDlgButtonChecked(h,283)==BST_CHECKED,"option survives refresh");
    Check(actions==int(ok!=nullptr)+int(second!=nullptr)+int(commandLinks==3)+(dualReport ? 2 : 0)+(optionActions ? optionActions+1 : 0) && veto==1 && !mixed && Row(h,false,false),"notice action and veto");
    printf("actions=%d veto=%d mixed=%d failures=%d\n",actions,veto,mixed,failures);
    finished=true;
}
void ExerciseChoice(HWND h) {
    Check(choices && Row(h,false,false),"choice red at left");
    if (!choices || !GetMenu(h)) { finished=true; return; }
    const auto menu=GetMenu(h);
    SendMessageW(choices,LB_ADDSTRING,0,LPARAM(L"First"));
    SendMessageW(choices,LB_ADDSTRING,0,LPARAM(L"Second"));
    auto change=[&](int index) {
        SendMessageW(choices,LB_SETCURSEL,index,0);
        SendMessageW(h,WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(choices),LBN_SELCHANGE),LPARAM(choices));
        Check(bool(GetMenuState(menu,0,MF_BYPOSITION)&MFS_DISABLED)==(index==0),"selection close policy");
    };
    Select(h,0xefa0);
    change(0);
    change(1);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    Check(!veto,"selection revoked pending close");
    Check(GetMenu(h)==menu,"selection preserves row");
    int buttons{};
    for (auto c=GetWindow(h,GW_CHILD);c;c=GetWindow(c,GW_HWNDNEXT)) {
        wchar_t name[32]{};
        if (GetClassNameW(c,name,32) && !_wcsicmp(name,L"Button")) {
            ++buttons;
            SendMessageW(c,BM_CLICK,0,0);
        }
    }
    const auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    Check(Row(h,false,true) && GetMenu(h)==menu,"choice mirror and theme");
    SetWindowLongW(h,GWL_EXSTYLE,ex);
    Select(h,0xefa0);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    Check(buttons>=2 && actions==buttons && veto==1 && !mixed && Row(h,false,false) &&
          SendMessageW(choices,LB_GETCURSEL,0,0)==1,"choice commands, selection and veto");
    printf("actions=%d veto=%d mixed=%d failures=%d\n",actions,veto,mixed,failures);
    fflush(stdout);
    finished=true;
}
// Resizable modal-frame dialogs with native drop-downs or a read-only inspector.
HWND selectedField{}, checkedOption{};
HWND editableChoice{};
int comboEdits{};
bool SelectionsIntact(HWND h) {
    if (!choices || GetParent(choices)!=h || !IsWindowVisible(choices)) return false;
    const bool list=FindWindowExW(h,nullptr,L"ListBox",nullptr)==choices;
    return SendMessageW(choices,list ? LB_GETCURSEL : CB_GETCURSEL,0,0)==1 &&
           (!selectedField || (GetParent(selectedField)==h && GetWindowTextLengthW(selectedField)==6)) &&
           (!checkedOption || SendMessageW(checkedOption,BM_GETCHECK,0,0)==BST_CHECKED);
}
void ExerciseSelections(HWND h) {
    const auto menu=GetMenu(h);
    Check(menu && Row(h,false,false),"selection title");
    if (!menu) { finished=true; return; }
    const auto list=FindWindowExW(h,nullptr,L"ListBox",nullptr);
    choices=list ? list : FindWindowExW(h,nullptr,L"ComboBox",nullptr);
    if (!choices) { Check(false,"missing selection"); finished=true; return; }
    for (auto text : {L"First", L"Second"})
        SendMessageW(choices,list ? LB_ADDSTRING : CB_ADDSTRING,0,LPARAM(text));
    auto change=[&](int index) {
        SendMessageW(choices,list ? LB_SETCURSEL : CB_SETCURSEL,index,0);
        SendMessageW(h,WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(choices),list ? LBN_SELCHANGE : CBN_SELCHANGE),LPARAM(choices));
        Check(bool(GetMenuState(menu,0,MF_BYPOSITION)&MFS_DISABLED)==(index==0),"host close policy");
    };
    Select(h,0xefa0);
    change(0);
    change(1);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    Check(!veto,"selection cancels queued close");
    // Drive the inline Edit itself: the outer dialog receives CBN_EDITCHANGE,
    // not the EN_CHANGE that a standalone text box would send.
    for (HWND combo=nullptr;(combo=FindWindowExW(h,combo,L"ComboBox",nullptr));) {
        if ((GetWindowLongW(combo,GWL_STYLE)&3)!=CBS_DROPDOWN) continue;
        editableChoice=combo;
        const auto input=FindWindowExW(combo,nullptr,L"Edit",nullptr);
        Check(input && IsWindowEnabled(input),"editable drop-down");
        if (!input) break;
        SetFocus(input);
        SendMessageW(input,EM_SETSEL,0,-1);
        Select(h,0xefa0);
        SendMessageW(input,WM_CHAR,L'x',1);
        Check(GetMenuState(menu,0,MF_BYPOSITION)&MFS_DISABLED,"typing revokes close");
        SendMessageW(input,WM_CHAR,VK_BACK,1);
        Check(!(GetMenuState(menu,0,MF_BYPOSITION)&MFS_DISABLED),"clearing restores close");
        SendMessageW(h,WM_COMMAND,0xefa0,0);
        printf("comboEdits=%d stale=%d\n",comboEdits,veto);
        Check(comboEdits==2 && !veto,"editing cancels queued close");
        editableChoice=nullptr;
        break;
    }
    selectedField=FindWindowExW(h,nullptr,list ? L"RichEdit20W" : L"Edit",nullptr);
    if (selectedField) SetWindowTextW(selectedField,L"sample");
    for (HWND c=nullptr;(c=FindWindowExW(h,c,L"Button",nullptr));) {
        if ((GetWindowLongW(c,GWL_STYLE)&BS_TYPEMASK)==BS_AUTOCHECKBOX) checkedOption=c;
        SendMessageW(c,BM_CLICK,0,0);
    }
    const auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    Check(Row(h,false,true) && GetMenu(h)==menu && SelectionsIntact(h),"mirrored selection");
    SetWindowLongW(h,GWL_EXSTYLE,ex);
    Select(h,0xefa0);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    Check(veto==1 && !mixed && Row(h,false,false) && SelectionsIntact(h),"dialog veto and content");
    printf("selections=%d actions=%d veto=%d mixed=%d failures=%d\n",SelectionsIntact(h),actions,veto,mixed,failures);
    fflush(stdout);
    finished=true;
}
INT_PTR CALLBACK Tabbed(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_INITDIALOG) {
        if (reportCommand) {
            sourceMenu=GetMenu(h);
            for (int i=0;i<GetMenuItemCount(sourceMenu);++i) reportMenus.push_back(GetSubMenu(sourceMenu,i));
            reportPopup=GetSubMenu(sourceMenu,0);
            reportCommand=GetMenuItemID(reportPopup,0);
            Check(sourceMenu && reportPopup && reportCommand && reportCommand!=UINT(-1),"source menu");
        }
        if (selectionMode) return TRUE;
        if (scrollMode) {
            for (auto cls : {L"Hex",L"ColumnListBox"})
                for (HWND c=nullptr; (c=FindWindowExW(h,c,cls,nullptr));) scrollFields.push_back(c);
            if (!scrollFields.empty()) choices=scrollFields.front();
            return TRUE;
        }
        if (noticeMode) {
            if (statusMode) {
                for (auto cls : {WC_LISTVIEWW,L"Edit",PROGRESS_CLASSW,L"Static",L"RichEdit20W"})
                    if ((choices=FindWindowExW(h,nullptr,cls,nullptr))) break;
                if (bitmapStatus) {
                    picture=FindWindowExW(h,nullptr,L"IConnMgr Bitmap Class",nullptr);
                    choices=GetDlgItem(h,1008);
                }
                if (choices && FindWindowExW(h,nullptr,WC_STATICW,nullptr)==choices) {
                    while (choices) {
                        const auto kind=GetWindowLongW(choices,GWL_STYLE)&SS_TYPEMASK;
                        if (kind<=SS_RIGHT || kind==SS_SIMPLE || kind==SS_LEFTNOWORDWRAP) break;
                        choices=FindWindowExW(h,choices,WC_STATICW,nullptr);
                    }
                }
                if (!choices && (GetWindowLongW(h,GWL_STYLE)&WS_MINIMIZEBOX))
                    choices=FindWindowExW(h,nullptr,WC_BUTTONW,nullptr);
                return TRUE;
            }
            if (commandLinks) {
                choices=FindWindowExW(h,nullptr,L"Button",nullptr);
                return TRUE;
            }
            choices=FindWindowExW(h,nullptr,richNotice ? L"RichEdit20A" : dualReport ? L"Edit" : L"Static",nullptr);
            if (!choices && outputMode) choices=FindWindowExW(h,nullptr,L"RichEdit50W",nullptr);
            return TRUE;
        }
        if (emptyMode) {
            emptyMin=(GetWindowLongW(h,GWL_STYLE)&WS_MINIMIZEBOX)!=0;
            emptyZoom=(GetWindowLongW(h,GWL_STYLE)&WS_MAXIMIZEBOX)!=0;
        }
        if (earlyAction) choices=AddBodyAction(h);
        if (emptyMode || detailsMode || progressMode || imagingMode) return TRUE;
        if (filtersMode) {
            choices=FindWindowExW(h,nullptr,L"Edit",nullptr);
            return TRUE;
        }
        if (registeredMode) { choices=FindWindowExW(h,nullptr,L"ComboBox",nullptr); return TRUE; }
        if (choiceMode) {
            choices=FindWindowExW(h,nullptr,L"ListBox",nullptr);
            return TRUE;
        }
        tab=FindWindowExW(h,nullptr,WC_TABCONTROLW,nullptr);
        queryTabs=sizingTabs && (GetWindowLongW(h,GWL_STYLE)&WS_MAXIMIZEBOX);
        SetWindowTextW(h,L"Tabbed form");
        for (int i=0; i<2; ++i) {
            wchar_t text[32]{};
            swprintf_s(text,L"Page %d",i+1);
            TCITEMW item{};
            item.mask=TCIF_TEXT;
            item.pszText=text;
            Check(SendMessageW(tab,TCM_INSERTITEMW,i,LPARAM(&item))==i,"insert page");
        }
        return TRUE;
    }
    if (msg==WM_NCPAINT && GetMenu(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION) ++mixed;
    if (msg==WM_PAINT && IsWindowVisible(h) && !GetPropW(h,L"Macdows.WindowStyler.Sample.FirstVisiblePaint"))
        SetPropW(h,L"Macdows.WindowStyler.Sample.FirstVisiblePaint",reinterpret_cast<HANDLE>(UINT_PTR(Row(h,!sizingTabs && !imagingMode && (!progressMode || minProgress) && !noticeMode && !detailsMode && !choiceMode && (!emptyMode || emptyMin),false) ? 2 : 3)));
    if (msg==WM_NOTIFY && l) {
        auto info=reinterpret_cast<NMHDR*>(l);
        if (detailTree && info->hwndFrom==detailTree &&
            (info->code==TVN_SELCHANGEDW || info->code==TVN_SELCHANGEDA)) {
            ++treeChanges;
            EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|
                           (TreeView_GetSelection(detailTree)==busyNode ? MF_GRAYED : MF_ENABLED));
        }
        if (virtualList && info->hwndFrom==virtualList && info->code==LVN_ODSTATECHANGED) {
            ++rangeChanges;
            const auto state=reinterpret_cast<NMLVODSTATECHANGE*>(l)->uNewState;
            EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|((state&LVIS_SELECTED) ? MF_GRAYED : MF_ENABLED));
        }
        if (detailList && info->hwndFrom==detailList && info->code==LVN_ITEMCHANGED) {
            auto change=reinterpret_cast<NMLISTVIEW*>(l);
            if (virtualList && ((change->uNewState^change->uOldState)&LVIS_STATEIMAGEMASK)) {
                ++checkChanges;
                EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|
                               ((change->uNewState&LVIS_STATEIMAGEMASK)==INDEXTOSTATEIMAGEMASK(2) ? MF_GRAYED : MF_ENABLED));
            }
            if (((change->uNewState^change->uOldState)&LVIS_SELECTED) && listChanges<4) {
                ++listChanges;
                EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|
                               ((change->uNewState&LVIS_SELECTED) ? MF_GRAYED : MF_ENABLED));
            }
        }
        if (calendarField && info->hwndFrom==calendarField && info->code==DTN_DROPDOWN) {
            ++calendarOpens;
            Check(IsWindow(DateTime_GetMonthCal(calendarField)),"calendar exists during notification");
            if (!queuedCalendar) {
                SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(GetMenu(h)));
                SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
                SendMessageW(h,WM_EXITMENULOOP,0,0);
            }
            SendMessageW(h,WM_COMMAND,0xefa0,0);
            PostMessageW(calendarField,DTM_CLOSEMONTHCAL,0,0);
        }
        if (info->hwndFrom==tab && info->code==TCN_SELCHANGE) {
            ++pageChanges;
            EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|
                           (TabCtrl_GetCurSel(tab)==1 ? MF_GRAYED : MF_ENABLED));
        }
    }
    if (fieldMode && l && !settingsFields.empty() &&
        ((msg==WM_COMMAND && HIWORD(w)==EN_CHANGE && HWND(l)==settingsFields.front().window) ||
         (msg==WM_HSCROLL && HWND(l)==settingsFields.front().window) ||
         (msg==WM_NOTIFY && reinterpret_cast<NMHDR*>(l)->hwndFrom==settingsFields.front().window &&
          (reinterpret_cast<NMHDR*>(l)->code==IPN_FIELDCHANGED ||
           reinterpret_cast<NMHDR*>(l)->code==DTN_DATETIMECHANGE || reinterpret_cast<NMHDR*>(l)->code==UDN_DELTAPOS)))) {
        EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|(pauseClose ? MF_GRAYED : MF_ENABLED));
        return TRUE;
    }
    if (editableChoice && msg==WM_COMMAND && HWND(l)==editableChoice && HIWORD(w)==CBN_EDITCHANGE) {
        ++comboEdits;
        EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|
                       (GetWindowTextLengthW(editableChoice) ? MF_GRAYED : MF_ENABLED));
        return TRUE;
    }
    if (registeredMode && msg==WM_COMMAND && l && HWND(l)==choices && HIWORD(w)==CBN_SELCHANGE) {
        EnableMenuItem(GetSystemMenu(h,FALSE),SC_MAXIMIZE,MF_BYCOMMAND|
                       (SendMessageW(choices,CB_GETCURSEL,0,0)==1 ? MF_GRAYED : MF_ENABLED));
        return TRUE;
    }
    if ((choiceMode || selectionMode) && msg==WM_COMMAND && l && HWND(l)==choices && HIWORD(w)==LBN_SELCHANGE) {
        const bool combo=FindWindowExW(h,nullptr,L"ComboBox",nullptr)==choices;
        EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|
                       (SendMessageW(choices,combo ? CB_GETCURSEL : LB_GETCURSEL,0,0)==0 ? MF_GRAYED : MF_ENABLED));
        return TRUE;
    }
    if (msg==WM_COMMAND && l && HIWORD(w)==BN_CLICKED) {
        if (statusMode && (GetWindowLongW(HWND(l),GWL_STYLE)&BS_TYPEMASK)==BS_AUTORADIOBUTTON) return TRUE;
        if (commandLinks) {
            const auto id=(commandLinks==2 ? 310 : 210)+actions;
            Check(LOWORD(w)==id && HWND(l)==GetDlgItem(h,id),"original command link routing");
        }
        ++actions;
        return TRUE;
    }
    if (helpInspector && msg==WM_SYSCOMMAND && (w&0xfff0)==SC_CONTEXTHELP) {
        ++inspectorHelpCalls;
        return TRUE;
    }
    if (sourceMenu && msg==WM_COMMAND && !l && w==reportCommand) { ++reportCalls; return TRUE; }
    if (msg==WM_COMMAND && !l && w==0xefa0) Check(false,"old red reached business handler");
    if (msg==WM_CLOSE) {
        if (!finished && GetMenu(h)) { ++veto; return TRUE; }
        if (richNotice) Check(NoticeSelection(),"Rich Edit selection after detach");
        if (sourceMenu) {
            Check(SameReportMenus(GetMenu(h),0) && GetMenuItemID(reportPopup,0)==reportCommand,"original submenu restored");
            SendMessageW(h,WM_COMMAND,reportCommand,0);
            Check(reportCalls==2,"restored menu dispatch");
            printf("menuCalls=%d ",reportCalls);
        }
        Check(GetMenu(h)==sourceMenu && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
              (selectionMode ? SelectionsIntact(h) : imagingMode ? ImagingIntact(h) : progressMode ? ProgressIntact(h) : scrollMode ? ScrollIntact(h) : fieldMode ? FieldsIntact(h) : statusMode ? StatusIntact(h) :
               optionActions ? IsDlgButtonChecked(h,283)==BST_CHECKED : noticeMode ? choices && GetParent(choices)==h && IsWindowVisible(choices) :
               detailsMode ? DetailsIntact(h) :
               emptyMode ? choices && GetDlgItem(h,73)==choices && IsWindowEnabled(choices) :
               filtersMode ? GetWindowTextLengthW(choices)==6 :
               registeredMode ? SendMessageW(choices,CB_GETCURSEL,0,0)==0 :
               choiceMode ? SendMessageW(choices,LB_GETCURSEL,0,0)==1 :
               TabCtrl_GetItemCount(tab)==2 && TabCtrl_GetCurSel(tab)==0),"restore content and caption");
        printf("restored=1 failures=%d\n",failures);
        DestroyWindow(h);
        return TRUE;
    }
    if (msg==WM_DESTROY) PostQuitMessage(0);
    return FALSE;
}
void ExerciseTabPermissions(HWND h) {
    auto change=[&](int index) {
        TabCtrl_SetCurSel(tab,index);
        NMHDR notify{tab,UINT_PTR(GetDlgCtrlID(tab)),TCN_SELCHANGE};
        SendMessageW(h,WM_NOTIFY,notify.idFrom,LPARAM(&notify));
    };
    for (bool tracking : {false, true}) {
        auto highlight=[&]() {
            SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(GetMenu(h)));
        };
        if (tracking) {
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            highlight();
        } else Select(h,0xefa0);
        change(1);
        Check(GetMenuState(GetMenu(h),0,MF_BYPOSITION)&MFS_DISABLED,"tab locks system close");
        change(0);
        if (tracking) {
            // USER32 can highlight the same entry again before the menu exits.
            highlight();
            SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
            SendMessageW(h,WM_EXITMENULOOP,0,0);
        }
        SendMessageW(h,WM_COMMAND,0xefa0,0);
        Check(!veto && !(GetMenuState(GetMenu(h),0,MF_BYPOSITION)&MFS_DISABLED),
              tracking ? "reselected stale red during tracking" : "queued red after page change");
    }
    Check(pageChanges==4,"two page round trips");
    printf("pageChanges=%d stale=%d\n",pageChanges,veto);
}

void ExerciseFilters(HWND h) {
    Check(choices && Row(h,true,false),"sizing form left edge");
    if (!choices || !GetMenu(h)) { finished=true; return; }
    // Model a form creating a tab selector after its first paint.
    tab=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD,0,0,0,0,h,HMENU(678),GetModuleHandleW(nullptr),nullptr);
    if (tab) {
        TCITEMW item{};
        for (int index=0; index<2; ++index)
            Check(SendMessageW(tab,TCM_INSERTITEMW,index,LPARAM(&item))==index,"insert filter page");
        ExerciseTabPermissions(h);
        DestroyWindow(tab);
        tab=nullptr;
    } else Check(false,"dynamic tab creation");
    SetWindowTextW(choices,L"filter");
    SendMessageW(GetDlgItem(h,IDOK),BM_CLICK,0,0);
    Select(h,0xefa0);
    const auto style=GetWindowLongW(h,GWL_STYLE);
    SetWindowLongW(h,GWL_STYLE,style & ~WS_THICKFRAME);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    SetWindowLongW(h,GWL_STYLE,style);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    Check(!veto && actions==1 && Row(h,true,false),"filter command and stale close");
    Select(h,0xefa1);
    SendMessageW(h,WM_COMMAND,0xefa1,0);
    Check(IsIconic(h),"minimize filters");
    ShowWindow(h,SW_RESTORE);
    SetWindowLongW(h,GWL_EXSTYLE,GetWindowLongW(h,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    Check(Row(h,true,true) && (GetWindowLongW(h,GWL_STYLE)&WS_THICKFRAME),"mirror and sizing border");
    Select(h,0xefa0);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    Check(veto==1 && !mixed,"filter veto");
    printf("actions=%d veto=%d mixed=%d failures=%d\n",actions,veto,mixed,failures);
    fflush(stdout);
    finished=true;
}
void ExerciseTabs(HWND h) {
    Check(tab && Row(h,!sizingTabs,false),"physical left above tabs");
    if (!tab || !GetMenu(h)) { finished=true; return; }
    auto combo=FindWindowExW(h,nullptr,WC_COMBOBOXEXW,nullptr);
    auto tools=FindWindowExW(h,nullptr,TOOLBARCLASSNAMEW,nullptr);
    if (combo) {
        COMBOBOXEXITEMW option{};
        wchar_t text[]=L"Profile";
        option.mask=CBEIF_TEXT;
        option.pszText=text;
        Check((sizingTabs || tools) && SendMessageW(combo,CBEM_INSERTITEMW,0,LPARAM(&option))==0 &&
              SendMessageW(combo,CB_SETCURSEL,0,0)==0,"original profile selector");
    }
    ExerciseTabPermissions(h);
    if (combo) {
        const auto inner=HWND(SendMessageW(combo,CBEM_GETCOMBOCONTROL,0,0));
        Check(inner && GetParent(inner)==combo,"native combo child");
        for (bool queued : {false,true}) {
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            auto highlight=[&] { SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(GetMenu(h))); };
            auto finish=[&] {
                SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
                SendMessageW(h,WM_EXITMENULOOP,0,0);
            };
            highlight();
            if (queued) finish();
            SendMessageW(inner,CB_SHOWDROPDOWN,TRUE,0);
            Check(SendMessageW(inner,CB_GETDROPPEDSTATE,0,0)!=0,"profile list opened");
            SendMessageW(inner,CB_SHOWDROPDOWN,FALSE,0);
            Check(!SendMessageW(inner,CB_GETDROPPEDSTATE,0,0) && SendMessageW(combo,CB_GETCURSEL,0,0)==0,
                  "profile list closed without changing selection");
            if (!queued) { highlight(); finish(); }
            SendMessageW(h,WM_COMMAND,0xefa0,0);
            Check(!veto,"old close crossed extended combo");
        }
        printf("extendedDropdowns=2 stale=%d\n",veto);
    }
    // Applications can change pages without TCN_SELCHANGE, a new child
    // window, or a change to SC_CLOSE. Discard the old page's selection.
    if (!combo) {
        for (int index : {1, 0}) {
            Select(h,0xefa0);
            const auto before=TabCtrl_GetCurSel(tab);
            Check(TabCtrl_SetCurSel(tab,index)==before && TabCtrl_GetCurSel(tab)==index,
                  "direct selection without notification");
            SendMessageW(h,WM_COMMAND,0xefa0,0);
            Check(!veto && pageChanges==4,"previous page close must not reach the replacement page");
        }
        printf("directPages=2 stale=%d\n",veto);
    }
    HWND inactive{};
    for (HWND button=nullptr; (button=FindWindowExW(h,button,L"Button",nullptr))!=nullptr;) {
        if (queryTabs && !IsWindowEnabled(button)) { inactive=button; continue; }
        if ((GetWindowLongW(button,GWL_STYLE)&BS_TYPEMASK)<=BS_DEFPUSHBUTTON) SendMessageW(button,BM_CLICK,0,0);
    }
    if (sizingTabs) {
        Check(actions>=2 && (GetWindowLongW(h,GWL_STYLE)&WS_THICKFRAME),"sizing tab actions");
        if (queryTabs) {
            Select(h,0xefa2);
            SendMessageW(h,WM_COMMAND,0xefa2,0);
            Check(IsZoomed(h) && Row(h,true,false),"zoomed query tabs");
            Select(h,0xefa2);
            SendMessageW(h,WM_COMMAND,0xefa2,0);
            Check(!IsZoomed(h) && IsWindowEnabled(tab),"restored query tabs");
        }
    } else {
        Check(actions==3,"three original button commands");
        Select(h,0xefa1);
        SendMessageW(h,WM_COMMAND,0xefa1,0);
        Check(IsIconic(h),"minimize");
        ShowWindow(h,SW_RESTORE);
    }
    const auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    if (combo) Check((sizingTabs ? FindWindowExW(h,combo,WC_COMBOBOXEXW,nullptr)!=nullptr : GetParent(tools)==h) &&
                     SendMessageW(combo,CB_GETCURSEL,0,0)==0,"keep other controls and selection");
    if (queryTabs) Check(inactive && !IsWindowEnabled(inactive) && GetParent(inactive)==h,
                         "inactive query action after page and theme changes");
    Check(Row(h,!sizingTabs,true) && TabCtrl_GetCurSel(tab)==0,"mirror and theme keep selected page");
    Select(h,0xefa0);
    if (!combo) Check(TabCtrl_SetCurSel(tab,0)==0,"same page remains selected");
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    Check(veto==1 && !mixed,"close veto without mixed caption");
    printf("changes=%d buttons=%d veto=%d mixed=%d failures=%d\n",pageChanges,actions,veto,mixed,failures);
    fflush(stdout);
    finished=true;
}

INT_PTR CALLBACK Wizard(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_INITDIALOG) {
        SetWindowTextW(h,L"Wizard template");
        SetDlgItemTextW(h,3,L"Back");
        ShowWindow(GetDlgItem(h,3),SW_SHOWNA);
        SetDlgItemTextW(h,IDOK,L"Next");
        SetDlgItemTextW(h,IDCANCEL,L"Cancel");
        return TRUE;
    }
    if (msg==WM_NCPAINT && GetMenu(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION) ++mixed;
    if (msg==WM_PAINT && IsWindowVisible(h) && !GetPropW(h,L"Macdows.WindowStyler.Sample.FirstVisiblePaint"))
        SetPropW(h,L"Macdows.WindowStyler.Sample.FirstVisiblePaint",reinterpret_cast<HANDLE>(UINT_PTR(Row(h,true,false) ? 2 : 3)));
    if (msg==WM_COMMAND && l && HIWORD(w)==BN_CLICKED) {
        int id=LOWORD(w);
        if (id==IDCANCEL) { ++cancelled; return TRUE; }
        if (id!=IDOK && id!=3) return FALSE;
        bool advance=id==IDOK;
        if (advance) {
            ++next;
            struct { DLGTEMPLATE dialog; WORD menu,cls,title; } area{};
            area.dialog.style=WS_CHILD|WS_VISIBLE|DS_CONTROL;
            area.dialog.cx=80; area.dialog.cy=26;
            page=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&area.dialog,h,Content,0);
        } else {
            ++back;
            if (page) DestroyWindow(page);
            page=nullptr;
        }
        EnableWindow(GetDlgItem(h,IDCANCEL),!advance);
        EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|(advance ? MF_GRAYED : MF_ENABLED));
        return TRUE;
    }
    if (msg==WM_COMMAND && !l && w==0xefa0) Check(false,"stale command reached application");
    if (msg==WM_CLOSE) {
        if (!finished && GetMenu(h)) { ++veto; return TRUE; }
        Check(!GetMenu(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
              IsWindowEnabled(GetDlgItem(h,IDCANCEL)),"detach");
        printf("restored=1 failures=%d\n",failures);
        DestroyWindow(h);
        return TRUE;
    }
    if (msg==WM_DESTROY) PostQuitMessage(0);
    return FALSE;
}
#include "WiaDialogs.inc"
}

int wmain(int argc,wchar_t **argv) {
    const wchar_t* resourcePath = argc==5 && !wcscmp(argv[3],L"--status") ? argv[4] : nullptr;
    if (resourcePath) --argc;
    if (argc==4 && !wcscmp(argv[3],L"--wia-pages")) return WiaDialogs(argv[1],argv[2]);
    sizingTabs=argc==4 && !wcscmp(argv[3],L"--sizing-tabs");
    const bool tabs=sizingTabs || (argc==4 && !wcscmp(argv[3],L"--tabs"));
    imagingMode=argc==4 && !wcscmp(argv[3],L"--imaging");
    minProgress=argc==4 && !wcscmp(argv[3],L"--min-progress");
    progressMode=minProgress || (argc==4 && !wcscmp(argv[3],L"--progress"));
    outputMode=argc==4 && !wcscmp(argv[3],L"--output");
    fieldMode=argc==4 && !wcscmp(argv[3],L"--fields");
    messageMode=argc==4 && !wcscmp(argv[3],L"--message");
    statusMode=argc==4 && !wcscmp(argv[3],L"--status");
    const bool optionNotice=argc==4 && !wcscmp(argv[3],L"--option-notice");
    selectionMode=argc==4 && !wcscmp(argv[3],L"--selections");
    scrollMode=argc==4 && !wcscmp(argv[3],L"--scroll-fields");
    noticeMode=argc==4 && (messageMode || selectionMode || scrollMode || optionNotice || fieldMode || statusMode || outputMode || !wcscmp(argv[3],L"--notice") || !wcscmp(argv[3],L"--about"));
    listPolicyMode=argc==4 && !wcscmp(argv[3],L"--list-policy");
    detailsMode=listPolicyMode || (argc==4 && !wcscmp(argv[3],L"--details"));
    choiceMode=argc==4 && !wcscmp(argv[3],L"--choice");
    registeredMode=argc==4 && !wcscmp(argv[3],L"--registered");
    earlyAction=argc==4 && !wcscmp(argv[3],L"--early-action");
    emptyMode=earlyAction || (argc==4 && !wcscmp(argv[3],L"--empty"));
    filtersMode=argc==4 && !wcscmp(argv[3],L"--filters");
    if (argc!=3 && !imagingMode && !progressMode && !noticeMode && !detailsMode && !filtersMode && !emptyMode && !registeredMode && !tabs && !choiceMode) return 2;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_TAB_CLASSES|ICC_USEREX_CLASSES|ICC_BAR_CLASSES};
    if (sizingTabs) controls.dwICC|=ICC_LISTVIEW_CLASSES|ICC_ANIMATE_CLASS;
    if (detailsMode) controls.dwICC=ICC_LISTVIEW_CLASSES|ICC_TREEVIEW_CLASSES|ICC_ANIMATE_CLASS|ICC_LINK_CLASS;
    if ((tabs || filtersMode || detailsMode) && !InitCommonControlsEx(&controls)) return 7;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    FILE *log{};
    if (_wfreopen_s(&log,argv[2],L"w",stdout)) return 3;
    std::ifstream in(argv[1],std::ios::binary|std::ios::ate);
    auto n=in.tellg();
    if (!in || (emptyMode ? n<52 : n<64) || n>65536) return 4;
    std::vector<char> bytes(static_cast<size_t>(n));
    if (!in.seekg(0).read(bytes.data(),n)) return 5;
    std::vector<char> bare;
    if (messageMode || selectionMode || scrollMode || optionNotice || fieldMode || statusMode || outputMode || imagingMode || progressMode || emptyMode) {
        auto fingerprint=[](std::vector<char>& data) -> std::wstring {
            UCHAR digest[32]{};
            if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,reinterpret_cast<PUCHAR>(data.data()),
                           ULONG(data.size()),digest,sizeof(digest))) return {};
            wchar_t hex[65]{};
            for (unsigned i=0;i<32;++i) swprintf_s(hex+2*i,3,L"%02x",unsigned(digest[i]));
            return hex;
        };
        auto digest=fingerprint(bytes);
        deferredEditor=digest==L"512c93356c834770fca27fb18e6271ede046e5679587c3448ef9be8fec2e3bba";
        if (resourcePath && !deferredEditor && digest!=L"f2f082e99ad05edfafd3f193d2870ecd9dcb7c88a172b7c190c6a316f88934db") return 8;
        if (messageMode) {
            richNotice=digest==L"465ef4ebbcdffaf81b26271383ea8be9f374f477e6fd64a1f94c2b92e895d93a";
            if (richNotice && !LoadLibraryExW(L"riched20.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32)) return 8;
            linkNotice=digest==L"8025ac965ffa172d2ca688279d7caa0ea13f99ff64c404127ab7a6e1408affb8" ||
                       digest==L"f9f755e017b776debe20635f2b2c4a08b14ab754b07762f9819ae4186138aba5";
            if (digest==L"2a88ed96c41f65b88369dc5f7357135a84302af3a3c656de78417d9bf4b5af0e") commandLinks=2;
            if (digest==L"b4930f4d9c44f1e2c2274943674e046efd3e06f5c8e1889c3cf7698a1d08afbd") commandLinks=3;
            if (linkNotice || commandLinks) controls.dwICC|=ICC_LINK_CLASS;
            if (!richNotice && !linkNotice && !commandLinks && digest!=L"4dce277e2f757cc3c61c284e45f3d8970a77d3954710b84e2e03033ece039e08" &&
                digest!=L"2213fd571b3c35ab7ace427d436d56b1ac4f68f39f0c8ecdaca53edf000ddc2a" &&
                digest!=L"fc92f3420af152c22c2d6603e561f2e2a1f9d2835875d92db19d34a622920188") return 8;
        } else if (selectionMode) {
            if (digest!=L"f91765aaff1c452cdb9bdc67fd07112a84a9b22560d8a6d315d056c98be73079" &&
                digest!=L"0e82b736829aebc07cddd1959759907a914ba185e39ef3220efdca6f41ad4243" &&
                digest!=L"ce1b81ed3875dc47965b1804547fd74cff41b449bf658c44dc720502640b9095" &&
                digest!=L"0e4138e5c4381a4877c6d0417c9cece20b88fd2441ac86d54b8064c627a68c2c" &&
                digest!=L"64c859c17cc6558deea21030cd0f822984c10624091fb12a087e75ef62fe4d87") return 8;
            if (!LoadLibraryExW(L"riched20.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32)) return 8;
        } else if (scrollMode) {
            if (digest!=L"f51c5325a246df0002ff4f078d581416decade1c99c9945cb635f3e4f084a80f" &&
                digest!=L"c352b5e7c7f7f6f25dbea28d20f59ae5675c19f58cca90dd3496ee92c5bde073" &&
                digest!=L"b634a74e2bf3724a7a1d191bba88b273be66bd7c68096ea2e7e440ad3cbb19b0" &&
                digest!=L"34ce1e9c08034b442a9df503a213f86287679f2745bc95e624846298feaae0d3") return 8;
            WNDCLASSW cls{};
            cls.lpfnWndProc=DefWindowProcW;
            cls.hInstance=GetModuleHandleW(nullptr);
            for (auto name : {L"Hex",L"ColumnListBox"}) {
                cls.lpszClassName=name;
                if (!RegisterClassW(&cls)) return 8;
            }
        } else if (fieldMode) {
            const bool addressForm=digest==L"f0abb7e8df140551b63ce61b16ea4cc346f8d23e5e06dad1c0498d10feaacc0d" ||
                digest==L"f5edd074931513e9367720a175bd1bb3c7e51f5a9d9d77bafcfbc48e1da71147";
            if (addressForm && !InitNetworkAddressControl()) return 7;
            if (!addressForm && digest!=L"c73e22bd45b8767bf31fb85259bcb5c9e8396a83ceeab574609f22ce078f8e69" &&
                digest!=L"49acaabfabff3728120492f1a466e6fff0f48bb2eed19fa7d396b2c28a6a7d81" &&
                digest!=L"20c408fb7ddfa7bd11c06574d06e77802a966043d847ddc7e1d80d67413e5f79" &&
                digest!=L"a57a77ac044bafff33ff26c326f5bfd33e04198788f75ef47bbb35020b93c380" &&
                digest!=L"36864e283648d91700fff1becfe04db85706f1164012d4151b68110281431906" &&
                digest!=L"45adc97907dcf4fe9bfa24af05bdc502c2abad5549e0deed287033bd0e662f53" &&
                digest!=L"aecbff391434f6c36850c1da325b101921f92bf74be11133c3fe6efd226f3aa2") return 8;
            controls.dwICC=ICC_DATE_CLASSES|ICC_UPDOWN_CLASS|ICC_BAR_CLASSES|ICC_LINK_CLASS|ICC_INTERNET_CLASSES;
            if (!InitCommonControlsEx(&controls)) return 7;
        } else if (optionNotice) {
            if (digest==L"806bc1b20ea2c0fedc33a757e8638c1edba3994966a5c1e1a364b35e32060e92") optionActions=1;
            else if (digest==L"442c1068b9cf21b8ac8b27cd6c3e25dc8a70f37bf658e1ca023442a28d970132") optionActions=2;
            else if (digest==L"9a99fbc1dd2c89fab7353ec302a95684fe2403899f75684a3c02ac22720b3540") optionActions=4;
            else return 8;
        } else if (statusMode) {
            richNotice=digest==L"04bce99a988e9fbec628801f0489ddcee949d20c1a4c1e1ae24fc415bca51492";
            if (richNotice && !LoadLibraryExW(L"riched20.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32)) return 8;
            bitmapStatus=digest==L"c8aba0db8c28a1f202a4b640feea3f8c92d4c51214bf26dec24ddbf2f68dd20e" ||
                         digest==L"c13496a715d1976bd5e15cc7d5cf6609afcaf38131351490e1441169de2b35e9";
            if (bitmapStatus && !RegisterStatusClasses()) return 7;
            helpInspector=digest==L"26550ac0531dc78b5c79a3584219b7f9bda5c360e8ae1d07fd2e128c894ce450" ||
                          digest==L"a0a9f020e8a89582524c43948e817ffa76012f10a289324af38b81e3b236b741" ||
                          digest==L"b624b50d2894e888908622b721c9092d1d029250e3caf56ab950e20caaafcc22" ||
                          digest==L"9a824998bcbefe73b944c5affc8856166b3409718ee8d18a4fafcbe996c6571b" ||
                          digest==L"d60f544770df85d91642ea475cb935915b4c9991f2e31b4f21f42c9a00f86ae7" ||
                          digest==L"e1f3d802ac36dbe7e780ab181ffc89d0859d3d972b68515229fade8055b52a40" ||
                          digest==L"8065658e710d616f6d211be1d34903b92a3eb31163dbe41083c727b19bf4f3d6";
            framedText=digest==L"38077f272d351d6ed06febc63b81769a162d8e65bc7e94abf826f0005e22f2cd";
            linkedReport=digest==L"3251b30755ea2bcdde9835ff06af7e63f2fccaa2cfd3fb373f274ed8d9da7247";
            if (!helpInspector && !framedText && !linkedReport &&
                digest!=L"512c93356c834770fca27fb18e6271ede046e5679587c3448ef9be8fec2e3bba" &&
                digest!=L"c8aba0db8c28a1f202a4b640feea3f8c92d4c51214bf26dec24ddbf2f68dd20e" &&
                digest!=L"c13496a715d1976bd5e15cc7d5cf6609afcaf38131351490e1441169de2b35e9" &&
                digest!=L"750a2e9dc2fc47cc3db22ef2b3f3f7de7ff31c7ef43efe62a5940d0b672464ad" &&
                digest!=L"103838d15d388ffa04be8a0d52c6a546b984ec67895f07bfb47edf1f2f238364" &&
                digest!=L"8b52e9b29dcdd1501dac5ab6ea0ba403f31cdd0f8656c2e2a39eeb5a5dc86b31" &&
                digest!=L"20c7c8d388a03223de2530ec15325434415e5c067a7a73f03bd04f981a8bb70f" &&
                digest!=L"47bdfbfadb4cc98dbe0e9044de1f89839a7a9306d068b101ac11081b5b2b8e67" &&
                digest!=L"15dbe6e0ffe262537751c9bc2cce0c5506dce07f49217fde452f9ec3e71ab34e" &&
                digest!=L"cad0c599d2835a85248321e8d24fd1ef9ec9c583a818376b9593f928fa3f3568" &&
                digest!=L"04bce99a988e9fbec628801f0489ddcee949d20c1a4c1e1ae24fc415bca51492" &&
                digest!=L"709ac83e3ce98e8aa283b84fb908bfec912aeb976d0c2aeb12616e9b59c5e667" &&
                digest!=L"02fbaa1431e1a17c264f6044ea708bcc262b31badacc1991d2d9719d4dd61b80" &&
                digest!=L"7b7c2c6e26f5d90fd91a41e613b6d826d3a630582fce61c5c343ddefd41ec27e" &&
                digest!=L"f2f082e99ad05edfafd3f193d2870ecd9dcb7c88a172b7c190c6a316f88934db" &&
                digest!=L"705c2fbc3f6fd25a05088ef163d0de69ac0db00027f9f7998d64d85d31ba3ae9" &&
                digest!=L"146e47e999e604f38c39078217789e09287a8080b399b181100fe9067f0b7c78" &&
                digest!=L"1fc630cb673c8932c4feed1c106c5f91c159939f5b4177c43daf3b4a571ca6fa" &&
                digest!=L"8d7c2cd34b9c527321d48f7ae70fe3ffee5a57099c9e3456c0fe855756faa35c" &&
                digest!=L"380bc695a4d3ac878b40ad075cb2ee6cfba61f0fc41cafc1e3c8c7112c256196" &&
                digest!=L"a38932cc64298e974f26b62c7570279de7fc3e34b5e7152118a34709087a0d6f" &&
                digest!=L"d8c53ae8852299283554b70e61b1fc688bf05c34fa9bde9cf01fb45ad7dd7eb6" &&
                digest!=L"e3047f6b9ffcfc7a581aa59505f0e0a9d07b2b20e345b433f980b6adaccae3da" &&
                digest!=L"36730a623d0fedb55eda9fe05f0a58ba06d635bf6425e24f7fa67cc11f2ec947" &&
                digest!=L"6571cb5ade4fa683ca3d26e4f618abb72763626d9cad2d1c1bae1d657c14f527" &&
                digest!=L"971130df67e8f3dd33272ef9a38d897a33be9e212e380de330fa91e5ff408a6b" &&
                digest!=L"544b37b1cb37bbd963eb307694a89bdb0dccbd3ca7158aa1ae4eb7670958c3dc" &&
                digest!=L"0ecd886bf02d05ddacd58ac136e20a6277776e613a3094801859a9524c945829" &&
                digest!=L"3b9c16db26f9561f060dd59ee68eefd033a26bd57d3f4e207cf4b24d5470420c" &&
                digest!=L"3dad854d2885630fbab3d40574444538d525164d00ebdeedbb54cc60b9619ef9" &&
                digest!=L"08b22f137f6a395aac503578496c1ae02de9cc9825e948e3ca8cc9caa88bf98f" &&
                digest!=L"4c719af047144eca0ada49305d9fc1c2494604fcdd7cbdd5a47664a53fdfa507" &&
                digest!=L"fd5dc94c5342cce78ebf406133f655e3644b151aa52c29f054f777415d450425" &&
                digest!=L"135b0ec142b22b45e96cf4a77e7b633056e2ee38dab5e5f39f0ca84afa7a5531" &&
                digest!=L"99b20ecd7b5fcb32807fb7a278c9e2f472c196f2622e136be7842b6a3c8d6bd9") return 8;
            controls.dwICC=ICC_LISTVIEW_CLASSES|ICC_PROGRESS_CLASS|ICC_LINK_CLASS|ICC_UPDOWN_CLASS;
            if (!InitCommonControlsEx(&controls)) return 7;
        } else if (outputMode) {
            if (digest==L"1e76eb02bf7223cb0d97848840df07612f805d760c7194aaa16a1b418d556c4b") {
                if (!LoadLibraryExW(L"Msftedit.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32)) return 8;
            } else if (digest==L"f0f4f7473c98a8b4814f3262dad04d8185c7a01cc496b8fefe91941d5c4a323b") {
                dualReport=true;
                controls.dwICC=ICC_LISTVIEW_CLASSES;
                if (!InitCommonControlsEx(&controls)) return 7;
            } else if (digest!=L"0c7f1b28bc67cda0c50ea355949b7940317d31f6745e6a14052eed85e0f1bf69") return 8;
        } else if (imagingMode) {
            if (digest!=L"19ad45ac9367964b725ffa449f7ba658ada076b385e4fb4172c48bed94e98450" &&
                digest!=L"1e873378751f452081145ac9db521014baedd93236fc011d438ada17ec98d8ab" &&
                digest!=L"5305114d23ac30a86b0bb99766ae1e44b1b4f47afbcdd1cca8b40cb1a644814c" &&
                digest!=L"ec8c442f39b30fcb98312cd5553ce443b37d773f63a3683ff23a67829bf4c2c9") return 8;
            controls.dwICC=ICC_LISTVIEW_CLASSES;
            if (!InitCommonControlsEx(&controls)) return 7;
            // Preserve the original template and child styles without a device.
            // These two private controls are inert in the fixture.
            WNDCLASSW cls{};
            cls.lpfnWndProc=DefWindowProcW;
            cls.hInstance=GetModuleHandleW(nullptr);
            for (auto name : {L"WiaPreviewControlFrame",L"WiaTextControl"}) {
                cls.lpszClassName=name;
                if (!RegisterClassW(&cls)) return 8;
            }
        } else if (minProgress) {
            controls.dwICC=ICC_ANIMATE_CLASS|ICC_PROGRESS_CLASS|ICC_LINK_CLASS;
            if (!InitCommonControlsEx(&controls)) return 7;
            linkedProgress=digest==L"82766ebf22bd1cd095a124939208a3b61e4f263452dc46a4045eb6e49bd10e4e";
            stripProgress=linkedProgress || digest==L"929356d9c115218ed9d7bbad3120ae5e1abdfbeb0b91c0dc33fe3e4080623216";
            if (!stripProgress && digest!=L"960a7953510d76fcddd886cfda127c14ae3923f29e23e9b32ed6b7a5131aa46f") return 8;
        } else if (progressMode) {
            controls.dwICC=ICC_ANIMATE_CLASS|ICC_PROGRESS_CLASS;
            if (!InitCommonControlsEx(&controls)) return 7;
            if (digest!=L"68b365534b23debf987d83a8f2ba299705353bdc3f45d2bbd20737aacc306c07") return 8;
            std::wstring file(argv[1]);
            const wchar_t* id=L"88b89d59cbe3b8250decd76307eaec40a823ab003ed0647394b03e7abf85baad";
            file=file.substr(0,file.find_last_of(L"/\\")+1)+id+L".dlg";
            std::ifstream second(file.c_str(),std::ios::binary|std::ios::ate);
            const auto length=second.tellg();
            if (!second || length<64 || length>65536) return 8;
            bare.resize(size_t(length));
            if (!second.seekg(0).read(bare.data(),length) || fingerprint(bare)!=id) return 8;
        } else {
            const bool late=digest==L"eefcb6b81feb9c6f6daeef46d269f5b90e21fbe34b5ef5c2eb18531577461be6" ||
                digest==L"f85cf6d08ce1410be54c0bfcc5d5a76def9766f506c755c5fee6fcc0cb978c28" ||
                digest==L"5611a1355f555cde98f7c4522c3674e17828b44446f492c79955207a747c83bd" ||
                digest==L"5e90a9991288275609708997c40a9b38212b15e1251ccd0f9c84bfff55b1442c" ||
                digest==L"abc6c7b61cf3509920eb69f10e327f5a7431d4ce31927bfcb701cd778f83d654" ||
                digest==L"5d92a9cf036a05c1319a82a067ee7d13c0a98add0c43333df7af45f985cc0f91" ||
                digest==L"4bd1fc6be629b99e3ae6e85a8c9108f508dde790900a1f75634c80c414a3e5a0" ||
                digest==L"ba268e91d7055177655ae25600b325e4afce1661e9ddbefbdf4979fd703dde3a" ||
                digest==L"e6728fc336cc96a7042a28d2eeb82009b3e5a969173a22e39795a1badc24ef1e" ||
                digest==L"3c9c17ad8b34f3dbecb4e6cdfd6df07b3767b1e594916c338d82fc92d886444d" ||
                digest==L"f8816affd81dc4cb8b409397d50287f377f8f1e9af52b1de5edc827b7660aee2" ||
                digest==L"933869b7ec68ca886c899eaa3e5f48cf57105f5faaaf01a86628850433655081" ||
                digest==L"dc4ef9f5330aa98bca56589f36ad6704f67b37cd0cb6c5961f85d8d6acd57d19" ||
                digest==L"8b1251241c4af1a7783b8e6218464a36057b86b198e38d2b2b98611ab3a46a2e";
            const auto hex=digest.c_str();
            const bool custom=!wcscmp(hex,L"96a2fc243fc7b3b64bd91d281d8770d2e878304a96d984fe287a81d845d56e2c");
            emptyMin=custom || !wcscmp(hex,L"5215ece0ef785d0a482e7be0650c40c3668eaee2657695af780e262da5adf73e");
            if (!late && !emptyMin && wcscmp(hex,L"4cf716efaf68e0cb2ec45ec55d291050b5712b05653cae68edbb999f803d2a98") &&
                wcscmp(hex,L"d0cfc1d35026489c5e6ec158a0380e46b1f3f713a49a66771559d29d007a9e86")) return 8;
            if (custom) {
                constexpr wchar_t name[]=L"TitleHost.x";
                memcpy(bytes.data()+28,name,sizeof(name));
                WNDCLASSW cls{};
                cls.lpfnWndProc=DefDlgProcW;
                cls.cbWndExtra=DLGWINDOWEXTRA;
                cls.hInstance=GetModuleHandleW(nullptr);
                cls.hbrBackground=GetSysColorBrush(COLOR_BTNFACE);
                cls.lpszClassName=name;
                if (!RegisterClassW(&cls)) return 8;
            }
        }
    }
    if (registeredMode && !RegisterTemplate(bytes)) return 8;
    HINSTANCE resources=GetModuleHandleW(nullptr);
    if (resourcePath) {
        resources=LoadLibraryExW(resourcePath,nullptr,LOAD_LIBRARY_AS_DATAFILE|LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        if (!resources) return 8;
        reportCommand=1;
    }
    HWND h=CreateDialogIndirectParamW(resources,
        reinterpret_cast<const DLGTEMPLATE*>(bytes.data()),nullptr,(imagingMode || progressMode || noticeMode || detailsMode || filtersMode || emptyMode || registeredMode || tabs || choiceMode) ? Tabbed : Wizard,0);
    if (!h) { printf("create error=%lu\n",GetLastError()); return 6; }
    ShowWindow(h,SW_SHOWNORMAL);
    UpdateWindow(h);
    if (selectionMode) ExerciseSelections(h); else if (imagingMode) ExerciseImaging(h); else if (progressMode) ExerciseProgress(h,bare); else if (noticeMode) ExerciseNotice(h); else if (detailsMode) ExerciseDetails(h); else if (filtersMode) ExerciseFilters(h); else if (emptyMode) ExerciseEmpty(h); else if (registeredMode) ExerciseRegistered(h); else if (choiceMode) ExerciseChoice(h); else if (tabs) ExerciseTabs(h); else Exercise(h);
    MSG msg{};
    while (GetMessageW(&msg,nullptr,0,0)>0) {
        if (!IsDialogMessageW(h,&msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    return failures || !finished ? 1 : 0;
}
