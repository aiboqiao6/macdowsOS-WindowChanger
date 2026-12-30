// Diagnostic-only callbacks for an explicitly owned private desktop.
#include <windows.h>
extern "C" __declspec(dllexport) LRESULT CALLBACK MacdowsRouteProbeCbt(int code,WPARAM wp,LPARAM lp){
    if(code==HCBT_CREATEWND)SetPropW(reinterpret_cast<HWND>(wp),L"WindowChanger.RouteProbe.Cbt",reinterpret_cast<HANDLE>(1));
    return CallNextHookEx(nullptr,code,wp,lp);
}
extern "C" __declspec(dllexport) void CALLBACK MacdowsRouteProbeWinEvent(HWINEVENTHOOK,DWORD event,HWND window,LONG object,LONG child,DWORD,DWORD){
    if(event==EVENT_OBJECT_CREATE&&window&&object==OBJID_WINDOW&&child==CHILDID_SELF)
        SetPropW(window,L"WindowChanger.RouteProbe.WinEvent",reinterpret_cast<HANDLE>(1));
}

BOOL WINAPI DllMain(HINSTANCE,DWORD,LPVOID){return TRUE;}
