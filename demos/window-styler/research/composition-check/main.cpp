// Test-only calibration. Capture only our own disposable color window.
// Check that frame delivery follows all three content changes before
// interpreting any inactive-desktop results as composition evidence.
#include <windows.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <array>
#include <cstdio>
#include <string_view>
namespace cap = winrt::Windows::Graphics::Capture;
namespace dx = winrt::Windows::Graphics::DirectX;
using winrt::check_hresult;
static constexpr std::array<COLORREF,3> colors{RGB(214,40,36),RGB(26,192,48),RGB(28,42,204)};
static unsigned stage;
static LRESULT CALLBACK Proc(HWND h,UINT m,WPARAM w,LPARAM l) {
    if (m != WM_PAINT) return DefWindowProc(h,m,w,l);
    PAINTSTRUCT paint{};
    HDC dc=BeginPaint(h,&paint);
    auto brush=CreateSolidBrush(colors.at(stage));
    FillRect(dc,&paint.rcPaint,brush);
    DeleteObject(brush);
    EndPaint(h,&paint);
    return 0;
}

int main() try {
    wchar_t desktop[160]{};
    DWORD length{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desktop,sizeof desktop,&length) ||
        !std::wstring_view(desktop).starts_with(L"WindowChanger-StartupTest-Capture-")) return 2;
    winrt::init_apartment();
    if (!cap::GraphicsCaptureSession::IsSupported()) {
        puts("GraphicsCaptureSession unsupported");
        return 3;
    }
    WNDCLASS wc{};
    wc.hInstance=GetModuleHandle(nullptr);
    wc.lpfnWndProc=Proc;
    wc.lpszClassName=L"WindowChangerCompositionCalibration";
    if (!RegisterClass(&wc)) return 4;
    HWND h=CreateWindow(wc.lpszClassName,L"Composition calibration",WS_OVERLAPPEDWINDOW,
                        CW_USEDEFAULT,CW_USEDEFAULT,320,180,nullptr,nullptr,wc.hInstance,nullptr);
    if (!h) return 5;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    UpdateWindow(h);
    // Let Windows register the new top-level surface. Respect the normal
    // message loop while waiting for a single post-show timer.
    MSG msg{};
    const auto shown=SetTimer(nullptr,0,500,nullptr);
    if (!shown) return 5;
    while (GetMessage(&msg,nullptr,0,0)>0) {
        if (msg.message==WM_TIMER && msg.wParam==shown) break;
        DispatchMessage(&msg);
    }
    KillTimer(nullptr,shown);
    DWORD cloaked{};
    const HRESULT cloak=DwmGetWindowAttribute(h,DWMWA_CLOAKED,&cloaked,sizeof cloaked);
    printf("visible=%d cloakResult=%08lx cloaked=%lu\n",IsWindowVisible(h),cloak,cloaked);
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> context;
    check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                  nullptr,0,D3D11_SDK_VERSION,device.put(),nullptr,context.put()));
    winrt::com_ptr<IInspectable> inspectable;
    check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(),inspectable.put()));
    auto factory=winrt::get_activation_factory<cap::GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
    cap::GraphicsCaptureItem item{nullptr};
    check_hresult(factory->CreateForWindow(h,winrt::guid_of<cap::GraphicsCaptureItem>(),winrt::put_abi(item)));
    auto size=item.Size();
    printf("capture size=%d x %d\n",size.Width,size.Height);
    auto pool=cap::Direct3D11CaptureFramePool::CreateFreeThreaded(
        inspectable.as<dx::Direct3D11::IDirect3DDevice>(),dx::DirectXPixelFormat::B8G8R8A8UIntNormalized,4,size);
    auto session=pool.CreateCaptureSession(item);
    session.IsCursorCaptureEnabled(false);
    const auto id=GetCurrentThreadId();
    auto token=pool.FrameArrived([id](auto const&,auto const&){PostThreadMessage(id,WM_APP,0,0);});
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=desc.Height=desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
    desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.Usage=D3D11_USAGE_STAGING;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    winrt::com_ptr<ID3D11Texture2D> sample;
    check_hresult(device->CreateTexture2D(&desc,nullptr,sample.put()));
    session.StartCapture();
    auto timer=SetTimer(nullptr,0,750,nullptr);
    if (!timer) return 5;
    unsigned frames=0,mask=0;
    while (GetMessage(&msg,nullptr,0,0)>0) {
        if (msg.message==WM_TIMER && msg.wParam==timer) {
            if (stage+1==colors.size()) break;
            ++stage;
            RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
        } else if (msg.message==WM_APP && !msg.hwnd) {
            while (auto frame=pool.TryGetNextFrame()) {
                winrt::com_ptr<ID3D11Texture2D> texture;
                check_hresult(frame.Surface().as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>()
                    ->GetInterface(__uuidof(ID3D11Texture2D),texture.put_void()));
                const UINT x=size.Width/2,y=size.Height/2;
                D3D11_BOX box{x,y,0,x+1,y+1,1};
                context->CopySubresourceRegion(sample.get(),0,0,0,0,texture.get(),0,&box);
                D3D11_MAPPED_SUBRESOURCE mapped{};
                check_hresult(context->Map(sample.get(),0,D3D11_MAP_READ,0,&mapped));
                auto pixel=static_cast<const BYTE*>(mapped.pData);
                auto value=RGB(pixel[2],pixel[1],pixel[0]);
                context->Unmap(sample.get(),0);
                ++frames;
                if (colors[stage]==value) mask|=1u<<stage;
                if (frames<12) printf("stage=%u rgb=%u,%u,%u\n",stage,GetRValue(value),GetGValue(value),GetBValue(value));
            }
        } else DispatchMessage(&msg);
    }
    KillTimer(nullptr,timer);
    pool.FrameArrived(token);
    session.Close();
    pool.Close();
    DestroyWindow(h);
    printf("frames=%u matchedStages=%u %s\n",frames,mask,mask==7?"PASS":"INCONCLUSIVE");
    return mask==7?0:6;
} catch(winrt::hresult_error const& ex) {
    printf("capture failed HRESULT=%08x %s\n",unsigned(ex.code().value),winrt::to_string(ex.message()).c_str());
    return 7;
}
