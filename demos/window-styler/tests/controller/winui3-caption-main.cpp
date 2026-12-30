// Run the callback from a DLL, just like the WinUI adapter. The in-context
// WinEvent contract requires the callback to live in a module.
extern "C" __declspec(dllimport) int RunCaptionChildTests();
int wmain() { return RunCaptionChildTests(); }
