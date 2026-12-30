// Isolated fixture only. The second view uses the pinned SDK's experimental
// creation API. Never copy this runner or its private SDK header to the kit.
#include <windows.h>
#include <flutter_windows.h>
#include "fixture_views.h"
#include <window_manager/window_manager_plugin.h>
#include <fstream>
#include <string>
#include <utility>

namespace {
constexpr char channel[] = "fixture.windows";
std::ofstream report("native.log");
struct Frame {
    HWND window{}, surface{};
    FlutterDesktopViewControllerRef view{};
    FlutterDesktopViewId id{};
    int closes{}, maximizes{}, restores{};
    void release() {
        if (view) FlutterDesktopViewControllerDestroy(std::exchange(view, nullptr));
        surface = nullptr;
        if (window) DestroyWindow(std::exchange(window, nullptr));
    }
    bool bind(FlutterDesktopViewControllerRef controller) {
        if (!controller) return false;
        view = controller;
        id = FlutterDesktopViewControllerGetViewId(view);
        surface = FlutterDesktopViewGetHWND(FlutterDesktopViewControllerGetView(view));
        if (!surface) return false;
        SetParent(surface, window);
        if (GetParent(surface) != window) return false;
        ShowWindow(surface, SW_SHOWNA);
        return true;
    }
    bool normal() const { return IsWindowVisible(window) && !IsZoomed(window) && !IsIconic(window); }
} mainFrame, secondary;

LRESULT CALLBACK procedure(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_NCCREATE)
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(b)->lpCreateParams));
    auto* frame = reinterpret_cast<Frame*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (frame && m == WM_CLOSE) {
        ++frame->closes;
        return 0; // Original application veto.
    }
    if (frame && frame->view) {
        LRESULT result{};
        if (FlutterDesktopViewControllerHandleTopLevelWindowProc(frame->view, w, m, a, b, &result))
            return result;
        if (m == WM_SIZE && a != SIZE_MINIMIZED && frame->surface) {
            // Standard embedding: the Flutter surface fills the entire client.
            SetWindowPos(frame->surface, nullptr, 0, 0, LOWORD(b), HIWORD(b),
                         SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER);
        }
    }
    return DefWindowProcW(w, m, a, b);
}

bool setup(HINSTANCE instance) {
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpszClassName = L"IsolatedFlutterView";
    wc.lpfnWndProc = procedure;
    if (!RegisterClassW(&wc)) return false;
    constexpr auto flags = WS_POPUP | WS_CLIPCHILDREN | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    mainFrame.window = CreateWindowExW(0, wc.lpszClassName, L"Test owner", flags, 0, 0, 820, 480,
                                      nullptr, nullptr, instance, &mainFrame);
    if (!mainFrame.window) return false;
    secondary.window = CreateWindowExW(0, wc.lpszClassName, L"Test dialog", flags, 0, 0, 610, 350,
                                      mainFrame.window, nullptr, instance, &secondary);
    if (!secondary.window || GetWindow(secondary.window, GW_OWNER) != mainFrame.window) return false;
    FlutterDesktopEngineProperties props{};
    props.assets_path = L"data\\flutter_assets";
    props.icu_data_path = L"data\\icudtl.dat";
    props.aot_library_path = L"data\\app.so";
    props.ui_thread_policy = RunOnSeparateThread;
    const auto engine = FlutterDesktopEngineCreate(&props);
    if (!engine || !mainFrame.bind(FlutterDesktopViewControllerCreate(820, 480, engine))) return false;
    WindowManagerPluginRegisterWithRegistrar(FlutterDesktopEngineGetPluginRegistrar(engine, "WindowManagerPlugin"));
    const FlutterDesktopViewControllerProperties dimensions{610, 350};
    if (!secondary.bind(FlutterDesktopEngineCreateViewController(engine, &dimensions))) return false;
    if (mainFrame.id == secondary.id || mainFrame.surface == secondary.surface ||
        FlutterDesktopViewControllerGetEngine(secondary.view) != engine ||
        FlutterDesktopViewControllerGetEngine(mainFrame.view) != engine) return false;
    report << "sameEngine=1 owned=1 initiallyHidden=" << (!IsWindowVisible(mainFrame.window) &&
        !IsWindowVisible(secondary.window)) << " ids=" << mainFrame.id << "," << secondary.id << std::endl;
    return true;
}

std::string command(const std::string& request) {
    if (request == "ids") return std::to_string(mainFrame.id) + "," + std::to_string(secondary.id);
    if (request == "present") {
        ShowWindow(mainFrame.window, SW_SHOWNORMAL);
        ShowWindow(secondary.window, SW_SHOWNORMAL);
        return mainFrame.normal() && secondary.normal() ? "ok" : "hidden";
    }
    if (request == "release") {
        if (secondary.closes != 1 || !mainFrame.normal() || !secondary.normal()) return "unexpected close";
        secondary.release();
        return mainFrame.normal() && mainFrame.closes == 0 ? "ok" : "owner changed";
    }
    if (request == "finish") {
        const bool valid = !secondary.view && mainFrame.normal() && mainFrame.closes == 1 &&
            !mainFrame.maximizes && !mainFrame.restores && secondary.closes == 1 &&
            secondary.maximizes == 1 && secondary.restores == 1;
        return valid ? "ok" : "counts";
    }
    for (auto *frame : {&mainFrame, &secondary}) {
        const auto prefix = std::to_string(frame->id) + "/";
        if (!frame->view || request.compare(0, prefix.size(), prefix)) continue;
        const auto op = request.substr(prefix.size());
        if (op == "zoom") {
            ++frame->maximizes;
            ShowWindow(frame->window, SW_MAXIMIZE);
            if (!IsZoomed(frame->window)) return "not maximized";
        } else if (op == "restore") {
            ++frame->restores;
            ShowWindow(frame->window, SW_RESTORE);
            if (!frame->normal()) return "not restored";
        } else if (op == "close") {
            SendMessageW(frame->window, WM_CLOSE, 0, 0);
            if (!frame->normal() || frame->closes != 1) return "veto failed";
        } else return "unknown";
        return mainFrame.normal() ? "ok" : "owner changed";
    }
    return "unknown view";
}

void receive(FlutterDesktopMessengerRef messenger, const FlutterDesktopMessage* msg, void*) {
    const std::string request(reinterpret_cast<const char*>(msg->message), msg->message_size);
    const auto reply = command(request);
    report << request << "=" << reply << std::endl;
    FlutterDesktopMessengerSendResponse(messenger, msg->response_handle,
        reinterpret_cast<const uint8_t*>(reply.data()), reply.size());
    if (request == "finish" || request == "failed") PostQuitMessage(reply == "ok" ? 0 : 2);
}
} // namespace

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, wchar_t*, int) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    if (!setup(instance)) { report << "setup failed" << std::endl; return 2; }
    auto messenger = FlutterDesktopEngineGetMessenger(FlutterDesktopViewControllerGetEngine(mainFrame.view));
    FlutterDesktopMessengerSetCallback(messenger, channel, receive, nullptr);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    FlutterDesktopMessengerSetCallback(messenger, channel, nullptr, nullptr);
    secondary.release();
    mainFrame.release();
    CoUninitialize();
    report << "shutdown" << std::endl;
    return static_cast<int>(msg.wParam);
}
