#include "../../controller-settings.h"
#include "../../protocol.h"
#include "../../startup-hook.h"
#include "../../dwm-presentation.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <taskschd.h>
#include <wrl/client.h>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <functional>
#include <atomic>
#include <thread>

namespace {
void Pump(DWORD ms) {
    auto end = GetTickCount64() + ms;
    do {
        MSG m{};
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(15);
    } while (GetTickCount64() < end);
}
bool Until(const std::function<bool()> &fn, DWORD timeout = 10000) {
    auto end = GetTickCount64() + timeout;
    do {
        if (fn())
            return true;
        Pump(50);
    } while (GetTickCount64() < end);
    return fn();
}
LRESULT Send(HWND w, UINT m, WPARAM wp = 0, LPARAM lp = 0) {
    DWORD_PTR result{};
    return SendMessageTimeoutW(w, m, wp, lp, SMTO_ABORTIFHUNG | SMTO_BLOCK, 4000, &result)
               ? static_cast<LRESULT>(result)
               : -1;
}
UINT Metrics() {
    return RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
}
bool SaveOwnedWindow(HWND window, const std::filesystem::path &path) {
    RECT rect{};
    if (!GetClientRect(window, &rect))
        return false;
    int width = rect.right - rect.left, height = rect.bottom - rect.top;
    if (width < 1 || width > 2048 || height < 1 || height > 1536)
        return false;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    auto dc = CreateCompatibleDC(nullptr);
    void *bits{};
    auto bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    auto old = bitmap ? SelectObject(dc, bitmap) : nullptr;
    bool ok = old && PrintWindow(window, dc, PW_CLIENTONLY);
    if (ok) {
        GdiFlush();
        BITMAPFILEHEADER file{};
        file.bfType = 0x4d42;
        file.bfOffBits = sizeof(file) + sizeof(info.bmiHeader);
        auto size = static_cast<DWORD>(width * height * 4);
        file.bfSize = file.bfOffBits + size;
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char *>(&file), sizeof(file));
        out.write(reinterpret_cast<const char *>(&info.bmiHeader), sizeof(info.bmiHeader));
        out.write(static_cast<const char *>(bits), size);
        ok = out.good();
    }
    if (old)
        SelectObject(dc, old);
    if (bitmap)
        DeleteObject(bitmap);
    if (dc)
        DeleteDC(dc);
    return ok;
}
struct Process {
    PROCESS_INFORMATION info{};
    bool Start(const std::wstring &exe, const std::wstring &args, int show = SW_SHOWNORMAL) {
        STARTUPINFOW startup{sizeof(startup)};
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = static_cast<WORD>(show);
        auto command = L"\"" + exe + L"\" " + args;
        return CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
                              &info) != FALSE;
    }
    bool Done() const {
        return info.hProcess && WaitForSingleObject(info.hProcess, 0) == WAIT_OBJECT_0;
    }
    void Close() {
        if (info.hThread)
            CloseHandle(info.hThread);
        if (info.hProcess)
            CloseHandle(info.hProcess);
        info = {};
    }
    ~Process() {
        Close();
    }
};
std::vector<HWND> OwnedWindows(DWORD pid, const wchar_t *property) {
    struct Find {
        DWORD pid;
        const wchar_t *property;
        std::vector<HWND> result;
    } find{pid, property, {}};
    EnumWindows(
        [](HWND window, LPARAM data) -> BOOL {
            auto &f = *reinterpret_cast<Find *>(data);
            DWORD pid{};
            GetWindowThreadProcessId(window, &pid);
            if (pid == f.pid && (f.property ? GetPropW(window, f.property) != nullptr
                                            : (GetAncestor(window, GA_ROOT) == window &&
                                               (GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION))))
                f.result.push_back(window);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&find));
    return find.result;
}
HWND Controller(DWORD pid) {
    auto found = OwnedWindows(pid, L"Macdows.WindowChanger.Primary.v3");
    return found.empty() ? nullptr : found.front();
}
bool Attached(HWND window) {
    return GetPropW(window, styler::OwnerProperty) != nullptr;
}
void Exit(Process &process) {
    if (!process.info.hProcess || process.Done())
        return;
    if (auto window = Controller(process.info.dwProcessId))
        Send(window, Metrics(), 9);
    if (!Until([&] { return process.Done(); }, 4000)) {
        // This is only a process created by this test, never a user app.
        TerminateProcess(process.info.hProcess, 0x54455354);
        WaitForSingleObject(process.info.hProcess, 3000);
    }
}
struct RevealEvents {
    HWND target{};
    unsigned uncloak{}, otherDiscovery{};
} revealEvents;

void CALLBACK ObserveReveal(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (window != revealEvents.target || object != OBJID_WINDOW || child != CHILDID_SELF)
        return;
    if (event == EVENT_OBJECT_UNCLOAKED)
        ++revealEvents.uncloak;
    else if (event == EVENT_OBJECT_SHOW || event == EVENT_SYSTEM_FOREGROUND || event == EVENT_SYSTEM_MINIMIZEEND)
        ++revealEvents.otherDiscovery;
}

bool SetCloak(HWND window, BOOL cloak) {
    DWORD observed{};
    return SUCCEEDED(DwmSetWindowAttribute(window, DWMWA_CLOAK, &cloak, sizeof(cloak))) &&
           SUCCEEDED(DwmFlush()) && IsWindowVisible(window) &&
           SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &observed, sizeof(observed))) &&
           observed == (cloak ? DWORD(DWM_CLOAKED_APP) : 0u);
}

// This same thread owns the target windows. Allow nested sent messages
// while querying the controller so it can finish the layout handshake.
LRESULT AskController(HWND owner, UINT msg, WPARAM wp, LPARAM lp = 0) {
    DWORD_PTR result{};
    return SendMessageTimeoutW(owner, msg, wp, lp, SMTO_ABORTIFHUNG, 4000, &result)
               ? static_cast<LRESULT>(result) : -1;
}

int StartupPauseFixture(const std::wstring &exe, bool desktopMode = false) {
    wchar_t desktop[128]{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME,
                                   desktop, sizeof(desktop), nullptr) ||
        !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix))
        return ERROR_INVALID_PARAMETER;
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const auto pid = GetCurrentProcessId();
    const styler::settings::Scope scope{L"pause-" + std::to_wstring(pid) + L"-" + std::to_wstring(GetTickCount64())};
    Process controller;
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *name) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
        return ok;
    };
    HWND owner{};
    const auto target = desktopMode ? styler::StartupDesktopTarget : pid;
    const auto mode = desktopMode ? L"--desktop-startup" : L"--verify-startup --scope-pid " + std::to_wstring(pid);
    if (check(controller.Start(exe, L"--background --paused " + mode + L" --test-mode " + scope.testId) &&
              Until([&] { return (owner = Controller(controller.info.dwProcessId)) != nullptr; }, 4000),
              "start paused in the private fixture scope")) {
        auto metric = [&](WPARAM id) { return AskController(owner, Metrics(), id); };
        auto paused = [&] {
            return metric(6) == 0 && metric(18) == 0 && metric(22) == 0 &&
                   !GetPropW(owner, styler::StartupTargetProperty);
        };
        check(paused(), "paused startup installs neither discovery nor pre-show subscriptions");
        AskController(owner, WM_COMMAND, 108);
        check(metric(6) == 1 && metric(18) == 1 && metric(22) == 1 && metric(25) == 0 &&
              reinterpret_cast<UINT_PTR>(GetPropW(owner, styler::StartupTargetProperty)) == target,
              desktopMode ? "enable isolated desktop creation" : "enable pre-show handling for only the fixture process");
        WNDCLASSW wc{};
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpfnWndProc = DefWindowProcW;
        wc.lpszClassName = L"WindowChanger.PauseStartupFixture";
        auto create = [&] {
            return CreateWindowExW(0, wc.lpszClassName, L"Native surface", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                   100, 100, 520, 270, nullptr, nullptr, wc.hInstance, nullptr);
        };
        auto first = RegisterClassW(&wc) ? create() : nullptr;
        const auto host = first ? static_cast<HWND>(GetPropW(first, styler::OwnerProperty)) : nullptr;
        const auto lease = first ? GetPropW(first, styler::OwnerLeaseProperty) : nullptr;
        check(host && lease && GetMenu(first) &&
              GetPropW(first, styler::SynchronousStartupProperty) == host &&
              GetPropW(host, styler::StartupHookProperty(EVENT_OBJECT_CREATE)) &&
              (!!GetPropW(host, styler::StartupHookProperty(EVENT_OBJECT_NAMECHANGE)) == !desktopMode),
              "visible-at-creation row is ready with only the selected startup policies");
        if (desktopMode) {
            auto late = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW,
                                        100, 100, 520, 270, nullptr, nullptr, wc.hInstance, nullptr);
            if (check(late && !IsWindowVisible(late), "create hidden untitled frame")) {
                auto awaitingShow = [&](HWND w) {
                    return AskController(owner, Metrics(), 26, reinterpret_cast<LPARAM>(w)) == 1;
                };
                check(Until([&] {return awaitingShow(late);}, 2000) &&
                      !AskController(owner,Metrics(),21,reinterpret_cast<LPARAM>(late)),
                      "hidden candidate awaits only its first show, not caption changes");
                SetWindowTextW(late, L"Deferred title");
                ShowWindow(late, SW_SHOWNOACTIVATE);
                const auto ticket = GetPropW(late, styler::OwnerLeaseProperty);
                check(ticket && GetPropW(late, styler::OwnerProperty) == host && GetMenu(late),
                      "late title ready on return from nonactivating show");
                for (int i=0; i<8; ++i) SetWindowTextW(late, i%2 ? L"Changed" : L"Original");
                Pump(100);
                check(ticket && GetPropW(late, styler::OwnerLeaseProperty) == ticket &&
                      !GetPropW(host, styler::StartupHookProperty(EVENT_OBJECT_NAMECHANGE)),
                      "repeated renames retain one lease without desktop name subscription");
                check(Until([&] {return !awaitingShow(late) && metric(27) == 2;},2000),
                      "first show consumes the wait and records both leases");
                const auto delivered = metric(28), attempts = metric(11), creations = metric(29);
                for (int i=0;i<5;++i) {
                    ShowWindow(late, SW_HIDE);
                    SetWindowTextW(late,i%2 ? L"Changed" : L"Original");
                    ShowWindow(late, SW_SHOWNOACTIVATE);
                }
                Pump(180);
                std::cout << "new-creates=" << metric(29)-creations << "; new-transitions=" << metric(28)-delivered
                          << "; new-attempts=" << metric(11)-attempts << "; lease-stable="
                          << (ticket==GetPropW(late,styler::OwnerLeaseProperty)) << std::endl;
                check(metric(28)==delivered && metric(11)==attempts && ticket &&
                      GetPropW(late,styler::OwnerLeaseProperty)==ticket && GetMenu(late),
                      "repeated show, hide and rename produce no desktop discovery messages");
                DestroyWindow(late);
                Pump(120);
                check(metric(28)==delivered, "no desktop destroy subscription");
                AskController(owner, WM_COMMAND, 102);
                check(Until([&]{return metric(27)==1;},1500), "explicit refresh retires destroyed caption");
                auto unused = CreateWindowExW(0,wc.lpszClassName,L"",WS_OVERLAPPEDWINDOW,
                    100,100,520,270,nullptr,nullptr,wc.hInstance,nullptr);
                check(unused && Until([&]{return awaitingShow(unused);},1500),
                      "first-show wait registered on a never-shown caption");
                DestroyWindow(unused);
                auto replacement = CreateWindowExW(0,wc.lpszClassName,L"",WS_OVERLAPPEDWINDOW,
                    100,100,520,270,nullptr,nullptr,wc.hInstance,nullptr);
                check(replacement && Until([&]{return awaitingShow(replacement) && !awaitingShow(unused);},1500),
                      "next creation retires a destroyed hidden candidate");
                DestroyWindow(replacement);
            }
        }
        Pump(150);
        AskController(owner, WM_COMMAND, 108);
        check(paused() && IsWindow(host) &&
              !GetPropW(host, styler::StartupHookProperty(EVENT_OBJECT_CREATE)) &&
              !GetPropW(host, styler::StartupHookProperty(EVENT_OBJECT_NAMECHANGE)),
              "pausing revokes all selected startup policies while the previous row remains owned");
        auto second = create();
        AskController(owner, WM_COMMAND, 102);
        Pump(150);
        check(second && !Attached(second) && !GetMenu(second) && !GetPropW(second, styler::PendingShowProperty) &&
              paused() && lease && GetPropW(first, styler::OwnerLeaseProperty) == lease,
              "manual refresh during pause leaves new captions native and existing rows intact");
        AskController(owner, WM_COMMAND, 108);
        check(Until([&] { return Attached(second) && metric(13) == 1; }, 4000) &&
              metric(11) == 1 && metric(22) == 1 && lease && GetPropW(first, styler::OwnerLeaseProperty) == lease,
              "re-enable restores startup delivery and reconciles only the missed caption");
        PostMessageW(owner, Metrics(), 9, 0);
        check(Until([&] { return controller.Done(); }, 4500) && !Attached(first) && !Attached(second) &&
              !GetMenu(first) && !GetMenu(second), "shutdown restores both original captions");
        if (second) DestroyWindow(second);
        if (first) DestroyWindow(first);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
    }
    Exit(controller);
    check(SUCCEEDED(styler::settings::RemoveTestSettings(scope)), "remove only the scoped preferences");
    if (SUCCEEDED(initialized)) CoUninitialize();
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}

