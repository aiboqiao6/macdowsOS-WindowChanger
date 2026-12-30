// Generic no-redirection/DirectComposition type fixture; no software adapters.
#include "protocol.h"
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <wrl/client.h>
#include <string>
#include <iostream>
#include <thread>
using Microsoft::WRL::ComPtr;
bool titleControls{}, childTitleControls{};
LRESULT CALLBACK TitleControl(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCHITTEST)
        return HTCLIENT;
    return DefWindowProcW(window, message, wp, lp);
}
LRESULT CALLBACK Window(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCCALCSIZE)
        return 0;
    if (message == WM_NCHITTEST) {
        RECT bounds{};
        POINT origin{};
        GetWindowRect(window, &bounds);
        ClientToScreen(window, &origin);
        const auto dpi = GetDpiForWindow(window);
        POINT point{SHORT(LOWORD(lp)) - bounds.left, SHORT(HIWORD(lp)) - origin.y};
        if (point.y >= 0 && point.y < MulDiv(36, dpi, 96)) {
            if (point.x < MulDiv(8, dpi, 96))
                return HTBORDER;
            return childTitleControls || !titleControls || point.x < MulDiv(110, dpi, 96) ? HTCAPTION : HTCLIENT;
        }
    }
    if (message == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wp, lp);
}
int wmain(int argc, wchar_t **argv) {
    const bool messageTransport = argc == 6 && !wcscmp(argv[5], L"--message-transport");
    if ((argc != 5 && !messageTransport) || wcscmp(argv[1], L"--presentation-fixture") ||
        wcscmp(argv[3], L"--fixture-gate"))
        return 2;
    std::wstring kind = argv[2];
    const bool asyncShow = kind.ends_with(L"-async-show"), asyncPosition = kind.ends_with(L"-async-position");
    if (asyncShow)
        kind.resize(kind.size() - 11);
    else if (asyncPosition)
        kind.resize(kind.size() - 15);
    const bool asynchronous = asyncShow || asyncPosition;
    const bool mirroredTitleControls = kind == L"composition-title-mirrored-controls";
    const bool nestedTitleControls = mirroredTitleControls || kind == L"composition-title-nested-controls";
    childTitleControls = nestedTitleControls || kind == L"composition-title-child-controls";
    titleControls = childTitleControls || kind == L"composition-title-controls";
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto prefix = std::wstring(L"Local\\Macdows.WindowStyler.Fixture.") + argv[4];
    auto ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, (prefix + L".Ready").c_str());
    auto start = OpenEventW(SYNCHRONIZE, FALSE, (prefix + L".Start").c_str());
    const bool released = ready && start && SetEvent(ready) && WaitForSingleObject(start, 15000) == WAIT_OBJECT_0;
    if (ready)
        CloseHandle(ready);
    if (start)
        CloseHandle(start);
    if (!released)
        return 3;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = Window;
    cls.lpszClassName = L"WindowChanger.CompositionType.Fixture";
    if (!RegisterClassW(&cls))
        return 4;
    auto window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST, cls.lpszClassName,
                                  asynchronous ? L"" : L"No-redirection composition type",
                                  WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX, 260, 220,
                                  600, 360, nullptr, nullptr, cls.hInstance, nullptr);
    if (!window)
        return 5;
    HWND titleParent = window;
    if (nestedTitleControls) {
        titleParent = CreateWindowExW(
            WS_EX_NOREDIRECTIONBITMAP | (mirroredTitleControls ? (WS_EX_LAYOUTRTL | WS_EX_NOINHERITLAYOUT) : 0),
            cls.lpszClassName, L"Full-client title ancestor", WS_CHILD | WS_VISIBLE, 0, 0, 600, 360, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(70)), cls.hInstance, nullptr);
        if (!titleParent)
            return 11;
    }
    HBRUSH controlBrush{};
    if (childTitleControls) {
        controlBrush = CreateSolidBrush(RGB(34, 170, 153));
        WNDCLASSW control{};
        control.hInstance = cls.hInstance;
        control.lpfnWndProc = TitleControl;
        control.hbrBackground = controlBrush;
        control.lpszClassName = L"WindowChanger.CompositionType.TitleControl";
        if (!RegisterClassW(&control))
            return 7;
        const auto dpi = GetDpiForWindow(window);
        for (int i = 0; i < 2; ++i)
            if (!CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, control.lpszClassName, L"Original title control",
                                 WS_CHILD | WS_VISIBLE,
                                 mirroredTitleControls ? 600 - MulDiv(i * 40 + 30, dpi, 96) : MulDiv(i * 40, dpi, 96),
                                 0, MulDiv(30, dpi, 96), MulDiv(36, dpi, 96), titleParent,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(71 + i)), cls.hInstance, nullptr))
                return 8;
    }
    SetPropW(window, styler::SampleProperty, reinterpret_cast<HANDLE>(1));
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    auto hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr,
                                0, D3D11_SDK_VERSION, &device, nullptr, &context);
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (SUCCEEDED(hr))
        hr = device.As(&dxgi);
    if (SUCCEEDED(hr))
        hr = dxgi->GetAdapter(&adapter);
    if (SUCCEEDED(hr))
        hr = adapter->GetParent(IID_PPV_ARGS(&factory));
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = 600;
    desc.Height = 500;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferCount = 2;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<ID3D11Texture2D> buffer;
    ComPtr<ID3D11RenderTargetView> view;
    if (SUCCEEDED(hr))
        hr = factory->CreateSwapChainForComposition(device.Get(), &desc, nullptr, &swap);
    if (SUCCEEDED(hr))
        hr = swap->GetBuffer(0, IID_PPV_ARGS(&buffer));
    if (SUCCEEDED(hr))
        hr = device->CreateRenderTargetView(buffer.Get(), nullptr, &view);
    if (SUCCEEDED(hr)) {
        const float blue[]{63 / 255.f, 115 / 255.f, 208 / 255.f, 1};
        context->ClearRenderTargetView(view.Get(), blue);
        if (titleControls && !childTitleControls) {
            ComPtr<ID3D11DeviceContext1> painter;
            hr = context.As(&painter);
            if (SUCCEEDED(hr)) {
                const auto dpi = GetDpiForWindow(window);
                const float control[]{34 / 255.f, 170 / 255.f, 153 / 255.f, 1};
                D3D11_RECT rectangle{MulDiv(110, dpi, 96), 0, MulDiv(250, dpi, 96), MulDiv(36, dpi, 96)};
                painter->ClearView(view.Get(), control, &rectangle, 1);
            }
        }
        if (SUCCEEDED(hr))
            hr = swap->Present(0, 0);
    }
    ComPtr<IDCompositionDevice> compositor;
    ComPtr<IDCompositionTarget> below, above;
    ComPtr<IDCompositionVisual> visual;
    if (SUCCEEDED(hr))
        hr = DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&compositor));
    // Occupy both application-owned composition layers: injection must not take either.
    if (SUCCEEDED(hr))
        hr = compositor->CreateTargetForHwnd(window, FALSE, &below);
    if (SUCCEEDED(hr))
        hr = compositor->CreateTargetForHwnd(window, TRUE, &above);
    if (SUCCEEDED(hr))
        hr = compositor->CreateVisual(&visual);
    if (SUCCEEDED(hr))
        hr = visual->SetContent(swap.Get());
    if (SUCCEEDED(hr))
        hr = (childTitleControls ? below : above)->SetRoot(visual.Get());
    ComPtr<IDCompositionTarget> childTargets[2];
    ComPtr<IDCompositionVisual> childVisuals[2];
    ComPtr<IDXGISwapChain1> childSwaps[2];
    // Each original HWND owns its own composition content. Parent injection
    // must preserve these targets while translating HWND geometry only.
    if (childTitleControls)
        for (int i = 0; i < 2 && SUCCEEDED(hr); ++i) {
            auto child = GetDlgItem(titleParent, 71 + i);
            RECT client{};
            GetClientRect(child, &client);
            auto childDesc = desc;
            childDesc.Width = client.right;
            childDesc.Height = client.bottom;
            ComPtr<ID3D11Texture2D> texture;
            ComPtr<ID3D11RenderTargetView> paint;
            hr = factory->CreateSwapChainForComposition(device.Get(), &childDesc, nullptr, &childSwaps[i]);
            if (SUCCEEDED(hr))
                hr = childSwaps[i]->GetBuffer(0, IID_PPV_ARGS(&texture));
            if (SUCCEEDED(hr))
                hr = device->CreateRenderTargetView(texture.Get(), nullptr, &paint);
            if (SUCCEEDED(hr)) {
                const float teal[]{34 / 255.f, 170 / 255.f, 153 / 255.f, 1};
                context->ClearRenderTargetView(paint.Get(), teal);
                hr = childSwaps[i]->Present(0, 0);
            }
            if (SUCCEEDED(hr))
                hr = compositor->CreateTargetForHwnd(child, TRUE, &childTargets[i]);
            if (SUCCEEDED(hr))
                hr = compositor->CreateVisual(&childVisuals[i]);
            if (SUCCEEDED(hr))
                hr = childVisuals[i]->SetContent(childSwaps[i].Get());
            if (SUCCEEDED(hr))
                hr = childTargets[i]->SetRoot(childVisuals[i].Get());
        }
    if (SUCCEEDED(hr))
        hr = compositor->Commit();
    if (FAILED(hr)) {
        std::cerr << "composition-error=" << std::hex << hr << std::endl;
        DestroyWindow(window);
        return 6;
    }
    if (asynchronous) {
        // Bypass the public title API so only the queued display can attach.
        SendMessageW(window, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"Queued composition title controls"));
        if ((GetPropW(window, styler::OwnerProperty) != nullptr) != messageTransport) {
            std::cerr << "async-fixture-title-ownership-mismatch" << std::endl;
            DestroyWindow(window);
            return 9;
        }
        const auto desktop = GetThreadDesktop(GetCurrentThreadId());
        bool accepted{};
        std::thread caller([&] {
            if (!SetThreadDesktop(desktop))
                return;
            accepted = (asyncPosition ? SetWindowPos(window, nullptr, 0, 0, 0, 0,
                                                     SWP_ASYNCWINDOWPOS | SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE |
                                                         SWP_NOZORDER | SWP_NOACTIVATE)
                                      : ShowWindowAsync(window, SW_SHOWNOACTIVATE)) != FALSE;
        });
        caller.join();
        if (!accepted || IsWindowVisible(window) ||
            (GetPropW(window, styler::OwnerProperty) != nullptr) != messageTransport) {
            std::cerr << "async-fixture-must-return-before-GUI-display" << std::endl;
            DestroyWindow(window);
            return 10;
        }
    } else
        ShowWindow(window, SW_SHOWNOACTIVATE);
    UpdateWindow(window);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (controlBrush)
        DeleteObject(controlBrush);
    return 0;
}
