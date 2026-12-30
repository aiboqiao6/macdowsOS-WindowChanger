#pragma once
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>
#include <functional>
#include <iostream>
#include "startup-region-attribution.h"

class PresentedStartup {
  public:
    HRESULT Initialize() {
        using Microsoft::WRL::ComPtr;
        ComPtr<IDXGIFactory1> factory;
        HRESULT result = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
        if (FAILED(result))
            return result;
        for (UINT index = 0;; ++index) {
            ComPtr<IDXGIAdapter1> adapter;
            result = factory->EnumAdapters1(index, &adapter);
            if (FAILED(result))
                return result;
            for (UINT i = 0;; ++i) {
                ComPtr<IDXGIOutput> output;
                result = adapter->EnumOutputs(i, &output);
                if (FAILED(result))
                    break;
                DXGI_OUTPUT_DESC desc{};
                if (FAILED(output->GetDesc(&desc)) || !desc.AttachedToDesktop || desc.DesktopCoordinates.left != 0 ||
                    desc.DesktopCoordinates.top != 0)
                    continue;
                if (desc.Rotation != DXGI_MODE_ROTATION_IDENTITY || desc.DesktopCoordinates.right < Right ||
                    desc.DesktopCoordinates.bottom < Bottom)
                    return DXGI_ERROR_UNSUPPORTED;
                ComPtr<IDXGIOutput1> captureOutput;
                result = output.As(&captureOutput);
                if (SUCCEEDED(result))
                    result = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
                                               D3D11_SDK_VERSION, &device_, nullptr, &context_);
                if (SUCCEEDED(result))
                    result = captureOutput->DuplicateOutput(device_.Get(), &capture_);
                if (FAILED(result))
                    return result;
                outputWidth_ = desc.DesktopCoordinates.right;
                outputHeight_ = desc.DesktopCoordinates.bottom;
                D3D11_TEXTURE2D_DESC staging{};
                staging.Width = Right - Left;
                staging.Height = Bottom - Top;
                staging.MipLevels = staging.ArraySize = staging.SampleDesc.Count = 1;
                staging.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                staging.Usage = D3D11_USAGE_STAGING;
                staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                result = device_->CreateTexture2D(&staging, nullptr, &staging_);
                if (SUCCEEDED(result))
                    images_.resize(8);
                return result;
            }
        }
    }

    // Actual-app captions can appear at an unknown position. Before any owned
    // root is discoverable, prove the entire owned backdrop is still presented;
    // do not discard an acquired update using an arbitrary small crop.
    HRESULT EnableWholeBackgroundProof() {
        if (!device_ || outputWidth_ <= 0 || outputHeight_ <= 0)
            return E_UNEXPECTED;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = outputWidth_;
        desc.Height = outputHeight_;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        return device_->CreateTexture2D(&desc, nullptr, &wholeBackground_);
    }

    // A verified uniform output needs only its known RGB value. Keep other
    // pre-launch references on the GPU and read back only located regions.
    HRESULT CaptureBaseline(bool requireBackground = false) {
        baselineUniform_ = false;
        using Microsoft::WRL::ComPtr;
        if (!capture_ || !device_ || !context_)
            return E_UNEXPECTED;
        for (unsigned attempt = 0; attempt < 5; ++attempt) {
            DXGI_OUTDUPL_FRAME_INFO info{};
            ComPtr<IDXGIResource> resource;
            auto result = capture_->AcquireNextFrame(100, &info, &resource);
            if (result == DXGI_ERROR_WAIT_TIMEOUT)
                continue;
            if (FAILED(result))
                return result;
            ComPtr<ID3D11Texture2D> desktop;
            result = resource.As(&desktop);
            if (SUCCEEDED(result)) {
                if (requireBackground) {
                    result = wholeBackground_ ? CheckWholeBackground(desktop.Get(), info) : E_UNEXPECTED;
                    baselineUniform_ = SUCCEEDED(result);
                    capture_->ReleaseFrame();
                    return result;
                }
                D3D11_TEXTURE2D_DESC desc{};
                desktop->GetDesc(&desc);
                desc.Usage = D3D11_USAGE_DEFAULT;
                desc.BindFlags = desc.CPUAccessFlags = desc.MiscFlags = 0;
                result = device_->CreateTexture2D(&desc, nullptr, &baseline_);
                if (SUCCEEDED(result)) {
                    context_->CopyResource(baseline_.Get(), desktop.Get());
                    staging_->GetDesc(&desc);
                    result = device_->CreateTexture2D(&desc, nullptr, &baselineStaging_);
                }
            }
            capture_->ReleaseFrame();
            return result;
        }
        return DXGI_ERROR_WAIT_TIMEOUT;
    }

    // An identical repaint may never generate a second DXGI update.
    // Retain the latest fully verified frame as a constant RGB reference.
    bool RetainVerifiedBackground() {
        baselineUniform_ = latestFrameWasUniform_;
        return baselineUniform_;
    }

    // Retain a composed owner frame in memory for popup diagnostics.
    HRESULT CaptureOwnerReference() {
        if (!wholeBackground_)
            return E_UNEXPECTED;
        const auto capture = CaptureBaseline();
        if (FAILED(capture))
            return capture;
        context_->CopyResource(wholeBackground_.Get(), baseline_.Get());
        return RetainOwnerReference();
    }

    HRESULT RetainOwnerReference() {
        ownerReference_.resize(size_t(outputWidth_) * outputHeight_);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const auto result = context_->Map(wholeBackground_.Get(), 0, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(result))
            return result;
        const size_t width = outputWidth_;
        for (size_t y = 0; y < size_t(outputHeight_); ++y) {
            std::memcpy(ownerReference_.data() + y * width,
                        static_cast<const BYTE *>(mapped.pData) + y * mapped.RowPitch, width * sizeof(uint32_t));
        }
        context_->Unmap(wholeBackground_.Get(), 0);
        return S_OK;
    }

    LONG OutputWidth() const {
        return outputWidth_;
    }

    bool ContainsCrop(POINT origin) const {
        return origin.x >= 0 && origin.y >= 0 && origin.x <= outputWidth_ - LONG(Right - Left) &&
               origin.y <= outputHeight_ - LONG(Bottom - Top);
    }

    bool VisibleCropOrigin(const RECT &window, POINT &origin) const {
        origin = {window.left < 0 ? 0 : window.left, window.top < 0 ? 0 : window.top};
        return ContainsCrop(origin) && window.right >= origin.x + LONG(Right - Left) &&
               window.bottom >= origin.y + LONG(Bottom - Top);
    }

    enum class Frame {
        NoUpdate,
        Background,
        Styled,
        Changed,
        Unavailable,
        Auxiliary
    };

    static bool ProvenCaptionPrefix(Frame frame, UINT updates, bool blocked, bool verifiedAuxiliary) {
        if (updates != 1)
            return false;
        if (frame == Frame::Background)
            return !blocked || verifiedAuxiliary;
        return frame == Frame::Auxiliary && verifiedAuxiliary;
    }
    struct AdditionalCrop {
        POINT origin{};
        Frame frame{Frame::Unavailable};
        std::vector<BYTE> pixels;
    };
    enum class UpdateRegion {
        Unknown,
        OutsideCrop,
        IntersectsCrop
    };
    struct SampleDiagnostics {
        UpdateRegion updateRegion{UpdateRegion::Unknown};
        LONGLONG acquireTicks{};
        LONGLONG mapTicks{};
        RECT ownerReferenceDifference{};
        RECT desktopUpdateBounds{};
        bool desktopUpdateRectsCoalesced{}, fullBackdropMatched{};
    };
    struct ClientSample {
        // Physical pixels relative to the captured region.
        UINT left{40}, top{90}, right{180}, bottom{150};
        uint32_t color{0x3f73d0};
        UINT minimum{1500}, matched{};
    };
    Frame Sample(UINT timeout, UINT &updates, LARGE_INTEGER *presented = nullptr, ClientSample *client = nullptr,
                 const std::function<bool(POINT &)> &locate = {}, ClientSample *retained = nullptr,
                 const std::function<Frame(const void *, UINT)> &classify = {},
                 const std::function<bool()> &wholeBackground = {}, SampleDiagnostics *diagnostics = nullptr,
                 const RECT *auxiliaryBounds = nullptr, std::vector<AdditionalCrop> *additional = nullptr,
                 bool confirmBackdropCrop = false) {
        using Microsoft::WRL::ComPtr;
        DXGI_OUTDUPL_FRAME_INFO info{};
        ComPtr<IDXGIResource> pixels;
        LARGE_INTEGER began{}, completed{};
        if (diagnostics) {
            *diagnostics = {};
            QueryPerformanceCounter(&began);
        }
        const auto result = capture_->AcquireNextFrame(timeout, &info, &pixels);
        if (diagnostics) {
            QueryPerformanceCounter(&completed);
            diagnostics->acquireTicks = completed.QuadPart - began.QuadPart;
        }
        if (result == DXGI_ERROR_WAIT_TIMEOUT)
            return Frame::NoUpdate;
        if (FAILED(result)) {
            latestFrameWasUniform_ = false;
            return Frame::Unavailable;
        }
        Frame frame = Frame::NoUpdate;
        if (info.LastPresentTime.QuadPart) {
            latestFrameWasUniform_ = false;
            updates = info.AccumulatedFrames;
            if (presented)
                *presented = info.LastPresentTime;
            POINT origin{Left, Top};
            if (locate && !locate(origin)) {
                capture_->ReleaseFrame();
                return Frame::NoUpdate;
            }
            if (wholeBackground && wholeBackground()) {
                ComPtr<ID3D11Texture2D> desktop;
                auto proof = pixels.As(&desktop);
                if (SUCCEEDED(proof))
                    proof = wholeBackground_
                                ? CheckWholeBackground(desktop.Get(), info, updates == 1 ? auxiliaryBounds : nullptr,
                                                       diagnostics ? &diagnostics->ownerReferenceDifference : nullptr)
                                : E_UNEXPECTED;
                if (diagnostics && proof == HRESULT_FROM_WIN32(ERROR_INVALID_DATA) &&
                    !IsRectEmpty(&diagnostics->ownerReferenceDifference)) {
                    ReadUpdateRegion(info, origin, &diagnostics->desktopUpdateBounds);
                    diagnostics->desktopUpdateRectsCoalesced = info.RectsCoalesced != FALSE;
                }
                capture_->ReleaseFrame();
                if (proof == S_FALSE)
                    return Frame::Auxiliary;
                if (SUCCEEDED(proof)) {
                    latestFrameWasUniform_ = true;
                    return Frame::Background;
                }
                return proof == HRESULT_FROM_WIN32(ERROR_INVALID_DATA) ? Frame::Changed : Frame::Unavailable;
            }
            if (!ContainsCrop(origin)) {
                capture_->ReleaseFrame();
                return Frame::Unavailable;
            }
            if (diagnostics && updates > 1)
                diagnostics->updateRegion = ReadUpdateRegion(info, origin);
            ComPtr<ID3D11Texture2D> desktop;
            frame = Frame::Unavailable;
            if (SUCCEEDED(pixels.As(&desktop))) {
                const D3D11_BOX region{
                    UINT(origin.x), UINT(origin.y), 0, UINT(origin.x) + Right - Left, UINT(origin.y) + Bottom - Top, 1};
                context_->CopySubresourceRegion(staging_.Get(), 0, 0, 0, 0, desktop.Get(), 0, &region);
                D3D11_MAPPED_SUBRESOURCE map{};
                if (diagnostics)
                    QueryPerformanceCounter(&began);
                const auto mapped = context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &map);
                if (diagnostics) {
                    QueryPerformanceCounter(&completed);
                    diagnostics->mapTicks = completed.QuadPart - began.QuadPart;
                }
                if (SUCCEEDED(mapped)) {
                    frame = classify ? classify(map.pData, map.RowPitch) : Classify(map);
                    if (locate && baselineUniform_) {
                        // The full output was proven constant before launch.
                        // No second GPU readback is needed for that reference.
                        if (IsUniformBackground(map))
                            frame = Frame::Background;
                    } else if (locate && baseline_ && baselineStaging_) {
                        context_->CopySubresourceRegion(baselineStaging_.Get(), 0, 0, 0, 0, baseline_.Get(), 0,
                                                        &region);
                        D3D11_MAPPED_SUBRESOURCE background{};
                        if (SUCCEEDED(context_->Map(baselineStaging_.Get(), 0, D3D11_MAP_READ, 0, &background))) {
                            // Compare displayed RGB colors, not the alpha byte.
                            // This does not diagnose earlier reference mismatches.
                            if (SameCropColors(map, background))
                                frame = Frame::Background;
                            context_->Unmap(baselineStaging_.Get(), 0);
                        } else
                            frame = Frame::Unavailable;
                    }
                    for (auto probe : {client, retained})
                        if (probe) {
                            probe->matched = 0;
                            for (UINT y = probe->top; y < probe->bottom && y < Bottom - Top; ++y) {
                                const auto row = reinterpret_cast<const uint32_t *>(
                                    static_cast<const BYTE *>(map.pData) + y * map.RowPitch);
                                for (UINT x = probe->left; x < probe->right && x < Right - Left; ++x)
                                    probe->matched += (row[x] & 0xffffffu) == probe->color;
                            }
                        }
                    if (presented &&
                        (frame == Frame::Changed ||
                         (frame == Frame::Styled && ((client && client->matched < client->minimum) ||
                                                     (retained && retained->matched < retained->minimum)))) &&
                        samples_ < images_.size()) {
                        auto &image = images_[samples_++];
                        for (UINT y = 0; y < Bottom - Top; ++y)
                            std::memcpy(image.data() + y * (Right - Left),
                                        static_cast<const BYTE *>(map.pData) + y * map.RowPitch,
                                        (Right - Left) * sizeof(uint32_t));
                    }
                    context_->Unmap(staging_.Get(), 0);
                }
                if (confirmBackdropCrop && diagnostics && frame == Frame::Background && updates == 1 &&
                    wholeBackground_ && baselineUniform_ && ownerReference_.empty()) {
                    // Window enumeration can see an HWND newer than the acquired frame.
                    // A crop alone cannot distinguish that race from a partial first draw.
                    diagnostics->fullBackdropMatched = CheckWholeBackground(desktop.Get(), info) == S_OK;
                }
                if (additional && baselineUniform_)
                    for (auto &crop : *additional)
                        ReadAdditionalCrop(desktop.Get(), crop);
            }
        }
        capture_->ReleaseFrame();
        return frame;
    }

    static constexpr UINT Left = 260, Top = 220, Right = 460, Bottom = 380;
    static constexpr COLORREF Background = RGB(13, 185, 161);

    using EdgePixels = std::array<BYTE, size_t(Right - Left) * (Bottom - Top) * 4>;

    template <class Locate>
    Frame SampleEdgePair(UINT timeout, UINT &updates, LARGE_INTEGER &presented, Locate locate, EdgePixels &left,
                         EdgePixels &right) {
        constexpr UINT width = Right - Left, height = Bottom - Top;
        constexpr size_t stride = size_t(width) * 4;
        if (!edgeStaging_) {
            D3D11_TEXTURE2D_DESC desc{};
            staging_->GetDesc(&desc);
            desc.Width = width * 2;
            if (FAILED(device_->CreateTexture2D(&desc, nullptr, &edgeStaging_)))
                return Frame::Unavailable;
        }
        DXGI_OUTDUPL_FRAME_INFO info{};
        Microsoft::WRL::ComPtr<IDXGIResource> resource;
        const auto acquired = capture_->AcquireNextFrame(timeout, &info, &resource);
        if (acquired == DXGI_ERROR_WAIT_TIMEOUT)
            return Frame::NoUpdate;
        if (FAILED(acquired)) {
            latestFrameWasUniform_ = false;
            return Frame::Unavailable;
        }
        struct ReleaseFrame {
            IDXGIOutputDuplication *capture;
            ~ReleaseFrame() {
                capture->ReleaseFrame();
            }
        } release{capture_.Get()};

        if (!info.LastPresentTime.QuadPart)
            return Frame::NoUpdate;
        latestFrameWasUniform_ = false;
        updates = info.AccumulatedFrames;
        presented = info.LastPresentTime;
        std::array<POINT, 2> origins{};
        if (!locate(origins[0], origins[1]))
            return Frame::NoUpdate;
        if (!ContainsCrop(origins[0]) || !ContainsCrop(origins[1]))
            return Frame::Unavailable;

        Microsoft::WRL::ComPtr<ID3D11Texture2D> desktop;
        if (FAILED(resource.As(&desktop)))
            return Frame::Unavailable;
        for (UINT edge = 0; edge < origins.size(); ++edge) {
            const auto x = static_cast<UINT>(origins[edge].x);
            const auto y = static_cast<UINT>(origins[edge].y);
            const D3D11_BOX region{x, y, 0, x + width, y + height, 1};
            context_->CopySubresourceRegion(edgeStaging_.Get(), 0, edge * width, 0, 0, desktop.Get(), 0, &region);
        }
        const bool compareBaseline = !baselineUniform_ && baseline_ && baselineStaging_;
        if (compareBaseline) {
            const auto x = static_cast<UINT>(origins[0].x);
            const auto y = static_cast<UINT>(origins[0].y);
            const D3D11_BOX region{x, y, 0, x + width, y + height, 1};
            context_->CopySubresourceRegion(baselineStaging_.Get(), 0, 0, 0, 0, baseline_.Get(), 0, &region);
        }
        // Submit both edge copies before waiting for the CPU mapping.
        D3D11_MAPPED_SUBRESOURCE map{};
        if (FAILED(context_->Map(edgeStaging_.Get(), 0, D3D11_MAP_READ, 0, &map)))
            return Frame::Unavailable;
        auto rightMap = map;
        rightMap.pData = static_cast<BYTE *>(map.pData) + stride;
        auto frame = (baselineUniform_ && IsUniformBackground(map)) || IsUniformBackground(rightMap) ? Frame::Background
                                                                                                     : Frame::Changed;
        if (frame == Frame::Changed && compareBaseline) {
            D3D11_MAPPED_SUBRESOURCE background{};
            if (SUCCEEDED(context_->Map(baselineStaging_.Get(), 0, D3D11_MAP_READ, 0, &background))) {
                if (SameCropColors(map, background))
                    frame = Frame::Background;
                context_->Unmap(baselineStaging_.Get(), 0);
            } else {
                frame = Frame::Unavailable;
            }
        }
        if (frame == Frame::Changed) {
            for (UINT y = 0; y < height; ++y) {
                const auto row = static_cast<const BYTE *>(map.pData) + size_t(y) * map.RowPitch;
                std::memcpy(left.data() + y * stride, row, stride);
                std::memcpy(right.data() + y * stride, row + stride, stride);
            }
        }
        context_->Unmap(edgeStaging_.Get(), 0);
        return frame;
    }

    void SaveChanged(const std::filesystem::path &path) {
        BITMAPFILEHEADER file{};
        file.bfType = 0x4d42;
        file.bfOffBits = sizeof(file) + sizeof(BITMAPINFOHEADER);
        file.bfSize = file.bfOffBits + sizeof(images_[0]);
        BITMAPINFOHEADER info{};
        info.biSize = sizeof(info);
        info.biWidth = Right - Left;
        info.biHeight = -static_cast<LONG>(Bottom - Top);
        info.biPlanes = 1;
        info.biBitCount = 32;
        for (size_t i = 0; i < samples_; ++i) {
            auto output = path;
            output += L"-" + std::to_wstring(i) + L".bmp";
            std::ofstream stream(output, std::ios::binary);
            stream.write(reinterpret_cast<const char *>(&file), sizeof(file));
            stream.write(reinterpret_cast<const char *>(&info), sizeof(info));
            stream.write(reinterpret_cast<const char *>(images_[i].data()), sizeof(images_[i]));
        }
        samples_ = 0;
    }

  private:
    static bool SameCropColors(const D3D11_MAPPED_SUBRESOURCE &first, const D3D11_MAPPED_SUBRESOURCE &second) {
        for (UINT y = 0; y < Bottom - Top; ++y) {
            const auto row =
                reinterpret_cast<const uint32_t *>(static_cast<const BYTE *>(first.pData) + size_t(y) * first.RowPitch);
            const auto reference = reinterpret_cast<const uint32_t *>(static_cast<const BYTE *>(second.pData) +
                                                                      size_t(y) * second.RowPitch);
            for (UINT x = 0; x < Right - Left; ++x)
                if (((row[x] ^ reference[x]) & 0xffffffu) != 0)
                    return false;
        }
        return true;
    }

    static bool IsUniformBackground(const D3D11_MAPPED_SUBRESOURCE &map) {
        for (UINT y = 0; y < Bottom - Top; ++y) {
            const auto row =
                reinterpret_cast<const uint32_t *>(static_cast<const BYTE *>(map.pData) + size_t(y) * map.RowPitch);
            for (UINT x = 0; x < Right - Left; ++x)
                if ((row[x] & 0xffffffu) != 0x0db9a1u)
                    return false;
        }
        return true;
    }

    void ReadAdditionalCrop(ID3D11Texture2D *desktop, AdditionalCrop &crop) {
        crop.frame = Frame::Unavailable;
        if (!ContainsCrop(crop.origin))
            return;
        constexpr UINT width = Right - Left, height = Bottom - Top;
        const auto x = static_cast<UINT>(crop.origin.x), y = static_cast<UINT>(crop.origin.y);
        const D3D11_BOX region{x, y, 0, x + width, y + height, 1};
        context_->CopySubresourceRegion(staging_.Get(), 0, 0, 0, 0, desktop, 0, &region);
        D3D11_MAPPED_SUBRESOURCE map{};
        if (FAILED(context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &map)))
            return;
        crop.frame = IsUniformBackground(map) ? Frame::Background : Frame::Changed;
        if (crop.frame == Frame::Changed) {
            const size_t rowBytes = size_t(width) * 4;
            crop.pixels.resize(rowBytes * height);
            for (UINT row = 0; row < height; ++row)
                std::memcpy(crop.pixels.data() + row * rowBytes,
                            static_cast<const BYTE *>(map.pData) + size_t(row) * map.RowPitch, rowBytes);
        }
        context_->Unmap(staging_.Get(), 0);
    }

    static Frame Classify(const D3D11_MAPPED_SUBRESOURCE &map) {
        constexpr auto background = 0x0db9a1u;
        constexpr std::array buttonColors{0xff5f57u, 0xffbd2eu, 0x28c840u};
        unsigned changed{}, inactive{};
        std::array<unsigned, 3> active{};
        for (UINT y = 0; y < Bottom - Top; ++y) {
            const auto row =
                reinterpret_cast<const uint32_t *>(static_cast<const BYTE *>(map.pData) + y * map.RowPitch);
            for (UINT x = 0; x < Right - Left; ++x) {
                const auto pixel = row[x] & 0xffffffu;
                changed += pixel != background;
                if (y >= 70 || x >= 140)
                    continue;
                inactive += pixel == 0x969696u;
                for (size_t i = 0; i < active.size(); ++i)
                    active[i] += pixel == buttonColors[i];
            }
        }
        if (!changed)
            return Frame::Background;
        if (inactive >= 48 || (active[0] >= 16 && active[1] >= 16 && active[2] >= 16))
            return Frame::Styled;
        return Frame::Changed;
    }

    HRESULT CheckWholeBackground(ID3D11Texture2D *desktop, const DXGI_OUTDUPL_FRAME_INFO &info,
                                 const RECT *auxiliaryBounds = nullptr, RECT *ownerDifference = nullptr) {
        D3D11_TEXTURE2D_DESC source{};
        desktop->GetDesc(&source);
        if (source.Width != UINT(outputWidth_) || source.Height != UINT(outputHeight_)) {
            std::cout << "background-texture-size=" << source.Width << 'x' << source.Height
                      << " output-size=" << outputWidth_ << 'x' << outputHeight_ << std::endl;
            return DXGI_ERROR_UNSUPPORTED;
        }
        context_->CopyResource(wholeBackground_.Get(), desktop);
        D3D11_MAPPED_SUBRESOURCE map{};
        const auto result = context_->Map(wholeBackground_.Get(), 0, D3D11_MAP_READ, 0, &map);
        if (FAILED(result))
            return result;

        styler::testing::StartupBackgroundCoverage coverage(auxiliaryBounds);
        const auto pixels = static_cast<const BYTE *>(map.pData);
        for (LONG y = 0; y < outputHeight_; ++y) {
            const auto row = reinterpret_cast<const uint32_t *>(pixels + size_t(y) * map.RowPitch);
            const auto reference =
                ownerReference_.empty() ? nullptr : ownerReference_.data() + size_t(y) * outputWidth_;
            if (reference && !std::memcmp(row, reference, size_t(outputWidth_) * sizeof(uint32_t)))
                continue;

            LONG firstDifference = outputWidth_, lastDifference = -1;
            for (LONG x = 0; x < outputWidth_; ++x) {
                const auto color = row[x] & 0xffffffu;
                const auto expected = reference ? reference[x] & 0xffffffu : 0x0db9a1u;
                if (color == expected || coverage.AcceptDifference({x, y}))
                    continue;
                if (ownerDifference && reference) {
                    firstDifference = std::min(firstDifference, x);
                    lastDifference = x;
                    continue;
                }
                if (backgroundDiagnostics_ < 8) {
                    ++backgroundDiagnostics_;
                    POINT pointer{};
                    GetCursorPos(&pointer);
                    const auto middle =
                        reinterpret_cast<const uint32_t *>(pixels + size_t(outputHeight_ / 2) * map.RowPitch);
                    std::cout << "background-mismatch=" << x << ',' << y << " rgb=" << color
                              << " center-rgb=" << (middle[outputWidth_ / 2] & 0xffffffu) << " output=" << outputWidth_
                              << 'x' << outputHeight_ << " screen=" << GetSystemMetrics(SM_CXSCREEN) << 'x'
                              << GetSystemMetrics(SM_CYSCREEN) << " cursor=" << pointer.x << ',' << pointer.y
                              << " pointer-separate=" << info.PointerPosition.Visible << std::endl;
                }
                context_->Unmap(wholeBackground_.Get(), 0);
                return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
            }
            if (lastDifference >= firstDifference) {
                const RECT rowDifference{firstDifference, y, lastDifference + 1, y + 1};
                UnionRect(ownerDifference, ownerDifference, &rowDifference);
            }
        }
        context_->Unmap(wholeBackground_.Get(), 0);
        if (ownerDifference && !IsRectEmpty(ownerDifference))
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        return coverage.Changed() ? S_FALSE : S_OK;
    }

    UpdateRegion ReadUpdateRegion(const DXGI_OUTDUPL_FRAME_INFO &info, POINT origin, RECT *bounds = nullptr) {
        if (!info.TotalMetadataBufferSize)
            return UpdateRegion::Unknown;
        std::array<RECT, 128> dirty{};
        std::array<DXGI_OUTDUPL_MOVE_RECT, 64> moved{};
        UINT dirtyBytes{}, movedBytes{};
        if (FAILED(capture_->GetFrameDirtyRects(sizeof(dirty), dirty.data(), &dirtyBytes)) ||
            FAILED(capture_->GetFrameMoveRects(sizeof(moved), moved.data(), &movedBytes)) ||
            dirtyBytes > sizeof(dirty) || dirtyBytes % sizeof(RECT) || movedBytes > sizeof(moved) ||
            movedBytes % sizeof(DXGI_OUTDUPL_MOVE_RECT) || (!dirtyBytes && !movedBytes))
            return UpdateRegion::Unknown;
        const RECT crop{origin.x, origin.y, origin.x + LONG(Right - Left), origin.y + LONG(Bottom - Top)};
        bool intersectsCrop{};
        auto include = [&](const RECT &rect) {
            RECT overlap{};
            intersectsCrop |= IntersectRect(&overlap, &crop, &rect) != FALSE;
            if (bounds)
                UnionRect(bounds, bounds, &rect);
        };
        for (UINT index = 0; index < dirtyBytes / sizeof(RECT); ++index)
            include(dirty[index]);
        for (UINT index = 0; index < movedBytes / sizeof(DXGI_OUTDUPL_MOVE_RECT); ++index) {
            const auto &move = moved[index];
            const auto &destination = move.DestinationRect;
            const RECT source{move.SourcePoint.x, move.SourcePoint.y,
                              move.SourcePoint.x + destination.right - destination.left,
                              move.SourcePoint.y + destination.bottom - destination.top};
            include(source);
            include(destination);
        }
        return intersectsCrop ? UpdateRegion::IntersectsCrop : UpdateRegion::OutsideCrop;
    }

    unsigned backgroundDiagnostics_{};
    bool baselineUniform_{}, latestFrameWasUniform_{};
    LONG outputWidth_{}, outputHeight_{};
    size_t samples_{};
    std::vector<std::array<uint32_t, (Right - Left) * (Bottom - Top)>> images_;
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGIOutputDuplication> capture_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging_, edgeStaging_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> baseline_, baselineStaging_, wholeBackground_;
    std::vector<uint32_t> ownerReference_;
};