unsigned NativeLampCount(HWND h) {
    // The non-interactive title occupies one additional menu slot.
    const auto menu=GetMenu(h);
    unsigned count{};
    for (int i=0; i<GetMenuItemCount(menu); ++i) {
        MENUITEMINFOW item{sizeof(item), MIIM_BITMAP|MIIM_FTYPE};
        if (GetMenuItemInfoW(menu,i,TRUE,&item) && item.hbmpItem && (item.fType&MFT_OWNERDRAW))
            ++count;
    }
    return count;
}

// A surface with standard frame flags can still own the entire client area.
// Preserve its painting and clean up pending, never-shown requests.
int HiddenNegative(const std::wstring &exe) {
    wchar_t desktop[128]{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME,
                                   desktop, sizeof desktop, nullptr) ||
        !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix))
        return ERROR_INVALID_PARAMETER;
    const auto initialized = CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    const styler::settings::Scope scope{L"negative-"+std::to_wstring(GetCurrentProcessId())};
    unsigned checks{},failures{};
    auto check=[&](bool ok,const char *name) {
        ++checks;
        failures+=!ok;
        std::cout<<(ok?"PASS ":"FAIL ")<<name<<std::endl;
        return ok;
    };
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.style=CS_HREDRAW|CS_VREDRAW;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hbrBackground=GetSysColorBrush(COLOR_WINDOW);
    wc.lpszClassName=L"WindowChanger.ExtendedClient";
    wc.lpfnWndProc=[](HWND h,UINT m,WPARAM w,LPARAM l)->LRESULT {
        if (m==WM_NCCALCSIZE) return 0;
        if (m==WM_PAINT && IsWindowVisible(h)) {
            PAINTSTRUCT paint{};
            auto dc=BeginPaint(h,&paint);
            if (dc) {
                FillRect(dc,&paint.rcPaint,GetSysColorBrush(COLOR_WINDOW));
                SetPropW(h,L"Test.Painted",HANDLE(1));
                if (GetMenu(h) || Attached(h) || (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)!=WS_CAPTION)
                    SetPropW(h,L"Test.Mixed",HANDLE(1));
            }
            EndPaint(h,&paint);
            return 0;
        }
        return DefWindowProcW(h,m,w,l);
    };
    if (!RegisterClassW(&wc)) return 2;
    auto create=[&](DWORD ex=0){
        return CreateWindowExW(ex,wc.lpszClassName,L"Original client",WS_OVERLAPPEDWINDOW,
                               100,100,510,320,nullptr,nullptr,wc.hInstance,nullptr);
    };
    auto clear=[](HWND h){
        return IsWindow(h) && !Attached(h) && !GetMenu(h) && !GetPropW(h,styler::RequestProperty) &&
               !GetPropW(h,styler::PendingShowProperty) && !GetPropW(h,styler::OwnerLeaseProperty);
    };
    auto existing=create(),paused=create(WS_EX_LAYOUTRTL),helper=create(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW);
    check(existing && paused && helper,"hidden client frames and auxiliary tool");
    Process controller;
    HWND owner{},fresh{},closing{};
    if (check(controller.Start(exe,L"--background --desktop-startup --test-mode "+scope.testId) &&
              Until([&]{return (owner=Controller(controller.info.dwProcessId))!=nullptr;},4000),
              "start private controller")) {
        auto waiting=[](HWND h){return GetPropW(h,styler::PendingShowProperty)!=nullptr;};
        check(Until([&]{return waiting(existing) && waiting(paused);},3500),
              "unready frames reserved without changing the client");
        check(clear(helper) && !IsWindowVisible(helper),"skip the hidden nonactivating helper");
        auto present=[&](HWND h) {
            check(SetWindowPos(h,nullptr,0,0,0,0,SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOMOVE|
                  SWP_NOSIZE|SWP_NOZORDER|SWP_NOSENDCHANGING)!=FALSE,"quiet presentation");
            UpdateWindow(h);
            check(Until([&]{return GetPropW(h,L"Test.Painted") && clear(h);},2000) &&
                  !GetPropW(h,L"Test.Mixed"),"first paint preserved on declined handoff");
            RemovePropW(h,L"Test.Painted");
            SendMessageW(h,WM_THEMECHANGED,0,0);
            RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_FRAME|RDW_ERASE);
            check(GetPropW(h,L"Test.Painted") && !GetPropW(h,L"Test.Mixed") &&
                  (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"host owns subsequent paint and style");
        };
        present(existing);
        fresh=create(WS_EX_LAYOUTRTL);
        check(waiting(fresh),"fresh mirrored client awaiting first show");
        present(fresh);
        PostMessageW(owner,WM_COMMAND,108,0);
        check(Until([&]{return clear(paused) && !AskController(owner,Metrics(),6);},3500) &&
              !IsWindowVisible(paused),"pause releases a hidden request");
        present(paused);
        closing=create();
        check(clear(closing),"no reservation while paused");
        PostMessageW(owner,WM_COMMAND,108,0);
        check(Until([&]{return waiting(closing);},3500),"resume discovers a never-shown frame");
        PostMessageW(owner,Metrics(),9,0);
        check(Until([&]{return controller.Done();},4500) && clear(closing) && !IsWindowVisible(closing),
              "exit releases the last hidden request without showing it");
    }
    Exit(controller);
    for(auto h:{existing,paused,helper,fresh,closing}) if (h) DestroyWindow(h);
    UnregisterClassW(wc.lpszClassName,wc.hInstance);
    check(SUCCEEDED(styler::settings::RemoveTestSettings(scope)),"remove test scope");
    if(SUCCEEDED(initialized)) CoUninitialize();
    std::cout<<"checks="<<checks<<"; failures="<<failures<<std::endl;
    return failures ? 1 : 0;
}

