// Optional GUI-thread trace for the isolated File-page fixture only.
#include <filesystem>
#include <fstream>
#include <string_view>
namespace {
struct PageTrace {
    static inline thread_local PageTrace* current;
    HWND frame, pane;
    std::ofstream log;
    HHOOK hook{};
    bool interruptRelease{};
    PageTrace(HWND f, HWND p) : frame(f), pane(p) {
        wchar_t folder[32768]{};
        if (!GetEnvironmentVariableW(L"WC_NETUI_TRACE", folder, ARRAYSIZE(folder))) return;
        log.open(std::filesystem::path(folder) / "transitions.log");
        interruptRelease = GetEnvironmentVariableW(L"WC_NETUI_RELEASE_TEST", nullptr, 0) != 0;
        current = this;
        hook = SetWindowsHookExW(WH_CALLWNDPROC, Observe, nullptr, GetCurrentThreadId());
    }
    ~PageTrace() {
        if (hook) UnhookWindowsHookEx(hook);
        if (current == this) current = nullptr;
    }
    static LRESULT CALLBACK Observe(int code, WPARAM w, LPARAM l) {
        if (current && code >= 0) current->Record(*reinterpret_cast<CWPSTRUCT*>(l));
        return CallNextHookEx(nullptr, code, w, l);
    }
    void Record(const CWPSTRUCT& m) {
        auto h = m.hwnd;
        // A modal transition can run inside ReleaseCapture before the
        // button-up handler checks whether to send its window command.
        if (interruptRelease && h == pane && m.message == WM_CAPTURECHANGED && !m.lParam) {
            const auto host = GetParent(pane);
            if (host && host != frame && IsChild(frame, host) && IsWindowEnabled(host)) {
                interruptRelease = false;
                EnableWindow(host, FALSE);
                const bool disabled = !IsWindowEnabled(host);
                EnableWindow(host, TRUE);
                log << "release-disabled " << disabled << " enabled " << !!IsWindowEnabled(host) << std::endl;
            }
        }
        const char* event{};
        unsigned flags{};
        switch (m.message) {
        case WM_PARENTNOTIFY: event = "parent"; flags = LOWORD(m.wParam); break;
        case WM_NCCREATE: event = "create"; break;
        case WM_DESTROY: event = "destroy"; break;
        case WM_SHOWWINDOW: event = "show"; flags = unsigned(m.wParam); break;
        case WM_WINDOWPOSCHANGING: event = "pos"; flags = reinterpret_cast<WINDOWPOS*>(m.lParam)->flags; break;
        case WM_SIZE: event = "size"; break;
        case WM_PAINT: event = "paint"; break;
        default: return;
        }
        wchar_t name[100]{};
        GetClassNameW(h, name, ARRAYSIZE(name));
        const char* role = h == frame ? "frame" : h == pane ? "document" :
            std::wstring_view(name) == L"FullpageUIHost" ? "host" :
            std::wstring_view(name) == L"NetUIHWND" ? "pane" :
            std::wstring_view(name) == L"MsoCommandBar" ? "bar" :
            std::wstring_view(name) == L"MsoWorkPane" ? "work" :
            std::wstring_view(name) == L"NUIPane" ? "host-pane" :
            std::wstring_view(name) == L"MsoCommandBarDock" ? "dock" : nullptr;
        if (!role || (m.message == WM_PAINT && h == frame)) return;
        log << role << ' ' << h << ' ' << event << ' ' << flags << " parent " << GetParent(h)
            << " child " << (m.message == WM_PARENTNOTIFY ? reinterpret_cast<HWND>(m.lParam) : nullptr)
            << " visible " << !!IsWindowVisible(h) << std::endl;
    }
};
}
