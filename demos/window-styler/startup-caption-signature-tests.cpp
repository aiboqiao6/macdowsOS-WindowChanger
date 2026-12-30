#include "startup-caption-signature.h"
#include "startup-presentation-tests.h"
#include "startup-region-attribution.h"
#include <dwmapi.h>
#include <string_view>
#include <iostream>

namespace {
bool backgroundMarker{};
LRESULT CALLBACK BackgroundProofWindow(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_PAINT) {
        PAINTSTRUCT paint{};
        auto dc = BeginPaint(window, &paint);
        RECT client{};
        GetClientRect(window, &client);
        auto brush = CreateSolidBrush(PresentedStartup::Background);
        FillRect(dc, &client, brush);
        DeleteObject(brush);
        if (backgroundMarker) {
            RECT outsideCrop{32, 32, 96, 96};
            auto mark = CreateSolidBrush(RGB(201, 41, 85));
            FillRect(dc, &outsideCrop, mark);
            DeleteObject(mark);
        }
        EndPaint(window, &paint);
        return 0;
    }
    return DefWindowProcW(window, message, wp, lp);
}
int RunBackgroundProof() {
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *message) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << message << std::endl;
        return ok;
    };
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    PresentedStartup capture;
    if (!check(SUCCEEDED(capture.Initialize()) && SUCCEEDED(capture.EnableWholeBackgroundProof()),
               "initialize full owned-background proof"))
        return 1;
    constexpr LONG width = PresentedStartup::Right - PresentedStartup::Left;
    constexpr LONG height = PresentedStartup::Bottom - PresentedStartup::Top;
    const POINT last{GetSystemMetrics(SM_CXSCREEN) - width, GetSystemMetrics(SM_CYSCREEN) - height};
    check(capture.ContainsCrop({0, 0}) && capture.ContainsCrop(last),
          "accept fixed crops through the last complete output position");
    check(!capture.ContainsCrop({-1, 0}) && !capture.ContainsCrop({0, -1}) &&
              !capture.ContainsCrop({last.x + 1, last.y}) && !capture.ContainsCrop({last.x, last.y + 1}),
          "reject crops crossing any edge of the duplicated output");
    POINT origin{};
    check(capture.VisibleCropOrigin({-11, -11, width + 1, height + 1}, origin) && origin.x == 0 && origin.y == 0,
          "locate a whole visible crop inside maximized bounds with invisible negative borders");
    check(!capture.VisibleCropOrigin({-11, -11, width - 1, height + 1}, origin) &&
              !capture.VisibleCropOrigin({last.x + 1, last.y, last.x + width + 1, last.y + height}, origin),
          "reject windows with insufficient visible pixels for a complete crop");
    const auto instance = GetModuleHandleW(nullptr);
    constexpr auto name = L"WindowChanger.BackgroundProof.Owned";
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpfnWndProc = BackgroundProofWindow;
    cls.lpszClassName = name;
    if (!check(RegisterClassW(&cls) != 0, "register only the proof window"))
        return 1;
    auto window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, name, L"", WS_POPUP, 0, 0,
                                  GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), nullptr, nullptr,
                                  instance, nullptr);
    if (window) {
        ShowWindow(window, SW_SHOWNOACTIVATE);
        UpdateWindow(window);
        DwmFlush();
    }
    bool cropReadBeforeLocation{};
    auto await = [&](PresentedStartup::Frame expected) {
        const auto until = GetTickCount64() + 1500;
        while (GetTickCount64() < until) {
            UINT updates{};
            const auto frame = capture.Sample(
                16, updates, nullptr, nullptr, {}, nullptr,
                [&](const void *, UINT) {
                    cropReadBeforeLocation = true;
                    return PresentedStartup::Frame::Changed;
                },
                [] { return true; });
            if (frame == expected)
                return true;
            if (frame == PresentedStartup::Frame::Unavailable)
                return false;
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        return false;
    };
    if (check(window != nullptr, "create only a temporary full-screen owned background")) {
        check(await(PresentedStartup::Frame::Background),
              "prove the complete owned background before a target is located");
        backgroundMarker = true;
        InvalidateRect(window, nullptr, FALSE);
        UpdateWindow(window);
        DwmFlush();
        check(await(PresentedStartup::Frame::Changed),
              "detect an update outside the local caption crop rather than accepting background");
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        DwmFlush();
        check(capture.CaptureBaseline(true) == HRESULT_FROM_WIN32(ERROR_INVALID_DATA),
              "reject a baseline with a changed pixel outside the local caption crop");
        backgroundMarker = false;
        InvalidateRect(window, nullptr, FALSE);
        UpdateWindow(window);
        DwmFlush();
        check(await(PresentedStartup::Frame::Background),
              "accept the complete background only after every changed pixel is restored");
        const RECT screen{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        const auto overlay = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED, name,
                                             L"", WS_POPUP, 100, 100, 128, 128, nullptr, nullptr, instance, nullptr);
        if (check(overlay && SetLayeredWindowAttributes(overlay, 0, 0, LWA_ALPHA),
                  "create an overlapping test surface with zero composed opacity")) {
            backgroundMarker = true;
            ShowWindow(overlay, SW_SHOWNOACTIVATE);
            UpdateWindow(overlay);
            DwmFlush();
            backgroundMarker = false;
            HWND blocker{};
            check(!styler::testing::UncoveredStartupRegion(window, screen, &blocker) && blocker == overlay,
                  "window metadata reports an overlap even at zero opacity");
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            DwmFlush();
            check(await(PresentedStartup::Frame::Background),
                  "prove the full unchanged compositor image behind the zero-opacity surface");
            check(SetLayeredWindowAttributes(overlay, 0, 255, LWA_ALPHA) != FALSE,
                  "make the same overlapping HWND opaque");
            backgroundMarker = true;
            RedrawWindow(overlay, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            DwmFlush();
            backgroundMarker = false;
            check(await(PresentedStartup::Frame::Changed),
                  "reject the same metadata overlap once it changes compositor pixels");
        }
        if (overlay) {
            DestroyWindow(overlay);
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            DwmFlush();
            check(await(PresentedStartup::Frame::Background),
                  "restore the reference background after the overlapping surface closes");
        }
        check(!cropReadBeforeLocation,
              "prove the whole background without reading or classifying an unowned caption crop");
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        DwmFlush();
        check(SUCCEEDED(capture.CaptureBaseline(true)),
              "retain a baseline only after the entire owned output is background again");
        auto relocated = [&](PresentedStartup::Frame expected) {
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            DwmFlush();
            const auto until = GetTickCount64() + 1500;
            while (GetTickCount64() < until) {
                UINT updates{};
                const auto frame = capture.Sample(
                    16, updates, nullptr, nullptr,
                    [](POINT &origin) {
                        origin = {0, 0};
                        return true;
                    },
                    nullptr, [](const void *, UINT) { return PresentedStartup::Frame::Changed; });
                if (frame == expected)
                    return true;
                if (frame == PresentedStartup::Frame::Unavailable)
                    return false;
            }
            return false;
        };
        check(relocated(PresentedStartup::Frame::Background),
              "prove an arbitrary relocated crop from the verified uniform background");
        backgroundMarker = true;
        check(relocated(PresentedStartup::Frame::Changed),
              "a changed relocated crop cannot be hidden by the uniform background reference");
        auto confirmBackdrop = [&](bool expected) {
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            DwmFlush();
            const auto until = GetTickCount64() + 1500;
            while (GetTickCount64() < until) {
                UINT updates{};
                PresentedStartup::SampleDiagnostics diagnostics{};
                const auto frame = capture.Sample(
                    16, updates, nullptr, nullptr,
                    [](POINT &position) {
                        position = {PresentedStartup::Left, PresentedStartup::Top};
                        return true;
                    },
                    nullptr, {}, {}, &diagnostics, nullptr, nullptr, true);
                if (frame == PresentedStartup::Frame::Background && updates == 1 &&
                    diagnostics.fullBackdropMatched == expected)
                    return true;
                if (frame == PresentedStartup::Frame::Unavailable)
                    return false;
            }
            return false;
        };
        check(confirmBackdrop(false), "a blank caption crop cannot prove the backdrop when pixels outside it changed");
        backgroundMarker = false;
        if (check(confirmBackdrop(true),
                  "a blank caption crop backed by the whole output confirms a background update") &&
            check(SUCCEEDED(capture.RetainOwnerReference()),
                  "retain the exact composed reference for owner comparisons")) {
            const auto awaitReference = [&](bool changed) {
                backgroundMarker = changed;
                RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
                DwmFlush();
                const auto until = GetTickCount64() + 1500;
                const RECT marker{32, 32, 96, 96};
                while (GetTickCount64() < until) {
                    UINT updates{};
                    PresentedStartup::SampleDiagnostics diagnostics{};
                    const auto frame = capture.Sample(
                        16, updates, nullptr, nullptr, {}, nullptr, {}, [] { return true; }, &diagnostics);
                    if (frame == PresentedStartup::Frame::Unavailable)
                        return false;
                    if (changed && frame == PresentedStartup::Frame::Changed &&
                        EqualRect(&marker, &diagnostics.ownerReferenceDifference))
                        return true;
                    if (!changed && frame == PresentedStartup::Frame::Background)
                        return true;
                }
                return false;
            };
            check(awaitReference(true), "owner comparison bounds exactly match the changed rows");
            check(awaitReference(false), "owner comparison recognizes the restored output");
        }
        DestroyWindow(window);
    }
    check(UnregisterClassW(name, instance) != 0, "release the owned proof window class");
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
} // namespace

int main(int argc, char **argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--background-proof")
        return RunBackgroundProof();
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *message) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << message << std::endl;
    };
    constexpr UINT width = 200, height = 160;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -LONG(height);
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    auto dc = CreateCompatibleDC(nullptr);
    void *bits{};
    auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dc || !bitmap || !bits)
        return 1;
    auto prior = SelectObject(dc, bitmap);
    constexpr std::array<POINT, 3> centers{{{30, 40}, {80, 40}, {130, 40}}};
    auto reset = [&] {
        auto brush = CreateSolidBrush(RGB(245, 245, 245));
        RECT rect{0, 0, LONG(width), LONG(height)};
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
    };
    auto draw = [&](int diameter, int mode, bool rectangles = false, int count = 3, unsigned roles = 0b111) {
        constexpr COLORREF colors[]{RGB(255, 95, 87), RGB(255, 189, 46), RGB(40, 200, 64)};
        constexpr COLORREF borders[]{RGB(222, 73, 65), RGB(218, 159, 35), RGB(30, 166, 48)};
        for (int i = 0; i < count; ++i) {
            if (!(roles & (1u << i)))
                continue;
            const bool colored = mode == 0 || (mode == 2 && i == 0);
            auto fill = CreateSolidBrush(colored ? colors[i] : RGB(150, 150, 150));
            auto pen = CreatePen(PS_SOLID, 1, colored ? borders[i] : RGB(128, 128, 128));
            auto oldFill = SelectObject(dc, fill);
            auto oldPen = SelectObject(dc, pen);
            auto p = centers[i];
            const auto x = p.x - diameter / 2, y = p.y - diameter / 2;
            if (rectangles)
                Rectangle(dc, x, y, x + diameter, y + diameter);
            else
                Ellipse(dc, x, y, x + diameter, y + diameter);
            SelectObject(dc, oldFill);
            SelectObject(dc, oldPen);
            DeleteObject(fill);
            DeleteObject(pen);
        }
        GdiFlush();
    };
    for (auto diameter : {12, 18, 24, 30, 36}) {
        styler::testing::CaptionSignature signature;
        check(signature.Build(centers, diameter, width, height), "build spatial proof for 96 through 288 DPI");
        for (auto mode : {0, 1, 2}) {
            reset();
            draw(diameter, mode);
            check(signature.Matches(bits, width * 4, width, height),
                  "accept three active, inactive, or disabled circular controls");
        }
        reset();
        draw(diameter, 0, true);
        check(!signature.Matches(bits, width * 4, width, height),
              "reject three colored rectangular controls with matching total colors");
        reset();
        draw(diameter, 1, true);
        check(!signature.Matches(bits, width * 4, width, height),
              "reject three gray rectangles with matching fill and border colors");
        reset();
        draw(diameter, 0, false, 2);
        check(!signature.Matches(bits, width * 4, width, height), "reject a missing third button");
        auto gray = CreateSolidBrush(RGB(150, 150, 150));
        RECT region{0, 0, LONG(width), LONG(height)};
        FillRect(dc, &region, gray);
        DeleteObject(gray);
        GdiFlush();
        check(!signature.Matches(bits, width * 4, width, height), "reject a flat gray title or application body");
    }
    {
        styler::testing::CaptionSignature scaled;
        check(scaled.BuildCompositorScaled(centers, 18, width, height),
              "build a DPI-virtualized caption signature at 150 percent");
        for (auto mode : {0, 1, 2}) {
            reset();
            draw(18, mode);
            auto *pixels = static_cast<uint32_t *>(bits);
            // Model compositor resampling by replacing every exact outline color.
            for (UINT i = 0; i < width * height; ++i) {
                const auto color = pixels[i] & 0xffffffu;
                if (color == 0xde4941u || color == 0xda9f23u || color == 0x1ea630u || color == 0x808080u)
                    pixels[i] = 0xdac9c0u;
            }
            check(scaled.Matches(bits, width * 4, width, height), "accept rounded controls with blended outlines");
        }
        reset();
        draw(18, 0, true);
        check(!scaled.Matches(bits, width * 4, width, height), "reject colored rectangles in the scaled caption path");
        reset();
        draw(18, 1, true);
        check(!scaled.Matches(bits, width * 4, width, height), "reject gray rectangles in the scaled caption path");
        reset();
        draw(18, 0, false, 2);
        check(!scaled.Matches(bits, width * 4, width, height), "reject a missing button in the scaled caption path");
        auto clipped = centers;
        clipped[1].x = 5;
        check(!scaled.BuildCompositorScaled(clipped, 18, width, height) &&
                  !scaled.Matches(bits, width * 4, width, height),
              "reject clipped scaled geometry and invalidate older probes");
    }
    {
        styler::testing::CaptionSignature hosted;
        check(hosted.BuildCompositorScaled(centers, 18, width, height, 0b111, true),
              "build the WinUI title signature for three composited circles");
        reset();
        draw(18, 0);
        check(hosted.Matches(bits, width * 4, width, height), "verify the shared palette and WinUI circular geometry");
        auto *pixels = static_cast<uint32_t *>(bits);
        for (UINT i = 0; i < width * height; ++i)
            if ((pixels[i] & 0xffffffu) == 0xffbd2eu)
                pixels[i] = 0xfebc2eu;
        check(!hosted.Matches(bits, width * 4, width, height), "reject the previous yellow");
        reset();
        draw(18, 0, true);
        check(!hosted.Matches(bits, width * 4, width, height), "reject WinUI-colored rectangles");
        reset();
        draw(18, 1);
        check(!hosted.Matches(bits, width * 4, width, height), "reject gray circles for the colored WinUI title");
    }
    {
        styler::testing::CaptionSignature compact;
        auto positions = centers;
        positions[1] = {};
        reset();
        draw(18, 0, false, 3, 0b101);
        check(compact.Build(positions, 18, width, height, 0b101) && compact.Matches(bits, width * 4, width, height),
              "match close and maximize using their roles when minimize is absent");
        reset();
        draw(18, 0, false, 1);
        check(!compact.Matches(bits, width * 4, width, height), "reject a missing required maximize button");
        check(compact.BuildCompositorScaled(positions, 18, width, height, 0b001) &&
                  compact.Matches(bits, width * 4, width, height),
              "match a scaled close-only title without fabricated button geometry");
        check(!compact.Build(positions, 18, width, height, 0b100) && !compact.Matches(bits, width * 4, width, height),
              "reject an invalid command mask and invalidate its predecessor");
    }
    styler::testing::CaptionSignature invalid;
    check(!invalid.Build(centers, 0, width, height), "reject invalid physical diameter");
    auto clipped = centers;
    clipped[0].x = 1;
    check(!invalid.Build(clipped, 12, width, height), "reject a clipped circle without accepting partial evidence");
    check(!invalid.Matches(bits, width * 4, width, height), "a failed build cannot reuse an earlier proof");
    SelectObject(dc, prior);
    DeleteObject(bitmap);
    DeleteDC(dc);
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
