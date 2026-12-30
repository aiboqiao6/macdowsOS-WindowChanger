// Isolated desktop only. Cancel real system dialogs without opening or saving files.
#include <windows.h>
#include <shobjidl.h>
#include <winspool.h>
#include <vector>
#pragma comment(lib,"winspool.lib")
#include <shlobj.h>
#include <commdlg.h>
#include <oledlg.h>
#pragma comment(lib,"oledlg.lib")
#include <dlgs.h>
#include <ColorDlg.h>
#pragma comment(lib,"comdlg32.lib")
#include <commctrl.h>
#include <cstdio>
#include <string>
#include <string_view>
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {
enum class Mode { Stock, Veto, Restore };
Mode mode;
bool taskPermission, taskAction;
bool task, font, legacy, browse, sheet, fileSheet, hookReady, visited, navigated, vetoed;
bool oleInsert, iconPicker, progress, noMinimize, modernFolder;
IFileDialogCustomize* customPicker{};
constexpr DWORD includeSubfolders=9001, folderAction=9002, previewOption=9003;
IProgressDialog* progressDialog{};
bool odbcDetails, systemAlert, choice, canCancel;
bool color, findText, replaceText, printDialog, printEx, pageSetup, odbc, translator;
HWND databaseSheet{}, fileWizard{}, browseOwner{};
unsigned helpCount, cancelCount, findCount, replaceCount;
UINT findMessage, helpMessage;
HWND fileWindow{}, advancedWindow{};
bool advancedSheet{}, multiSheet{}, wizard97{}, classicWizard{};
int failures;
TASKDIALOGCONFIG page{};
void Check(bool ok, const char* what) {
    if (!ok) { ++failures; printf("FAIL %s\n", what); }
}
void Inspect(HWND h, const char* phase) {
    const DWORD style = GetWindowLongW(h, GWL_STYLE);
    auto bar = GetMenu(h);
    auto proc = GetWindowLongPtrW(h, DWLP_DLGPROC);
    HMODULE module{};
    wchar_t path[MAX_PATH]{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(proc), &module);
    if (module) GetModuleFileNameW(module, path, MAX_PATH);
    const auto name = wcsrchr(path, L'\\');
    printf("phase=%s style=%08lx ex=%08lx proc=%ls count=%d children=", phase, style,
        static_cast<DWORD>(GetWindowLongW(h,GWL_EXSTYLE)),name ? name+1 : path, GetMenuItemCount(bar));
    for (auto child = GetWindow(h,GW_CHILD); child; child=GetWindow(child,GW_HWNDNEXT)) {
        char cls[128]{};
        GetClassNameA(child, cls, sizeof(cls));
        printf(" %s(%d)", cls, GetDlgCtrlID(child));
    }
    printf("\n");
    if (mode == Mode::Stock) {
        Check(!bar && (style & WS_CAPTION) == WS_CAPTION, "stock frame");
        return;
    }
    const bool help = (GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_CONTEXTHELP)!=0;
    const bool maximize = h == advancedWindow;
    const bool pages = !help && !(style & (WS_THICKFRAME|WS_MINIMIZEBOX|WS_MAXIMIZEBOX)) &&
                       FindWindowExW(h,nullptr,WC_TABCONTROLW,nullptr) && FindWindowExW(h,nullptr,L"#32770",nullptr) &&
                       GetDlgItem(h,IDOK) && GetDlgItem(h,IDCANCEL);
    const bool notice = (choice || systemAlert) && !help;
    const bool picker = !help && (style & WS_THICKFRAME) && GetDlgItem(h,IDOK) && GetDlgItem(h,IDCANCEL) &&
                        (FindWindowExW(h,nullptr,L"DUIViewWndClassName",nullptr) ||
                         FindWindowExW(h,nullptr,L"SHELLDLL_DefView",nullptr) ||
                         FindWindowExW(h,nullptr,L"SHBrowseForFolder ShellNameSpace Control",nullptr));
    const int title = (pages || notice || picker) ? 3 : maximize || taskPermission || (progress && !noMinimize) ? 2 : 1;
    if (pages || notice || picker)
        Check(GetMenuItemID(bar,2)==0xefa2 && (GetMenuState(bar,0xefa2,MF_BYCOMMAND)&MFS_DISABLED) &&
              (GetMenuState(bar,0xefa1,MF_BYCOMMAND)&MFS_DISABLED),"dialog gray commands");
    Check((style & WS_CAPTION) == WS_BORDER && GetMenuItemCount(bar) == title + 1 + help &&
          GetMenuItemID(bar,0) == 0xefa0 && (title == 1 || GetMenuItemID(bar,1) == (maximize ? 0xefa2u : 0xefa1u)) &&
          GetMenuItemID(bar,title) == 0xefa3, "declared controls and title");
    RECT red{}, text{};
    POINT start{};
    RECT bounds{};
    GetWindowRect(h,&bounds);
    Check(ClientToScreen(h,&start) && GetMenuItemRect(h,bar,0,&red) && GetMenuItemRect(h,bar,title,&text) &&
          red.left >= bounds.left && red.left <= start.x + 2 && red.right <= text.left && red.top == text.top &&
          red.bottom <= start.y, "left edge, single row");
    if (help) {
        RECT question{};
        Check(GetMenuItemID(bar,2)==0xefa4 && GetMenuItemRect(h,bar,2,&question) &&
              question.left>=text.right && question.top==red.top &&
              SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(question.left+2,question.top+2))==HTMENU,
              "context help retained on title row");
    }
    TITLEBARINFOEX info{sizeof(info)};
    SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&info));
    if (picker) {
        for (int index : {2,3,5})
            Check(IsRectEmpty(&info.rgrect[index]) &&
                  (info.rgstate[index] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE)) ==
                  (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE), "retired picker command");
        Check(!IsIconic(h) && !IsZoomed(h), "picker unchanged");
    }
    if (title == 2)
        Check((info.rgstate[maximize ? 3 : 2] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE)) ==
              (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE), "original size command unavailable");
    Check((info.rgstate[5] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE)) ==
          (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE), "original close unavailable");
}
LRESULT CALLBACK Veto(HWND h, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
    if (message == WM_SYSCOMMAND && (w & 0xfff0) == SC_CLOSE) {
        RemoveWindowSubclass(h,Veto,id);
        vetoed=true;
        printf("dialog vetoed red close\n");
        fflush(stdout);
        return 0;
    }
    return DefSubclassProc(h,message,w,l);
}
void Finish(HWND h) {
    fflush(stdout);
    if (mode == Mode::Restore && !failures) return;
    if (mode == Mode::Veto && !failures) {
        // Reproduce the managed owner's menu refresh before invoking Close.
        MENUITEMINFOW clear{sizeof(clear), MIIM_DATA};
        Check(SetMenuItemInfoW(GetMenu(h),0,TRUE,&clear)!=FALSE,"clear optional item data");
        Check(SetWindowSubclass(h,Veto,1,0)!=FALSE,"install close veto");
        PostMessageW(h,WM_SYSCOMMAND,SC_KEYMENU,0);
        for (auto key : {VK_HOME,VK_RETURN}) PostMessageW(h,WM_KEYDOWN,key,0);
    } else PostMessageW(h,WM_CLOSE,0,0);
}
HWND printOwner{}, printPage{};
unsigned printVisits{};
INT_PTR CALLBACK PrintPage(HWND h, UINT msg, WPARAM, LPARAM l) {
    if (msg == WM_INITDIALOG) {
        printPage = h;
        return TRUE;
    }
    if (msg == WM_NOTIFY && reinterpret_cast<NMHDR*>(l)->code == PSN_SETACTIVE) ++printVisits;
    return FALSE;
}
bool printPreferences, pairedRestore, preferencesSeen;
HWND printSheet{};
void CheckPrintPages(HWND h) {
    const auto bar = GetMenu(h);
    const auto tab = PropSheet_GetTabControl(h);
    const auto original = PropSheet_GetCurrentPageHwnd(h);
    const auto cancel = GetDlgItem(h, IDCANCEL), ok = GetDlgItem(h, IDOK);
    const int count = tab ? TabCtrl_GetItemCount(tab) : 0;
    const int start = tab ? TabCtrl_GetCurSel(tab) : -1;
    printf("print pages=%d selected=%d owner-disabled=%d\n", count, start, !IsWindowEnabled(printOwner));
    if (!original || count < 2 || start < 0 || start >= count || !ok || !cancel) {
        Check(false,"extended print sheet, general page and footer");
        return;
    }
    Check(GetWindow(h,GW_OWNER)==printOwner && !IsWindowEnabled(printOwner) &&
          IsWindowEnabled(cancel) && IsWindowEnabled(ok), "modal print owner and enabled footer");
    // The driver may supply other pages. Locate the application page by its own callback.
    for (int i=0; i<count; ++i) {
        if (i!=start && PropSheet_SetCurSel(h,nullptr,i) && printPage &&
            PropSheet_GetCurrentPageHwnd(h)==printPage) break;
    }
    Check(printVisits && IsWindowVisible(printPage) && !IsWindowVisible(original) &&
          GetMenu(h)==bar, "application print page activated");
    SendMessageW(h,WM_THEMECHANGED,0,0);
    Check(PropSheet_SetCurSel(h,nullptr,start) && PropSheet_GetCurrentPageHwnd(h)==original &&
          IsWindowVisible(original) && !IsWindowVisible(printPage) && PropSheet_GetTabControl(h)==tab &&
          GetMenu(h)==bar && cancel==GetDlgItem(h,IDCANCEL) && ok==GetDlgItem(h,IDOK) &&
          IsWindowEnabled(cancel) && IsWindowEnabled(ok), "return to general print page after refresh");
    Inspect(h,"after-print-pages");
}
void CheckPrintSettings(HWND h) {
    const auto bar = GetMenu(h);
    const auto ok = GetDlgItem(h, IDOK), cancel = GetDlgItem(h, IDCANCEL);
    // COMDLG32 uses different control IDs for page margins and print ranges.
    const int firstId = pageSetup ? edt4 : edt1, lastId = pageSetup ? edt5 : edt2;
    const int choiceId = pageSetup ? cmb2 : cmb4;
    const auto first = GetDlgItem(h, firstId), last = GetDlgItem(h, lastId);
    const auto choice = GetDlgItem(h, choiceId);
    Check(ok && cancel && IsWindowEnabled(ok) && IsWindowEnabled(cancel), "dialog footer enabled");
    Check(first && last && IsWindowVisible(first) && IsWindowEnabled(first) &&
          IsWindowVisible(last) && IsWindowEnabled(last), "editable range or margins");
    Check(choice && IsWindowEnabled(choice), "printer or paper selector enabled");
    wchar_t before[64]{}, after[64]{};
    GetWindowTextW(first, before, ARRAYSIZE(before));
    if (printDialog) {
        Check(GetDlgItemInt(h, edt1, nullptr, FALSE) == 2 && GetDlgItemInt(h, edt2, nullptr, FALSE) == 4,
              "requested print range");
    } else {
        Check(GetDlgItem(h, edt6) && GetDlgItem(h, edt7) &&
              (IsDlgButtonChecked(h, rad1) != IsDlgButtonChecked(h, rad2)),
              "four margins and current orientation");
    }
    SendMessageW(first, EM_SETSEL, 0, 1);
    SendMessageW(h, WM_THEMECHANGED, 0, 0);
    GetWindowTextW(first, after, ARRAYSIZE(after));
    const bool selected = SendMessageW(first, EM_GETSEL, 0, 0) == MAKELRESULT(0, 1);
    Check(before[0] && !wcscmp(before, after) && selected && GetDlgItem(h, firstId) == first &&
          GetDlgItem(h, lastId) == last && GetDlgItem(h, choiceId) == choice && GetDlgItem(h, IDOK) == ok &&
          GetDlgItem(h, IDCANCEL) == cancel && IsWindowEnabled(cancel) && GetMenu(h) == bar,
          "theme preserves selection, fields, selector, footer and title");
    printf("print-range=%d margins=%d selection=%d\n", printDialog, pageSetup, selected);
    Inspect(h, "after-theme");
}
void CheckColor(HWND h) {
    auto bar = GetMenu(h);
    auto ok = GetDlgItem(h, IDOK);
    auto cancel = GetDlgItem(h, IDCANCEL);
    auto mix = GetDlgItem(h, COLOR_MIX);
    RECT before{}, after{};
    GetWindowRect(h, &before);
    Check(mix && IsWindowEnabled(mix), "compact color picker");
    SendMessageW(mix, BM_CLICK, 0, 0);
    GetWindowRect(h, &after);
    Check(after.right-after.left > before.right-before.left &&
          IsWindowVisible(GetDlgItem(h, COLOR_RED)) && IsWindowEnabled(GetDlgItem(h,COLOR_ADD)),
          "expanded color picker");
    Check(SetDlgItemInt(h, COLOR_RED, 75, FALSE) != FALSE, "edit red channel");
    SendMessageW(h, WM_THEMECHANGED, 0, 0);
    Check(GetDlgItemInt(h, COLOR_RED, nullptr, FALSE)==75 && ok==GetDlgItem(h, IDOK) &&
          cancel==GetDlgItem(h, IDCANCEL) && IsWindowEnabled(ok) && IsWindowEnabled(cancel) &&
          GetMenu(h)==bar, "color, footer and title survive expansion and theme");
    printf("color width=%ld->%ld red=%u\n", before.right-before.left, after.right-after.left,
           GetDlgItemInt(h, COLOR_RED, nullptr, FALSE));
    Inspect(h, "expanded");
}
void CheckSearch(HWND h) {
    auto bar = GetMenu(h);
    auto input = GetDlgItem(h, edt1);
    Check(input && SetWindowTextW(input, L"Alpha"), "find input");
    if (replaceText) Check(SetDlgItemTextW(h, edt2, L"Beta") != FALSE, "replace input");
    SendDlgItemMessageW(h, chx2, BM_CLICK, 0, 0);
    SendMessageW(h, WM_THEMECHANGED, 0, 0);
    Check(input==GetDlgItem(h,edt1) && IsDlgButtonChecked(h,chx2)==BST_CHECKED &&
          GetMenu(h)==bar && IsWindowEnabled(GetDlgItem(h,IDOK)), "input and match case survive theme");
    SendDlgItemMessageW(h, IDOK, BM_CLICK, 0, 0);
    if (replaceText) SendDlgItemMessageW(h, psh1, BM_CLICK, 0, 0);
    SendDlgItemMessageW(h, pshHelp, BM_CLICK, 0, 0);
    Check(findCount==1 && replaceCount==unsigned(replaceText) && helpCount==1 && !cancelCount &&
          IsWindowEnabled(GetDlgItem(h,IDCANCEL)), "original owner notifications and cancel");
    Inspect(h, "after-search");
}
// Observe the first visible paint on this fixture's UI thread. The system
// dialog has no application test callback of its own.
HWND translatorOwner{};
LRESULT CALLBACK TranslatorPaint(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION) {
        const auto& msg = *reinterpret_cast<const CWPSTRUCT*>(l);
        constexpr auto key = L"Macdows.WindowStyler.Sample.FirstVisiblePaint";
        if (msg.message == WM_PAINT && GetWindow(msg.hwnd, GW_OWNER) == translatorOwner &&
            IsWindowVisible(msg.hwnd) && !GetPropW(msg.hwnd, key) && GetDlgItem(msg.hwnd, 1123)) {
            const auto bar = GetMenu(msg.hwnd);
            const bool ready = (GetWindowLongW(msg.hwnd, GWL_STYLE) & WS_CAPTION) == WS_BORDER &&
                GetMenuItemCount(bar) == 2 && GetMenuItemID(bar, 0) == 0xefa0 && GetMenuItemID(bar, 1) == 0xefa3;
            SetPropW(msg.hwnd, key, HANDLE(UINT_PTR(ready ? 2 : 3)));
        }
    }
    return CallNextHookEx(nullptr, code, w, l);
}
// Use the installed driver manager's property sheet. Inspect control
// identities only. Do not read data source names or invoke a configuration command.
bool ShowOdbcSheet() {
    const auto module = LoadLibraryExW(L"odbccp32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return false;
    const auto manage = reinterpret_cast<BOOL (WINAPI *)(HWND)>(GetProcAddress(module, "SQLManageDataSources"));
    auto owner = CreateWindowExW(0, L"Static", L"", WS_OVERLAPPED, CW_USEDEFAULT, CW_USEDEFAULT,
                                 CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (translator) {
        // Only open the selector and cancel. Never submit a selection.
        using Select = BOOL (WINAPI *)(HWND, LPWSTR, WORD, WORD*, LPWSTR, WORD, WORD*, DWORD*);
        const auto selectTranslator = reinterpret_cast<Select>(GetProcAddress(module, "SQLGetTranslatorW"));
        wchar_t name[256]{}, path[MAX_PATH]{};
        WORD nameSize{}, pathSize{};
        DWORD option{};
        translatorOwner = owner;
        auto paint = SetWindowsHookExW(WH_CALLWNDPROC, TranslatorPaint, nullptr, GetCurrentThreadId());
        const bool cancelled = paint && owner && selectTranslator && !selectTranslator(owner, name, ARRAYSIZE(name),
            &nameSize, path, ARRAYSIZE(path), &pathSize, &option);
        if (paint) UnhookWindowsHookEx(paint);
        translatorOwner = nullptr;
        const bool closed = databaseSheet && !IsWindow(databaseSheet) && IsWindowEnabled(owner);
        printf("SQLGetTranslatorW cancelled=%d closed=%d\n", cancelled, closed);
        if (owner) DestroyWindow(owner);
        FreeLibrary(module);
        return cancelled && closed;
    }
    const auto result = owner && manage && manage(owner);
    const bool closed = databaseSheet && !IsWindow(databaseSheet) && owner && IsWindowEnabled(owner);
    printf("SQLManageDataSources bits=%zu result=%d closed=%d\n", sizeof(void*) * 8, result, closed);
    if (owner) DestroyWindow(owner);
    FreeLibrary(module);
    return result && closed;
}
// Give the out-of-process SHOW observer time to read this transient modal.
// This timer belongs only to the isolated test dialog and fires once.
void CALLBACK CancelNotice(HWND h, UINT, UINT_PTR id, DWORD) {
    KillTimer(h, id);
    const auto owner = GetWindow(h,GW_OWNER);
    if (owner && (owner==databaseSheet || owner==fileWizard || owner==browseOwner || owner==printSheet) && !IsWindowEnabled(owner))
        PostMessageW(h, WM_CLOSE, 0, 0);
}
#include "OdbcDetails.inc"
void CheckOdbcSheet(HWND h) {
    databaseSheet = h;
    const auto tab = PropSheet_GetTabControl(h);
    const auto first = PropSheet_GetCurrentPageHwnd(h);
    const auto bar = GetMenu(h);
    const auto cancel = GetDlgItem(h, IDCANCEL);
    const int count = tab ? TabCtrl_GetItemCount(tab) : 0;
    printf("ODBC pages=%d active=%d cancel=%d\n", count, first != nullptr, cancel != nullptr);
    if (count < 2 || !first || !cancel || TabCtrl_GetCurSel(tab) != 0) {
        Check(false, "expected multi-page driver manager");
        return;
    }
    Check(PropSheet_SetCurSel(h, nullptr, 1) != FALSE, "switch to second ODBC page");
    const auto second = PropSheet_GetCurrentPageHwnd(h);
    Check(second && first != second && IsWindowVisible(second) && !IsWindowVisible(first) &&
          TabCtrl_GetCurSel(tab) == 1, "second ODBC page active");
    SendMessageW(h, WM_THEMECHANGED, 0, 0);
    Check(PropSheet_SetCurSel(h, nullptr, 0) && PropSheet_GetTabControl(h) == tab &&
          PropSheet_GetCurrentPageHwnd(h) == first && TabCtrl_GetCurSel(tab) == 0 &&
          cancel == GetDlgItem(h, IDCANCEL) && IsWindowEnabled(cancel) && GetMenu(h) == bar,
          "ODBC tabs, cancel and title survive theme and return");
    Inspect(h, "after-odbc-pages");
}
// Leave the show callback first so the hook can inspect nested modal dialogs.
// A 32-bit print client can receive its preferences sheet from a separate
// process. Observe only its direct owned dialog on the isolated desktop.
// The external probe inspects and closes both windows after restoring them.
void CALLBACK PairedShown(HWINEVENTHOOK, DWORD, HWND h, LONG object, LONG child, DWORD, DWORD) {
    if (!printSheet || object!=OBJID_WINDOW || child || GetWindow(h,GW_OWNER)!=printSheet ||
        GetAncestor(h,GA_ROOT)!=h || !IsWindowVisible(h)) return;
    wchar_t cls[64]{};
    GetClassNameW(h,cls,ARRAYSIZE(cls));
    if (std::wstring_view(cls)!=L"#32770") return;
    DWORD pid{};
    GetWindowThreadProcessId(h,&pid);
    preferencesSeen=true;
    printf("paired preferences pid=%lu owner-pid=%lu owner-disabled=%d\n",
           pid,GetCurrentProcessId(),!IsWindowEnabled(printSheet));
    Check(!IsWindowEnabled(printSheet) && IsWindowEnabled(h),"paired print modality");
}
const UINT visitPreferences = RegisterWindowMessageW(L"WindowChanger.Test.PrintPreferences.v1");
LRESULT CALLBACK VisitPreferences(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
    if (msg != visitPreferences) return DefSubclassProc(h,msg,w,l);
    RemoveWindowSubclass(h,VisitPreferences,id);
    CheckPrintPages(h);
    const auto bar=GetMenu(h);
    const auto current=PropSheet_GetCurrentPageHwnd(h);
    const auto cancel=GetDlgItem(h,IDCANCEL);
    wchar_t name[]=L"Microsoft Print to PDF";
    HANDLE printer{};
    if (!failures && OpenPrinterW(name,&printer,nullptr)) {
        const LONG size=DocumentPropertiesW(h,printer,name,nullptr,nullptr,0);
        if (size>0) {
            std::vector<BYTE> copy(size);
            printSheet=h;
            const auto hook=pairedRestore ? SetWinEventHook(EVENT_OBJECT_SHOW,EVENT_OBJECT_SHOW,
                nullptr,PairedShown,0,0,WINEVENT_OUTOFCONTEXT) : nullptr;
            if (pairedRestore) Check(hook!=nullptr,"observe paired sheet");
            // The driver only receives a process-local output buffer. Never ask it to update defaults.
            const LONG result=DocumentPropertiesW(h,printer,name,reinterpret_cast<DEVMODEW*>(copy.data()),
                                                  nullptr,DM_OUT_BUFFER | DM_IN_PROMPT);
            if (hook) UnhookWinEvent(hook);
            printSheet=nullptr;
            printf("preferences result=%ld seen=%d owner-enabled=%d\n",result,preferencesSeen,IsWindowEnabled(h));
            Check(result==IDCANCEL && preferencesSeen && IsWindowEnabled(h) && !IsWindowEnabled(printOwner) &&
                  PropSheet_GetCurrentPageHwnd(h)==current && IsWindowVisible(current) &&
                  GetDlgItem(h,IDCANCEL)==cancel && IsWindowEnabled(cancel), "print sheet restored after preferences");
            if (pairedRestore) {
                Check(!GetMenu(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,
                      "restored native print title on modal return");
            } else {
                Check(GetMenu(h)==bar,"same print title on modal return");
                Inspect(h,"after-preferences");
            }
        } else Check(false,"driver settings buffer");
        ClosePrinter(printer);
    } else Check(false,"open local PDF printer");
    Finish(h);
    return 0;
}
const UINT checkPages = RegisterWindowMessageW(L"WindowChanger.Test.OdbcPages.v1");
LRESULT CALLBACK VisitPages(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
    if (msg != checkPages) return DefSubclassProc(h,msg,w,l);
    RemoveWindowSubclass(h, VisitPages, id);
    if (odbcDetails) CheckOdbcDetails(h);
    else CheckOdbcSheet(h);
    Check(IsWindowEnabled(h), "sheet enabled after page switch");
    Finish(h);
    return 0;
}
// Exercise the shell's own modal browser. Return from the show hook
// before clicking Browse so it can receive the nested dialog event.
bool browseChild{};
const UINT visitOle = RegisterWindowMessageW(L"WindowChanger.Test.OleBrowse.v1");
LRESULT CALLBACK VisitOle(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
    if (msg != visitOle) return DefSubclassProc(h, msg, w, l);
    RemoveWindowSubclass(h, VisitOle, id);
    const auto bar = GetMenu(h);
    const auto objects = GetDlgItem(h, IDC_IO_OBJECTTYPELIST);
    const auto create = GetDlgItem(h, IDC_IO_CREATENEW);
    const auto file = GetDlgItem(h, IDC_IO_CREATEFROMFILE);
    const auto cancel = GetDlgItem(h, IDCANCEL);
    const auto selected = SendMessageW(objects, LB_GETCURSEL, 0, 0);
    Check(objects && IsWindowVisible(objects) && selected != LB_ERR &&
          create && file && IsWindowEnabled(file), "OLE type chooser");
    SendMessageW(file, BM_CLICK, 0, 0);
    // The dialog resource uses IDC_IO_FILE for Browse and FILEDISPLAY
    // for the editable path. Verify classes before sending any input.
    const auto input = GetDlgItem(h, IDC_IO_FILEDISPLAY);
    const auto browseButton = GetDlgItem(h, IDC_IO_FILE);
    wchar_t editor[32]{}, button[32]{};
    if (!GetClassNameW(input, editor, ARRAYSIZE(editor)) || _wcsicmp(editor, L"Edit") ||
        !GetClassNameW(browseButton, button, ARRAYSIZE(button)) || _wcsicmp(button, L"Button") ||
        !IsWindowEnabled(browseButton) || !IsWindowVisible(browseButton)) {
        Check(false, "OLE file editor and browse button");
        Finish(h);
        return 0;
    }
    Check(input && IsWindowVisible(input) && IsWindowEnabled(input) &&
          !IsWindowVisible(objects), "OLE file mode exposes original editor");
    constexpr wchar_t sample[] = L"WindowChanger-probe.txt";
    Check(SetWindowTextW(input, sample), "edit temporary OLE file name");
    browseOwner = h;
    SendMessageW(browseButton, BM_CLICK, 0, 0);
    browseOwner = nullptr;
    wchar_t returned[MAX_PATH]{};
    Check(browseChild && IsWindowEnabled(h) && GetMenu(h) == bar &&
          GetDlgItem(h, IDC_IO_FILEDISPLAY) == input && GetWindowTextW(input, returned, MAX_PATH) &&
          !wcscmp(returned, sample), "OLE browser cancellation preserves edit and title");
    SetWindowTextW(input, L"");
    SendMessageW(h, WM_THEMECHANGED, 0, 0);
    SendMessageW(create, BM_CLICK, 0, 0);
    Check(objects == GetDlgItem(h, IDC_IO_OBJECTTYPELIST) && IsWindowVisible(objects) &&
          selected == SendMessageW(objects, LB_GETCURSEL, 0, 0) && GetMenu(h) == bar &&
          cancel && IsWindowEnabled(cancel) && IsWindowVisible(cancel), "OLE type selection and cancel retained");
    Inspect(h, "ole-return");
    Finish(h);
    return 0;
}
const UINT visitIcons = RegisterWindowMessageW(L"WindowChanger.Test.IconBrowse.v1");
LRESULT CALLBACK VisitIcons(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
    if (msg != visitIcons) return DefSubclassProc(h,msg,w,l);
    RemoveWindowSubclass(h,VisitIcons,id);
    const auto bar=GetMenu(h);
    const auto browseButton=GetDlgItem(h,12288), edit=GetDlgItem(h,12290), icons=GetDlgItem(h,12297);
    const auto ok=GetDlgItem(h,IDOK), cancel=GetDlgItem(h,IDCANCEL);
    wchar_t before[MAX_PATH]{}, after[MAX_PATH]{};
    const auto count=SendMessageW(icons,LB_GETCOUNT,0,0);
    const auto selected=SendMessageW(icons,LB_GETCURSEL,0,0);
    printf("icon list=%ld selected=%ld\n",long(count),long(selected));
    if (!IsWindowEnabled(browseButton) || !IsWindowEnabled(edit) || count<=0 ||
        !GetWindowTextW(edit,before,MAX_PATH) || !IsWindowEnabled(ok) || !IsWindowEnabled(cancel)) {
        Check(false,"icon picker controls ready");
    } else {
        browseOwner=h;
        SendMessageW(browseButton,BM_CLICK,0,0);
        browseOwner=nullptr;
        SendMessageW(h,WM_THEMECHANGED,0,0);
        Check(browseChild && IsWindowEnabled(h) && GetMenu(h)==bar && GetDlgItem(h,12288)==browseButton &&
              GetDlgItem(h,12290)==edit && GetWindowTextW(edit,after,MAX_PATH) && !wcscmp(before,after) &&
              GetDlgItem(h,12297)==icons && SendMessageW(icons,LB_GETCURSEL,0,0)==selected &&
              GetDlgItem(h,IDOK)==ok && GetDlgItem(h,IDCANCEL)==cancel && IsWindowEnabled(cancel),
              "picker title, selection, original buttons and path after modal return");
        Inspect(h,"after-icon-browse");
    }
    Finish(h);
    return 0;
}
// Only the local blank-file fixture. Never inspect or change an access entry.
void CALLBACK OpenAdvancedButton(HWND, UINT, UINT_PTR id, DWORD) {
    KillTimer(nullptr,id);
    const auto current=PropSheet_GetCurrentPageHwnd(fileWindow);
    const auto button=GetDlgItem(current,1005);
    wchar_t text[64]{};
    if (button && IsWindowVisible(button) && IsWindowEnabled(button) &&
        GetWindowTextW(button,text,ARRAYSIZE(text)) &&
        std::wstring_view(text)==L"\u9ad8\u7ea7(&V)" && PostMessageW(button,BM_CLICK,0,0)) return;
    Check(false,"advanced action unavailable");
    PostMessageW(fileWindow,WM_CLOSE,0,0);
}
bool OpenSheetPage(HWND h, const wchar_t* label, TIMERPROC action) {
    const auto tab=PropSheet_GetTabControl(h);
    for (int i=0; i<TabCtrl_GetItemCount(tab); ++i) {
        wchar_t name[80]{};
        TCITEMW item{TCIF_TEXT};
        item.pszText=name;
        item.cchTextMax=ARRAYSIZE(name);
        if (!SendMessageW(tab, TCM_GETITEMW, i, LPARAM(&item))) continue;
        if (!std::wstring_view(name).starts_with(label)) continue;
        if (TabCtrl_GetCurSel(tab)!=i && !PropSheet_SetCurSel(h,nullptr,i)) return false;
        // Allow the shell to finish populating this page before opening its dialog.
        return SetTimer(nullptr,0,450,action)!=0;
    }
    return false;
}
void ExerciseAdvanced(HWND h) {
    const auto view=FindWindowExW(h,nullptr,L"DirectUIHWND",nullptr);
    const auto bar=GetMenu(h);
    const auto parentBar=GetMenu(fileWindow);
    Check(view && IsWindowVisible(view) && bar && parentBar && bar!=parentBar &&
          !GetWindow(view,GW_HWNDNEXT),"distinct titles, original DirectUI client");
    if (!bar || GetMenuItemID(bar,1)!=0xefa2) return;
    const auto green=[&] {
        SendMessageW(h,WM_ENTERMENULOOP,0,0);
        SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa2,MF_MOUSESELECT),LPARAM(bar));
        SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
        SendMessageW(h,WM_EXITMENULOOP,0,0);
        SendMessageW(h,WM_COMMAND,0xefa2,0);
    };
    green();
    Check(IsZoomed(h) && GetMenu(h)==bar,"maximize via second lamp");
    SendMessageW(h,WM_THEMECHANGED,0,0);
    Inspect(h,"maximized-theme");
    if (IsZoomed(h)) green();
    Check(!IsZoomed(h) && GetMenu(h)==bar && GetMenu(fileWindow)==parentBar &&
          !IsWindowEnabled(fileWindow) && IsWindowVisible(view) && GetWindow(h,GW_CHILD)==view,
          "restore, same client and same disabled parent");
    Inspect(h,"returned");
}
// Shell property sheets may run on another thread. Post modal actions and
// let the hook thread check the owner once after each DESTROY event.
constexpr int sheetApplyNow = 0x3021; // Common Controls property sheet Apply button
bool iconSheet{}, folderSheet{};
struct IconSheetStack {
    HWND page{}, change{}, picker{}, browser{}, list{}, folderType{}, apply{};
    LRESULT folderSelection{};
    bool canApply{};
    HMENU sheetBar{}, pickerBar{};
    LRESULT count{}, selected{};
    bool returned{};
} iconStack;
void CALLBACK OpenSheetIcons(HWND, UINT, UINT_PTR id, DWORD) {
    KillTimer(nullptr,id);
    auto& s=iconStack;
    s.sheetBar=GetMenu(fileWindow);
    s.page=PropSheet_GetCurrentPageHwnd(fileWindow);
    if (folderSheet) {
        s.folderType=FindWindowExW(s.page,nullptr,L"ComboBox",nullptr);
        s.folderSelection=SendMessageW(s.folderType,CB_GETCURSEL,0,0);
        s.apply=GetDlgItem(fileWindow,sheetApplyNow);
        s.canApply=!!IsWindowEnabled(s.apply);
        printf("folder template count=%Id selected=%Id apply=%d\n",
               SendMessageW(s.folderType,CB_GETCOUNT,0,0),s.folderSelection,s.canApply);
        Check(s.page && s.folderType && IsWindowEnabled(s.folderType) &&
              s.folderSelection>=0 && s.apply,"folder customization controls");
    }
    if (s.page) for (HWND b=nullptr; (b=FindWindowExW(s.page,b,L"Button",nullptr));) {
        wchar_t name[100]{};
        GetWindowTextW(b,name,ARRAYSIZE(name));
        if (!std::wstring_view(name).starts_with(L"\u66f4\u6539\u56fe\u6807")) continue;
        s.change=b;
        Check(IsWindowVisible(b) && IsWindowEnabled(b) && PostMessageW(b,BM_CLICK,0,0),"open icon picker");
        return;
    }
    Check(false,"property page change icon button");
    Finish(fileWindow);
}
void CALLBACK CloseIconSheetLayer(HWND, UINT, UINT_PTR id, DWORD) {
    KillTimer(nullptr,id);
    auto& s=iconStack;
    HWND h=IsWindow(s.browser) ? s.browser : IsWindow(s.picker) ? s.picker : fileWindow;
    Check(IsWindowEnabled(h) && IsWindowVisible(h),"modal owner enabled on return");
    if (h==fileWindow) {
        s.returned=true;
        Check(GetMenu(h)==s.sheetBar && PropSheet_GetCurrentPageHwnd(h)==s.page &&
              IsWindowVisible(s.change) && IsWindowEnabled(s.change) &&
              IsWindowEnabled(GetDlgItem(h,IDOK)) && IsWindowEnabled(GetDlgItem(h,IDCANCEL)),
              "original icon page and commands restored");
        if (folderSheet) {
            const auto tab=PropSheet_GetTabControl(h);
            const int selected=TabCtrl_GetCurSel(tab);
            Check(selected>0 && PropSheet_SetCurSel(h,nullptr,0) &&
                  PropSheet_GetCurrentPageHwnd(h)!=s.page && GetMenu(h)==s.sheetBar &&
                  PropSheet_SetCurSel(h,nullptr,selected) && PropSheet_GetCurrentPageHwnd(h)==s.page,
                  "folder General and Customize roundtrip");
            Check(FindWindowExW(s.page,nullptr,L"ComboBox",nullptr)==s.folderType &&
                  IsWindowEnabled(s.folderType) && SendMessageW(s.folderType,CB_GETCURSEL,0,0)==s.folderSelection &&
                  GetDlgItem(h,sheetApplyNow)==s.apply && !!IsWindowEnabled(s.apply)==s.canApply &&
                  GetMenu(h)==s.sheetBar,"folder type, Apply state and original title");
        }
        Inspect(h,folderSheet ? "folder-return" : "shortcut-return");
        Finish(h);
        return;
    }
    if (h==s.picker) {
        Check(!IsWindowEnabled(fileWindow) && GetMenu(h)==s.pickerBar &&
              GetDlgItem(h,12297)==s.list && SendMessageW(s.list,LB_GETCOUNT,0,0)==s.count &&
              SendMessageW(s.list,LB_GETCURSEL,0,0)==s.selected &&
              IsWindowEnabled(GetDlgItem(h,12288)),"picker selection and browse restored");
        Inspect(h,"picker-return");
    }
    fflush(stdout);
    if (mode==Mode::Stock) { PostMessageW(h,WM_CLOSE,0,0); return; }
    const auto bar=GetMenu(h);
    if (!bar || GetMenuItemID(bar,0)!=0xefa0 || !IsWindowEnabled(h)) {
        Check(false,"available modal red lamp");
        return;
    }
    // Let USER32 queue the selection and command in the real menu loop.
    Check(PostMessageW(h,WM_SYSCOMMAND,SC_KEYMENU,0) &&
          PostMessageW(h,WM_KEYDOWN,VK_HOME,0) && PostMessageW(h,WM_KEYDOWN,VK_RETURN,0),
          "invoke first menu item");
}
void VisitIconSheetLayer(HWND h) {
    auto& s=iconStack;
    if (!s.picker && GetWindow(h,GW_OWNER)==fileWindow && GetDlgItem(h,12297)) {
        s.picker=h;
        s.pickerBar=GetMenu(h);
        Inspect(h,folderSheet ? "folder-picker" : "shortcut-picker");
        s.list=GetDlgItem(h,12297);
        s.count=SendMessageW(s.list,LB_GETCOUNT,0,0);
        s.selected=SendMessageW(s.list,LB_GETCURSEL,0,0);
        Check(s.count>0 && s.selected>=0 && !IsWindowEnabled(fileWindow) && IsWindowEnabled(h) &&
              (mode==Mode::Stock || s.sheetBar!=s.pickerBar) && GetDlgItem(h,12290),"independent icon picker");
        if (folderSheet) {
            for (auto w : {fileWindow,h}) SendMessageW(w,WM_THEMECHANGED,0,0);
            Check(!IsWindowEnabled(fileWindow) && IsWindowEnabled(h) &&
                  GetMenu(h)==s.pickerBar && GetMenu(fileWindow)==s.sheetBar,
                  "folder sheet and icon picker keep independent frames after theme");
            Check(SetTimer(nullptr,0,250,CloseIconSheetLayer)!=0,"schedule picker close");
        } else {
            const auto button=GetDlgItem(h,12288);
            Check(button && IsWindowEnabled(button) && PostMessageW(button,BM_CLICK,0,0),"browse icons");
        }
    } else if (s.picker && !s.browser && GetWindow(h,GW_OWNER)==s.picker && GetDlgItem(h,IDCANCEL)) {
        s.browser=h;
        const auto bar=GetMenu(h);
        for (auto w : {fileWindow,s.picker,h}) SendMessageW(w,WM_THEMECHANGED,0,0);
        Inspect(h,"shortcut-browser");
        Check(!IsWindowEnabled(fileWindow) && !IsWindowEnabled(s.picker) && IsWindowEnabled(h) &&
              GetMenu(h)==bar && GetMenu(s.picker)==s.pickerBar && GetMenu(fileWindow)==s.sheetBar &&
              (mode==Mode::Stock || (bar!=s.pickerBar && bar!=s.sheetBar)) &&
              FindWindowExW(h,nullptr,L"DUIViewWndClassName",nullptr),"three independent frames after theme");
        Check(SetTimer(nullptr,0,400,CloseIconSheetLayer)!=0,"schedule browser red");
    }
    fflush(stdout);
}
unsigned staleCloseRequests;
LRESULT CALLBACK StaleClose(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (msg == WM_SYSCOMMAND && (w & 0xfff0) == SC_CLOSE) {
        ++staleCloseRequests;
        return 0;
    }
    return DefSubclassProc(h, msg, w, l);
}
void CALLBACK Shown(HWINEVENTHOOK, DWORD, HWND h, LONG object, LONG child, DWORD, DWORD) {
    if ((visited && !odbc && !browseOwner && !printSheet && !advancedSheet && !iconSheet) || object != OBJID_WINDOW || child || !IsWindowVisible(h) || GetAncestor(h,GA_ROOT)!=h) return;
    wchar_t cls[64]{};
    GetClassNameW(h,cls,64);
    if (progress) printf("shell role=%ls\n",cls);
    if (std::wstring_view(cls) != L"#32770") return;
    if (visited) {
        if (iconSheet) { VisitIconSheetLayer(h); return; }
        if (advancedSheet && GetWindow(h,GW_OWNER)==fileWindow && !advancedWindow) {
            advancedWindow=h;
            Inspect(h,"advanced");
            if (mode==Mode::Restore) ExerciseAdvanced(h);
            Check(!IsWindowEnabled(fileWindow) && IsWindowEnabled(h),"independent owned dialog");
            fflush(stdout);
            if (mode==Mode::Stock) PostMessageW(h,WM_CLOSE,0,0);
            return;
        }
        if (!pairedRestore && printSheet && GetWindow(h,GW_OWNER)==printSheet) {
            preferencesSeen=true;
            Inspect(h,"preferences");
            const auto tab=PropSheet_GetTabControl(h);
            const auto current=PropSheet_GetCurrentPageHwnd(h);
            const auto cancel=GetDlgItem(h,IDCANCEL), ok=GetDlgItem(h,IDOK);
            const auto bar=GetMenu(h);
            SendMessageW(h,WM_THEMECHANGED,0,0);
            Check(!IsWindowEnabled(printSheet) && IsWindowEnabled(h) && GetMenu(h)==bar &&
                  (mode==Mode::Stock || bar!=GetMenu(printSheet)) &&
                  tab && TabCtrl_GetItemCount(tab)>0 && PropSheet_GetCurrentPageHwnd(h)==current &&
                  IsWindowVisible(current) && IsWindowEnabled(cancel) && IsWindowEnabled(ok),
                  "independent preferences title, native page and footer");
            if (!SetTimer(h,reinterpret_cast<UINT_PTR>(CancelNotice),500,CancelNotice))
                PostMessageW(h,WM_CLOSE,0,0);
            return;
        }
        if (browseOwner && GetWindow(h,GW_OWNER)==browseOwner) {
            browseChild=true;
            Inspect(h,oleInsert ? "ole-browse" : "icon-browse");
            Check(!IsWindowEnabled(browseOwner) && IsWindowEnabled(h) && IsWindowEnabled(GetDlgItem(h,IDCANCEL)) &&
                  (mode==Mode::Stock || GetMenu(h)!=GetMenu(browseOwner)), "independent browser and modal owner");
            if (!SetTimer(h, reinterpret_cast<UINT_PTR>(CancelNotice), 400, CancelNotice))
                PostMessageW(h,WM_CLOSE,0,0);
            return;
        }
        if (odbcDetails && InspectOdbcDetail(h)) return;
        if (databaseSheet && GetWindow(h, GW_OWNER) == databaseSheet && !IsWindowEnabled(databaseSheet)) {
            Inspect(h, "odbc-owned-notice");
            Check(IsWindowEnabled(h) && (mode == Mode::Stock || GetMenu(h) != GetMenu(databaseSheet)), "independent notice title");
            Check(IsWindowEnabled(GetDlgItem(h, IDCANCEL)) != FALSE, "notice cancel available");
            if (!SetTimer(h, reinterpret_cast<UINT_PTR>(CancelNotice), 400, CancelNotice))
                PostMessageW(h, WM_CLOSE, 0, 0);
        }
        return;
    }
    visited=true;
    Inspect(h,"shown");
    if (oleInsert) {
        if (SetWindowSubclass(h, VisitOle, 1, 0) && PostMessageW(h, visitOle, 0, 0)) return;
        Check(false, "schedule OLE browser");
    } else if (choice) {
        auto bar = GetMenu(h);
        auto yes = GetDlgItem(h, IDYES), no = GetDlgItem(h, IDNO), cancel = GetDlgItem(h, IDCANCEL);
        Check(yes && no && (!!cancel == canCancel) && IsWindowEnabled(yes) && IsWindowEnabled(no) &&
              IsWindowVisible(yes) && IsWindowVisible(no), "choice buttons");
        auto policy = [&] {
            auto native = GetMenuState(GetSystemMenu(h, FALSE), SC_CLOSE, MF_BYCOMMAND);
            auto lamp = GetMenuState(bar, 0, MF_BYPOSITION);
            printf("allowCancel=%d native=%x red=%x default=%u\n",canCancel,native,lamp,
                   LOWORD(SendMessageW(h,DM_GETDEFID,0,0)));
            Check(lamp != UINT(-1) && !(lamp & MFS_DISABLED) == canCancel &&
                  !(native & MFS_DISABLED) == canCancel, "red follows native Close policy");
            Check(LOWORD(SendMessageW(h,DM_GETDEFID,0,0)) == IDNO, "default remains No");
            for (UINT id : {0xefa1u,0xefa2u}) {
                Check(GetMenuState(bar,id,MF_BYCOMMAND)!=UINT(-1) &&
                      (GetMenuState(bar,id,MF_BYCOMMAND)&MFS_DISABLED),"unavailable size command");
                SendMessageW(h,WM_COMMAND,id,0);
            }
            Check(!IsIconic(h) && !IsZoomed(h),"size commands remain inert");
        };
        policy();
        SendMessageW(h, WM_THEMECHANGED, 0, 0);
        Inspect(h,"choice-theme");
        Check(GetMenu(h)==bar && GetDlgItem(h,IDYES)==yes && GetDlgItem(h,IDNO)==no &&
              GetDlgItem(h,IDCANCEL)==cancel, "original choices survive");
        policy();
        if (!canCancel) {
            Check(SetWindowSubclass(h,StaleClose,1,0)!=FALSE,"monitor forbidden close");
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(bar));
            SendMessageW(h,WM_EXITMENULOOP,0,0);
            SendMessageW(h,WM_COMMAND,0xefa0,0);
            RemoveWindowSubclass(h,StaleClose,1);
            Check(!staleCloseRequests && IsWindowEnabled(no), "mandatory choice cannot close");
        }
        fflush(stdout);
        return;
    } else if (systemAlert) {
        const auto ok = FindWindowExW(h, nullptr, L"Button", nullptr);
        const auto id = GetDlgCtrlID(ok);
        const auto bar = GetMenu(h);
        SendMessageW(h, WM_THEMECHANGED, 0, 0);
        Check(ok && (id == IDOK || id == IDCANCEL) && ok == GetDlgItem(h,id) && IsWindowEnabled(ok) && IsWindowVisible(ok) &&
              (GetWindowLongW(h,GWL_EXSTYLE) & WS_EX_TOPMOST) && GetMenu(h) == bar,
              "system alert retains default action and z-order");
        Inspect(h,"alert-theme");
    } else if (progress) {
        const auto body=FindWindowExW(h,nullptr,L"DirectUIHWND",nullptr);
        const auto bar=GetMenu(h);
        Check(body && IsWindowVisible(body) && !GetWindow(body,GW_HWNDNEXT), "native progress view");
        Check(SUCCEEDED(progressDialog->SetLine(1,L"Updated",FALSE,nullptr)) &&
              SUCCEEDED(progressDialog->SetProgress(3,4)), "progress update");
        SendMessageW(h,WM_THEMECHANGED,0,0);
        Check(GetMenu(h)==bar && GetWindow(h,GW_CHILD)==body && IsWindowVisible(body),
              "progress view and title retained");
        Inspect(h,"updated");
        fflush(stdout);
    } else if (task) {
        if (taskPermission) {
            // A pending selection can reach the new page inside TDN_NAVIGATED.
            Check(SetWindowSubclass(h, StaleClose, 1, 0) != FALSE, "observe pending command");
            SendMessageW(h, WM_ENTERMENULOOP, 0, 0);
            SendMessageW(h, WM_MENUSELECT, 0xefa0, LPARAM(GetMenu(h)));
            SendMessageW(h, WM_EXITMENULOOP, 0, 0);
            SendMessageW(h, TDM_NAVIGATE_PAGE, 0, LPARAM(&page));
        } else PostMessageW(h,TDM_NAVIGATE_PAGE,0,LPARAM(&page));
        return;
    } else if (translator) {
        databaseSheet = h;
        const auto list = GetDlgItem(h, 1123), cancel = GetDlgItem(h, IDCANCEL), help = GetDlgItem(h, 1038);
        const auto bar = GetMenu(h);
        SendMessageW(h, WM_THEMECHANGED, 0, 0);
        Check(list && IsWindowVisible(list) && GetDlgItem(h, 1123) == list &&
              IsWindowEnabled(cancel) && GetDlgItem(h, IDCANCEL) == cancel &&
              help && GetDlgItem(h, 1038) == help && GetMenu(h) == bar &&
              GetWindow(h, GW_OWNER) && !IsWindowEnabled(GetWindow(h, GW_OWNER)),
              "translator list, modal owner, help and cancel");
        Inspect(h, "translator-theme");
    } else if (odbc) {
        if (checkPages && SetWindowSubclass(h, VisitPages, 1, 0) && PostMessageW(h, checkPages, 0, 0)) return;
        Check(false, "schedule ODBC pages");
    } else if (iconPicker) {
        if (visitIcons && SetWindowSubclass(h,VisitIcons,1,0) && PostMessageW(h,visitIcons,0,0)) return;
        Check(false,"schedule icon browser");
    } else if (fileSheet) {
        fileWindow = h;
        const auto tab = PropSheet_GetTabControl(h);
        const auto current = PropSheet_GetCurrentPageHwnd(h);
        Check(tab && TabCtrl_GetItemCount(tab) > 0 && current && IsWindowVisible(current) &&
              IsWindowEnabled(GetDlgItem(h, IDOK)) && IsWindowEnabled(GetDlgItem(h, IDCANCEL)),
              "Shell file properties retain native pages and footer");
        if (multiSheet) {
            const auto ok = GetDlgItem(h, IDOK), cancel = GetDlgItem(h, IDCANCEL);
            const auto bar = GetMenu(h);
            const auto count = TabCtrl_GetItemCount(tab);
            SendMessageW(h, WM_THEMECHANGED, 0, 0);
            Check(GetMenu(h) == bar && PropSheet_GetTabControl(h) == tab &&
                  TabCtrl_GetItemCount(tab) == count && PropSheet_GetCurrentPageHwnd(h) == current &&
                  IsWindowVisible(current) && GetDlgItem(h, IDOK) == ok && GetDlgItem(h, IDCANCEL) == cancel &&
                  IsWindowEnabled(ok) && IsWindowEnabled(cancel), "multi-file sheet survives theme refresh");
            printf("selection=2 pages=%d\n",count);
            Inspect(h, "multi-theme");
        }
        if (iconSheet) {
            const auto tabName=folderSheet ? L"\u81ea\u5b9a\u4e49" : L"\u5feb\u6377\u65b9\u5f0f";
            if (OpenSheetPage(h,tabName,OpenSheetIcons)) return;
            Check(false,"icon property page");
        }
        if (advancedSheet) {
            if (OpenSheetPage(h,L"\u5b89\u5168",OpenAdvancedButton)) { fflush(stdout); return; }
            Check(false,"could not open advanced sheet");
        }
    } else if (classicWizard) {
        const auto bar = GetMenu(h);
        const auto cancel = GetDlgItem(h, IDCANCEL);
        HWND pages[4]{};
        for (int at : {0,1,2,3,2,1,0}) {
            auto current = PropSheet_GetCurrentPageHwnd(h);
            if (!current || !IsWindowVisible(current)) { Check(false,"missing wizard page"); break; }
            if (!pages[at]) pages[at] = current;
            const auto child = FindWindowExW(current,nullptr,at==1 ? L"ListBox" :
                at==2 ? PROGRESS_CLASSW : L"Edit",nullptr);
            Check(current==pages[at] && child && GetMenu(h)==bar && !GetMenu(current) &&
                  GetDlgItem(h,IDCANCEL)==cancel && IsWindowEnabled(cancel),"original page, field and footer");
            printf("page=%d style=%lx child=%d sameMenu=%d cancel=%u\n",at,GetWindowLongW(current,GWL_STYLE),
                   !!child,GetMenu(h)==bar,cancelCount);
            if (at==2) SendMessageW(h,WM_THEMECHANGED,0,0);
            if (!at && pages[3]) break;
            const bool back = !!pages[3];
            const auto button = GetDlgItem(h,back ? 0x3023 : 0x3024);
            Check(button && IsWindowVisible(button) && IsWindowEnabled(button),"wizard navigation");
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            auto red=[&] { SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(bar)); };
            red();
            SendMessageW(h,PSM_PRESSBUTTON,back ? PSBTN_BACK : PSBTN_NEXT,0);
            red();
            SendMessageW(h,WM_EXITMENULOOP,0,0);
            SendMessageW(h,WM_COMMAND,0xefa0,0);
            if (!IsWindow(h) || cancelCount) { Check(false,"stale wizard close"); return; }
            Check(!IsWindowVisible(current),"previous page hidden");
        }
        Inspect(h,"wizard-return");
    } else if (wizard97) {
        constexpr int backId = 0x3023, nextId = 0x3024; // Common Controls wizard footer
        const auto first = PropSheet_GetCurrentPageHwnd(h);
        const auto bar = GetMenu(h);
        const auto next = GetDlgItem(h, nextId);
        const auto back = GetDlgItem(h, backId);
        Check(first && IsWindowVisible(first) && IsWindowVisible(next) && IsWindowEnabled(next),
              "wizard starts with Next");
        SendMessageW(h, PSM_PRESSBUTTON, PSBTN_NEXT, 0);
        const auto second = PropSheet_GetCurrentPageHwnd(h);
        Check(second && second != first && IsWindowVisible(second) && !IsWindowVisible(first) &&
              IsWindowVisible(back) && IsWindowEnabled(back) && GetMenu(h) == bar,
              "wizard advanced with original Back and stable title");
        SendMessageW(h, PSM_PRESSBUTTON, PSBTN_HELP, 0);
        SendMessageW(h, WM_THEMECHANGED, 0, 0);
        SendMessageW(h, PSM_PRESSBUTTON, PSBTN_BACK, 0);
        Check(helpCount == 1 && !cancelCount && PropSheet_GetCurrentPageHwnd(h) == first &&
              IsWindowVisible(first) && !IsWindowVisible(second) && GetDlgItem(h, nextId) == next &&
              IsWindowEnabled(next) && IsWindowEnabled(GetDlgItem(h, IDCANCEL)) && GetMenu(h) == bar,
              "wizard Help, Back, Next and Cancel retained across theme refresh");
        Inspect(h, "after-wizard-back");
    } else if (sheet) {
        const auto tab = PropSheet_GetTabControl(h);
        const auto first = PropSheet_GetCurrentPageHwnd(h);
        const auto bar = GetMenu(h);
        Check(tab && TabCtrl_GetItemCount(tab) == 2 && first && IsWindowVisible(first),
              "native property sheet and initial page");
        Check(PropSheet_SetCurSel(h, nullptr, 1) != FALSE, "select second page");
        const auto second = PropSheet_GetCurrentPageHwnd(h);
        Check(second && first != second && !IsWindowVisible(first) && IsWindowVisible(second) &&
              PropSheet_GetTabControl(h) == tab && TabCtrl_GetCurSel(tab) == 1 && GetMenu(h) == bar,
              "page changed without replacing the tab or title");
        SendMessageW(h, PSM_PRESSBUTTON, PSBTN_HELP, 0);
        Check(helpCount == 1 && IsWindowEnabled(GetDlgItem(h, IDOK)) &&
              IsWindowEnabled(GetDlgItem(h, IDCANCEL)), "page Help, OK and Cancel retained");
        SendMessageW(h, WM_THEMECHANGED, 0, 0);
        Check(PropSheet_SetCurSel(h, nullptr, 0) && PropSheet_GetCurrentPageHwnd(h) == first &&
              TabCtrl_GetCurSel(tab) == 0, "return to original page after theme refresh");
        Inspect(h, "after-pages");
    } else if (printPreferences) {
        if (visitPreferences && SetWindowSubclass(h,VisitPreferences,1,0) && PostMessageW(h,visitPreferences,0,0)) return;
        Check(false,"schedule local printer preferences");
    } else if (printEx) {
        CheckPrintPages(h);
    } else if (printDialog || pageSetup) {
        CheckPrintSettings(h);
    } else if (color) {
        CheckColor(h);
    } else if (findText || replaceText) {
        CheckSearch(h);
    } else if (font) {
        Check(IsWindowEnabled(GetDlgItem(h,IDOK)) && IsWindowEnabled(GetDlgItem(h,IDCANCEL)) &&
              IsWindowVisible(GetDlgItem(h,0x470)), "font selector, OK and Cancel");
    } else {
        auto view=FindWindowExW(h,nullptr,browse ? L"SHBrowseForFolder ShellNameSpace Control" :
                                legacy ? L"SHELLDLL_DefView" : L"DUIViewWndClassName",nullptr);
        auto cancel=GetDlgItem(h,IDCANCEL);
        const auto edit=GetDlgItem(h,browse ? 14148 : 1148);
        const auto toolbar=FindWindowExW(h,nullptr,L"ToolbarWindow32",nullptr);
        const auto childDialog=FindWindowExW(h,nullptr,L"#32770",nullptr);
        if (legacy || browse) {
            Check(edit && IsWindowEnabled(edit), "original input enabled");
            if (legacy) Check(toolbar && childDialog, "toolbar and hook dialog exist");
            SendMessageW(h,WM_THEMECHANGED,0,0);
        }
        const auto pickerMenu=GetMenu(h);
        const auto accept=GetDlgItem(h,IDOK);
        if (modernFolder) {
            Check(SUCCEEDED(customPicker->SetCheckButtonState(includeSubfolders,TRUE)) &&
                  SUCCEEDED(customPicker->SetSelectedControlItem(folderAction,2)) &&
                  SUCCEEDED(customPicker->SetControlState(previewOption,CDCS_VISIBLE)),
                  "custom folder options update");
            SendMessageW(h,WM_THEMECHANGED,0,0);
        }
        RECT rect{};
        GetWindowRect(h,&rect);
        SetWindowPos(h,nullptr,0,0,rect.right-rect.left+40,rect.bottom-rect.top+30,
                     SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOZORDER);
        Check(view && IsWindowVisible(view) && GetDlgItem(h,IDCANCEL)==cancel && IsWindowEnabled(cancel),
              "file view and cancel remain");
        if (legacy || browse) {
            Check(GetDlgItem(h,browse ? 14148 : 1148)==edit && IsWindowEnabled(edit),
                  "same input after theme and resize");
            if (legacy) Check(IsWindow(toolbar) && IsWindow(childDialog), "toolbar and hook dialog preserved");
        }
        if (modernFolder) {
            BOOL checked{};
            DWORD selected{};
            CDCONTROLSTATEF flags{};
            Check(SUCCEEDED(customPicker->GetCheckButtonState(includeSubfolders,&checked)) && checked &&
                  SUCCEEDED(customPicker->GetSelectedControlItem(folderAction,&selected)) && selected==2 &&
                  SUCCEEDED(customPicker->GetControlState(previewOption,&flags)) && flags==CDCS_VISIBLE,
                  "custom selection and disabled state survived");
            Check(SUCCEEDED(customPicker->SetControlState(previewOption,CDCS_ENABLEDVISIBLE)) &&
                  SUCCEEDED(customPicker->GetControlState(previewOption,&flags)) && flags==CDCS_ENABLEDVISIBLE &&
                  GetMenu(h)==pickerMenu && GetDlgItem(h,IDOK)==accept && accept && IsWindowVisible(accept),
                  "original folder actions and title retained");
            printf("folder checked=%d selection=%lu preview=%lu sameMenu=%d\n",checked,selected,
                   DWORD(flags),GetMenu(h)==pickerMenu);
        }
        Inspect(h,"resized");
    }
    Finish(h);
}
bool firstTaskPaint;
LRESULT CALLBACK TaskPaint(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
    if ((msg == WM_NCPAINT || msg == WM_PAINT) && IsWindowVisible(h)) {
        RemoveWindowSubclass(h, TaskPaint, id);
        const auto menu = GetMenu(h);
        firstTaskPaint = (GetWindowLongW(h, GWL_STYLE) & WS_CAPTION) == WS_BORDER &&
            GetMenuItemCount(menu) == 3 && GetMenuItemID(menu, 0) == 0xefa0 &&
            GetMenuItemID(menu, 1) == 0xefa1 && GetMenuItemID(menu, 2) == 0xefa3;
        printf("first-visible-paint=%u title-ready=%d\n", msg, firstTaskPaint);
    }
    return DefSubclassProc(h, msg, w, l);
}
HRESULT CALLBACK Notification(HWND h, UINT code, WPARAM w, LPARAM, LONG_PTR) {
    if (taskPermission && code == TDN_DIALOG_CONSTRUCTED)
        Check(SetWindowSubclass(h, TaskPaint, 1, 0) != FALSE, "observe task paint");
    if (taskPermission && code == TDN_BUTTON_CLICKED && w == 101) {
        taskAction = true;
        return S_FALSE;
    }
    if (code==TDN_NAVIGATED) {
        navigated=true;
        Inspect(h,"navigated");
        if (taskPermission) {
            SendMessageW(h, WM_COMMAND, 0xefa0, 0);
            RemoveWindowSubclass(h, StaleClose, 1);
            printf("previous-page-close=%u\n", staleCloseRequests);
            Check(!staleCloseRequests, "old red cannot close the next page");
            auto menu = GetMenu(h);
            auto system = GetSystemMenu(h, FALSE);
            for (bool allow : {false, true}) {
                SendMessageW(h, TDM_ENABLE_BUTTON, IDCANCEL, allow);
                auto close = GetMenuState(system, SC_CLOSE, MF_BYCOMMAND);
                auto red = GetMenuState(menu, 0, MF_BYPOSITION);
                auto yellow = GetMenuState(menu, 1, MF_BYPOSITION);
                printf("cancel=%d system=%x red=%x yellow=%x\n", allow, close, red, yellow);
                Check(close != UINT(-1) && !(close & MFS_DISABLED) == !(red & MFS_DISABLED) &&
                      !(yellow & MFS_DISABLED), "preserve native close and minimize policy");
                if (!allow) SendMessageW(h, TDM_CLICK_BUTTON, 101, 0);
            }
            SendMessageW(h, WM_THEMECHANGED, 0, 0);
            Check(taskAction && menu == GetMenu(h), "command link and menu survive policy change");
            SendMessageW(h, WM_ENTERMENULOOP, 0, 0);
            SendMessageW(h, WM_MENUSELECT, 0xefa1, LPARAM(menu));
            SendMessageW(h, WM_EXITMENULOOP, 0, 0);
            SendMessageW(h, WM_COMMAND, 0xefa1, 0);
            const bool minimized = IsIconic(h);
            SendMessageW(h, WM_SYSCOMMAND, SC_RESTORE, 0);
            Check(minimized && !IsIconic(h) && GetMenu(h) == menu, "yellow minimizes same page");
            printf("command-link=%d minimized=%d restored=%d\n", taskAction, minimized, !IsIconic(h));
            Inspect(h,"theme");
        }
        Finish(h);
    }
    return S_OK;
}
bool ShowTask() {
    page.cbSize=sizeof(page);
    page.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION | TDF_USE_COMMAND_LINKS;
    if (taskPermission) page.dwFlags = TDF_CAN_BE_MINIMIZED | TDF_USE_COMMAND_LINKS;
    page.dwCommonButtons=TDCBF_CANCEL_BUTTON;
    page.pszWindowTitle=L"Window layout test";
    page.pszMainInstruction=L"Second page";
    page.pfCallback=Notification;
    TASKDIALOG_BUTTON action{101,L"Sample action\nContent only"};
    page.cButtons=1;
    page.pButtons=&action;
    auto first=page;
    first.dwFlags=taskPermission ? TDF_CAN_BE_MINIMIZED : TDF_ALLOW_DIALOG_CANCELLATION;
    first.pszMainInstruction=L"First page";
    first.cButtons=0;
    first.pButtons=nullptr;
    int choice{};
    return SUCCEEDED(TaskDialogIndirect(&first,&choice,nullptr,nullptr)) && choice==IDCANCEL;
}
INT_PTR CALLBACK SheetPage(HWND h, UINT msg, WPARAM, LPARAM l) {
    if (msg != WM_NOTIFY) return FALSE;
    const auto code = reinterpret_cast<NMHDR*>(l)->code;
    if (code == PSN_HELP) {
        ++helpCount;
        return TRUE;
    }
    if (code == PSN_QUERYCANCEL) {
        ++cancelCount;
        SetWindowLongPtrW(h, DWLP_MSGRESULT, FALSE);
        return TRUE;
    }
    return FALSE;
}
struct alignas(DWORD) PageTemplate {
    DLGTEMPLATE dialog{WS_CHILD | DS_CONTROL, 0, 0, 0, 0, 220, 110};
    WORD menu{}, windowClass{}, title{};
};
bool ShowClassicWizard(const wchar_t* path) {
    // Read the four original page resources only. No installer callbacks.
    auto data=LoadLibraryExW(path,nullptr,LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!data) return false;
    PROPSHEETPAGEW pages[4]{};
    for (int i=0;i<4;i++) {
        auto& item=pages[i];
        item.dwSize=sizeof(item);
        item.hInstance=data;
        item.pszTemplate=MAKEINTRESOURCEW(107+i);
        item.pfnDlgProc=SheetPage;
    }
    PROPSHEETHEADERW options{sizeof(options)};
    options.dwFlags=PSH_PROPSHEETPAGE | PSH_WIZARD;
    options.pszCaption=L"Classic page fixture";
    options.nPages=ARRAYSIZE(pages);
    options.ppsp=pages;
    const auto result=PropertySheetW(&options);
    FreeLibrary(data);
    printf("classic result=%Id cancel=%u\n",result,cancelCount);
    return result==0 && cancelCount==1;
}
bool ShowSheet() {
    PageTemplate resource{};
    PROPSHEETPAGEW pages[2]{};
    for (auto& item : pages) {
        item.dwSize = sizeof(item);
        item.dwFlags = PSP_DLGINDIRECT | PSP_USETITLE | PSP_HASHELP;
        item.hInstance = GetModuleHandleW(nullptr);
        item.pResource = &resource.dialog;
        item.pszTitle = &item == pages ? L"First" : L"Second";
        item.pfnDlgProc = SheetPage;
    }
    PROPSHEETHEADERW options{sizeof(options)};
    options.dwFlags = PSH_PROPSHEETPAGE | PSH_HASHELP;
    if (wizard97) {
        options.dwFlags |= PSH_WIZARD97;
        for (auto& item : pages) {
            item.dwFlags |= PSP_USEHEADERTITLE;
            item.pszHeaderTitle = item.pszTitle;
        }
    }
    options.pszCaption = L"Property sheet";
    options.nPages = ARRAYSIZE(pages);
    options.ppsp = pages;
    const auto result = PropertySheetW(&options);
    printf("sheet result=%Id help=%u cancel=%u\n", result, helpCount, cancelCount);
    return result == 0 && cancelCount == 1;
}
void CALLBACK SheetClosed(HWINEVENTHOOK, DWORD, HWND h, LONG object, LONG child, DWORD, DWORD) {
    if (iconSheet && h && object==OBJID_WINDOW && !child && (h==iconStack.browser || h==iconStack.picker))
        Check(SetTimer(nullptr,0,120,CloseIconSheetLayer)!=0,"schedule modal return");
    if (h && h == advancedWindow && object == OBJID_WINDOW && !child) {
        if (mode==Mode::Stock) PostMessageW(fileWindow,WM_CLOSE,0,0);
        else Check(!GetMenu(fileWindow) && (GetWindowLongW(fileWindow,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,
                   "original parent caption after controller exit");
    }
    if (h && h == fileWindow && object == OBJID_WINDOW && !child) PostQuitMessage(0);
}
bool ShowProgress() {
    IProgressDialog* dialog{};
    if (FAILED(CoCreateInstance(CLSID_ProgressDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)))) return false;
    progressDialog=dialog;
    dialog->SetTitle(L"WindowChanger test");
    dialog->SetLine(1,L"Preview",FALSE,nullptr);
    dialog->SetProgress(1,4);
    const bool started=SUCCEEDED(dialog->StartProgressDialog(nullptr,nullptr,PROGDLG_NOTIME | (noMinimize ? PROGDLG_NOMINIMIZE : 0),nullptr));
    const auto timer=SetTimer(nullptr,0,mode==Mode::Stock ? 1800 : 4300,nullptr);
    MSG msg{};
    while (started && timer && GetMessageW(&msg,nullptr,0,0)>0) {
        if (!msg.hwnd && msg.message==WM_TIMER && msg.wParam==timer) break;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (timer) KillTimer(nullptr,timer);
    const bool cancelled=dialog->HasUserCancelled()!=FALSE;
    if (started) dialog->StopProgressDialog();
    progressDialog=nullptr;
    dialog->Release();
    return cancelled;
}
bool OpenMultiSheet(const wchar_t* path) {
    const std::wstring folder(path);
    auto parent = ILCreateFromPathW(path);
    auto first = ILCreateFromPathW((folder + L"\\one.txt").c_str());
    auto second = ILCreateFromPathW((folder + L"\\two.txt").c_str());
    bool opened = false;
    if (parent && first && second) {
        PCUITEMID_CHILD children[] = { ILFindLastID(first), ILFindLastID(second) };
        IDataObject* data{};
        if (SUCCEEDED(SHCreateDataObject(parent, 2, children, nullptr, IID_PPV_ARGS(&data)))) {
            opened = SUCCEEDED(SHMultiFileProperties(data, 0));
            data->Release();
        }
    }
    ILFree(second);
    ILFree(first);
    ILFree(parent);
    return opened;
}
bool ShowFileSheet(const wchar_t* path) {
    // The Shell can return before its property-sheet thread has shown the window.
    auto destroy = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_DESTROY, nullptr, SheetClosed,
                                   GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
    if (!destroy) return false;
    auto timer = SetTimer(nullptr, 0, 9000, nullptr);
    const bool opened = timer && (multiSheet ? OpenMultiSheet(path) : SHObjectProperties(nullptr, SHOP_FILEPATH, path, nullptr));
    MSG msg{};
    while (opened && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!msg.hwnd && msg.message == WM_TIMER && msg.wParam == timer) break;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (timer) KillTimer(nullptr, timer);
    UnhookWinEvent(destroy);
    return opened && fileWindow && msg.message == WM_QUIT;
}
bool ShowPrintPages(PRINTDLGW& printer) {
    PageTemplate resource{};
    PROPSHEETPAGEW pageInfo{sizeof(pageInfo)};
    pageInfo.dwFlags = PSP_DLGINDIRECT | PSP_USETITLE;
    pageInfo.hInstance = GetModuleHandleW(nullptr);
    pageInfo.pResource = &resource.dialog;
    pageInfo.pszTitle = L"Application options";
    pageInfo.pfnDlgProc = PrintPage;
    printOwner = CreateWindowExW(0,L"STATIC",L"Print owner",WS_OVERLAPPED,
                                 CW_USEDEFAULT,CW_USEDEFAULT,0,0,nullptr,nullptr,pageInfo.hInstance,nullptr);
    if (!printOwner) return false;
    auto extra = CreatePropertySheetPageW(&pageInfo);
    if (!extra) { DestroyWindow(printOwner); return false; }
    PRINTDLGEXW request{sizeof(request)};
    request.hwndOwner = printOwner;
    request.hDevNames = printer.hDevNames;
    request.hDevMode = printer.hDevMode;
    request.Flags = PD_NOSELECTION | PD_NOPAGENUMS | PD_USEDEVMODECOPIESANDCOLLATE;
    request.nCopies = 1;
    request.nStartPage = START_PAGE_GENERAL;
    request.nPropertyPages = 1;
    request.lphPropertyPages = &extra;
    const HRESULT result = PrintDlgExW(&request);
    printer.hDevNames = request.hDevNames;
    printer.hDevMode = request.hDevMode;
    printf("PrintDlgEx hr=%08lx action=%lu page-visits=%u owner-enabled=%d\n",
           result,request.dwResultAction,printVisits,IsWindowEnabled(printOwner));
    Check(IsWindowEnabled(printOwner)!=FALSE, "print owner enabled after cancellation");
    DestroyWindow(printOwner);
    return result == S_OK && request.dwResultAction == PD_RESULT_CANCEL;
}
bool ShowPrintSettings() {
    // No DC, document or printing API. Use only a private copy of the
    // default local PDF printer's options, and require cancellation.
    PRINTDLGW printer{sizeof(printer)};
    printer.Flags = PD_RETURNDEFAULT;
    bool cancelled = false;
    if (PrintDlgW(&printer)) {
        const auto names = static_cast<const DEVNAMES*>(GlobalLock(printer.hDevNames));
        const bool localPdf = names && !wcscmp(reinterpret_cast<const wchar_t*>(names) + names->wDeviceOffset,
                                               L"Microsoft Print to PDF");
        if (names) GlobalUnlock(printer.hDevNames);
        if (!localPdf) {
            printf("requires local PDF printer as current default\n");
        } else if (printEx) {
            cancelled = ShowPrintPages(printer);
        } else if (pageSetup) {
            PAGESETUPDLGW setup{sizeof(setup)};
            setup.hDevNames = printer.hDevNames;
            setup.hDevMode = printer.hDevMode;
            setup.Flags = PSD_INHUNDREDTHSOFMILLIMETERS | PSD_MARGINS;
            setup.rtMargin = {2000, 2000, 2000, 2000};
            cancelled = !PageSetupDlgW(&setup) && !CommDlgExtendedError();
            printer.hDevNames = setup.hDevNames;
            printer.hDevMode = setup.hDevMode;
        } else {
            printer.Flags = PD_PAGENUMS | PD_NOSELECTION | PD_USEDEVMODECOPIESANDCOLLATE;
            printer.nMinPage = 1;
            printer.nMaxPage = 10;
            printer.nFromPage = 2;
            printer.nToPage = 4;
            printer.nCopies = 1;
            cancelled = !PrintDlgW(&printer) && !CommDlgExtendedError();
        }
    }
    if (printer.hDevMode) GlobalFree(printer.hDevMode);
    if (printer.hDevNames) GlobalFree(printer.hDevNames);
    return cancelled;
}
bool ShowColor() {
    COLORREF custom[16]{};
    CHOOSECOLORW options{sizeof(options)};
    options.lpCustColors = custom;
    options.rgbResult = RGB(32,64,95);
    options.Flags = CC_RGBINIT;
    return !ChooseColorW(&options) && !CommDlgExtendedError();
}
LRESULT CALLBACK SearchOwner(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == helpMessage) {
        ++helpCount;
        return 0;
    }
    if (msg == findMessage && l) {
        auto &request = *reinterpret_cast<FINDREPLACEW*>(l);
        if (request.Flags & FR_DIALOGTERM) {
            ++cancelCount;
            PostQuitMessage(0);
        } else {
            Check((request.Flags & FR_MATCHCASE) && !wcscmp(request.lpstrFindWhat,L"Alpha"),
                  "owner receives query and match case");
            if (request.Flags & FR_FINDNEXT) ++findCount;
            if (request.Flags & FR_REPLACE) {
                ++replaceCount;
                Check(!wcscmp(request.lpstrReplaceWith,L"Beta"), "owner receives replacement");
            }
        }
        return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
bool ShowSearch() {
    findMessage = RegisterWindowMessageW(FINDMSGSTRINGW);
    helpMessage = RegisterWindowMessageW(HELPMSGSTRINGW);
    WNDCLASSW cls{};
    cls.lpfnWndProc = SearchOwner;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"CommonDialogSearchOwner";
    if (!findMessage || !helpMessage || !RegisterClassW(&cls)) return false;
    auto owner = CreateWindowW(cls.lpszClassName, L"", WS_OVERLAPPED, CW_USEDEFAULT, CW_USEDEFAULT,
                               CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, cls.hInstance, nullptr);
    if (!owner) return false;
    wchar_t query[64]{}, replacement[64]{};
    FINDREPLACEW options{sizeof(options)};
    options.hwndOwner = owner;
    options.Flags = FR_DOWN | FR_SHOWHELP;
    options.lpstrFindWhat = query;
    options.wFindWhatLen = ARRAYSIZE(query);
    options.lpstrReplaceWith = replacement;
    options.wReplaceWithLen = ARRAYSIZE(replacement);
    auto dialog = replaceText ? ReplaceTextW(&options) : FindTextW(&options);
    MSG msg{};
    while (dialog && GetMessageW(&msg,nullptr,0,0)>0) {
        if (IsDialogMessageW(dialog,&msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    DestroyWindow(owner);
    printf("find=%u replace=%u help=%u term=%u\n", findCount, replaceCount, helpCount, cancelCount);
    return dialog && cancelCount == 1 && !IsWindow(dialog);
}
bool ShowFont() {
    LOGFONTW data{};
    CHOOSEFONTW options{sizeof(options)};
    options.lpLogFont=&data;
    options.Flags=CF_SCREENFONTS|CF_EFFECTS;
    return !ChooseFontW(&options) && !CommDlgExtendedError();
}
UINT_PTR CALLBACK FileHook(HWND, UINT msg, WPARAM, LPARAM data) {
    if (msg == WM_NOTIFY && reinterpret_cast<NMHDR*>(data)->code == CDN_INITDONE) hookReady=true;
    return 0;
}
bool ShowLegacy(bool save, const wchar_t* path) {
    wchar_t file[MAX_PATH]{};
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.lpstrFile=file;
    dialog.nMaxFile=ARRAYSIZE(file);
    dialog.lpstrInitialDir=path;
    dialog.Flags=OFN_EXPLORER | OFN_ENABLEHOOK | OFN_ENABLESIZING | OFN_DONTADDTORECENT | OFN_NOCHANGEDIR;
    dialog.lpfnHook=FileHook;
    const auto result=save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
    return !result && !CommDlgExtendedError() && hookReady;
}
bool ShowIconPicker() {
    wchar_t path[MAX_PATH]{};
    if (!GetModuleFileNameW(GetModuleHandleW(L"shell32.dll"),path,MAX_PATH)) return false;
    int index{};
    return PickIconDlg(nullptr,path,MAX_PATH,&index)==0;
}
bool ShowBrowse(const wchar_t* path) {
    PIDLIST_ABSOLUTE root{};
    if (FAILED(SHParseDisplayName(path,nullptr,&root,0,nullptr))) return false;
    BROWSEINFOW dialog{};
    dialog.pidlRoot=root;
    dialog.ulFlags=BIF_USENEWUI | BIF_RETURNONLYFSDIRS | BIF_NONEWFOLDERBUTTON;
    auto choice=SHBrowseForFolderW(&dialog);
    CoTaskMemFree(root);
    CoTaskMemFree(choice);
    return !choice;
}
bool ShowPicker(bool save, const wchar_t* path) {
    IFileDialog* picker{};
    if (FAILED(CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog,nullptr,
                                CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&picker)))) return false;
    IShellItem* folder{};
    FILEOPENDIALOGOPTIONS flags{};
    GUID client{};
    auto hr=E_FAIL;
    const bool isolated=SUCCEEDED(CoCreateGuid(&client)) && SUCCEEDED(picker->SetClientGuid(client));
    // A separate, blank client and a private directory. Never accept the selection.
    const bool ready=!modernFolder || (
        SUCCEEDED(picker->QueryInterface(IID_PPV_ARGS(&customPicker))) &&
        SUCCEEDED(customPicker->AddCheckButton(includeSubfolders,L"Include subfolders",FALSE)) &&
        SUCCEEDED(customPicker->AddComboBox(folderAction)) &&
        SUCCEEDED(customPicker->AddControlItem(folderAction,1,L"Names")) &&
        SUCCEEDED(customPicker->AddControlItem(folderAction,2,L"Details")) &&
        SUCCEEDED(customPicker->SetSelectedControlItem(folderAction,1)) &&
        SUCCEEDED(customPicker->AddPushButton(previewOption,L"Preview")));
    if (isolated && ready && SUCCEEDED(picker->GetOptions(&flags)) &&
        SUCCEEDED(picker->SetOptions(flags | FOS_NOCHANGEDIR | FOS_DONTADDTORECENT |
                                     (modernFolder ? FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM : 0))) &&
        SUCCEEDED(SHCreateItemFromParsingName(path,nullptr,IID_PPV_ARGS(&folder))) &&
        SUCCEEDED(picker->SetFolder(folder))) hr=picker->Show(nullptr);
    if (folder) folder->Release();
    if (customPicker) { customPicker->Release(); customPicker=nullptr; }
    if (isolated) picker->ClearClientData();
    picker->Release();
    return hr==HRESULT_FROM_WIN32(ERROR_CANCELLED);
}
}
// No IOF_CREATE* flags, storage or client site. Only exercise the chooser.
static bool ShowInsertObject() {
    wchar_t path[MAX_PATH]{};
    OLEUIINSERTOBJECTW dialog{sizeof(dialog)};
    dialog.dwFlags = IOF_SELECTCREATENEW;
    dialog.lpszFile = path;
    dialog.cchFile = ARRAYSIZE(path);
    const auto result = OleUIInsertObjectW(&dialog);
    printf("OLE result=%u empty=%d\n", result, !path[0]);
    return result == OLEUI_CANCEL && !path[0];
}
int wmain(int argc, wchar_t** argv) {
    if (argc!=4 && argc!=5) return 2;
    wchar_t desk[160]{};
    DWORD bytes{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desk,sizeof(desk),&bytes) ||
        !std::wstring_view(desk).starts_with(L"WindowChanger-StartupTest-")) return 3;
    FILE* output{};
    if (argc==5 && _wfreopen_s(&output,argv[4],L"w",stdout)) return 6;
    noMinimize = !wcscmp(argv[1],L"progress-close");
    progress = noMinimize || !wcscmp(argv[1],L"progress");
    oleInsert = !wcscmp(argv[1],L"ole-insert");
    iconPicker = !wcscmp(argv[1],L"icon");
    advancedSheet = !wcscmp(argv[1],L"advanced-sheet");
    folderSheet = !wcscmp(argv[1],L"folder-sheet");
    if (folderSheet && (!std::wstring_view(argv[3]).ends_with(L"\\shell-folder1\\fixture") ||
        GetFileAttributesW(argv[3])!=FILE_ATTRIBUTE_DIRECTORY)) return 2;
    iconSheet = folderSheet || !wcscmp(argv[1],L"shortcut-sheet");
    if (!folderSheet && iconSheet && !std::wstring_view(argv[3]).ends_with(L"\\shell-shortcut1\\fixture.lnk")) return 2;
    systemAlert = !wcscmp(argv[1], L"system-alert");
    canCancel = !wcscmp(argv[1], L"cancel-choice");
    choice = canCancel || !wcscmp(argv[1], L"mandatory-choice");
    if (choice && wcscmp(argv[2], L"restore")) return 2;
    multiSheet = !wcscmp(argv[1],L"multi-sheet");
    fileSheet = multiSheet || iconSheet || advancedSheet || !wcscmp(argv[1],L"file-sheet");
    classicWizard = !wcscmp(argv[1],L"classic-wizard");
    wizard97 = !wcscmp(argv[1],L"wizard97");
    sheet = wizard97 || !wcscmp(argv[1],L"sheet");
    translator = !wcscmp(argv[1],L"translator");
    if (translator && wcscmp(argv[2], L"restore")) return 2;
    odbcDetails = !wcscmp(argv[1],L"odbc-details");
    odbc = odbcDetails || !wcscmp(argv[1],L"odbc");
    taskPermission = !wcscmp(argv[1],L"task-permission");
    if (taskPermission && !wcscmp(argv[2], L"stock")) return 2;
    task = taskPermission || !wcscmp(argv[1],L"task");
    font = !wcscmp(argv[1],L"font");
    printDialog = !wcscmp(argv[1],L"print");
    pairedRestore = !wcscmp(argv[1],L"print-paired");
    printPreferences = pairedRestore || !wcscmp(argv[1],L"print-preferences");
    printEx = printPreferences || !wcscmp(argv[1],L"print-ex");
    pageSetup = !wcscmp(argv[1],L"page-setup");
    color = !wcscmp(argv[1],L"color");
    findText = !wcscmp(argv[1],L"find");
    replaceText = !wcscmp(argv[1],L"replace");
    legacy = !wcscmp(argv[1],L"legacy-open") || !wcscmp(argv[1],L"legacy-save");
    browse = !wcscmp(argv[1],L"browse");
    modernFolder = !wcscmp(argv[1],L"modern-folder");
    mode = !wcscmp(argv[2],L"stock") ? Mode::Stock :
           !wcscmp(argv[2],L"veto") ? Mode::Veto : Mode::Restore;
    if (pairedRestore && mode!=Mode::Restore) return 2;
    if ((fileSheet || progress) && mode == Mode::Veto) return 2; // Shell may own the sheet on another UI thread.
    if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 4;
    auto hook=SetWinEventHook(EVENT_OBJECT_SHOW,EVENT_OBJECT_SHOW,nullptr,Shown,GetCurrentProcessId(),
                              (fileSheet || progress) ? 0 : GetCurrentThreadId(),WINEVENT_OUTOFCONTEXT);
    if (!hook) return 5;
    const bool finished=choice ? MessageBoxW(nullptr, L"Keep the original choice?", L"WindowChanger choice",
        MB_ICONQUESTION | MB_SYSTEMMODAL | MB_DEFBUTTON2 | (canCancel ? MB_YESNOCANCEL : MB_YESNO))
        == (canCancel ? IDCANCEL : IDNO) : oleInsert ? ShowInsertObject() : systemAlert ? MessageBoxW(nullptr, L"Window test", L"System alert",
        MB_OK | MB_SYSTEMMODAL | MB_ICONWARNING) == IDOK : progress ? ShowProgress() : iconPicker ? ShowIconPicker() : (odbc || translator) ? ShowOdbcSheet() : fileSheet ? ShowFileSheet(argv[3]) :
        classicWizard ? ShowClassicWizard(argv[3]) : sheet ? ShowSheet() : task ? ShowTask() : font ? ShowFont() :
        (printDialog || printEx || pageSetup) ? ShowPrintSettings() :
        color ? ShowColor() : (findText || replaceText) ? ShowSearch() :
        browse ? ShowBrowse(argv[3]) : legacy ? ShowLegacy(!wcscmp(argv[1],L"legacy-save"),argv[3]) :
        ShowPicker(!wcscmp(argv[1],L"save"),argv[3]);
    UnhookWinEvent(hook);
    CoUninitialize();
    if (iconSheet) Check(iconStack.picker && (folderSheet || iconStack.browser) &&
                         iconStack.returned,"icon sheet modal roundtrip");
    if (advancedSheet) Check(advancedWindow!=nullptr,"advanced sheet opened");
    if (task) Check(navigated, "navigation callback");
    if (taskPermission) Check(firstTaskPaint, "two lamps ready at first visible paint");
    if (mode==Mode::Veto) Check(vetoed,"red reached dialog");
    printf("visited=%d %s=%d failures=%d\n",visited,(fileSheet || odbc) ? "closed" : "cancelled",finished,failures);
    return visited && finished && !failures ? 0 : 1;
}
