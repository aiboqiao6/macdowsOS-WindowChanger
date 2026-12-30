// Standalone Common Controls 6 sample for InstalledWindowProbe --framework-tree.
// On an isolated desktop only. Never invokes a diagnostic, installer or elevated application.
#include <windows.h>
#include <commctrl.h>
#include <ole2.h>
#include <string_view>
#include <cstdio>

struct Session {
    TASKDIALOGCONFIG page{};
    HWND first{};
    bool navigated{};
    FILE *log{};
};

static HRESULT CALLBACK Observe(HWND hwnd, UINT notification, WPARAM, LPARAM, LONG_PTR data) {
    auto& sample = *reinterpret_cast<Session*>(data);
    if (notification != TDN_CREATED && notification != TDN_NAVIGATED)
        return S_OK;
    const bool initial = notification == TDN_CREATED;
    if (initial) sample.first = hwnd;
    TITLEBARINFOEX info{sizeof(info)};
    SendMessageW(hwnd, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&info));
    const auto style = GetWindowLongW(hwnd, GWL_STYLE);
    const auto menu = GetSystemMenu(hwnd, FALSE);
    const bool close = menu && GetMenuState(menu, SC_CLOSE, MF_BYCOMMAND) != UINT(-1) &&
        !(info.rgstate[5] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE));
    const bool caption = (style & WS_CAPTION) == WS_CAPTION;
    const bool same = sample.first == hwnd;
    std::fprintf(sample.log, "phase=%s sameWindow=%d caption=%d close=%d systemMenu=%d children:",
        initial ? "created" : "navigated", same, caption, close, !!menu);
    for (auto child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        char cls[128]{};
        GetClassNameA(child, cls, sizeof(cls));
        std::fprintf(sample.log, " %s", cls);
    }
    std::fputc('\n', sample.log);
    std::fflush(sample.log);
    if (initial)
        PostMessageW(hwnd, TDM_NAVIGATE_PAGE, 0, reinterpret_cast<LPARAM>(&sample.page));
    else
        sample.navigated = same && caption && close;
    return S_OK;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    wchar_t desktop[160]{};
    DWORD bytes{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof(desktop), &bytes) ||
        !std::wstring_view(desktop).starts_with(L"WindowChanger-StartupTest-")) return 2;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 3;
    Session sample;
    if (_wfopen_s(&sample.log, L"task-dialog-events.log", L"wx")) return 4;
    auto &page = sample.page;
    page.cbSize = sizeof(page);
    page.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_USE_COMMAND_LINKS | TDF_EXPANDED_BY_DEFAULT;
    page.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    page.pszWindowTitle = L"Task dialog";
    page.pszMainInstruction = L"Choose an action";
    page.pszExpandedInformation = L"Details inside the original content panel";
    TASKDIALOG_BUTTON action{101, L"Sample command\nContent only"};
    page.cButtons = 1;
    page.pButtons = &action;
    page.pfCallback = Observe;
    page.lpCallbackData = reinterpret_cast<LONG_PTR>(&sample);
    TASKDIALOGCONFIG first = page;
    first.pszMainInstruction = L"Initial page";
    first.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
    first.cButtons = 0;
    first.pButtons = nullptr;
    first.pszExpandedInformation = nullptr;
    int choice{};
    auto hr = TaskDialogIndirect(&first, &choice, nullptr, nullptr);
    std::fprintf(sample.log, "result=%08lx cancelled=%d navigated=%d\n", hr, choice == IDCANCEL, sample.navigated);
    std::fclose(sample.log);
    CoUninitialize();
    return SUCCEEDED(hr) && sample.navigated && choice == IDCANCEL ? 0 : 1;
}
