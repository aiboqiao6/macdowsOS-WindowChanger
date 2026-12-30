// Standalone windowed or DirectComposition WebView2 controller, using a disposable local profile.
#include <windows.h>
#include <wrl.h>
#include <dcomp.h>
#include <WebView2.h>
#include <cstdio>
#include <string>
#include <memory>
#include "../../win32-frame-role.h"
using namespace Microsoft::WRL;
namespace {
FILE *logFile;
bool inspect, early, blank, cold, bare, customFrame, mixed, composition, positional, nested, bars, tabbed, multiple, navigation, splitTabs, listNavigation, paneTabs;
HMENU originalMenu;
std::wstring reloadUri;
LPCWSTR existingController;
PROCESS_INFORMATION process{};
HWND primary;
ULONGLONG deadline;
bool stopping;
const UINT test=RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
int errors, actions, vetoes, mainCloses;
constexpr UINT exercise = WM_APP+1, finish = WM_APP+2;
constexpr UINT red = 0xefa0, yellow = red+1, green = red+2, title = red+3, business = 701;
void Check(bool condition, const wchar_t *label) {
    if (!condition) ++errors;
    fwprintf(logFile,L"%s %s\n",condition ? L"PASS" : L"FAIL", label);
    fflush(logFile);
}
ComPtr<ICoreWebView2Environment> environment;
struct Window {
    HWND hwnd{}, address{}, go{}, pane{};
    HWND tabs{}, notes{}, otherPane{}, tree{}, secondTabs{}, secondNotes{};
    HWND PreviewParent() const { return secondTabs ? secondTabs : PageParent(); }
    ComPtr<ICoreWebView2Controller> preview;
    HTREEITEM overview{}, detail{};
    HWND tabPane{};
    static LRESULT CALLBACK PaneMessage(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data) {
        if (msg==WM_NCDESTROY) RemoveWindowSubclass(h,PaneMessage,id);
        // A clipping pane owns the native notifications itself.
        if (msg==WM_NOTIFY && l && reinterpret_cast<NMHDR*>(l)->code==TCN_SELCHANGE) {
            reinterpret_cast<Window*>(data)->SwitchPage();
            return 0;
        }
        return DefSubclassProc(h,msg,w,l);
    }
    void AddNavigation() {
        if (listNavigation) {
            tree=CreateWindowW(WC_LISTVIEWW,nullptr,WS_CHILD|WS_VISIBLE|WS_TABSTOP|LVS_REPORT|LVS_SINGLESEL,
                               0,0,1,1,hwnd,HMENU(706),GetModuleHandleW(nullptr),nullptr);
            LVCOLUMNW column{};
            column.mask=LVCF_TEXT|LVCF_WIDTH;
            column.pszText=const_cast<LPWSTR>(L"Section");
            column.cx=100;
            ListView_InsertColumn(tree,0,&column);
            for (auto name : {L"Overview",L"Detail"}) {
                LVITEMW item{};
                item.mask=LVIF_TEXT;
                item.pszText=const_cast<LPWSTR>(name);
                item.iItem=ListView_GetItemCount(tree);
                ListView_InsertItem(tree,&item);
            }
            ListView_SetItemState(tree,0,LVIS_SELECTED,LVIS_SELECTED);
            Check(tree && ListView_GetItemCount(tree)==2 && ListView_GetHeader(tree),L"report navigation created");
            return;
        }
        tree=CreateWindowW(WC_TREEVIEWW,nullptr,WS_CHILD|WS_VISIBLE|WS_TABSTOP|TVS_SHOWSELALWAYS,
                           0,0,1,1,hwnd,HMENU(706),GetModuleHandleW(nullptr),nullptr);
        auto add=[&](LPCWSTR name) {
            TVINSERTSTRUCTW item{};
            item.hParent=TVI_ROOT;
            item.hInsertAfter=TVI_LAST;
            item.item.mask=TVIF_TEXT;
            item.item.pszText=const_cast<LPWSTR>(name);
            return TreeView_InsertItem(tree,&item);
        };
        overview=add(L"Overview");
        detail=add(L"Detail");
        Check(tree && overview && detail && TreeView_SelectItem(tree,overview), L"navigation created");
    }
    HWND PageParent() const { return tabs ? tabs : hwnd; }
    HWND ViewParent() const { return pane ? pane : PageParent(); }
    void AddTabs() {
        if (splitTabs) {
            secondTabs=CreateWindowW(WC_TABCONTROLW,nullptr,WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN|WS_TABSTOP,
                0,0,1,1,hwnd,HMENU(707),GetModuleHandleW(nullptr),nullptr);
            for (auto name : {L"Preview",L"Details"}) {
                TCITEMW page{TCIF_TEXT};
                page.pszText=const_cast<wchar_t*>(name);
                TabCtrl_InsertItem(secondTabs,TabCtrl_GetItemCount(secondTabs),&page);
            }
            secondNotes=CreateWindowW(L"Edit",L"details",WS_CHILD|WS_TABSTOP|ES_MULTILINE,
                0,0,1,1,secondTabs,HMENU(708),GetModuleHandleW(nullptr),nullptr);
            Check(secondTabs && secondNotes && TabCtrl_GetItemCount(secondTabs)==2,L"second browser group created");
        }
        if (paneTabs) {
            tabPane=CreateWindowW(L"Static",nullptr,WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS|WS_CLIPCHILDREN,
                                  0,0,1,1,hwnd,nullptr,GetModuleHandleW(nullptr),nullptr);
            Check(tabPane && SetWindowSubclass(tabPane,PaneMessage,1,DWORD_PTR(this)),L"native tab pane created");
        }
        tabs=CreateWindowW(WC_TABCONTROLW,nullptr,WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN|WS_TABSTOP,
            0,0,1,1,tabPane ? tabPane : hwnd,HMENU(704),GetModuleHandleW(nullptr),nullptr);
        for (auto name : {L"Browser",multiple && !splitTabs ? L"Preview" : L"Notes"}) {
            TCITEMW page{TCIF_TEXT};
            page.pszText=const_cast<wchar_t*>(name);
            TabCtrl_InsertItem(tabs,TabCtrl_GetItemCount(tabs),&page);
        }
        if (!multiple || splitTabs) notes=CreateWindowW(L"Edit",L"draft",WS_CHILD|WS_TABSTOP|ES_MULTILINE,
            0,0,1,1,tabs,HMENU(705),GetModuleHandleW(nullptr),nullptr);
        Check(tabs && (multiple || notes) && TabCtrl_GetItemCount(tabs)==2,L"original tab pages created");
    }
    void SwitchPage() {
        const bool web=TabCtrl_GetCurSel(tabs)==0;
        if (notes) ShowWindow(notes,web ? SW_HIDE : SW_SHOWNA);
        if (secondTabs) {
            const bool showing=TabCtrl_GetCurSel(secondTabs)==0;
            ShowWindow(secondNotes,showing ? SW_HIDE : SW_SHOWNA);
            preview->put_IsVisible(showing);
            if (otherPane) ShowWindow(otherPane,showing ? SW_SHOWNA : SW_HIDE);
        } else if (preview) preview->put_IsVisible(!web);
        if (!secondTabs && otherPane) ShowWindow(otherPane,web ? SW_HIDE : SW_SHOWNA);
        if (controller) controller->put_IsVisible(web);
        if (pane) ShowWindow(pane,web ? SW_SHOWNA : SW_HIDE);
    }
    void CheckTabs(bool programmatic, bool right=false) {
        const auto target=right ? secondTabs : tabs;
        auto menu=GetMenu(hwnd);
        auto switchTo=[&](int index) {
            if (programmatic) {
                TabCtrl_SetCurSel(target,index);
                SwitchPage();
            } else {
                SendMessageW(target,WM_KEYDOWN,index ? VK_RIGHT : VK_LEFT,0);
            }
            BOOL shown{}, second{};
            if (secondTabs) {
                Check(TabCtrl_GetCurSel(target)==index && !!IsWindowVisible(right ? secondNotes : notes)==!!index &&
                      SUCCEEDED(controller->get_IsVisible(&shown)) && !!shown==(right || !index) &&
                      SUCCEEDED(preview->get_IsVisible(&second)) && !!second==(!right || !index) &&
                      GetMenu(hwnd)==menu, right ? L"second tab selection preserves first browser" :
                                                 L"native tab selection preserves second browser");
                return;
            }
            const bool other=preview ? SUCCEEDED(preview->get_IsVisible(&second)) && !!second==!!index :
                                       !!IsWindowVisible(notes)==!!index;
            Check(TabCtrl_GetCurSel(tabs)==index && other &&
                  SUCCEEDED(controller->get_IsVisible(&shown)) && !!shown==!index && GetMenu(hwnd)==menu,
                  preview ? L"native tab selection switches independent controllers" :
                            L"native tab selection keeps title and swaps browser and notes");
        };
        switchTo(1);
        switchTo(0);
    }
    HMENU firstRow{};
    int presses{}, toolCommands{};
    HWND tools{}, status{};
    void AddBars() {
        tools=CreateWindowW(TOOLBARCLASSNAMEW,nullptr,WS_CHILD|WS_VISIBLE|CCS_TOP|TBSTYLE_LIST,
            0,0,0,0,hwnd,nullptr,GetModuleHandleW(nullptr),nullptr);
        SendMessageW(tools,TB_BUTTONSTRUCTSIZE,sizeof(TBBUTTON),0);
        TBBUTTON item{};
        item.iBitmap=I_IMAGENONE;
        item.idCommand=red;
        item.fsState=TBSTATE_ENABLED;
        item.fsStyle=BTNS_BUTTON|BTNS_AUTOSIZE|BTNS_SHOWTEXT;
        item.iString=INT_PTR(L"Refresh");
        Check(SendMessageW(tools,TB_ADDBUTTONSW,1,LPARAM(&item))!=0,L"toolbar command created");
        status=CreateWindowW(STATUSCLASSNAMEW,nullptr,WS_CHILD|WS_VISIBLE|CCS_BOTTOM,
            0,0,0,0,hwnd,nullptr,GetModuleHandleW(nullptr),nullptr);
        SendMessageW(status,SB_SETTEXTW,0,LPARAM(L"Ready"));
    }
    void CheckBars() {
        const int before=toolCommands;
        // Exercise the application's own toolbar using its native hit target.
        RECT button{};
        Check(SendMessageW(tools,TB_GETRECT,red,LPARAM(&button))!=0,L"original toolbar button available");
        const LPARAM hit=MAKELPARAM((button.left+button.right)/2,(button.top+button.bottom)/2);
        SendMessageW(tools,WM_LBUTTONDOWN,MK_LBUTTON,hit);
        SendMessageW(tools,WM_LBUTTONUP,0,hit);
        wchar_t text[64]{};
        SendMessageW(status,SB_GETTEXTW,0,LPARAM(text));
        Check(GetParent(tools)==hwnd && IsWindowVisible(tools) && toolCommands==before+1 &&
              GetParent(status)==hwnd && IsWindowVisible(status) && !wcscmp(text,L"Refreshed"),
              L"toolbar invokes same-id command and updates original status");
    }
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<IDCompositionDesktopDevice> device;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual2> visual;
    ComPtr<ICoreWebView2CompositionController> browser;
    HRESULT Connect(ICoreWebView2CompositionController *view) {
        browser=view;
        HRESULT hr=DCompositionCreateDevice2(nullptr,IID_PPV_ARGS(&device));
        if (SUCCEEDED(hr)) hr=device->CreateTargetForHwnd(ViewParent(),TRUE,&target);
        if (SUCCEEDED(hr)) hr=device->CreateVisual(&visual);
        if (SUCCEEDED(hr)) hr=target->SetRoot(visual.Get());
        if (SUCCEEDED(hr)) hr=browser->put_RootVisualTarget(visual.Get());
        if (SUCCEEDED(hr)) hr=device->Commit();
        return hr;
    }
    void Disconnect() {
        if (browser) browser->put_RootVisualTarget(nullptr);
        if (preview) preview->Close();
        preview.Reset();
        if (controller) controller->Close();
        browser.Reset();
        controller.Reset();
        visual.Reset();
        target.Reset();
        device.Reset();
    }
    void AddButton() {
        // Deliberately collide with the menu's close command.
        go = CreateWindowW(L"Button",L"Go",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,
            230,0,60,26,hwnd,HMENU(UINT_PTR(red)),GetModuleHandleW(nullptr),nullptr);
    }
    void AddControls() {
        address = CreateWindowW(L"Edit",L"local selection",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_BORDER,
            0,0,230,26,hwnd,HMENU(702),GetModuleHandleW(nullptr),nullptr);
        SendMessageW(address,EM_SETSEL,2,7);
        AddButton();
    }
    void CheckControls() {
        wchar_t value[32]{};
        GetWindowTextW(address,value,ARRAYSIZE(value));
        Check(IsWindowVisible(address) && GetParent(address)==hwnd && !wcscmp(value,L"local selection") &&
              SendMessageW(address,EM_GETSEL,0,0)==MAKELONG(2,7),L"native edit retains selection and text");
        int old = presses;
        SendMessageW(go,BM_CLICK,0,0);
        Check(IsWindowVisible(go) && IsWindowEnabled(go) && GetParent(go)==hwnd &&
              presses==old+1 && IsWindow(hwnd),L"same-id client command remains independent");
    }
    void Resize() {
        RECT body{};
        if (controller && GetClientRect(hwnd, &body)) {
            if (address) body.top = std::min(body.bottom, 26L);
            if (tools && status) {
                SendMessageW(tools,TB_AUTOSIZE,0,0);
                SendMessageW(status,WM_SIZE,0,0);
                RECT bar{};
                GetClientRect(tools,&bar);
                body.top=std::min(body.bottom,bar.bottom);
                GetClientRect(status,&bar);
                body.bottom=std::max(body.top,body.bottom-bar.bottom);
            }
            if (tree) {
                const auto width=(body.right-body.left)/4;
                MoveWindow(tree,body.left,body.top,width,body.bottom-body.top,TRUE);
                body.left+=width;
            }
            if (secondTabs) {
                const auto middle=body.left+(body.right-body.left)/2;
                MoveWindow(secondTabs,middle,body.top,body.right-middle,body.bottom-body.top,TRUE);
                body.right=middle;
                RECT area{};
                GetClientRect(secondTabs,&area);
                TabCtrl_AdjustRect(secondTabs,FALSE,&area);
                MoveWindow(secondNotes,area.left,area.top,area.right-area.left,area.bottom-area.top,TRUE);
                if (otherPane) {
                    MoveWindow(otherPane,area.left,area.top,area.right-area.left,area.bottom-area.top,TRUE);
                    GetClientRect(otherPane,&area);
                }
                if (preview) preview->put_Bounds(area);
            }
            if (tabs) {
                if (tabPane) {
                    MoveWindow(tabPane,body.left,body.top,body.right-body.left,body.bottom-body.top,TRUE);
                    GetClientRect(tabPane,&body);
                }
                MoveWindow(tabs,body.left,body.top,body.right-body.left,body.bottom-body.top,TRUE);
                GetClientRect(tabs,&body);
                TabCtrl_AdjustRect(tabs,FALSE,&body);
                if (notes) MoveWindow(notes,body.left,body.top,body.right-body.left,body.bottom-body.top,TRUE);
                if (!secondTabs && otherPane) MoveWindow(otherPane,body.left,body.top,body.right-body.left,body.bottom-body.top,TRUE);
            }
            if (pane) {
                MoveWindow(pane,body.left,body.top,body.right-body.left,body.bottom-body.top,TRUE);
                GetClientRect(pane,&body);
            }
            controller->put_Bounds(body);
            if (!secondTabs && preview) preview->put_Bounds(body);
        }
    }
} mainWindow, dialog;

BOOL CALLBACK Print(HWND hwnd, LPARAM) {
    DWORD pid{};
    DWORD tid = GetWindowThreadProcessId(hwnd, &pid);
    wchar_t cls[128]{}, file[MAX_PATH]{};
    GetClassNameW(hwnd, cls, ARRAYSIZE(cls));
    auto proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    DWORD length = ARRAYSIZE(file);
    if (proc) {
        QueryFullProcessImageNameW(proc, 0, file, &length);
        CloseHandle(proc);
    }
    if (pid == GetCurrentProcessId()) {
        wchar_t module[MAX_PATH]{};
        auto klass=reinterpret_cast<HMODULE>(GetClassLongPtrW(hwnd,GCLP_HMODULE));
        GetModuleFileNameW(klass,module,ARRAYSIZE(module));
        auto simple=wcsrchr(module,L'\\');
        fwprintf(logFile,L"registration=%s loader=%d engine=%d\n",simple ? simple+1 : module,
            !!GetModuleHandleW(L"WebView2Loader.dll"), !!GetModuleHandleW(L"EmbeddedBrowserWebView.dll"));
    }
    auto name = wcsrchr(file, L'\\');
    fwprintf(logFile, L"%p parent=%p class=%s process=%s thread=%lu style=%lx ex=%lx\n",
        hwnd, GetParent(hwnd), cls, name ? name+1 : file, tid, GetWindowLongW(hwnd,GWL_STYLE), GetWindowLongW(hwnd,GWL_EXSTYLE));
    fflush(logFile);
    return TRUE;
}

bool Matches(HWND hwnd, std::initializer_list<UINT> ids) {
    const HMENU bar = GetMenu(hwnd);
    int count = bar ? GetMenuItemCount(bar) : 0;
    auto profile = ULONG_PTR(GetPropW(hwnd,L"Macdows.WindowStyler.Inline.v4"));
    auto pending = ULONG_PTR(GetPropW(hwnd,L"Macdows.WindowStyler.OriginalTitle.v1"));
    auto style = GetWindowLongW(hwnd,GWL_STYLE);
    fwprintf(logFile,L"frame=%p style=%lx profile=%zu pending=%zu menu=",hwnd,style,profile,pending);
    for (int i=0;i<count;++i) fwprintf(logFile,L"%u ",GetMenuItemID(bar,i));
    fwprintf(logFile,L"\n");
    const bool adapted = ids.size() && *ids.begin()==red;
    if (count!=int(ids.size()) || profile!=(adapted?301:0) || pending!=(adapted?0:2) ||
        (adapted && (style&WS_CAPTION)!=WS_BORDER)) return false;
    int pos=0;
    for (auto id:ids) if (GetMenuItemID(bar,pos++)!=id) return false;
    return true;
}
bool MainTitle(HWND h) {
    return bare ? Matches(h,{red,yellow,green,title}) : Matches(h,{red,yellow,green,title,business});
}
bool MainClient(HWND h) {
    return bare ? !GetMenu(h) && Matches(h,{}) : Matches(h,{business});
}
void Reflow(HWND window) {
    SetWindowPos(window,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
}
void SelectAcrossFrame(HWND frame, bool handoff) {
    auto menu=GetMenu(frame);
    SendMessageW(frame,WM_ENTERMENULOOP,0,0);
    SendMessageW(frame,WM_INITMENU,WPARAM(menu),0);
    SendMessageW(frame,WM_MENUSELECT,MAKEWPARAM(red,MF_MOUSESELECT),LPARAM(menu));
    customFrame=handoff;
    Reflow(frame);
    customFrame=false;
    Reflow(frame);
    SendMessageW(frame,WM_MENUSELECT,MAKEWPARAM(red,MF_MOUSESELECT),LPARAM(menu));
    if (listNavigation && !handoff) {
        ListView_SetItemState(mainWindow.tree,1,LVIS_FOCUSED,LVIS_FOCUSED);
        Check(ListView_GetNextItem(mainWindow.tree,-1,LVNI_FOCUSED)==1 &&
              ListView_GetNextItem(mainWindow.tree,-1,LVNI_SELECTED)==0,L"focus alone keeps the selected page");
    }
    SendMessageW(frame,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
    SendMessageW(frame,WM_EXITMENULOOP,0,0);
    if (positional) SendMessageW(frame,WM_MENUCOMMAND,0,LPARAM(menu));
    else SendMessageW(frame,WM_COMMAND,red,0);
}
void Exercise() {
    HWND frame=mainWindow.hwnd, child=dialog.hwnd;
    if (!MainTitle(frame) || !Matches(child,{red,title})) {
        Check(false,L"initial system titles");
        return;
    }
    if (navigation) {
        const auto original=GetMenu(frame);
        SendMessageW(frame,WM_ENTERMENULOOP,0,0);
        SendMessageW(frame,WM_MENUSELECT,MAKEWPARAM(red,MF_MOUSESELECT),LPARAM(original));
        for (auto win : {&mainWindow,&dialog}) {
            if (listNavigation) {
                const auto header=ListView_GetHeader(win->tree);
                ListView_SetItemState(win->tree,1,LVIS_SELECTED,LVIS_SELECTED);
                const bool moved=ListView_GetNextItem(win->tree,-1,LVNI_SELECTED)==1;
                ListView_SetItemState(win->tree,0,LVIS_SELECTED,LVIS_SELECTED);
                Check(moved && ListView_GetNextItem(win->tree,-1,LVNI_SELECTED)==0 &&
                      ListView_GetHeader(win->tree)==header && GetParent(win->tree)==win->hwnd,
                      L"navigation round trip preserves report and header");
                continue;
            }
            Check(TreeView_SelectItem(win->tree,win->detail) && TreeView_GetSelection(win->tree)==win->detail &&
                  TreeView_SelectItem(win->tree,win->overview) && TreeView_GetSelection(win->tree)==win->overview,
                  L"navigation round trip preserves controls");
        }
        SendMessageW(frame,WM_MENUSELECT,MAKEWPARAM(red,MF_MOUSESELECT),LPARAM(original));
        SendMessageW(frame,WM_EXITMENULOOP,0,0);
        if (positional) SendMessageW(frame,WM_MENUCOMMAND,0,LPARAM(original));
        else SendMessageW(frame,WM_COMMAND,red,0);
        Check(!mainCloses && MainTitle(frame) && GetMenu(frame)==original,L"navigation cancels old close");
    }
    if (tabbed) {
        for (int group=0;group<(splitTabs ? 2 : 1);++group)
        for (bool programmatic : {false,true}) {
            const auto menu=GetMenu(frame);
            auto select=[&] { SendMessageW(frame,WM_MENUSELECT,MAKEWPARAM(red,MF_MOUSESELECT),LPARAM(menu)); };
            SendMessageW(frame,WM_ENTERMENULOOP,0,0);
            select();
            if (!blank) {
                mainWindow.CheckTabs(programmatic,group!=0);
                select();
            }
            SendMessageW(frame,WM_EXITMENULOOP,0,0);
            // Cold-start cases also exercise the gap before USER32 delivers
            // the queued command. The ID and ordinal paths must both expire.
            if (blank) mainWindow.CheckTabs(programmatic);
            if (positional) SendMessageW(frame,WM_MENUCOMMAND,0,LPARAM(menu));
            else SendMessageW(frame,WM_COMMAND,red,0);
            Check(!mainCloses && MainTitle(frame),group ? L"old close retired after second group" : L"old close retired after tab round trip");
        }
        dialog.CheckTabs(false);
    }
    if (mixed) {
        mainWindow.CheckControls();
        dialog.CheckControls();
        DestroyWindow(mainWindow.go);
        mainWindow.AddButton();
    }
    if (bars) {
        mainWindow.CheckBars();
        dialog.CheckBars();
        DestroyWindow(mainWindow.tools);
        DestroyWindow(mainWindow.status);
        mainWindow.AddBars();
        mainWindow.Resize();
    }
    SetWindowLongW(frame,GWL_STYLE,GetWindowLongW(frame,GWL_STYLE)&~WS_MAXIMIZEBOX);
    Check(bare ? Matches(frame,{red,yellow,title}) : Matches(frame,{red,yellow,title,business}),L"remove only maximize");
    SetWindowLongW(frame,GWL_STYLE,GetWindowLongW(frame,GWL_STYLE)|WS_MAXIMIZEBOX);
    SendMessageW(frame,WM_THEMECHANGED,0,0);
    Check(MainTitle(frame),L"theme and maximize return");
    const LONG ex=GetWindowLongW(frame,GWL_EXSTYLE);
    SetWindowLongW(frame,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL|WS_EX_NOINHERITLAYOUT);
    Reflow(frame);
    RECT redBox{},greenBox{};
    auto menu=GetMenu(frame);
    Check(GetMenuItemID(menu,3)==red && GetMenuItemID(menu,1)==green &&
        GetMenuItemRect(frame,menu,3,&redBox) && GetMenuItemRect(frame,menu,1,&greenBox) &&
        redBox.left<greenBox.left && (bare ? GetMenuItemCount(menu)==4 : GetMenuItemID(menu,4)==business),L"mirror keeps red at the physical left");
    SetWindowLongW(frame,GWL_EXSTYLE,ex);
    Reflow(frame);
    customFrame=true;
    Reflow(frame);
    Check(MainClient(frame) && Matches(child,{red,title}),L"custom client retains original menu state and child");
    customFrame=false;
    Reflow(frame);
    Check(MainTitle(frame),L"system frame returns on layout alone");
    if (mixed) {
        mainWindow.CheckControls();
        dialog.CheckControls();
        Check(!vetoes,L"client clicks never reached the owned close handler");
    }
    if (bars) {
        mainWindow.CheckBars();
        dialog.CheckBars();
        Check(!vetoes && !mainCloses,L"toolbar did not invoke either close handler");
    }
    if (tabbed) {
        mainWindow.CheckTabs(false);
        dialog.CheckTabs(true);
    }
    SelectAcrossFrame(frame,true);
    Check(mainCloses==0,L"temporary client title cancels repeated selection");
    const auto before=mainCloses;
    SelectAcrossFrame(frame,false);
    Check(mainCloses==before+1,L"ordinary frame passes preserve a fresh close");
    for (bool client : {true,false}) {
        ShowWindow(frame,SW_MINIMIZE);
        customFrame=client;
        Reflow(frame);
        Check(IsIconic(frame)!=FALSE,L"decoration changes while minimized");
        ShowWindow(frame,SW_RESTORE);
        Check(!IsIconic(frame) && (client ? MainClient(frame) :
              MainTitle(frame)) && Matches(child,{red,title}),
              client ? L"restore to client title" : L"restore to system title");
    }
    SetActiveWindow(frame);
    if (!bare) SendMessageW(frame,WM_SYSCOMMAND,SC_KEYMENU,L'i');
    SetActiveWindow(child);
    PostMessageW(child,WM_SYSCOMMAND,SC_KEYMENU,0);
    // Enter commits asynchronously. A queued Esc would cancel that command.
    for (WPARAM key : {VK_HOME,VK_RETURN}) PostMessageW(child,WM_KEYDOWN,key,0);
}
bool Original() {
    auto bar=GetMenu(mainWindow.hwnd);
    for (auto h : {mainWindow.hwnd,dialog.hwnd}) {
        if (!IsWindowVisible(h) || GetPropW(h,L"Macdows.WindowStyler.Inline.v4") ||
            (GetWindowLongW(h,GWL_STYLE)&(WS_CAPTION|WS_SYSMENU))!=(WS_CAPTION|WS_SYSMENU)) return false;
    }
    return !GetMenu(dialog.hwnd) && GetMenuItemCount(bar)==1 && GetMenuItemID(bar,0)==business;
}
void StartExisting() {
    Check(Original(),L"both original frames visible before controller");
    auto pid=std::to_wstring(GetCurrentProcessId());
    auto command=std::wstring(L"\"")+existingController+L"\" --background --scope-pid "+pid+
        L" --test-mode wv-existing-"+pid+L"-"+std::to_wstring(GetTickCount64());
    STARTUPINFOW si{sizeof(si)};
    if (!CreateProcessW(existingController,command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&process)) {
        Check(false,L"start scoped controller");
        PostQuitMessage(1);
        return;
    }
    CloseHandle(process.hThread);
    deadline=GetTickCount64()+6000;
    SetTimer(mainWindow.hwnd,1,50,nullptr);
}
// The startup probe expects every observed top-level window to be
// managed. Exercise deliberate exclusions in the scoped controller run.
void CheckEmptyExclusions() {
    HWND parent{};
    for (bool owned : {false,true}) {
        const DWORD flags=(owned ? WS_CAPTION|WS_SYSMENU : WS_OVERLAPPEDWINDOW)|WS_CLIPCHILDREN;
        HWND other=CreateWindowW(L"FrameTest.WebHost",L"Unrelated",flags,CW_USEDEFAULT,CW_USEDEFAULT,
            360,230,parent,nullptr,GetModuleHandleW(nullptr),nullptr);
        if (other) ShowWindow(other,SW_SHOWNOACTIVATE);
        Check(other && IsWindowVisible(other) && !GetMenu(other) &&
            !GetPropW(other,L"Macdows.WindowStyler.Inline.v4") &&
            (GetWindowLongW(other,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,
            owned ? L"owned frame without browser on parent left intact" : L"menu-free blank main left intact");
        if (!owned) parent=other;
        else if (other) DestroyWindow(other);
        if (!parent) break;
    }
    if (parent) DestroyWindow(parent);
}
void ObserveExisting() {
    if (!primary) EnumWindows([](HWND h,LPARAM)->BOOL {
        DWORD id{};
        GetWindowThreadProcessId(h,&id);
        if (id!=process.dwProcessId || !GetPropW(h,L"Macdows.WindowChanger.Primary.v3")) return TRUE;
        primary=h;
        return FALSE;
    },0);
    if (stopping && WaitForSingleObject(process.hProcess,0)==WAIT_OBJECT_0) {
        Check(Original(),L"both original frames and business menu restored");
        fwprintf(logFile,L"failures=%d\n",errors);
        PostQuitMessage(errors);
    } else if (!stopping && primary && GetPropW(mainWindow.hwnd,L"Macdows.WindowStyler.Inline.v4") &&
               GetPropW(dialog.hwnd,L"Macdows.WindowStyler.Inline.v4")) {
        KillTimer(mainWindow.hwnd,1);
        Check(SendMessageW(primary,test,14,0)==GetCurrentProcessId(),L"controller scoped to existing frames");
        CheckEmptyExclusions();
        PostMessageW(mainWindow.hwnd,exercise,0,0);
    } else if (GetTickCount64()>deadline) {
        Check(false,stopping?L"restore timed out":L"existing frames not claimed");
        if (primary) PostMessageW(primary,test,9,0);
        PostQuitMessage(1);
    }
}
LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg==WM_NCCALCSIZE && w && customFrame && hwnd==mainWindow.hwnd) return 0;
    if (tabbed && msg==WM_NOTIFY && l && reinterpret_cast<NMHDR*>(l)->code==TCN_SELCHANGE) {
        for (auto win : {&mainWindow,&dialog})
            if (win->hwnd==hwnd && (win->tabs==reinterpret_cast<NMHDR*>(l)->hwndFrom ||
                (win->secondTabs && win->secondTabs==reinterpret_cast<NMHDR*>(l)->hwndFrom))) win->SwitchPage();
        return 0;
    }
    if (msg==WM_COMMAND && l && w==red) {
        for (auto win : {&mainWindow,&dialog}) {
            if (hwnd==win->hwnd && HWND(l)==win->tools) {
                ++win->toolCommands;
                SendMessageW(win->status,SB_SETTEXTW,0,LPARAM(L"Refreshed"));
                return 0;
            }
            if (hwnd==win->hwnd && HWND(l)==win->go) { ++win->presses; return 0; }
        }
    }
    if (existingController && msg==WM_TIMER && hwnd==mainWindow.hwnd && w==1) { ObserveExisting(); return 0; }
    if (msg==exercise) { Exercise(); return 0; }
    if (msg==WM_MENUCOMMAND && positional && hwnd==mainWindow.hwnd) {
        Check(!w && HMENU(l)==originalMenu && GetMenuItemID(originalMenu,0)==business,
              L"Inspect uses original menu and position");
        ++actions;
        return 0;
    }
    if (msg==WM_COMMAND && w==business && !l) {
        if (positional) Check(false,L"positional command changed to ID");
        ++actions;
        return 0;
    }
    if (msg==WM_CLOSE && hwnd==mainWindow.hwnd && GetPropW(hwnd,L"Macdows.WindowStyler.Inline.v4")) {
        ++mainCloses;
        return 0;
    }
    if (msg==WM_CLOSE && hwnd==dialog.hwnd && GetPropW(hwnd,L"Macdows.WindowStyler.Inline.v4")) {
        ++vetoes;
        PostMessageW(mainWindow.hwnd,finish,0,0);
        return 0;
    }
    if (msg==finish) {
        if (bare) Check(!actions && !originalMenu,L"no business menu or spurious command");
        else Check(actions==1,L"original Inspect mnemonic runs once");
        Check(vetoes==1 && IsWindow(dialog.hwnd) && Matches(dialog.hwnd,{red,title}),L"owned red reaches close veto once");
        auto &host=mainWindow;
        ComPtr<ICoreWebView2> page;
        host.controller->get_CoreWebView2(&page);
        page->ExecuteScript(L"document.getElementById('field').value",
            Callback<ICoreWebView2ExecuteScriptCompletedHandler>([](HRESULT hr, LPCWSTR value) -> HRESULT {
                Check(SUCCEEDED(hr) && value && !wcscmp(value,L"\"retained\""),L"page input survived frame changes");
                if (existingController) {
                    stopping=true;
                    deadline=GetTickCount64()+4000;
                    PostMessageW(primary,test,9,0);
                    SetTimer(mainWindow.hwnd,1,50,nullptr);
                    return S_OK;
                }
                fwprintf(logFile,L"failures=%d\n",errors);
                fflush(logFile);
                return S_OK;
            }).Get());
        return 0;
    }
    if (msg == WM_SIZE) {
        if (hwnd == mainWindow.hwnd) mainWindow.Resize();
        if (hwnd == dialog.hwnd) dialog.Resize();
    }
    if (msg == WM_DESTROY && hwnd == mainWindow.hwnd) PostQuitMessage(0);
    return DefWindowProcW(hwnd,msg,w,l);
}
HRESULT Done(HRESULT hr) {
    if (FAILED(hr)) {
        fwprintf(logFile,L"FAIL hr=%lx\n",hr);
        fflush(logFile);
        PostQuitMessage(1);
    }
    return hr;
}
HRESULT CreateFrame(Window &window, HWND owner) {
    auto menu = owner || bare ? nullptr : CreateMenu();
    if (menu) {
        originalMenu=menu;
        AppendMenuW(menu, MF_STRING, business, L"&Inspect");
        if (positional) {
            MENUINFO mode{sizeof(mode),MIM_STYLE,MNS_NOTIFYBYPOS};
            Check(SetMenuInfo(menu,&mode)!=FALSE,L"positional menu enabled");
        }
    }
    auto style = (owner ? WS_CAPTION | WS_SYSMENU : WS_OVERLAPPEDWINDOW) | WS_CLIPCHILDREN;
    window.hwnd = CreateWindowW(L"FrameTest.WebHost", owner ? L"Owned browser" : L"Main browser",
        style,CW_USEDEFAULT,CW_USEDEFAULT,owner ? 460 : 840,owner ? 340 : 560,owner,menu,GetModuleHandleW(nullptr),nullptr);
    if (!window.hwnd) return Done(HRESULT_FROM_WIN32(GetLastError()));
    if (blank) {
        ShowWindow(window.hwnd,SW_SHOW);
        UpdateWindow(window.hwnd);
        window.firstRow=GetMenu(window.hwnd);
        Check(!GetWindow(window.hwnd,GW_CHILD) &&
              (owner ? Matches(window.hwnd,{red,title}) : MainTitle(window.hwnd)),
              L"empty native frame ready before controller request");
    }
    if (mixed) window.AddControls();
    if (bars) window.AddBars();
    if (tabbed) window.AddTabs();
    if (navigation) window.AddNavigation();
    if (nested) {
        window.pane=CreateWindowW(L"Static",nullptr,WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS|WS_CLIPCHILDREN,
            0,0,1,1,window.PageParent(),nullptr,GetModuleHandleW(nullptr),nullptr);
        if (!window.pane) return Done(HRESULT_FROM_WIN32(GetLastError()));
        if (multiple) {
            window.otherPane=CreateWindowW(L"Static",nullptr,WS_CHILD|WS_CLIPSIBLINGS|WS_CLIPCHILDREN|(splitTabs ? WS_VISIBLE : 0),
                0,0,1,1,window.PreviewParent(),nullptr,GetModuleHandleW(nullptr),nullptr);
            if (!window.otherPane) return Done(HRESULT_FROM_WIN32(GetLastError()));
        }
    }
    Check(!styler::native_frame::WebViewFrame(window.hwnd,false),L"loader without a direct view cannot claim the window");
    return S_OK;
}
HRESULT Open(Window &window, HWND owner);
// Only the disposable SDK fixture listens for its own offline page. Verify
// Reload on every controller without navigating the installed application.
HRESULT ReloadViews(Window& window, HWND owner) {
    auto remaining = std::make_shared<unsigned>(window.preview ? 2 : 1);
    const auto menu = GetMenu(window.hwnd);
    for (auto* control : {window.controller.Get(),window.preview.Get()}) {
        if (!control) continue;
        HWND parent{};
        ComPtr<ICoreWebView2> page;
        if (FAILED(control->get_ParentWindow(&parent)) || FAILED(control->get_CoreWebView2(&page)))
            return Done(E_FAIL);
        auto token = std::make_shared<EventRegistrationToken>();
        auto second = std::make_shared<bool>(false);
        auto callback=Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [&window,owner,control,parent,menu,remaining,second,token](ICoreWebView2* sender,
                ICoreWebView2WebMessageReceivedEventArgs*) -> HRESULT {
                if (!*second) {
                    *second = true;
                    return Done(sender->Reload());
                }
                sender->remove_WebMessageReceived(*token);
                HWND current{};
                ComPtr<ICoreWebView2> retained;
                Check(SUCCEEDED(control->get_ParentWindow(&current)) && current==parent &&
                    SUCCEEDED(control->get_CoreWebView2(&retained)) && retained.Get()==sender &&
                    GetMenu(window.hwnd)==menu && (owner ? Matches(window.hwnd,{red,title}) : MainTitle(window.hwnd)),
                    L"offline reload preserves controller parent and command row");
                if (--*remaining) return S_OK;
                if (!owner) return Open(dialog,window.hwnd);
                PostMessageW(mainWindow.hwnd,exercise,0,0);
                return S_OK;
            });
        if (FAILED(page->add_WebMessageReceived(callback.Get(),token.get()))) return Done(E_FAIL);
        if (FAILED(page->Navigate(reloadUri.c_str()))) return Done(E_FAIL);
    }
    return S_OK;
}
HRESULT Open(Window &window, HWND owner) {
    if (!window.hwnd) {
        const auto hr=CreateFrame(window,owner);
        if (FAILED(hr)) return hr;
    }
    auto ready = [&window,owner](HRESULT hr, ICoreWebView2Controller *controller) -> HRESULT {
        if (FAILED(hr) || !controller) return Done(FAILED(hr)?hr:E_FAIL);
        window.controller = controller;
        window.Resize();
        Print(window.hwnd,0);
        EnumChildWindows(window.hwnd,Print,0);
        if (blank) Check(window.firstRow && window.firstRow==GetMenu(window.hwnd),L"view arrival preserves first menu row");
        if (nested) {
            HWND parent{};
            controller->get_ParentWindow(&parent);
            Check(parent==window.pane && GetParent(parent)==window.PageParent() &&
                  FindWindowExW(parent,nullptr,L"Chrome_WidgetWin_0",nullptr) && !GetMenu(parent),
                  L"SDK view belongs to original client pane");
            if (!early && !blank) {
                HWND extra=CreateWindowW(L"Button",L"Pane action",WS_CHILD,0,0,0,0,window.pane,
                    nullptr,GetModuleHandleW(nullptr),nullptr);
                Check(extra && !styler::native_frame::WebViewFrame(window.hwnd,false),
                      L"pane with a second child stays outside the rule");
                if (extra) DestroyWindow(extra);
            }
        }
        if (tabbed && !early && !blank) {
            HWND host{};
            controller->get_ParentWindow(&host);
            Check(host==window.ViewParent() && GetParent(window.tabs)==(window.tabPane ? window.tabPane : window.hwnd) &&
                  styler::native_frame::WebViewFrame(window.hwnd,false),L"SDK controller in native tab");
            if (window.tabPane) {
                auto extra=CreateWindowW(L"Edit",nullptr,WS_CHILD,0,0,0,0,window.tabPane,nullptr,GetModuleHandleW(nullptr),nullptr);
                Check(extra && !styler::native_frame::WebViewFrame(window.hwnd,false),L"unrelated tab siblings rejected");
                DestroyWindow(extra);
            }
            auto other=CreateWindowW(L"ListBox",nullptr,WS_CHILD,0,0,0,0,window.tabs,nullptr,GetModuleHandleW(nullptr),nullptr);
            Check(other && !styler::native_frame::WebViewFrame(window.hwnd,false),L"unrecognized tab content rejected");
            DestroyWindow(other);
        }
        if (!early && !blank && (mixed || bars)) {
            Check(styler::native_frame::WebViewFrame(window.hwnd,false),L"view with native siblings");
            HWND other=CreateWindowW(L"ListBox",L"",WS_CHILD,0,0,0,0,window.hwnd,nullptr,GetModuleHandleW(nullptr),nullptr);
            Check(other && !styler::native_frame::WebViewFrame(window.hwnd,false),L"unrecognized sibling leaves frame alone");
            DestroyWindow(other);
        }
        if (!early && !blank) ShowWindow(window.hwnd,SW_SHOW);
        UpdateWindow(window.hwnd);
        if (inspect) {
            if (!owner) return Open(dialog,window.hwnd);
            PostQuitMessage(0);
            return S_OK;
        }
        if (owner) {
            if (existingController) { StartExisting(); return S_OK; }
            Check(Matches(window.hwnd,{red,title}),L"single close on owned first show");
            if (!reloadUri.empty()) return ReloadViews(window,owner);
            PostMessageW(mainWindow.hwnd,exercise,0,0);
            return S_OK;
        }
        if (!existingController) Check(MainTitle(window.hwnd),L"native frame and business menu on first show");
        if (!reloadUri.empty()) return ReloadViews(window,owner);
        ComPtr<ICoreWebView2> page;
        window.controller->get_CoreWebView2(&page);
        EventRegistrationToken token{};
        Done(page->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [](ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs*) -> HRESULT {
                return dialog.hwnd ? S_OK : Open(dialog,mainWindow.hwnd);
            }).Get(),&token));
        Done(page->NavigateToString(L"<input id=field value=retained><script>chrome.webview.postMessage('ready')</script>"));
        return S_OK;
    };
    HRESULT result;
    if (composition) {
        ComPtr<ICoreWebView2Environment3> env;
        if (FAILED(result=environment.As(&env))) return Done(result);
        result=Done(env->CreateCoreWebView2CompositionController(window.ViewParent(),
            Callback<ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler>(
                [&window,ready](HRESULT hr,ICoreWebView2CompositionController *view) -> HRESULT {
                    if (FAILED(hr) || !view) return Done(FAILED(hr)?hr:E_FAIL);
                    ComPtr<ICoreWebView2Controller> controller;
                    hr=view->QueryInterface(IID_PPV_ARGS(&controller));
                    if (SUCCEEDED(hr)) hr=window.Connect(view);
                    Check(SUCCEEDED(hr),L"composition visual connected");
                    return ready(hr,controller.Get());
                }).Get()));
    } else if (multiple) {
        result=Done(environment->CreateCoreWebView2Controller(window.otherPane ? window.otherPane : window.PreviewParent(),
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [&window,ready](HRESULT hr,ICoreWebView2Controller *second) -> HRESULT {
                    if (FAILED(hr) || !second) return Done(FAILED(hr)?hr:E_FAIL);
                    window.preview=second;
                    if (FAILED(hr=second->put_IsVisible(splitTabs))) return Done(hr);
                    return Done(environment->CreateCoreWebView2Controller(window.ViewParent(),
                        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(ready).Get()));
                }).Get()));
    } else {
        result=Done(environment->CreateCoreWebView2Controller(window.ViewParent(),
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(ready).Get()));
    }
    if (early && SUCCEEDED(result)) {
        fwprintf(logFile,L"controller requested\n");
        Print(window.hwnd,0);
        EnumChildWindows(window.hwnd,Print,0);
        ShowWindow(window.hwnd,SW_SHOW);
        UpdateWindow(window.hwnd);
        fwprintf(logFile,L"first presentation\n");
        if (!inspect) Check(owner ? Matches(window.hwnd,{red,title}) : MainTitle(window.hwnd),
            L"controller pending at first show");
    }
    return result;
}
}
int wmain(int argc, wchar_t **argv) {
    if (argc != 3 && argc != 4) return 2;
    if (argc==4) existingController=argv[3];
    const std::wstring dir=argv[1];
    if (wcsstr(argv[2],L"-reload")) {
        if (existingController) return 2;
        FILE* file{};
        auto path=dir+L"\\offline.html";
        if (_wfopen_s(&file,path.c_str(),L"wb")) return 2;
        fputs("<input id=field value=retained><script>chrome.webview.postMessage('ready')</script>",file);
        fclose(file);
        for (auto& c : path) if (c==L'\\') c=L'/';
        reloadUri=L"file:///"+path;
    }
    bare=wcsstr(argv[2],L"-bare")!=nullptr;
    cold=!wcsncmp(argv[2],L"blank-cold",10);
    blank=!wcsncmp(argv[2],L"blank",5);
    early=!wcsncmp(argv[2],L"early",5);
    inspect=wcsstr(argv[2],L"inspect")!=nullptr;
    mixed=wcsstr(argv[2],L"mixed")!=nullptr;
    nested=wcsstr(argv[2],L"nested")!=nullptr;
    bars=wcsstr(argv[2],L"-bars")!=nullptr;
    tabbed=wcsstr(argv[2],L"-tabs")!=nullptr;
    splitTabs=wcsstr(argv[2],L"-split")!=nullptr;
    multiple=splitTabs || wcsstr(argv[2],L"-multiple")!=nullptr;
    listNavigation=wcsstr(argv[2],L"-report")!=nullptr;
    paneTabs=wcsstr(argv[2],L"-outer")!=nullptr;
    navigation=listNavigation || wcsstr(argv[2],L"-navigation")!=nullptr;
    if (bars || tabbed || navigation) {
        INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_BAR_CLASSES|ICC_TAB_CLASSES|ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES};
        if (!InitCommonControlsEx(&controls)) return 3;
    }
    positional=wcsstr(argv[2],L"positional")!=nullptr;
    composition=wcsstr(argv[2],L"composition")!=nullptr;
    if (_wfopen_s(&logFile,(dir+L"\\frame.log").c_str(),L"w, ccs=UTF-8")) return 2;
    if (nested) fwprintf(logFile,L"nested view pane\n");
    if (mixed) fwprintf(logFile,L"mixed client controls\n");
    if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 3;
    WNDCLASSW cls{};
    if (bare) {
        cls.style=CS_HREDRAW|CS_VREDRAW;
        cls.hbrBackground=GetSysColorBrush(COLOR_WINDOW);
        fwprintf(logFile,L"menu-free redraw surface\n");
    }
    cls.lpfnWndProc=Proc;
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpszClassName=L"FrameTest.WebHost";
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if (!RegisterClassW(&cls)) return 4;
    if (cold) {
        if (FAILED(CreateFrame(mainWindow,nullptr))) return 5;
        Check(!GetModuleHandleW(L"EmbeddedBrowserWebView.dll") && !GetModuleHandleW(L"WebView2Loader.dll"),
              L"first presentation precedes both SDK and browser runtime");
    }
    Done(CreateCoreWebView2EnvironmentWithOptions(nullptr,(dir+L"\\profile").c_str(),nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [](HRESULT hr, ICoreWebView2Environment *env) -> HRESULT {
                if (FAILED(hr) || !env) return Done(FAILED(hr)?hr:E_FAIL);
                environment=env;
                return Open(mainWindow,nullptr);
            }).Get()));
    MSG message{};
    while (GetMessageW(&message,nullptr,0,0)>0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    for (auto win : {&dialog,&mainWindow}) {
        win->Disconnect();
        if (IsWindow(win->hwnd)) DestroyWindow(win->hwnd);
    }
    if (process.hProcess) CloseHandle(process.hProcess);
    environment.Reset();
    CoUninitialize();
    fclose(logFile);
    return int(message.wParam);
}