// Existing windows have already missed CREATE. Capture their first visible
// paint, not just the eventual lease after the message pump drains.
int HiddenDesktop(const std::wstring &exe) {
    wchar_t desktop[128]{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME,
                                   desktop, sizeof desktop, nullptr) ||
        !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix))
        return ERROR_INVALID_PARAMETER;
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const styler::settings::Scope scope{L"hidden-" + std::to_wstring(GetCurrentProcessId())};
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *name) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
        return ok;
    };
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.lpfnWndProc = [](HWND h,UINT m,WPARAM w,LPARAM l) -> LRESULT {
        if ((m == WM_NCPAINT || m == WM_PAINT) && IsWindowVisible(h) && !(GetWindowLongW(h,GWL_STYLE)&WS_CHILD)) {
            // Reflow can paint synchronously before the lease is published.
            // Test what can be drawn, then check the committed lease separately.
            const auto key = m == WM_NCPAINT ? L"Test.FirstFrame" : L"Test.FirstPaint";
            if (!GetPropW(h,key)) {
                const auto style = GetWindowLongW(h,GWL_STYLE);
                const bool retired = (style & WS_CAPTION) != WS_CAPTION;
                const auto count = NativeLampCount(h);
                const auto expected=1u+!!(style&WS_MINIMIZEBOX)+!!(style&WS_MAXIMIZEBOX);
                SetPropW(h,key,reinterpret_cast<HANDLE>(UINT_PTR(count==expected && retired ? 1 : 2)));
                if (!retired || count!=expected)
                    std::cout<<"paint "<<m<<" count="<<count<<" expected="<<expected<<" retired="<<retired<<std::endl;
            }
        }
        return DefWindowProcW(h,m,w,l);
    };
    wc.lpszClassName = L"WindowChanger.HiddenDesktop";
    if (!RegisterClassW(&wc)) return 2;
    auto make = [&](DWORD ex, HWND parent, DWORD style) {
        return CreateWindowExW(ex,wc.lpszClassName,L"Deferred surface",style,100,100,520,270,
                               parent,nullptr,wc.hInstance,nullptr);
    };
    auto main = make(0,nullptr,WS_OVERLAPPEDWINDOW);
    auto mirror = make(WS_EX_LAYOUTRTL,nullptr,WS_OVERLAPPEDWINDOW);
    auto quiet = make(0,nullptr,WS_OVERLAPPEDWINDOW);
    auto clipped = make(0,nullptr,WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN);
    auto resumed = make(0,nullptr,WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE);
    check(clipped && resumed && !GetMenu(resumed) && IsWindowVisible(resumed), "unmanaged visible redraw frame");
    wc.style |= CS_OWNDC;
    wc.lpszClassName = L"Tao Thread Event Target";
    RegisterClassW(&wc);
    auto routing = CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,
        wc.lpszClassName,L"",WS_POPUP|WS_VISIBLE,0,0,1,1,nullptr,nullptr,wc.hInstance,nullptr);
    wc.lpszClassName = L"WRY_WEBVIEW";
    RegisterClassW(&wc);
    wc.lpszClassName = L"Tauri Window";
    RegisterClassW(&wc);
    auto tao = [&](HWND parent,DWORD style) {
        auto h=make(0,parent,style|WS_CLIPSIBLINGS);
        check(h && CreateWindowExW(0,L"WRY_WEBVIEW",L"",WS_CHILD|WS_VISIBLE,0,0,150,150,
                                   h,nullptr,wc.hInstance,nullptr), "create hidden view");
        return h;
    };
    auto document = tao(nullptr,WS_OVERLAPPEDWINDOW);
    Process controller;
    HWND owner{},leaf{},tool{};
    if (check(controller.Start(exe,L"--background --desktop-startup --test-mode "+scope.testId) &&
              Until([&]{return (owner=Controller(controller.info.dwProcessId))!=nullptr;},4000),
              "start controller with existing hidden windows")) {
        auto metric=[&](WPARAM id) {return AskController(owner,Metrics(),id);};
        check(Until([&]{return metric(22)==1 && metric(6)==1;},3000),"startup ready");
        check(Until([&]{return Attached(main) && Attached(mirror) && Attached(document) && Attached(quiet);},3000),
              "initial native frames complete before any show call");
        check(Until([&]{return Attached(clipped) && !IsWindowVisible(clipped) && Attached(resumed) &&
                               NativeLampCount(resumed)==3;},3000),
              "controller reconciles empty clipped frames before show and after launch");
        auto verify=[&](HWND h, const char *kind){
            UpdateWindow(h);
            auto ready=Until([&]{return Attached(h) && GetMenu(h);},1000);
            std::cout<<kind<<" painted="<<UINT_PTR(GetPropW(h,L"Test.FirstPaint"))
                     <<" attached="<<ready<<" inline="<<UINT_PTR(GetPropW(h,styler::InlineProperty))<<std::endl;
            check(ready && GetPropW(h,L"Test.FirstPaint")==HANDLE(1),kind);
        };
        const auto attempts=metric(23);
        AskController(owner,WM_COMMAND,102);
        check(attempts>0 && metric(23)==attempts,"manual refresh does not repeat hidden preparation");
        check(!IsWindowVisible(main) && !IsWindowVisible(mirror) && !IsWindowVisible(document),
              "discovery preserves hidden state");
        ShowWindow(main,SW_SHOWNOACTIVATE);
        verify(main,"existing normal show");
        ShowWindow(clipped,SW_SHOWNOACTIVATE);
        verify(clipped,"clipped redraw first paint");
        auto content=CreateWindowW(L"EDIT",L"Document",WS_CHILD|WS_VISIBLE,0,0,160,40,clipped,
                                   nullptr,wc.hInstance,nullptr);
        SendMessageW(clipped,WM_THEMECHANGED,0,0);
        check(content && GetParent(content)==clipped && GetWindowTextLengthW(content)==8 &&
              NativeLampCount(clipped)==3 && Attached(clipped),"late content keeps the original caption lease");
        constexpr UINT flags=SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOZORDER|SWP_SHOWWINDOW;
        SetWindowPos(mirror,nullptr,0,0,0,0,flags);
        verify(mirror,"existing mirrored SetWindowPos");
        SetWindowPos(quiet,nullptr,0,0,0,0,flags|SWP_NOSENDCHANGING);
        verify(quiet,"show without WM_WINDOWPOSCHANGING");
        check(GetPropW(quiet,L"Test.FirstFrame")==HANDLE(1) && !GetPropW(quiet,styler::PendingShowProperty),
              "replacement menu before original frame paint and pending request consumed");
        SetWindowPos(document,nullptr,0,0,0,0,flags|SWP_NOSENDCHANGING);
        verify(document,"existing native webview");
        for (auto ex : {0L, WS_EX_LAYOUTRTL}) {
            auto fresh = CreateWindowExW(ex,L"WindowChanger.HiddenDesktop",L"New",WS_OVERLAPPEDWINDOW,
                                         100,100,520,270,nullptr,nullptr,wc.hInstance,nullptr);
            SetWindowPos(fresh,nullptr,0,0,0,0,flags|SWP_NOSENDCHANGING);
            verify(fresh,"fresh hidden creation without WM_WINDOWPOSCHANGING");
            check(GetPropW(fresh,L"Test.FirstFrame")==HANDLE(1) && !GetPropW(fresh,styler::PendingShowProperty),
                  "first nonclient paint has only the replacement group");
            if (fresh) DestroyWindow(fresh);
        }
        const auto lease=GetPropW(document,styler::OwnerLeaseProperty);
        AskController(owner,WM_COMMAND,108);
        check(!metric(6) && !metric(22),"pause before owned creation");
        tool=tao(document,WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX);
        leaf=tao(tool,WS_CAPTION|WS_SYSMENU);
        AskController(owner,WM_COMMAND,108);
        check(Until([&]{return metric(22)==1 && metric(6)==1;},3000),"resume before show");
        check(Until([&]{return Attached(tool) && Attached(leaf);},3000),
              "owned views prepared before batch presentation");
        check(!IsWindowVisible(tool) && !IsWindowVisible(leaf) && lease &&
              lease==GetPropW(document,styler::OwnerLeaseProperty),"resume preserves parent and hidden children");
        auto batch=BeginDeferWindowPos(2);
        if (batch) batch=DeferWindowPos(batch,tool,nullptr,0,0,0,0,flags);
        if (batch) batch=DeferWindowPos(batch,leaf,nullptr,0,0,0,0,flags);
        check(batch && EndDeferWindowPos(batch),"present two owned views in one batch");
        verify(tool,"resumed two-key tool");
        verify(leaf,"resumed nested one-key view");
        const auto leafLease=GetPropW(leaf,styler::OwnerLeaseProperty);
        ShowWindow(leaf,SW_HIDE);
        SetWindowPos(leaf,nullptr,0,0,0,0,flags|SWP_NOSENDCHANGING);
        check(IsWindowVisible(leaf) && leafLease && leafLease==GetPropW(leaf,styler::OwnerLeaseProperty),
              "nested view survives hidden re-show without positioning notification");
        check(GetWindow(leaf,GW_OWNER)==tool && GetWindow(tool,GW_OWNER)==document &&
              NativeLampCount(document)==3 && NativeLampCount(tool)==2 && NativeLampCount(leaf)==1,
              "retain owned chain and native command counts");
        PostMessageW(owner,Metrics(),9,0);
        check(Until([&]{return controller.Done();},4500),"controller exits");
    }
    Exit(controller);
    for (auto h:{leaf,tool,document,quiet,mirror,main,clipped,resumed}) if (h) {
        check(!Attached(h) && !GetMenu(h),"original frame restored");
        DestroyWindow(h);
    }
    DestroyWindow(routing);
    for (auto name:{L"Tauri Window",L"WRY_WEBVIEW",L"Tao Thread Event Target",L"WindowChanger.HiddenDesktop"})
        UnregisterClassW(name,wc.hInstance);
    check(SUCCEEDED(styler::settings::RemoveTestSettings(scope)),"remove test scope");
    if (SUCCEEDED(initialized)) CoUninitialize();
    std::cout<<"checks="<<checks<<"; failures="<<failures<<std::endl;
    return failures ? 1 : 0;
}

