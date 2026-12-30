#include <windows.h>
extern "C" __declspec(dllexport) void CALLBACK MacdowsStartupHook(
    HWINEVENTHOOK hook, DWORD event, HWND window, LONG object, LONG child, DWORD thread, DWORD time) {
    const auto calls = reinterpret_cast<UINT_PTR>(GetPropW(window, L"WindowChanger.BridgeTest.Calls"));
    SetPropW(window, L"WindowChanger.BridgeTest.Calls", reinterpret_cast<HANDLE>(calls + 1));
    SetPropW(window, L"WindowChanger.BridgeTest.Time", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(time)));
    if (auto reenter = reinterpret_cast<WINEVENTPROC>(GetPropW(window, L"WindowChanger.BridgeTest.Reenter")))
        reenter(hook, event, window, object, child, thread, time);
}
