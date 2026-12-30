// Local Node-API fixture. Only inspect BrowserWindows created by this test.
#include "../../adapter-api.h"
#include "../../win32-frame-role.h"
#include <string>
#include <sstream>
#include <cstring>
#include <cstdint>
namespace {
using Handle = void*;
using Callback = Handle(*)(Handle,Handle);
template<class F> F api(const char* name) {
    auto p = GetProcAddress(GetModuleHandleW(nullptr),name);
    if (!p) std::terminate();
    return reinterpret_cast<F>(p);
}
Handle reply(Handle env, const std::string& s) {
    Handle v{};
    api<int(*)(Handle,const char*,size_t,Handle*)>("napi_create_string_utf8")(env,s.c_str(),s.size(),&v);
    return v;
}
std::string describe(HWND w) {
    char name[120]{};
    GetClassNameA(w,name,sizeof(name));
    std::ostringstream out;
    out << name << ':' << std::hex << DWORD(GetWindowLongW(w,GWL_STYLE)) << '/' << DWORD(GetWindowLongW(w,GWL_EXSTYLE))
        << '/' << GetClassLongW(w,GCL_STYLE) << '/' << (GetClassLongPtrW(w,GCLP_HMODULE)==ULONG_PTR(GetModuleHandleW(nullptr)))
        << '/' << (GetWindowThreadProcessId(w,nullptr)==GetCurrentThreadId());
    return out.str();
}
std::string exercise(HWND h, int op) {
    using namespace styler;
    static const auto host=CreateWindowExW(0,L"STATIC",L"Fixture",0,0,0,0,0,HWND_MESSAGE,nullptr,
                                         GetModuleHandleW(nullptr),nullptr);
    static const auto lib=[]{
        HMODULE module{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&exercise),&module);
        wchar_t path[32768]{};
        GetModuleFileNameW(module,path,32768);
        auto file=std::wstring(path);
        file.resize(file.find_last_of(L"/\\")+1);
        return LoadLibraryW((file+L"frame-menu.dll").c_str());
    }();
    auto probe=reinterpret_cast<AdapterProbeV1>(GetProcAddress(lib,"MacdowsTitleLayoutProbeV1"));
    auto attach=reinterpret_cast<AdapterAttachV1>(GetProcAddress(lib,"MacdowsTitleLayoutAttachV1"));
    if (!host || !probe || !attach) return "missing fixture";
    AdapterContextV1 c;
    c.owner=host;
    c.window=h;
    c.adapterId=301;
    if (op==1 || op==2) {
        if (GetPropW(h,OwnerProperty) || GetPropW(h,RequestProperty)) return "occupied";
        wchar_t name[96]{};
        GetClassNameW(h,name,ARRAYSIZE(name));
        bool match=native_frame::ElectronSystemFrame(h,name);
        if(op==1 && !IsWindowVisible(h)) SetPropW(h,PendingShowProperty,host);
        SetPropW(h,RequestProperty,host);
        SetPropW(h,AdapterProperty,HANDLE(301));
        auto res=probe(&c);
        if(!res) res=attach(&c);
        RemovePropW(h,RequestProperty);
        RemovePropW(h,PendingShowProperty);
        if(res) RemovePropW(h,AdapterProperty);
        return std::to_string(match)+"/"+std::to_string(res);
    }
    if (op==3) return SendMessageW(h,DetachMessage(),WPARAM(host),0)==Acknowledged ? "restored" : "failed";
    if (op==5) {
        if (!(GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_TOOLWINDOW)) return "not tool";
        for (UINT id : {0xefa1u,0xefa2u}) {
            const auto state=GetMenuState(GetMenu(h),id,MF_BYCOMMAND);
            if (state==UINT(-1) || !(state&MFS_DISABLED)) return "missing or enabled";
        }
        return "inert";
    }
    if (op>=10 && op<=12) {
        const UINT id=0xefa0+op-10;
        SendMessageW(h,WM_ENTERMENULOOP,0,0);
        SendMessageW(h,WM_INITMENU,WPARAM(GetMenu(h)),0);
        SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(id,MF_MOUSESELECT),LPARAM(GetMenu(h)));
        SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
        SendMessageW(h,WM_EXITMENULOOP,0,0);
        SendMessageW(h,WM_COMMAND,id,0);
    }
    if (op==4) {
        SetWindowLongW(h,GWL_STYLE,GetWindowLongW(h,GWL_STYLE)|WS_CAPTION);
        SendMessageW(h,WM_THEMECHANGED,0,0);
        SendMessageW(h,WM_SETTINGCHANGE,SPI_SETNONCLIENTMETRICS,0);
        SetWindowPos(h,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    }
    std::ostringstream state;
    state << (GetPropW(h,OwnerProperty)==host) << (GetPropW(h,InlineProperty)==HANDLE(301))
          << !!(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME);
    for(int i=0;i<GetMenuItemCount(GetMenu(h));++i)
        state << '-' << std::hex << GetMenuItemID(GetMenu(h),i);
    return state.str();
}
Handle inspect(Handle env,Handle info) {
    Handle args[2]{};
    size_t n=2, length{};
    void* data{};
    auto read=api<int(*)(Handle,Handle,size_t*,Handle*,Handle*,void**)>("napi_get_cb_info");
    auto buffer=api<int(*)(Handle,Handle,void**,size_t*)>("napi_get_buffer_info");
    if (read(env,info,&n,args,nullptr,nullptr) || !n ||
        buffer(env,args[0],&data,&length) || length!=sizeof(HWND)) return reply(env,"invalid");
    HWND h{};
    memcpy(&h,data,sizeof(h));
    if (GetWindowThreadProcessId(h,nullptr)!=GetCurrentThreadId() || GetAncestor(h,GA_ROOT)!=h)
        return reply(env,"foreign");
    if (n==2) {
        int32_t op{};
        auto number=api<int(*)(Handle,Handle,int32_t*)>("napi_get_value_int32");
        if (number(env,args[1],&op)) return reply(env,"bad mode");
        return reply(env,exercise(h,op));
    }
    std::ostringstream log;
    log << describe(h) << " menu=" << GetMenuItemCount(GetMenu(h));
    RECT bounds{};
    GetWindowRect(h,&bounds);
    WINDOWPOS position{h,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER|SWP_FRAMECHANGED};
    NCCALCSIZE_PARAMS layout{{bounds,bounds,bounds}, &position};
    auto system=layout;
    SendMessageW(h,WM_NCCALCSIZE,TRUE,LPARAM(&layout));
    DefWindowProcW(h,WM_NCCALCSIZE,TRUE,LPARAM(&system));
    log << " system=" << EqualRect(layout.rgrc,system.rgrc) << " frame=" << !EqualRect(&bounds,system.rgrc);
    for(auto child=GetWindow(h,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))
        log << " " << describe(child);
    return reply(env,log.str());
}
}
extern "C" __declspec(dllexport) Handle napi_register_module_v1(Handle env,Handle) {
    Handle fn{};
    auto make=api<int(*)(Handle,const char*,size_t,Callback,void*,Handle*)>("napi_create_function");
    return make(env,"inspect",7,inspect,nullptr,&fn) ? nullptr : fn;
}
