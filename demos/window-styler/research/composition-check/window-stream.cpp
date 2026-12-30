#include "window-stream.h"
#include <d3d11.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <stdexcept>
namespace cap = winrt::Windows::Graphics::Capture;
namespace dx = winrt::Windows::Graphics::DirectX;
using winrt::check_hresult;

struct WindowStream::Capture {
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> context;
    winrt::com_ptr<ID3D11Texture2D> sample;
    cap::GraphicsCaptureItem item{nullptr};
    cap::Direct3D11CaptureFramePool pool{nullptr};
    cap::GraphicsCaptureSession session{nullptr};
    cap::Direct3D11CaptureFramePool::FrameArrived_revoker arrival;
    winrt::Windows::Graphics::SizeInt32 size{};

    HWND target{};
    bool running{};
    int readRows{};
    void validate() const {
        DWORD pid{};
        if (GetWindowThreadProcessId(target, &pid) != GetCurrentThreadId() ||
            pid != GetCurrentProcessId() || GetAncestor(target,GA_ROOT) != target)
            throw std::runtime_error("Only the calling thread's own top-level fixture is allowed");
    }
    Capture(HWND source, std::function<void()> notify, int topRows) : target(source) {
        validate();
        if (!cap::GraphicsCaptureSession::IsSupported()) throw std::runtime_error("WGC unavailable");
        auto factory=winrt::get_activation_factory<cap::GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
        const auto hr = factory->CreateForWindow(target,winrt::guid_of<cap::GraphicsCaptureItem>(),winrt::put_abi(item));
        if (FAILED(hr)) throw winrt::hresult_error(hr, L"GraphicsCaptureItem.CreateForWindow");
        size=item.Size();
        if (size.Width<=0 || size.Height<=0) throw std::runtime_error("Empty capture target");
        check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr,0,D3D11_SDK_VERSION,device.put(),nullptr,context.put()));
        winrt::com_ptr<IInspectable> inspectable;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(),inspectable.put()));
        pool=cap::Direct3D11CaptureFramePool::CreateFreeThreaded(
            inspectable.as<dx::Direct3D11::IDirect3DDevice>(),dx::DirectXPixelFormat::B8G8R8A8UIntNormalized,6,size);
        session=pool.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(false);
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=size.Width;
        if (topRows<0 || topRows>size.Height) throw std::runtime_error("Invalid capture row count");
        readRows=topRows ? topRows : size.Height;
        desc.Height=readRows;
        desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
        desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.Usage=D3D11_USAGE_STAGING;
        desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        check_hresult(device->CreateTexture2D(&desc,nullptr,sample.put()));
        arrival=pool.FrameArrived(winrt::auto_revoke,[notify=std::move(notify)](auto const&,auto const&){notify();});
    }
    void start(HWND owned) {
        if (running) throw std::runtime_error("Capture already running");
        validate();
        DWORD pid{};
        if (owned) {
            if(GetWindow(owned,GW_OWNER)!=target ||
                GetWindowThreadProcessId(owned,&pid)!=GetCurrentThreadId() || pid!=GetCurrentProcessId())
                throw std::runtime_error("Invalid owned fixture");
            auto extra=session.try_as<cap::IGraphicsCaptureSession6>();
            if(!extra) throw std::runtime_error("WGC secondary windows unavailable");
            extra.IncludeSecondaryWindows(true);
        }
        session.StartCapture();
        running = true;
    }
    ~Capture() {
        arrival.revoke();
        try { session.Close(); pool.Close(); } catch (...) {}
    }
};
WindowStream::WindowStream(HWND h, std::function<void()> notify, int topRows)
    :capture(std::make_unique<Capture>(h,std::move(notify),topRows)) {}
void WindowStream::start(HWND owned) { capture->start(owned); }
WindowStream::WindowStream(HWND h, HWND owned, std::function<void()> notify)
    :WindowStream(h,std::move(notify)) { start(owned); }
WindowStream::~WindowStream()=default;
void WindowStream::drain(const Consumer& consume) {
    auto& c=*capture;
    if (!c.running) throw std::runtime_error("Capture has not started");
    while (auto frame=c.pool.TryGetNextFrame()) {
        const auto size=frame.ContentSize();
        if (size.Width!=c.size.Width || size.Height!=c.size.Height)
            throw std::runtime_error("Fixture changed size during capture");
        winrt::com_ptr<ID3D11Texture2D> texture;
        check_hresult(frame.Surface().as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>()
            ->GetInterface(__uuidof(ID3D11Texture2D),texture.put_void()));
        auto timestamp=frame.SystemRelativeTime().count();
        if (c.readRows == size.Height) c.context->CopyResource(c.sample.get(),texture.get());
        else {
            const D3D11_BOX title{0,0,0,UINT(size.Width),UINT(c.readRows),1};
            c.context->CopySubresourceRegion(c.sample.get(),0,0,0,0,texture.get(),0,&title);
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check_hresult(c.context->Map(c.sample.get(),0,D3D11_MAP_READ,0,&mapped));
        try {
            consume(static_cast<const uint32_t*>(mapped.pData),size.Width,c.readRows,mapped.RowPitch/4,timestamp);
        } catch (...) {
            c.context->Unmap(c.sample.get(),0);
            throw;
        }
        c.context->Unmap(c.sample.get(),0);
    }
}