int MinimizedDesktop(const std::wstring &exe) {
    wchar_t desktop[128]{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME,
                                   desktop, sizeof desktop, nullptr) ||
        !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix))
        return ERROR_INVALID_PARAMETER;
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const styler::settings::Scope scope{L"minimized-" + std::to_wstring(GetCurrentProcessId())};
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *name) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
        return ok;
    };
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"WindowChanger.MinimizedDesktop";
    if (!RegisterClassW(&wc)) return 2;
    auto make = [&](DWORD ex, HWND parent, DWORD style) {
        auto h = CreateWindowExW(ex, wc.lpszClassName, L"Existing title", style, 140,90,570,330,
                                 parent, nullptr, wc.hInstance, nullptr);
        if (h) ShowWindow(h, SW_SHOWMINNOACTIVE);
        return h;
    };
    auto main = make(0,nullptr,WS_OVERLAPPEDWINDOW);
    auto mirror = make(WS_EX_LAYOUTRTL,nullptr,WS_OVERLAPPEDWINDOW);
    wc.style |= CS_OWNDC;
    wc.lpszClassName = L"Tao Thread Event Target";
    RegisterClassW(&wc);
    auto routing = CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,
        wc.lpszClassName,L"",WS_POPUP|WS_VISIBLE,0,0,1,1,nullptr,nullptr,wc.hInstance,nullptr);
    wc.lpszClassName = L"WRY_WEBVIEW";
    RegisterClassW(&wc);
    wc.lpfnWndProc = [](HWND h,UINT m,WPARAM w,LPARAM l) -> LRESULT {
        if (m == WM_NCCALCSIZE && GetPropW(h,L"Test.ClientFrame")) return 0;
        return DefWindowProcW(h,m,w,l);
    };
    wc.lpszClassName = L"Tauri Window";
    RegisterClassW(&wc);
    auto document = make(0,nullptr,WS_OVERLAPPEDWINDOW|WS_CLIPSIBLINGS);
    auto child = [&](HWND frame) {
        return CreateWindowExW(0,L"WRY_WEBVIEW",L"",WS_CHILD|WS_VISIBLE,0,0,150,150,
                               frame,nullptr,wc.hInstance,nullptr);
    };
    auto view = child(document);
    auto switching = make(0,nullptr,WS_OVERLAPPEDWINDOW|WS_CLIPSIBLINGS);
    auto content = child(switching);
    auto tool = make(0,document,WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPSIBLINGS);
    auto pane = child(tool);
    auto nested = make(0,tool,WS_CAPTION|WS_SYSMENU|WS_CLIPSIBLINGS);
    auto leaf = child(nested);
    auto unsupported = make(0,nullptr,WS_OVERLAPPEDWINDOW|WS_CLIPSIBLINGS);
    Pump(110);
    HWND frames[]{main,mirror,document,tool,nested};
    const char *roles[]{"system","rtl","wry","owned","nested"};
    WINDOWPLACEMENT saved[5]{};
    HANDLE leases[5]{};
    check(view && pane && leaf && GetWindow(tool,GW_OWNER)==document && GetWindow(nested,GW_OWNER)==tool,
          "native root, owned and nested framework layouts");
    for (int i=0;i<5;++i) {
        saved[i].length = sizeof(WINDOWPLACEMENT);
        check(frames[i] && IsIconic(frames[i]) && !Attached(frames[i]) && GetWindowPlacement(frames[i], &saved[i]),
              "original minimized placement recorded");
    }
    const auto active = GetForegroundWindow();
    HWND owner{};
    Process controller;
    if (check(controller.Start(exe,L"--background --desktop-startup --test-mode "+scope.testId) &&
              Until([&]{return (owner=Controller(controller.info.dwProcessId))!=nullptr;},4000),
              "start controller after minimization")) {
        auto metric=[&](WPARAM id) {return AskController(owner,Metrics(),id);};
        Until([&]{return metric(11)>=7;},3500);
        Pump(200);
        for (int i=0;i<5;++i) {
            const auto h=frames[i];
            leases[i]=GetPropW(h,styler::OwnerLeaseProperty);
            WINDOWPLACEMENT now{sizeof(WINDOWPLACEMENT)};
            std::cout<<roles[i]<<" iconic="<<IsIconic(h)<<" attached="<<Attached(h)
                     <<" inline="<<reinterpret_cast<UINT_PTR>(GetPropW(h,styler::InlineProperty))
                     <<" native="<<reinterpret_cast<UINT_PTR>(GetPropW(h,styler::chrome::OriginalTitleProperty))
                     <<" menu="<<!!GetMenu(h)<<std::endl;
            check(IsIconic(h) && GetWindowPlacement(h,&now) && now.showCmd==saved[i].showCmd &&
                  EqualRect(&now.rcNormalPosition,&saved[i].rcNormalPosition),
                  "no show, move or resize during takeover");
            check(leases[i] && Attached(h) && GetMenu(h) && GetPropW(h,styler::InlineProperty),
                  "lamp row installed while minimized");
        }
        check(GetForegroundWindow()==active && !Attached(unsupported) && !GetMenu(unsupported),
              "foreground unchanged and incomplete framework left native");
        const auto attempts=metric(11);
        AskController(owner,WM_COMMAND,102); Pump(200);
        check(attempts==metric(11),"manual refresh does not repeat a minimized attempt");
        for(int i=0;i<5;++i) {
            auto h=frames[i];
            ShowWindow(h,SW_SHOWNOACTIVATE);
            Pump(65);
            check(!IsIconic(h) && leases[i] && GetPropW(h,styler::OwnerLeaseProperty)==leases[i] &&
                 GetMenu(h) && SendMessageW(h,styler::DiagnosticMessage(),WPARAM(styler::Metric::InlineWidth),0)>0,
                 "restore keeps the same lamp row and lease");
        }
        check(GetParent(view)==document && GetParent(pane)==tool && GetParent(leaf)==nested,
              "framework child topology preserved");
        const auto originalLease=GetPropW(switching,styler::OwnerLeaseProperty);
        check(content && originalLease && GetMenu(switching) && IsIconic(switching) &&
              SetPropW(switching,L"Test.ClientFrame",HANDLE(1)), "change title owner while minimized");
        ShowWindow(switching,SW_SHOWNOACTIVATE);
        check(!IsIconic(switching) && !GetMenu(switching) && GetParent(content)==switching &&
              GetPropW(switching,styler::chrome::OriginalTitleProperty) &&
              GetPropW(switching,styler::OwnerLeaseProperty)==originalLease,
              "first restore yields to client frame synchronously");
        RemovePropW(switching,L"Test.ClientFrame");
        SetWindowPos(switching,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        check(GetMenu(switching) && GetPropW(switching,styler::InlineProperty) &&
              GetPropW(switching,styler::OwnerLeaseProperty)==originalLease,
              "next frame pass recovers the lamp row without rediscovery");
        auto added=child(unsupported);
        ShowWindow(unsupported,SW_SHOWNOACTIVATE);
        check(added && Until([&]{return Attached(unsupported) && GetMenu(unsupported);},3000) &&
              metric(11)==attempts+1,"incomplete layout retries only on first restore");
        ShowWindow(mirror,SW_SHOWMINNOACTIVE);
        Pump(80);
        // Keep the fixture's UI thread pumping while the controller
        // synchronously returns each title, including owned windows.
        PostMessageW(owner,Metrics(),9,0);
        check(Until([&]{return controller.Done();},4500) &&
              !Attached(switching) && !GetMenu(switching) && !Attached(unsupported) &&
              !GetMenu(unsupported), "graceful exit returns both changing layouts");
    }
    Exit(controller);
    for(auto h:frames) check(!Attached(h) && !GetMenu(h) &&
        (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"exit returns original frame");
    check(IsIconic(mirror),"exit preserves minimized state");
    for(auto h:{unsupported,switching,nested,tool,document,routing,mirror,main}) if(h) DestroyWindow(h);
    for(auto name:{L"Tauri Window",L"WRY_WEBVIEW",L"Tao Thread Event Target",L"WindowChanger.MinimizedDesktop"})
        UnregisterClassW(name,wc.hInstance);
    styler::settings::RemoveTestSettings(scope);
    if (SUCCEEDED(initialized)) CoUninitialize();
    std::cout<<"checks="<<checks<<"; failures="<<failures<<std::endl;
    return failures ? 1 : 0;
}

int RevealFixture(const std::wstring &exe) {
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *name) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
        return ok;
    };

    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"WindowChanger.ControllerRevealFixture";
    if (!RegisterClassW(&wc)) return 2;
    auto create = [&](int top) {
        const auto window = CreateWindowExW(0, wc.lpszClassName, L"Background native caption",
            WS_OVERLAPPEDWINDOW, 100, top, 520, 270, nullptr, nullptr, instance, nullptr);
        if (window) ShowWindow(window, SW_SHOWNOACTIVATE);
        return window;
    };
    const auto target = create(100), control = create(405);
    RECT outer{}, client{};
    POINT clientOrigin{};
    const auto dpi = GetDpiForWindow(target);
    const bool original = target && control && dpi && GetWindowRect(target, &outer) &&
        GetClientRect(target, &client) && ClientToScreen(target, &clientOrigin);
    const LONG oldX = outer.right - (clientOrigin.x - outer.left) - MulDiv(20, dpi, 96);
    const LONG oldY = (clientOrigin.y + outer.top + (clientOrigin.x - outer.left)) / 2;
    const auto hit = [&](LONG x, LONG y) {
        return SendMessageW(target, WM_NCHITTEST, 0, MAKELPARAM(x, y));
    };
    bool setup = check(original && hit(oldX, oldY) == HTCLOSE, "record the original right-side close button");
    if (setup)
        setup = check(SetCloak(target, TRUE) && SetCloak(control, TRUE),
                      "keep WS_VISIBLE on both native windows while DWM cloaks them");
    const auto pid = GetCurrentProcessId();
    revealEvents.target = target;
    const HWINEVENTHOOK observers[]{
        SetWinEventHook(EVENT_OBJECT_UNCLOAKED, EVENT_OBJECT_UNCLOAKED, nullptr, ObserveReveal, pid, 0, WINEVENT_OUTOFCONTEXT),
        SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, ObserveReveal, pid, 0, WINEVENT_OUTOFCONTEXT),
        SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MINIMIZEEND, nullptr, ObserveReveal, pid, 0, WINEVENT_OUTOFCONTEXT),
    };
    if (setup)
        setup = check(observers[0] && observers[1] && observers[2], "observe real uncloak and competing discovery events");
    const styler::settings::Scope scope{L"reveal-" + std::to_wstring(pid) + L"-" + std::to_wstring(GetTickCount64())};
    Process controller;
    HWND owner{};
    if (setup)
        setup = check(controller.Start(exe, L"--background --scope-pid " + std::to_wstring(pid) +
                                           L" --test-mode " + scope.testId) &&
                      Until([&] { return (owner = Controller(controller.info.dwProcessId)) != nullptr; }, 4000),
                      "start automatic management for only the fixture process");
    auto ask = [&](UINT msg, WPARAM wp, LPARAM lp = 0) { return AskController(owner, msg, wp, lp); };
    if (setup) {
        ask(WM_COMMAND, 102); // Complete an initial discovery while both windows are still cloaked.
        check(ask(Metrics(), 6) == 1 && ask(Metrics(), 11) == 0 &&
              !Attached(target) && !Attached(control), "initial discovery skips both cloaked windows");
        Pump(150);
        check(ask(Metrics(), 18) == 2,
              "one lifecycle hook and one shared uncloak hook for two same-thread windows");
        revealEvents = {target};
        const auto started = GetTickCount64();
        const bool revealed = SetCloak(target, FALSE);
        const bool styled = revealed && Until([&] {
            return Attached(target) &&
                   SendMessageW(target, styler::DiagnosticMessage(), WPARAM(styler::Metric::InlineWidth), 0) > 0;
        }, 4500);
        std::cout << "uncloak-events=" << revealEvents.uncloak
                  << "; other-discovery-events=" << revealEvents.otherDiscovery
                  << "; observation-ms=" << GetTickCount64() - started << std::endl;
        auto trace = [&] {
            std::cout << "callbacks=" << ask(Metrics(), 16) << "; events=" << ask(Metrics(), 17)
                      << "; attempts=" << ask(Metrics(), 11) << "; accepted=" << ask(Metrics(), 13)
                      << "; hooks=" << ask(Metrics(), 18) << std::endl;
        };
        trace();
        check(revealed && revealEvents.uncloak && !revealEvents.otherDiscovery,
              "uncloak the window without a show, focus or minimize-end event");
        if (check(styled, "automatically style the window revealed by DWM")) {
            const auto diagnostic = styler::DiagnosticMessage();
            auto measure = [&](styler::Metric metric) {
                return SendMessageW(target, diagnostic, WPARAM(metric), 0);
            };
            const auto bar = GetMenu(target);
            bool anchored = bar && measure(styler::Metric::InlineKind) == 23 &&
                            measure(styler::Metric::InlineOriginalButtonsVisible) == 0;
            RECT previous{};
            for (int i = 0; i < 3; ++i) {
                RECT slot{};
                anchored = anchored && GetMenuItemRect(target, bar, i, &slot) &&
                           (i ? slot.left == previous.right : slot.left == clientOrigin.x) &&
                           hit(slot.left + 1, slot.top + 1) == HTMENU;
                previous = slot;
            }
            check(anchored && hit(oldX, oldY) != HTCLOSE,
                  "three adjacent menu slots at the physical left replace the original close hit");
            const auto lease = GetPropW(target, styler::OwnerLeaseProperty);
            const auto transitions = revealEvents.uncloak;
            check(SetCloak(target, TRUE) && SetCloak(target, FALSE) &&
                  Until([&] { return revealEvents.uncloak > transitions; }, 1000),
                  "observe another uncloak on the already styled window");
            Pump(250);
            check(lease && GetPropW(target, styler::OwnerLeaseProperty) == lease && ask(Metrics(), 11) == 1,
                  "keep the same lease without a second attachment attempt");
        }
        DWORD controlCloak{};
        check(!Attached(control) && SUCCEEDED(DwmGetWindowAttribute(control, DWMWA_CLOAKED,
              &controlCloak, sizeof(controlCloak))) && controlCloak == DWM_CLOAKED_APP,
              "leave the other cloaked window alone");
        check(ask(Metrics(), 18) == 2, "retain the remaining sibling's uncloak hook");
        const auto lease = GetPropW(target, styler::OwnerLeaseProperty);
        ask(WM_COMMAND, 108);
        check(ask(Metrics(), 6) == 0 && ask(Metrics(), 18) == 0 &&
              ask(Metrics(), 22) == 0, "pause releases all discovery subscriptions");
        const auto callbacks = ask(Metrics(), 16);
        const auto messages = ask(Metrics(), 17);
        auto minimized = CreateWindowExW(0, wc.lpszClassName, L"Deferred restore",
            WS_OVERLAPPEDWINDOW, 100, 100, 430, 220, nullptr, nullptr, instance, nullptr);
        if (minimized) ShowWindow(minimized, SW_SHOWMINNOACTIVE);
        check(minimized && IsIconic(minimized) && SetCloak(control, FALSE), "create and reveal while paused");
        Pump(200);
        check(!Attached(control) && !Attached(minimized) && ask(Metrics(), 16) == callbacks &&
              ask(Metrics(), 17) == messages && ask(Metrics(), 11) == 1 &&
              lease && GetPropW(target, styler::OwnerLeaseProperty) == lease,
              "pause retains the existing lease without receiving new events or attempts");
        ask(WM_COMMAND, 108);
        check(Until([&] { return Attached(control) && ask(Metrics(), 18) == 2; }, 4500) &&
              ask(Metrics(), 6) == 1 && ask(Metrics(), 11) == 2 &&
              !Attached(minimized) && GetPropW(target, styler::OwnerLeaseProperty) == lease,
              "resume reconciles the revealed sibling exactly once and defers the minimized window");
        if (minimized) ShowWindow(minimized, SW_SHOWNOACTIVATE);
        check(Until([&] { return Attached(minimized) && ask(Metrics(), 18) == 1; }, 4500) &&
              ask(Metrics(), 11) == 3, "restore in background consumes the last deferred hook");
        trace();
        if (minimized) DestroyWindow(minimized);

        auto unnamed = [&] {
            return CreateWindowExW(0, wc.lpszClassName, L"", WS_POPUP | WS_THICKFRAME,
                                   80, 80, 410, 220, nullptr, nullptr, instance, nullptr);
        };
        auto first = unnamed(), second = unnamed();
        auto waiting = [&](HWND w) { return ask(Metrics(), 21, reinterpret_cast<LPARAM>(w)) == 1; };
        check(Until([&] { return waiting(first) && waiting(second); }, 2000) &&
              ask(Metrics(), 18) == 2, "unnamed hidden siblings share one title subscription");
        if (first) DestroyWindow(first);
        check(Until([&] { return !waiting(first); }, 2000) && waiting(second) &&
              ask(Metrics(), 18) == 2, "destruction retires only one title wait");
        if (second) {
            SetWindowLongPtrW(second, GWL_STYLE, WS_OVERLAPPEDWINDOW);
            SetWindowPos(second, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            SetWindowTextW(second, L"Title now ready");
        }
        const auto host = GetPropW(target, styler::OwnerProperty);
        check(host && Until([&] {
            return (GetPropW(second, styler::OwnerProperty) == host ||
                    GetPropW(second, styler::PendingShowProperty) == host) && !waiting(second);
        }, 2000) && !IsWindowVisible(second) && ask(Metrics(), 18) == 1,
              "title arrival prepares the final sibling before first show and releases its hook");
        trace();
        if (second) {
            ShowWindow(second, SW_SHOWNOACTIVATE);
            const bool firstFrame = Attached(second) && GetMenu(second) &&
                SendMessageW(second, styler::DiagnosticMessage(), WPARAM(styler::Metric::InlineWidth), 0) > 0;
            Pump(150);
            check(firstFrame && !GetPropW(second, styler::PendingShowProperty) &&
                  ask(Metrics(), 11) == 4, "first show commits the prepared row without repeating discovery");
            DestroyWindow(second);
        }
    }
    Exit(controller);
    RECT restored{};
    check(GetClientRect(target, &restored) && EqualRect(&client, &restored) &&
          !Attached(target) && hit(oldX, oldY) == HTCLOSE,
          "restore the original client size and right-side command on exit");
    for (const auto observer : observers)
        if (observer) UnhookWinEvent(observer);
    if (target) DestroyWindow(target);
    if (control) DestroyWindow(control);
    UnregisterClassW(wc.lpszClassName, instance);
    check(SUCCEEDED(styler::settings::RemoveTestSettings(scope)), "remove only the scoped fixture settings");
    if (SUCCEEDED(initialized)) CoUninitialize();
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}

