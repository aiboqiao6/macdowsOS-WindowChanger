// Exercise a local JDK 8 AppletViewer on the test desktop. No changes to
// the Java runtime, its menus, or the application's window procedures.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <string>

namespace {
HWND mainFrame{}, tagFrame{};
UINT_PTR timer{};
bool requested{}, closed{};
FILE* logFile{};

bool Key(HWND h, WPARAM key) {
    return PostMessageW(h, WM_KEYDOWN, key, 0) != FALSE;
}
bool MenuKeys(HWND h, bool tag) {
    GUITHREADINFO state{sizeof(state)};
    auto bar = GetMenu(h);
    if (!GetGUIThreadInfo(GetWindowThreadProcessId(h, nullptr), &state) || state.hwndActive != h ||
        GetMenuItemID(bar, 0) != 0xefa0 || GetMenuItemCount(bar) != (tag ? 5 : 4)) return false;
    if (tag) {
        // JDK 8 sun.applet.AppletViewer builds six actions, a separator,
        // then Tag. Only use the known menu shape in this test.
        auto applet = GetSubMenu(bar, 4);
        if (GetMenuItemCount(applet) != 18 || !(GetMenuState(applet, 6, MF_BYPOSITION) & MF_SEPARATOR) ||
            GetMenuItemID(applet, 7) == UINT(-1) || !(GetMenuState(applet, 9, MF_BYPOSITION) & MFS_DISABLED))
            return false;
    }
    if (!PostMessageW(h, WM_SYSCOMMAND, SC_KEYMENU, 0) || !Key(h, VK_HOME)) return false;
    if (tag) {
        for (int i=0; i<4; ++i) if (!Key(h, VK_RIGHT)) return false;
        if (!Key(h, VK_DOWN) || !Key(h, VK_HOME)) return false;
        for (int i=0; i<6; ++i) if (!Key(h, VK_DOWN)) return false;
    }
    return Key(h, VK_RETURN) && Key(h, VK_ESCAPE);
}
void CALLBACK Invoke(HWND, UINT, UINT_PTR id, DWORD) {
    KillTimer(nullptr, id);
    timer = 0;
    auto h = tagFrame ? tagFrame : mainFrame;
    auto bar = GetMenu(h);
    const bool sent = MenuKeys(h, !tagFrame);
    fprintf(logFile, "%s posted=%d count=%d popup=%d\n", tagFrame ? "red" : "tag", sent,
            GetMenuItemCount(bar), GetMenuItemCount(GetSubMenu(bar,4)));
    fflush(logFile);
    if (tagFrame) requested = sent;
}
void CALLBACK WindowEvent(HWINEVENTHOOK, DWORD event, HWND h, LONG object, LONG child, DWORD, DWORD) {
    if (!h || object != OBJID_WINDOW || child != CHILDID_SELF) return;
    if (event == EVENT_OBJECT_DESTROY) {
        if (h == tagFrame && requested && !closed) {
            closed = IsWindowVisible(mainFrame) && IsWindowEnabled(mainFrame) &&
                     GetSubMenu(GetMenu(mainFrame),4);
            fprintf(logFile, "tag-destroyed main-ready=%d\n", closed);
            fflush(logFile);
        }
        return;
    }
    if (event != EVENT_OBJECT_SHOW || timer || tagFrame) return;
    wchar_t cls[64]{}, name[128]{};
    if (!GetClassNameW(h, cls, 64) || wcscmp(cls, L"SunAwtFrame") ||
        !GetWindowTextW(h, name, 128)) return;
    if (!mainFrame && wcsstr(name, L"LocalPanel.class")) mainFrame = h;
    else if (mainFrame && h != mainFrame && !wcscmp(name, L"Applet HTML Tag")) tagFrame = h;
    else return;
    // Keep the secondary window alive through the probe's layout snapshot.
    timer = SetTimer(nullptr, 0, tagFrame ? 2600 : 480, Invoke);
}
}

int wmain(int argc, wchar_t** argv) {
    wchar_t name[128]{};
    DWORD bytes{};
    if (argc != 3 || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME,
        name, sizeof(name), &bytes) || !std::wstring_view(name).starts_with(L"WindowChanger-StartupTest-")) return 2;
    const std::wstring work = argv[2];
    if (_wfopen_s(&logFile, (work + L"\\input.log").c_str(), L"w")) return 3;
    const std::wstring exe = std::wstring(argv[1]) + L"\\bin\\appletviewer.exe";
    auto command = L"\"" + exe + L"\" \"-J-Duser.home=" + work +
                   L"\" -J-Duser.language=en \"" + work + L"\\index.html\"";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION viewer{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW,
                        nullptr, work.c_str(), &startup, &viewer)) return 4;
    auto hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_SHOW, nullptr, WindowEvent,
                                viewer.dwProcessId, 0, WINEVENT_OUTOFCONTEXT);
    if (!hook || ResumeThread(viewer.hThread) == DWORD(-1)) {
        TerminateProcess(viewer.hProcess, 5);
        return 5;
    }
    CloseHandle(viewer.hThread);
    while (MsgWaitForMultipleObjects(1, &viewer.hProcess, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0+1) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    UnhookWinEvent(hook);
    CloseHandle(viewer.hProcess);
    fclose(logFile);
    return closed ? 0 : 6;
}
