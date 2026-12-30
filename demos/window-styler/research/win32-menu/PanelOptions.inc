// Recreate only control types and roles. Never run a control-panel module.
namespace panel_options {
enum class Body { Icons, Tree, List, TwoChecks, FourChecks, Label, Pair };
struct Template {
    DLGTEMPLATE data{WS_OVERLAPPEDWINDOW | DS_SHELLFONT, 0, 0, 0, 0, 290, 210};
    WORD menu{}, cls{}, title{}, points{9};
    wchar_t face[12]{L"Segoe UI"};
};
int shown, actions;
INT_PTR CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_SHOWWINDOW && w && !shown++) {
        Check(GetPropW(h,InlineProperty) && !(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME),
              "options row ready before first show");
    }
    if (msg == WM_CLOSE) { ++closes; return TRUE; }
    if (msg == WM_COMMAND && HIWORD(w) == BN_CLICKED && l) { ++actions; return TRUE; }
    return FALSE;
}
HWND Fill(HWND h, Body kind) {
    int next=100;
    auto child=[&](LPCWSTR cls,DWORD flags) {
        const int id=next++;
        int x=12+((id-100)%3)*120, y=10+((id-100)/3)*40;
        auto item=CreateWindowExW(0,cls,L"Item",WS_CHILD|WS_VISIBLE|flags,x,y,105,27,h,
                                  HMENU(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
        Check(!!item,"create panel control");
        return item;
    };
    auto push=[&](DWORD flags=BS_PUSHBUTTON) {return child(WC_BUTTONW,WS_TABSTOP|flags);};
    auto labels=[&](int n) {while(n--) child(WC_STATICW,SS_LEFT|WS_GROUP);};
    switch(kind) {
    case Body::Icons: {
        labels(1);
        auto list=child(WC_LISTVIEWW,WS_TABSTOP|WS_GROUP|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_AUTOARRANGE);
        LVITEMW item{}; item.mask=LVIF_TEXT;
        wchar_t text[]=L"First"; item.pszText=text;
        SendMessageW(list,LVM_INSERTITEMW,0,LPARAM(&item));
        ListView_SetItemState(list,0,LVIS_SELECTED,LVIS_SELECTED);
        push(WS_DISABLED); push(WS_DISABLED|BS_SPLITBUTTON); push(WS_DISABLED);
        return list;
    }
    case Body::Tree: {
        labels(5);
        auto field=child(WC_COMBOBOXW,WS_TABSTOP|CBS_DROPDOWNLIST|CBS_SORT|WS_VSCROLL);
        SendMessageW(field,CB_ADDSTRING,0,LPARAM(L"Value"));
        SendMessageW(field,CB_SETCURSEL,0,0);
        child(WC_COMBOBOXW,WS_TABSTOP|CBS_DROPDOWNLIST|CBS_SORT|WS_VSCROLL);
        child(WC_TREEVIEWW,WS_TABSTOP|TVS_HASBUTTONS|TVS_HASLINES|TVS_SHOWSELALWAYS);
        push(WS_DISABLED|BS_AUTOCHECKBOX);
        for (int i=0;i<4;++i) push();
        return field;
    }
    case Body::List: {
        labels(5);
        auto field=child(WC_LISTBOXW,LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|WS_TABSTOP|WS_VSCROLL|WS_BORDER);
        SendMessageW(field,LB_ADDSTRING,0,LPARAM(L"A"));
        SendMessageW(field,LB_ADDSTRING,0,LPARAM(L"B"));
        SendMessageW(field,LB_SETCURSEL,1,0);
        push(); push();
        return field;
    }
    case Body::TwoChecks: case Body::FourChecks: {
        labels(4);
        auto check=push(BS_AUTOCHECKBOX);
        SendMessageW(check,BM_SETCHECK,BST_CHECKED,0);
        push(BS_AUTOCHECKBOX);
        if (kind==Body::FourChecks) { push(BS_AUTOCHECKBOX); push(BS_AUTOCHECKBOX); }
        return check;
    }
    default:
        labels(kind==Body::Label ? 1 : 2);
        return GetDlgItem(h,100);
    }
}
bool Preserved(HWND h, Body kind, HWND control) {
    if (!control || GetParent(control)!=h) return false;
    switch(kind) {
    case Body::Icons: return ListView_GetSelectedCount(control)==1;
    case Body::Tree: return SendMessageW(control,CB_GETCURSEL,0,0)==0;
    case Body::List: return SendMessageW(control,LB_GETCURSEL,0,0)==1;
    case Body::TwoChecks: case Body::FourChecks: return SendMessageW(control,BM_GETCHECK,0,0)==BST_CHECKED;
    default: return GetWindowTextLengthW(control)==4;
    }
}
int Run(AdapterProbeV1 probe,AdapterAttachV1 attach,HWND controller) {
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_WIN95_CLASSES|ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&init);
    auto parent=CreateWindowW(WC_STATICW,L"Parent",WS_OVERLAPPEDWINDOW,0,0,720,460,nullptr,nullptr,nullptr,nullptr);
    AdapterContextV1 ctx;
    ctx.owner=controller;
    ctx.adapterId=301;
    for (auto kind:{Body::Icons,Body::Tree,Body::List,Body::TwoChecks,Body::FourChecks,Body::Label,Body::Pair}) {
        alignas(DWORD) Template tpl;
        if (kind==Body::Tree) tpl.data.style &= ~WS_THICKFRAME;
        for (bool rtl:{false,true}) {
            auto owner=rtl?parent:nullptr;
            tpl.data.dwExtendedStyle=rtl?WS_EX_LAYOUTRTL:0;
            auto h=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&tpl.data,owner,Proc,0);
            if (!h) return 3;
            shown=0;
            SetWindowTextW(h,L"Options");
            auto field=Fill(h,kind);
            const DWORD style=GetWindowLongW(h,GWL_STYLE);
            printf("options body=%d owned-rtl=%d style=%08lx ex=%08lx\n",int(kind),rtl,style,
                   DWORD(GetWindowLongW(h,GWL_EXSTYLE)));
            ctx.window=h;
            SetPropW(h,RequestProperty,controller);
            SetPropW(h,PendingShowProperty,controller);
            if (!rtl && kind==Body::Label) {
                auto foreign=CreateWindowW(WC_EDITW,L"",WS_CHILD,0,0,60,20,h,nullptr,nullptr,nullptr);
                Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"reject unrelated field");
                DestroyWindow(foreign);
                auto bar=MakeMenu();
                SetMenu(h,bar);
                Check(probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(h)==bar,"business menu not replaced");
                SetMenu(h,nullptr);
                DestroyMenu(bar);
            }
            auto status=probe(&ctx);
            if (!status) status=attach(&ctx);
            RemovePropW(h,PendingShowProperty);
            RemovePropW(h,RequestProperty);
            Check(!status && !IsWindowVisible(h),"hidden options attach");
            if (status) {printf("status %lu\n",DWORD(status)); DestroyWindow(h);continue;}
            auto current=[&](int lights) {
                const auto bar=GetMenu(h);
                return bar && GetMenuItemCount(bar)==lights+1 && GetMenuItemID(bar,rtl?lights:0)==0xefa0 &&
                    !(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME) && GetWindow(h,GW_OWNER)==owner &&
                    Preserved(h,kind,field);
            };
            ShowWindow(h,SW_SHOWNOACTIVATE);
            Pump();
            Check(shown==1 && current(3) && PaintedLamps(h,{redDot,yellowDot,greenDot}),"single painted reveal");
            if (kind==Body::Icons)
                Check(!IsWindowEnabled(GetDlgItem(h,102)) && !IsWindowEnabled(GetDlgItem(h,103)) &&
                      !IsWindowEnabled(GetDlgItem(h,104)), "disabled split and actions remain disabled");
            if (rtl && kind==Body::Tree) {
                auto nested=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&tpl.data,h,Proc,0);
                if (!nested) return 4;
                auto selected=Fill(nested,kind);
                ctx.window=nested;
                SetPropW(nested,RequestProperty,controller);
                SetPropW(nested,PendingShowProperty,controller);
                auto nestedStatus=probe(&ctx);
                if (!nestedStatus) nestedStatus=attach(&ctx);
                RemovePropW(nested,PendingShowProperty);
                RemovePropW(nested,RequestProperty);
                Check(!nestedStatus && GetPropW(nested,InlineProperty) && !IsWindowVisible(nested),
                      "nested panel attached before show");
                const int parentShown=shown;
                shown=0;
                ShowWindow(nested,SW_SHOWNOACTIVATE);
                Pump();
                Check(shown==1 && GetWindow(nested,GW_OWNER)==h && current(3) &&
                      GetMenu(nested)!=GetMenu(h) && PaintedLamps(nested,{redDot,yellowDot,greenDot}),
                      "nested panel has independent caption");
                Check(SendMessageW(nested,DetachMessage(),WPARAM(controller),0)==Acknowledged &&
                      !GetMenu(nested) && Preserved(nested,kind,selected) && current(3),
                      "nested detach keeps owner intact");
                DestroyWindow(nested);
                shown=parentShown;
                ctx.window=h;
            }
            auto pageTpl=tpl;
            pageTpl.data.style=WS_CHILD|DS_CONTROL|DS_SHELLFONT;
            auto page=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&pageTpl.data,h,Proc,0);
            auto inner=page?Fill(page,kind):nullptr;
            ctx.window=page;
            Check(page && inner && probe(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(page) && current(3),
                  "embedded page leaves outer system commands intact");
            DestroyWindow(page);
            ctx.window=h;
            if (kind==Body::List) {
                const int previous=actions;
                SendDlgItemMessageW(h,106,BM_CLICK,0,0);
                Check(actions==previous+1 && current(3),"body action still dispatched");
            }
            if (kind==Body::List || kind==Body::Tree) {
                auto row=GetMenu(h);
                for (int id=100;id<114;++id) {
                    if (auto item=GetDlgItem(h,id)) DestroyWindow(item);
                }
                field=Fill(h,kind);
                Pump();
                Check(current(3) && row==GetMenu(h) && shown==1, "body rebuilt without remount");
            }
            SetWindowTextW(h,L"Rebuilt");
            SendMessageW(h,WM_THEMECHANGED,0,0);
            auto refresh=[&](DWORD flags) {
                SetWindowLongW(h,GWL_STYLE,(GetWindowLongW(h,GWL_STYLE)&~(WS_MAXIMIZEBOX|WS_MINIMIZEBOX))|
                                WS_CAPTION|flags);
                SetWindowPos(h,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
            };
            const auto gray=RGB(150,150,150);
            auto unavailable=[&](UINT cmd) {
                const auto state=GetMenuState(GetMenu(h),cmd,MF_BYCOMMAND);
                return state!=UINT(-1) && (state&MFS_DISABLED);
            };
            refresh(0);
            Check(current(3) && unavailable(0xefa1) && unavailable(0xefa2) &&
                  PaintedLamps(h,{redDot,gray,gray}),"close only");
            refresh(WS_MAXIMIZEBOX);
            Check(current(3) && unavailable(0xefa1) && PaintedLamps(h,{redDot,gray,greenDot}),"restore zoom permission");
            refresh(WS_MINIMIZEBOX);
            Check(current(3) && unavailable(0xefa2) && PaintedLamps(h,{redDot,yellowDot,gray}),"replace green with yellow");
            refresh(WS_MAXIMIZEBOX|WS_MINIMIZEBOX);
            Check(current(3) && shown==1 && PaintedLamps(h,{redDot,yellowDot,greenDot}),"no second reveal");
            if (kind==Body::Icons || kind==Body::Tree) {
                SelectLamp(h,0xefa2); Pump();
                Check(IsZoomed(h) && current(3),"maximize");
                SelectLamp(h,0xefa2); Pump();
                Check(!IsZoomed(h) && current(3),"restore");
                SelectLamp(h,0xefa1); Pump();
                Check(IsIconic(h),"minimize");
                ShowWindow(h,SW_RESTORE);
                Check(!IsIconic(h) && current(3),"restore selection");
            }
            const int before=closes;
            SelectLamp(h,0xefa0); Pump();
            Check(closes==before+1 && current(3),"close veto");
            Check(SendMessageW(h,DetachMessage(),WPARAM(controller),0)==Acknowledged &&
                  !GetMenu(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
                  Preserved(h,kind,field),"restore original caption and selection");
            DestroyWindow(h);
        }
    }
    DestroyWindow(parent);
    printf("panel checks=%d failures=%d\n",checks,failures);
    return failures?1:0;
}
}