int OuterFixture(const std::wstring &exe) {
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    unsigned failures{};
    auto check = [&](bool ok, const char *name) {
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
        return ok;
    };
    const auto pid = GetCurrentProcessId();
    const styler::settings::Scope scope{L"snapshot-" + std::to_wstring(pid) + L"-" + std::to_wstring(GetTickCount64())};
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"WindowChanger.OuterFixture";
    if (!RegisterClassW(&wc)) return 2;
    auto create = [&](const wchar_t *name, DWORD flags, int top) {
        auto w = CreateWindowExW(WS_EX_LAYERED, wc.lpszClassName, name, WS_POPUP | flags,
                                 100, top, 540, 240, nullptr, nullptr, wc.hInstance, nullptr);
        if (w) ShowWindow(w, SW_SHOWNOACTIVATE);
        return w;
    };
    HWND target = create(L"External fixture", WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX, 90);
    HWND negative = create(L"No commands", 0, 400);
    Process controller;
    HWND owner{};
    auto count = [&](const wchar_t *title, bool visible = true) {
        unsigned n{};
        HWND w{};
        while ((w = FindWindowExW(nullptr, w, L"Macdows.WindowStyler.OuterTitle.v1", title))) {
            DWORD process{};
            GetWindowThreadProcessId(w, &process);
            if (process == controller.info.dwProcessId && (!visible || IsWindowVisible(w))) ++n;
        }
        return n;
    };
    if (check(target && negative && controller.Start(exe, L"--background --scope-pid " + std::to_wstring(pid) +
                      L" --test-mode " + scope.testId) &&
              Until([&] { return (owner = Controller(controller.info.dwProcessId)) != nullptr; }, 5000),
              "isolated outer controller") &&
        check(Until([&] { return count(L"External fixture") == 1; }, 6000), "controller fallback")) {
        check(!Attached(target) && !Attached(negative) && !count(L"No commands", false), "no duplicate or commandless frame");
        SetWindowTextW(target, L"Renamed fixture");
        check(Until([&] { return count(L"Renamed fixture") == 1; }, 2500), "follow title");
        ShowWindow(target, SW_HIDE);
        check(Until([&] { return !count(nullptr); }, 2500), "hide with target");
        ShowWindow(target, SW_SHOWNOACTIVATE);
        check(Until([&] { return count(L"Renamed fixture") == 1; }, 2500), "show with target");
        PostMessageW(owner, WM_COMMAND, 102, 0);
        Pump(400);
        check(count(nullptr, false) == 1 && !Attached(target), "snapshot remains unique");
        PostMessageW(owner, WM_COMMAND, 105, 0);
        check(Until([&] { return !count(nullptr, false); }, 4000), "pause removes frame");
        PostMessageW(owner, WM_COMMAND, 108, 0);
        check(Until([&] { return count(L"Renamed fixture") == 1; }, 5000), "resume adds frame");
    }
    Exit(controller);
    check(!count(nullptr, false) && IsWindow(target) && !Attached(target), "exit leaves target intact");
    if (target) DestroyWindow(target);
    if (negative) DestroyWindow(negative);
    check(SUCCEEDED(styler::settings::RemoveTestSettings(scope)), "remove test settings");
    if (SUCCEEDED(initialized)) CoUninitialize();
    return failures ? 1 : 0;
}

