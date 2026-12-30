// Test-only adapter for a console on an inactive desktop. Forward
// both calls to the unmodified release DLL and observe its first nonclient paint.
#include "../../adapter-api.h"
#include <commctrl.h>
#include <string>
using namespace styler;
extern "C" IMAGE_DOS_HEADER __ImageBase;
namespace {
HMODULE Runtime() {
    wchar_t path[MAX_PATH]{}, desktop[128]{};
    DWORD used{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof(desktop), &used)
        || std::wstring_view(desktop).find(L"WindowChanger-StartupTest-Capture-") != 0) return nullptr;
    const DWORD n = GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), path, MAX_PATH);
    if (!n || n >= MAX_PATH) return nullptr;
    std::wstring file(path);
    file.resize(file.find_last_of(L"\\") + 1);
    file += L"ObservedMdi.dll";
    return LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
}
AdapterProbeV1 Entry(const char *name) {
    static const auto module = Runtime();
    return module ? reinterpret_cast<AdapterProbeV1>(GetProcAddress(module,name)) : nullptr;
}
void Inspect(HWND root, bool paint) {
    const auto client = FindWindowExW(root, nullptr, L"MDIClient", nullptr);
    const auto doc = client ? FindWindowExW(client, nullptr, L"MMCChildFrm", nullptr) : nullptr;
    const auto host = FindWindowExW(root, nullptr, L"SizeableRebar", nullptr);
    const auto rebar = host ? FindWindowExW(host, nullptr, REBARCLASSNAMEW, nullptr) : nullptr;
    const auto keys = rebar ? FindWindowExW(rebar, nullptr, L"AfxWnd42u", nullptr) : nullptr;
    if (!paint && rebar) {
        for (auto tool=FindWindowExW(rebar,nullptr,TOOLBARCLASSNAMEW,nullptr); tool;
             tool=FindWindowExW(rebar,tool,TOOLBARCLASSNAMEW,nullptr)) {
            if (!(GetWindowLongW(tool,GWL_STYLE)&TBSTYLE_LIST)) continue;
            UINT_PTR mask=1;
            int count = int(SendMessageW(tool,TB_BUTTONCOUNT,0,0));
            for (int i=0; i<count && i<15; ++i) {
                TBBUTTON item{};
                if (SendMessageW(tool,TB_GETBUTTON,i,LPARAM(&item)))
                    mask = (mask << 4) | ((item.fsStyle & BTNS_DROPDOWN) ? 1 : 0) |
                           ((item.fsState & TBSTATE_HIDDEN) ? 2 : 0) | ((item.fsState & TBSTATE_ENABLED) ? 4 : 0);
            }
            SetPropW(root,L"Test.Mdi.Dropdowns",HANDLE(mask));
        }
    }
    if (paint && doc && rebar) {
        auto menu = GetSystemMenu(doc,FALSE);
        UINT_PTR states = 0;
        for (auto id : {SC_CLOSE,SC_RESTORE,SC_MINIMIZE,SC_MAXIMIZE})
            states = (states << 8) | (GetMenuState(menu,id,MF_BYCOMMAND) & 255);
        SetPropW(root,L"Test.Mdi.SystemState", HANDLE(states+1));
    }
    UINT_PTR flags = 1;
    if (doc && IsZoomed(doc)) flags |= 2;
    if (keys && (GetWindowLongW(keys,GWL_STYLE) & WS_VISIBLE)) flags |= 4;
    if (keys && IsWindowEnabled(keys)) flags |= 8;
    for (int i = 0; rebar && i < SendMessageW(rebar,RB_GETBANDCOUNT,0,0); ++i) {
        REBARBANDINFOW band{sizeof(band),RBBIM_CHILD | RBBIM_STYLE};
        if (SendMessageW(rebar,RB_GETBANDINFOW,i,LPARAM(&band)) && keys && band.hwndChild==keys)
            flags |= 16 | (UINT_PTR(band.fStyle) << 8);
    }
    SetPropW(root,paint ? L"Test.Mdi.PaintBand" : L"Test.Mdi.NativeBand", HANDLE(flags));
}
LRESULT CALLBACK First(HWND root, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(root, First, id);
    if (msg == WM_NCPAINT && IsWindowVisible(root)) {
        RemoveWindowSubclass(root, First, id);
        Inspect(root,true);
        SetPropW(root,L"Test.Mdi.PaintCount",HANDLE(INT_PTR(GetMenuItemCount(GetMenu(root))+1)));
        auto bar = GetMenu(root);
        auto client = FindWindowExW(root, nullptr, L"MDIClient", nullptr);
        auto doc = client ? FindWindowExW(client, nullptr, L"MMCChildFrm", nullptr) : nullptr;
        auto host = FindWindowExW(root, nullptr, L"SizeableRebar", nullptr);
        auto rebar = host ? FindWindowExW(host, nullptr, REBARCLASSNAMEW, nullptr) : nullptr;
        auto keys = rebar ? FindWindowExW(rebar, nullptr, L"AfxWnd42u", nullptr) : nullptr;
        UINT_PTR observations = 1;
        if (doc && IsZoomed(doc)) observations |= 2;
        if (!(GetWindowLongW(root, GWL_STYLE) & WS_DLGFRAME)) observations |= 4;
        if (keys && !IsWindowVisible(keys)) observations |= 8;
        if (keys && !IsWindowEnabled(keys)) observations |= 16;
        bool lamps = GetMenuItemCount(bar) == 8;
        for (int i=0; i<3; ++i)
            lamps &= GetMenuItemID(bar,i) == UINT(0xefa0+i) && GetMenuItemID(bar,i+4) == UINT(0xefe0+i);
        if (lamps) observations |= 32;
        if (lamps && !(GetMenuState(bar,4,MF_BYPOSITION) & MFS_DISABLED)) observations |= 64;
        SetPropW(root, L"Test.Mdi.FirstNc", HANDLE(observations));
    }
    return DefSubclassProc(root,msg,w,l);
}
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const AdapterContextV1 *c) {
    auto probe = Entry("MacdowsTitleLayoutProbeV1");
    return probe ? probe(c) : ERROR_NOT_SUPPORTED;
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const AdapterContextV1 *c) {
    auto attach = Entry("MacdowsTitleLayoutAttachV1");
    if (!attach || IsWindowVisible(c->window) || !SetWindowSubclass(c->window, First, 1, 0))
        return ERROR_NOT_SUPPORTED;
    Inspect(c->window,false);
    auto result = attach(c);
    if (result) RemoveWindowSubclass(c->window, First, 1);
    return result;
}