// Present after startup, without the linked DWM client, foreground activation or a rescan.
int FirstShowFixture(const std::wstring &exe) {
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    unsigned failures{};
    auto check = [&](bool ok, const char *name) {
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
        return ok;
    };
    const auto pid = GetCurrentProcessId();
    const styler::settings::Scope scope{L"snapshot-show-" + std::to_wstring(pid) + L"-" + std::to_wstring(GetTickCount64())};
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"WindowChanger.FirstShow";
    if (!RegisterClassW(&wc)) return 2;
    Process controller;
    HWND owner{};
    auto metric = [&](WPARAM key) { return AskController(owner, Metrics(), key); };
    auto create = [&](DWORD style, int width, DWORD ex = 0) {
        return CreateWindowExW(ex, wc.lpszClassName, L"Unlinked fixture", style, 60, 80, width, 270,
                               nullptr, nullptr, wc.hInstance, nullptr);
    };
    HWND first = create(WS_OVERLAPPEDWINDOW, 540);
    if (check(first && controller.Start(exe, L"--background --scope-pid " + std::to_wstring(pid) +
                                        L" --test-mode " + scope.testId) &&
              Until([&] { return (owner = Controller(controller.info.dwProcessId)) && metric(6) == 1; }, 4500),
              "isolated automatic controller")) {
        Pump(320);
        const auto active = GetForegroundWindow();
        check(!Attached(first) && !GetMenu(first) && !metric(11), "hidden window untouched at startup");
        const auto started = GetTickCount64();
        ShowWindow(first, SW_SHOWNOACTIVATE);
        const auto ready = [](HWND w) { return Attached(w) && GetMenu(w) && !styler::IsOriginalTitlePending(w); };
        const bool shown = Until([&] { return ready(first); }, 2300);
        std::cout << "first-show ms=" << GetTickCount64() - started << " attempts=" << metric(11) << std::endl;
        check(shown && metric(11) == 1 && GetForegroundWindow() == active, "first SHOW installs row with no input");
        const auto lease = GetPropW(first, styler::OwnerLeaseProperty);
        const auto menu = GetMenu(first);
        for (int i = 0; i < 8; ++i)
            NotifyWinEvent(EVENT_OBJECT_SHOW, first, OBJID_WINDOW, CHILDID_SELF);
        styler::presentation::Publish(first, true, owner);
        HWND transient = create(WS_OVERLAPPEDWINDOW, 540);
        ShowWindow(transient, SW_SHOWNOACTIVATE);
        DestroyWindow(transient);
        HWND passive = create(WS_POPUP, 340, WS_EX_NOACTIVATE | WS_EX_TRANSPARENT);
        ShowWindow(passive, SW_SHOWNOACTIVATE);
        Pump(350);
        const auto attempts = metric(11);
        // CREATE can be delivered before or after ShowWindow. Destruction
        // can interrupt either path. Minimized frames may only race preflight.
        auto rejectedAttempt = [&](HWND target, LRESULT index, bool hiddenOnly) {
            const auto source = AskController(owner, Metrics(), 42, index);
            const auto attempted = reinterpret_cast<HWND>(AskController(owner, Metrics(), 40, index));
            const auto accepted = AskController(owner, Metrics(), 47, index);
            std::cout << "interrupted request " << index << " source=" << source
                      << " target-match=" << (attempted == target) << " accepted=" << accepted << std::endl;
            return attempted == target && (source == 1 || (!hiddenOnly && source == 0)) && accepted == 0;
        };
        check(lease && GetPropW(first, styler::OwnerLeaseProperty) == lease && GetMenu(first) == menu &&
              !Attached(passive) && metric(13) == 1 &&
              (attempts == 1 || (attempts == 2 && rejectedAttempt(transient, 2, false))),
              "coalesced hints, no lease for passive or destroyed surfaces");
        HWND delayed = create(WS_POPUP, 0);
        ShowWindow(delayed, SW_SHOWNOACTIVATE);
        Pump(260);
        check(!Attached(delayed) && metric(18) == 6, "only the empty surface awaits layout");
        SetWindowLongPtrW(delayed, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowPos(delayed, nullptr, 0, 0, 490, 260, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE | SWP_FRAMECHANGED);
        check(Until([&] { return ready(delayed); }, 3000) && metric(11) == attempts + 1 && metric(18) == 5, "late first layout without a second show");
        HWND label = create(WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX, 450, WS_EX_LAYERED);
        SetWindowTextW(label, L"");
        ShowWindow(label, SW_SHOWNOACTIVATE);
        check(Until([&] { return metric(18) == 6; }, 1800) && !Attached(label), "untitled fallback waits for its name");
        SetWindowTextW(label, L"First show late title");
        auto outer = [&] {
            DWORD process{};
            const auto w = FindWindowW(L"Macdows.WindowStyler.OuterTitle.v1", L"First show late title");
            return w && GetWindowThreadProcessId(w, &process) && process == controller.info.dwProcessId &&
                   IsWindowVisible(w);
        };
        check(Until(outer, 2600) && !Attached(label) && metric(18) == 5, "late title creates one outer frame");
        const auto beforeLate = metric(11);
        HWND late = create(WS_OVERLAPPEDWINDOW, 550);
        ShowWindow(late, SW_SHOWMINNOACTIVE);
        Pump(180);
        const auto beforeRestore = metric(11);
        check(IsIconic(late) && !Attached(late) &&
              (beforeRestore == beforeLate || (beforeRestore == beforeLate + 1 && rejectedAttempt(late, beforeRestore, true))),
              "new minimized document stays minimized");
        ShowWindow(late, SW_SHOWNOACTIVATE);
        check(Until([&] { return ready(late); }, 3000) && metric(11) == beforeRestore + 1 && metric(13) == 3, "restore without focus or refresh");
        check(GetForegroundWindow() == active, "foreground unchanged throughout discovery");
        AskController(owner, WM_COMMAND, 108);
        HWND paused = create(WS_OVERLAPPEDWINDOW, 520);
        ShowWindow(paused, SW_SHOWNOACTIVATE);
        Pump(320);
        check(!metric(6) && !Attached(paused) && !metric(18), "pause disarms automatic discovery");
        AskController(owner, WM_COMMAND, 108);
        check(Until([&] { return ready(paused); }, 3500) && metric(11) == beforeRestore + 2 && metric(13) == 4, "resume checks missed document once");
        HWND fixed = create(WS_CAPTION | WS_SYSMENU, 480);
        ShowWindow(fixed, SW_SHOWNOACTIVATE);
        check(Until([&] { return ready(fixed); }, 2200), "fixed close-only native row without manual refresh");
        const auto startedHidden = metric(23);
        const auto beforeEarly = GetForegroundWindow();
        HWND early = create(WS_OVERLAPPEDWINDOW, 510);
        check(Until([&] { return GetPropW(early, styler::PendingShowProperty) || Attached(early); }, 1800) &&
              metric(23) == startedHidden + 1 &&
              !IsWindowVisible(early) && GetForegroundWindow() == beforeEarly,
              "CREATE starts preflight without showing or activating a document");
        ShowWindow(early, SW_SHOWNOACTIVATE);
        check(Until([&] { return ready(early); }, 2500), "first presentation completes the created document");
        SetWindowLongPtrW(label, GWL_EXSTYLE, WS_EX_WINDOWEDGE);
        SetWindowLongPtrW(label, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowPos(label, nullptr, 0, 0, 0, 0, SWP_NOZORDER | SWP_NOMOVE | SWP_NOSIZE |
                     SWP_NOACTIVATE | SWP_FRAMECHANGED);
        auto content = CreateWindowW(L"STATIC", L"Late content", WS_VISIBLE | WS_CHILD, 0, 0, 100, 40,
                                     label, nullptr, wc.hInstance, nullptr);
        check(content && Until([&] { return ready(label) && !outer(); }, 3000),
              "direct child creation upgrades the outer frame to one native row");
        // The fixture owns all target HWNDs. Pump while the host delivers detach.
        PostMessageW(owner, Metrics(), 9, 0);
        check(Until([&] { return controller.Done(); }, 4000) && !outer(), "outer title gone after exit");
        for (auto w : {first, delayed, late, paused, passive, label, fixed, early}) {
            check(w && IsWindow(w) && !Attached(w) && !GetMenu(w), "original window restored");
            if (w) DestroyWindow(w);
        }
        first = nullptr;
    }
    Exit(controller);
    if (first) DestroyWindow(first);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    styler::settings::RemoveTestSettings(scope);
    if (SUCCEEDED(initialized)) CoUninitialize();
    return failures ? 1 : 0;
}

int SnapshotFixture(const std::wstring &exe) {
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    unsigned failures{};
    auto check = [&](bool ok, const char *name) {
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
        return ok;
    };
    const auto pid = GetCurrentProcessId();
    const styler::settings::Scope scope{L"snapshot-" + std::to_wstring(pid) + L"-" + std::to_wstring(GetTickCount64())};
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"WindowChanger.DwmSnapshotFrame";
    if (!RegisterClassW(&wc))
        return 2;
    auto create = [&](int top) {
        HWND frame = CreateWindowExW(0, wc.lpszClassName, L"Snapshot fixture", WS_OVERLAPPEDWINDOW,
                                     100, top, 520, 270, nullptr, nullptr, instance, nullptr);
        if (frame)
            ShowWindow(frame, SW_SHOWNOACTIVATE);
        return frame;
    };
    HWND target = create(50), other = create(365);
    Process controller;
    HWND owner{};
    if (check(target && other && SetCloak(target, TRUE) && SetCloak(other, TRUE), "stage cloaked frames") &&
        check(controller.Start(exe, L"--background --scope-pid " + std::to_wstring(pid) +
                                    L" --test-mode " + scope.testId) &&
              Until([&] { return (owner = Controller(controller.info.dwProcessId)) != nullptr; }, 4000),
              "isolated snapshot controller")) {
        auto metric = [&](WPARAM key) { return AskController(owner, Metrics(), key); };
        auto refresh = [&] { PostMessageW(owner, WM_COMMAND, 102, 0); };
        check(Until([&] { return metric(30) == 2; }, 2500) && metric(11) == 0 && metric(18) == 5,
              "snapshot remembers cloaked frames with five discovery events");
        check(SetCloak(target, FALSE), "reveal first layout");
        check(Until([&] { return Attached(target) && GetMenu(target); }, 4000) &&
                  !Attached(other) && metric(11) == 1 && metric(18) == 5,
              "uncloak picks up only the revealed frame without refresh");
        const auto menu = GetMenu(target);
        const auto lease = GetPropW(target, styler::OwnerProperty);
        refresh();
        Pump(220);
        check(menu && GetMenu(target) == menu && lease && GetPropW(target, styler::OwnerProperty) == lease &&
                  metric(11) == 1, "owned frame keeps its original lease and row");
        AskController(owner, WM_COMMAND, 108);
        check(metric(6) == 0 && SetCloak(other, FALSE), "pause before revealing the second frame");
        refresh();
        Pump(220);
        check(!Attached(other) && metric(11) == 1 && metric(18) == 0,
              "paused refresh does not modify the second frame");
        AskController(owner, WM_COMMAND, 108);
        check(Until([&] { return Attached(other) && GetMenu(other); }, 4000) &&
                  metric(11) == 2 && metric(18) == 5, "resume checks outstanding frames once");
        DestroyWindow(other);
        other = nullptr;
        check(metric(30) == 2, "destroy does not require a listener");
        refresh();
        check(Until([&] { return metric(30) == 1 && metric(27) == 1; }, 2000) &&
                  metric(11) == 2 && GetMenu(target) == menu && !IsWindowVisible(owner),
              "refresh retires stale records and stays in the tray");
        // A host can publish transient surfaces without ever publishing a
        // destroy. Keep one real frame alive throughout the pruning boundary.
        auto transient = [&] {
            HWND popup = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP | WS_VISIBLE,
                                         0, 0, 24, 24, nullptr, nullptr, instance, nullptr);
            if (popup)
                styler::presentation::Publish(popup, false, owner);
            return popup;
        };
        HWND batch[62]{};
        for (auto &popup : batch)
            popup = transient();
        check(Until([&] { return metric(30) == 63; }, 3000) && metric(11) == 2,
              "presentation hints record 62 borderless surfaces without adding title bars");
        for (auto popup : batch)
            if (popup)
                DestroyWindow(popup);
        check(metric(30) == 63, "no eager scan below the pruning threshold");
        auto last = transient();
        check(last && Until([&] { return metric(30) == 2; }, 3000) && metric(27) == 1 &&
                  metric(11) == 2 && metric(18) == 5 && GetMenu(target) == menu &&
                  GetPropW(target, styler::OwnerProperty) == lease && !Attached(last),
              "64th record prunes stale handles without a refresh or a new lease");
        if (last)
            DestroyWindow(last);

        // A tray document is hidden after minimization. It has an existing
        // layout, unlike the same toolkit's still-empty proxy.
        auto tao = wc;
        tao.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
        tao.lpszClassName = L"Tao Thread Event Target";
        RegisterClassW(&tao);
        const auto router = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            tao.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
        tao.lpszClassName = L"WRY_WEBVIEW";
        RegisterClassW(&tao);
        tao.lpszClassName = L"Tauri Window";
        RegisterClassW(&tao);
        auto minimizeToTray = [&] {
            auto h = CreateWindowExW(WS_EX_APPWINDOW, tao.lpszClassName, L"Tray document",
                WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS, 90, 100, 680, 380, nullptr, nullptr, instance, nullptr);
            if (h) {
                ShowWindow(h, SW_SHOWMINNOACTIVE);
                ShowWindow(h, SW_HIDE);
            }
            return h;
        };
        auto hidden = minimizeToTray(), empty = minimizeToTray();
        auto content = CreateWindowW(L"WRY_WEBVIEW", L"", WS_CHILD | WS_VISIBLE, 0, 0, 410, 260, hidden,
                                     nullptr, instance, nullptr);
        WINDOWPLACEMENT before{sizeof(WINDOWPLACEMENT)}, after{sizeof(WINDOWPLACEMENT)};
        const auto active = GetForegroundWindow();
        check(router && content && empty && IsIconic(hidden) && !IsWindowVisible(hidden) &&
              GetWindowPlacement(hidden, &before), "hidden minimized WebView document staged");
        refresh();
        check(Until([&] { return Attached(hidden) && GetMenu(hidden); }, 3200) && IsIconic(hidden) &&
              !IsWindowVisible(hidden) && GetForegroundWindow() == active && GetWindowPlacement(hidden, &after) &&
              EqualRect(&before.rcNormalPosition, &after.rcNormalPosition) && before.showCmd == after.showCmd,
              "snapshot prepares tray row without showing or moving it");
        auto hiddenLease = GetPropW(hidden, styler::OwnerLeaseProperty);
        refresh();
        Pump(200);
        check(hiddenLease && GetPropW(hidden, styler::OwnerLeaseProperty) == hiddenLease &&
              !Attached(empty) && !GetMenu(empty) && metric(18) == 5 && metric(11) == 3,
              "empty proxy skipped without extra subscriptions or duplicate work");
        if (hidden) ShowWindow(hidden, SW_SHOWNOACTIVATE);
        check(hidden && !IsIconic(hidden) && GetMenu(hidden) && GetParent(content) == hidden &&
              GetPropW(hidden, styler::OwnerLeaseProperty) == hiddenLease && GetForegroundWindow() == active,
              "first restore retains row, content, focus and lease");
        if (hidden) {
            ShowWindow(hidden, SW_SHOWMINNOACTIVE);
            ShowWindow(hidden, SW_HIDE);
        }
        // A separate tray thread stalls until after the next manual scan.
        // Keep the controller and the other documents pumping normally.
        std::atomic<HWND> blocked{};
        std::atomic<bool> resume{}, done{};
        std::thread worker([&] {
            auto route = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                L"Tao Thread Event Target", L"", WS_POPUP | WS_VISIBLE, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
            auto doc = minimizeToTray();
            auto view = doc ? CreateWindowW(L"WRY_WEBVIEW", L"", WS_CHILD | WS_VISIBLE, 0, 0, 410, 260, doc,
                                            nullptr, instance, nullptr) : nullptr;
            Pump(60);
            if (route && view) {
                blocked = doc;
                PostMessageW(doc, WM_NULL, 0, 0);
                while (!resume) Sleep(20);
                while (!done) Pump(20);
            }
            if (doc) DestroyWindow(doc);
            if (route) DestroyWindow(route);
        });
        const auto attempts = metric(23);
        const auto accepted = metric(24);
        const auto stalled = Until([&] { return blocked.load() && IsHungAppWindow(blocked.load()); }, 7500);
        if (check(stalled, "system identifies stalled tray thread")) {
            refresh();
            Pump(350);
            check(metric(23) == attempts && !Attached(blocked.load()) && metric(18) == 5,
                  "snapshot skips stalled document without waiting or adding a subscription");
        }
        resume = true;
        if (stalled && check(Until([&] { return !IsHungAppWindow(blocked.load()); }, 1200),
                             "tray thread responsive again")) {
            refresh();
            check(Until([&] { return Attached(blocked.load()) && metric(24) == accepted + 1; }, 2300) &&
                  metric(23) == attempts + 1 && metric(18) == 5 && !IsWindowVisible(blocked.load()) &&
                  IsIconic(blocked.load()), "explicit refresh prepares recovered tray document once");
        }
        PostMessageW(owner, Metrics(), 9, 0);
        check(Until([&] { return controller.Done(); }, 4000) && !Attached(target) && !GetMenu(target),
              "shutdown restores remaining native frame");
        check(hidden && !IsWindowVisible(hidden) && IsIconic(hidden) && !Attached(hidden) && !GetMenu(hidden) &&
              (GetWindowLongW(hidden, GWL_STYLE) & WS_CAPTION) == WS_CAPTION,
              "shutdown returns original hidden tray title");
        done = true;
        worker.join();
        for (auto h : {empty, hidden, router})
            if (h) DestroyWindow(h);
        for (auto name : {L"Tauri Window", L"WRY_WEBVIEW", L"Tao Thread Event Target"})
            UnregisterClassW(name, instance);
    }
    Exit(controller);
    if (target) DestroyWindow(target);
    if (other) DestroyWindow(other);
    UnregisterClassW(wc.lpszClassName, instance);
    styler::settings::RemoveTestSettings(scope);
    if (SUCCEEDED(initialized)) CoUninitialize();
    return failures ? 1 : 0;
}

} // namespace
int wmain(int argc, wchar_t **argv) {
    if (argc == 3 && !wcscmp(argv[1], L"--first-show"))
        return FirstShowFixture(std::filesystem::absolute(argv[2]).wstring());
    if (argc == 3 && !wcscmp(argv[1], L"--outer"))
        return OuterFixture(std::filesystem::absolute(argv[2]).wstring());
    if (argc == 3 && !wcscmp(argv[1], L"--snapshot"))
        return SnapshotFixture(std::filesystem::absolute(argv[2]).wstring());
    if (argc == 3 && !wcscmp(argv[1], L"--hidden-negative"))
        return HiddenNegative(std::filesystem::absolute(argv[2]).wstring());
    if (argc == 3 && !wcscmp(argv[1], L"--hidden-desktop"))
        return HiddenDesktop(std::filesystem::absolute(argv[2]).wstring());
    if (argc == 3 && !wcscmp(argv[1], L"--minimized-desktop"))
        return MinimizedDesktop(std::filesystem::absolute(argv[2]).wstring());
    if (argc == 3 && !wcscmp(argv[1], L"--desktop-creation"))
        return StartupPauseFixture(std::filesystem::absolute(argv[2]).wstring(),true);
    if (argc == 3 && !wcscmp(argv[1], L"--paused-startup"))
        return StartupPauseFixture(std::filesystem::absolute(argv[2]).wstring());
    if (argc == 3 && !wcscmp(argv[1], L"--uncloak"))
        return RevealFixture(std::filesystem::absolute(argv[2]).wstring());
    if (argc != 4)
        return ERROR_INVALID_PARAMETER;
    auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto exe = std::filesystem::absolute(argv[1]).wstring(), fixtureExe = std::filesystem::absolute(argv[2]).wstring();
    auto output = std::filesystem::absolute(argv[3]);
    std::filesystem::create_directories(output);
    auto initialForeground = GetForegroundWindow();
    styler::settings::Scope scope{L"ui-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                  std::to_wstring(GetTickCount64())};
    auto realAuto = styler::settings::LoadAutoManage({});
    auto realStartup = styler::settings::QueryStartup({}, exe);
    Process fixture, ui, second;
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *name) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
        return ok;
    };
    std::vector<HWND> targets;
    auto args = L"--test-mode " + scope.testId;
    bool setup =
        check(fixture.Start(fixtureExe, L"--pair --unseen"), "start only an owned pair of native fixture windows");
    if (setup)
        setup = check(Until([&] {
                          targets = OwnedWindows(fixture.info.dwProcessId, nullptr);
                          return targets.size() == 2;
                      }),
                      "owned native fixtures expose both HWNDs");
    if (setup) {
        check(!GetPropW(targets[0], styler::SampleProperty) && !GetPropW(targets[1], styler::SampleProperty),
              "unseen automatic targets have no special sample marker");
        wchar_t unknownClass[128]{};
        GetClassNameW(targets[0], unknownClass, 128);
        check(!wcsncmp(unknownClass, L"UnverifiedNative-", 17),
              "arbitrary never-tested window classes are selected by capability");
        args += L" --scope-pid " + std::to_wstring(fixture.info.dwProcessId);
        ShowWindow(targets[1], SW_MINIMIZE);
        Pump(200);
        setup = check(ui.Start(exe, args + L" --background"),
                      "start isolated background controller for only the owned fixture PID");
    }
    HWND window{};
    if (setup)
        setup = check(Until([&] {
                          window = Controller(ui.info.dwProcessId);
                          return window != nullptr;
                      }),
                      "controller publishes its primary HWND");
    if (setup) {
        check(!IsWindowVisible(window) && Send(window, Metrics(), 5) == 1,
              "background start has a real registered tray icon and no visible main window");
        check(Send(window, Metrics(), 15) == 1,
              "elevated controller admits only Explorer tray and taskbar-recreated callbacks across UIPI");
        check(Send(window, Metrics(), 6) == 1, "automatic management is enabled on first run");
        check(Until([&] { return Attached(targets[0]); }),
              "automatic management attaches a stable supported original window");
        check(!Attached(targets[1]), "initially minimized window is deferred without activating it");
        ShowWindow(targets[1], SW_RESTORE);
        check(Until([&] { return Attached(targets[1]); }),
              "restored original window is automatically discovered and attached");
        check(Send(window, Metrics(), 8) == 2 &&
                  static_cast<DWORD>(Send(window, Metrics(), 14)) == fixture.info.dwProcessId,
              "automatic scope and both owned leases are confirmed");
        DWORD ownerPid{}, controllerType{}, fixtureType{};
        GetWindowThreadProcessId(reinterpret_cast<HWND>(GetPropW(targets[0], styler::OwnerProperty)), &ownerPid);
        auto ownerProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ownerPid);
        wchar_t helperPath[32768]{};
        DWORD helperLength = 32768;
        bool helper = ownerProcess && QueryFullProcessImageNameW(ownerProcess, 0, helperPath, &helperLength) &&
                      GetBinaryTypeW(exe.c_str(), &controllerType) && GetBinaryTypeW(fixtureExe.c_str(), &fixtureType);
        auto expectedHelper = std::filesystem::weakly_canonical(std::filesystem::path(exe).parent_path());
        if (controllerType != fixtureType)
            expectedHelper /= fixtureType == SCS_32BIT_BINARY ? L"x86" : L"x64";
        expectedHelper /= L"WindowStyleHost.exe";
        check(helper && !_wcsicmp(helperPath, expectedHelper.c_str()),
              "automatic capture uses the matching helper from the tested runtime directory");
        if (ownerProcess)
            CloseHandle(ownerProcess);
        check(!GetDlgItem(window, 101) && !GetDlgItem(window, 106) && !GetDlgItem(window, 107),
              "sample launch and screenshot audit controls are absent from the production UI");
        check(GetDlgItem(window, 102) && GetDlgItem(window, 103) && GetDlgItem(window, 104) &&
                  GetDlgItem(window, 105) && GetDlgItem(window, 108) && GetDlgItem(window, 109),
              "essential controls and two setting switches are present");
        Send(window, Metrics(), 2);
        check(IsWindowVisible(window), "tray action opens the main window");
        check(GetDlgItem(window, 200) && GetDlgItem(window, 201) && GetDlgItem(window, 202) && GetDlgItem(window, 203),
              "global, application rules, windows and settings navigation exists");
        Send(window, WM_COMMAND, 202);
        check(SaveOwnedWindow(window, output / L"controller.bmp"),
              "render only the scoped controller and owned fixture list for visual verification");
        RECT originalRect{};
        GetWindowRect(window, &originalRect);
        auto dpi = GetDpiForWindow(window);
        SetWindowPos(window, nullptr, 0, 0, MulDiv(980, dpi, 96), MulDiv(620, dpi, 96),
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        RECT client{};
        GetClientRect(window, &client);
        bool fits = true;
        for (int id : {100, 102, 103, 104, 105, 108, 109}) {
            RECT rect{};
            fits = GetWindowRect(GetDlgItem(window, id), &rect) && fits;
            MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&rect), 2);
            fits =
                fits && rect.left >= 0 && rect.top >= 0 && rect.right <= client.right && rect.bottom <= client.bottom;
        }
        check(fits, "all essential controls fit the minimum supported controller window size");
        SetWindowPos(window, nullptr, 0, 0, originalRect.right - originalRect.left,
                     originalRect.bottom - originalRect.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        Send(window, WM_CLOSE);
        check(!IsWindowVisible(window) && !ui.Done() && Attached(targets[0]),
              "closing main window keeps the controller and leases alive in the tray");
        auto trayAdds = Send(window, Metrics(), 10);
        Send(window, Metrics(), 4);
        check(Send(window, Metrics(), 5) == 1 && Send(window, Metrics(), 10) == trayAdds + 1,
              "tray registration is restored after taskbar reconstruction");
        check(second.Start(exe, args), "start a second invocation of the same isolated instance");
        check(Until([&] { return second.Done() && IsWindowVisible(window) && !ui.Done(); }),
              "single-instance second launch exits and reveals the existing window");
        Send(window, WM_COMMAND, 104);
        check(Until([&] { return !Attached(targets[0]) || !Attached(targets[1]); }),
              "manual selected restore detaches one owned window");
        auto detached = !Attached(targets[0]) ? targets[0] : targets[1];
        Pump(1700);
        check(!Attached(detached) && Send(window, Metrics(), 6) == 0,
              "manual restore pauses globally instead of adding a deny-list entry");
        Send(window, WM_COMMAND, 105);
        check(Until([&] { return !Attached(targets[0]) && !Attached(targets[1]); }) && Send(window, Metrics(), 6) == 0,
              "restore all pauses automatic mode and restores both leases");
        check(!styler::settings::LoadAutoManage(scope), "paused automatic setting is persisted");
        Send(window, WM_COMMAND, 108);
        check(Until([&] { return Attached(targets[0]) && Attached(targets[1]); }),
              "resuming automatic mode reapplies all supported windows without a software list");
        Send(window, WM_COMMAND, 109);
        auto startup = styler::settings::QueryStartup(scope, exe);
        check(SUCCEEDED(startup.result) && startup.exists && startup.enabled && startup.owned && startup.currentPath &&
                  Send(window, Metrics(), 12) == 0,
              "startup toggle registers a current-user highest-privilege background task");
        if (startup.exists) {
            using Microsoft::WRL::ComPtr;
            ComPtr<ITaskService> service;
            ComPtr<ITaskFolder> folder;
            ComPtr<IRegisteredTask> task;
            ComPtr<ITaskDefinition> definition;
            ComPtr<IPrincipal> principal;
            ComPtr<ITriggerCollection> triggers;
            ComPtr<ITrigger> trigger;
            VARIANT empty{};
            BSTR root = SysAllocString(L"\\"), name = SysAllocString(scope.TaskName().c_str());
            auto result = CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&service));
            if (SUCCEEDED(result))
                result = service->Connect(empty, empty, empty, empty);
            if (SUCCEEDED(result))
                result = service->GetFolder(root, &folder);
            if (SUCCEEDED(result))
                result = folder->GetTask(name, &task);
            if (SUCCEEDED(result))
                result = task->get_Definition(&definition);
            if (SUCCEEDED(result))
                result = definition->get_Principal(&principal);
            TASK_RUNLEVEL_TYPE level{};
            TASK_LOGON_TYPE logon{};
            TASK_TRIGGER_TYPE2 type{};
            LONG count{};
            if (SUCCEEDED(result))
                result = principal->get_RunLevel(&level);
            if (SUCCEEDED(result))
                result = principal->get_LogonType(&logon);
            if (SUCCEEDED(result))
                result = definition->get_Triggers(&triggers);
            if (SUCCEEDED(result))
                result = triggers->get_Count(&count);
            if (SUCCEEDED(result))
                result = triggers->get_Item(1, &trigger);
            if (SUCCEEDED(result))
                result = trigger->get_Type(&type);
            check(SUCCEEDED(result) && level == TASK_RUNLEVEL_HIGHEST && logon == TASK_LOGON_INTERACTIVE_TOKEN &&
                      count == 1 && type == TASK_TRIGGER_LOGON,
                  "registered task uses logon trigger interactive token and highest privilege without a password");
            // Stop this isolated instance; the actual scheduler must launch it.
            Exit(ui);
            ui.Close();
            ComPtr<IRunningTask> running;
            result = task ? task->Run(empty, &running) : E_FAIL;
            auto instanceProperty = L"Macdows.WindowChanger.Instance." + scope.TaskName();
            HWND scheduled{};
            check(SUCCEEDED(result) && Until([&] {
                      struct Find {
                          const wchar_t *property;
                          HWND found{};
                      } find{instanceProperty.c_str()};
                      EnumWindows(
                          [](HWND w, LPARAM p) -> BOOL {
                              auto &f = *reinterpret_cast<Find *>(p);
                              if (GetPropW(w, f.property)) {
                                  f.found = w;
                                  return FALSE;
                              }
                              return TRUE;
                          },
                          reinterpret_cast<LPARAM>(&find));
                      scheduled = find.found;
                      return scheduled != nullptr;
                  }),
                  "Task Scheduler actually launches the isolated background controller");
            if (scheduled) {
                check(!IsWindowVisible(scheduled) && Send(scheduled, Metrics(), 5) == 1 &&
                          Send(scheduled, Metrics(), 14) == 0,
                      "scheduled launch is tray-only and cannot manage unrelated PIDs in test mode");
                Send(scheduled, Metrics(), 9);
                check(Until([&] { return !IsWindow(scheduled); }),
                      "scheduled test controller exits and removes its tray icon");
            }
            SysFreeString(root);
            SysFreeString(name);
            if (running)
                running->Stop();
            check(SUCCEEDED(styler::settings::SetStartup(scope, exe, false)) &&
                      !styler::settings::QueryStartup(scope, exe).exists,
                  "disable startup removes only the isolated registered task");
            // A conflicting task in this fixture's unique namespace must not
            // be overwritten/deleted just because its name matches ours.
            ComPtr<IRegistrationInfo> foreignInfo;
            auto conflict = definition->get_RegistrationInfo(&foreignInfo);
            BSTR foreign = SysAllocString(L"Owned test conflict, not a WindowChanger task");
            if (SUCCEEDED(conflict))
                conflict = foreignInfo->put_Description(foreign);
            BSTR taskName = SysAllocString(scope.TaskName().c_str());
            ComPtr<IRegisteredTask> foreignTask;
            if (SUCCEEDED(conflict))
                conflict = folder->RegisterTaskDefinition(taskName, definition.Get(), TASK_CREATE_OR_UPDATE, empty,
                                                          empty, TASK_LOGON_INTERACTIVE_TOKEN, empty, &foreignTask);
            auto refused = SUCCEEDED(conflict) && styler::settings::SetStartup(scope, exe, true) == E_ACCESSDENIED &&
                           styler::settings::SetStartup(scope, exe, false) == E_ACCESSDENIED;
            check(refused, "unrecognized conflicting task is not overwritten or deleted");
            if (SUCCEEDED(conflict))
                check(SUCCEEDED(folder->DeleteTask(taskName, 0)),
                      "remove only the foreign-marker task created by this test");
            SysFreeString(foreign);
            SysFreeString(taskName);
        }
        if (!ui.info.hProcess) {
            check(ui.Start(exe, args + L" --background"),
                  "restart the controller after startup execution verification");
            check(Until([&] {
                      window = Controller(ui.info.dwProcessId);
                      return window != nullptr;
                  }),
                  "restarted isolated controller publishes its HWND");
        }
        Send(window, WM_COMMAND, 105);
        check(Until([&] { return !Attached(targets[0]) && !Attached(targets[1]); }),
              "restart verification begins with no fixture leases");
        Exit(ui);
        ui.Close();
        check(ui.Start(exe, args + L" --background") && Until([&] {
                  window = Controller(ui.info.dwProcessId);
                  return window != nullptr;
              }),
              "controller restarts from saved per-user settings");
        Pump(1200);
        check(Send(window, Metrics(), 6) == 0 && !Attached(targets[0]) && !Attached(targets[1]),
              "saved paused mode survives restart and performs no automatic attach");
        Send(window, WM_COMMAND, 108);
        check(Until([&] { return Attached(targets[0]) && Attached(targets[1]); }),
              "automatic mode can be reenabled after restart");
        TerminateProcess(ui.info.hProcess, 0x54455354);
        WaitForSingleObject(ui.info.hProcess, 3000);
        check(Until([&] { return !Attached(targets[0]) && !Attached(targets[1]); }),
              "controller crash restores only its own fixture leases");
        check(IsWindow(targets[0]) && IsWindow(targets[1]), "fixture windows remain alive after controller crash");
    }
    Exit(second);
    Exit(ui);
    if (fixture.info.hProcess && !fixture.Done()) {
        for (auto w : OwnedWindows(fixture.info.dwProcessId, nullptr))
            PostMessageW(w, WM_CLOSE, 0, 0);
        if (!Until([&] { return fixture.Done(); }, 4000)) {
            TerminateProcess(fixture.info.hProcess, 0x54455354);
            WaitForSingleObject(fixture.info.hProcess, 3000);
        }
    }
    check(SUCCEEDED(styler::settings::RemoveTestSettings(scope)),
          "remove all fixture-created startup and preference settings");
    auto afterStartup = styler::settings::QueryStartup({}, exe);
    bool realPreferencesPreserved =
        realAuto == styler::settings::LoadAutoManage({}) && realStartup.exists == afterStartup.exists &&
        realStartup.enabled == afterStartup.enabled && realStartup.executable == afterStartup.executable;
    check(realPreferencesPreserved, "real user startup and automatic preferences remain unchanged");
    if (IsWindow(initialForeground) && !IsIconic(initialForeground))
        SetForegroundWindow(initialForeground);
    std::ofstream report(output / L"result.json");
    report << "{\"checks\":" << checks << ",\"failures\":" << failures
           << ",\"realPreferencesPreserved\":" << (realPreferencesPreserved ? "true" : "false")
           << ",\"testScopeOnly\":true}\n";
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    if (SUCCEEDED(initialized))
        CoUninitialize();
    return failures ? 1 : 0;
}
