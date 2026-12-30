#pragma once
#include "startup-presentation-tests.h"
#include "startup-region-attribution.h"
#include "startup-owned-windows.h"
#include <iostream>

// Explicit active-desktop experiment. Owns only its small backdrop and observes
// every acquired compositor update; any ambiguity invalidates the whole trial.
class OriginPresentation {
    PresentedStartup capture_;
    HWND backdrop_{};
    HBRUSH brush_{};
    HINSTANCE instance_{GetModuleHandleW(nullptr)};
    static constexpr wchar_t ClassName[] = L"WindowChanger.OriginSession.Backdrop";

  public:
    bool verified{};
    ~OriginPresentation() {
        if (backdrop_)
            DestroyWindow(backdrop_);
        UnregisterClassW(ClassName, instance_);
        if (brush_)
            DeleteObject(brush_);
    }
    template <class Check, class Pump> bool Begin(Check check, Pump pump) {
        if (!check(SUCCEEDED(capture_.Initialize()),
                   "initialize compositor capture before releasing the first-HWND gate"))
            return false;
        brush_ = CreateSolidBrush(PresentedStartup::Background);
        WNDCLASSW cls{};
        cls.hInstance = instance_;
        cls.lpfnWndProc = DefWindowProcW;
        cls.lpszClassName = ClassName;
        cls.hbrBackground = brush_;
        if (!check(brush_ && RegisterClassW(&cls), "register only this experiment's backdrop"))
            return false;
        backdrop_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, ClassName, L"", WS_POPUP,
                                    PresentedStartup::Left - 24, PresentedStartup::Top - 24, 248, 208, nullptr, nullptr,
                                    instance_, nullptr);
        if (!check(backdrop_ != nullptr, "create the owned backdrop over the sampled region"))
            return false;
        ShowWindow(backdrop_, SW_SHOWNOACTIVATE);
        UpdateWindow(backdrop_);
        DwmFlush();
        bool background{};
        const auto end = GetTickCount64() + 1000;
        while (!background && GetTickCount64() < end) {
            UINT count{};
            background = capture_.Sample(16, count) == PresentedStartup::Frame::Background;
            pump();
        }
        if (!check(background, "confirm the owned background before creating any target HWND"))
            return false;
        return check(SUCCEEDED(capture_.CaptureBaseline()), "retain the pre-launch GPU background for attribution");
    }
    template <class Check, class Pump>
    bool Observe(HANDLE job, HANDLE start, const std::filesystem::path &output, Check check, Pump pump,
                 bool originalTitle = false, bool childTitle = false) {
        unsigned styled{}, unstyled{}, blank{}, missed{}, unavailable{}, disappeared{}, occluded{}, misplaced{},
            multiple{}, appearances{}, overwrittenControls{};
        bool visible{};
        HWND firstBlocker{};
        DWORD firstBlockerPid{};
        wchar_t firstBlockerClass[256]{};
        auto locate = [&](POINT &origin) {
            origin = {PresentedStartup::Left, PresentedStartup::Top};
            const RECT region{LONG(PresentedStartup::Left), LONG(PresentedStartup::Top), LONG(PresentedStartup::Right),
                              LONG(PresentedStartup::Bottom)};
            const auto attribution = styler::testing::AttributeStartupRegion(
                backdrop_, region, [&] { return styler::testing::OwnedVisibleWindows(job); });
            multiple += attribution.windows.size() > 1;
            appearances += attribution.appearanceResolved;
            if (attribution.misplaced)
                ++misplaced;
            else if (attribution.target != backdrop_) {
                RECT bounds{};
                if (!GetWindowRect(attribution.target, &bounds) || bounds.left != region.left ||
                    bounds.top != region.top)
                    ++misplaced;
            }
            if (!attribution.uncovered) {
                ++occluded;
                if (!firstBlocker) {
                    firstBlocker = attribution.blocker;
                    GetWindowThreadProcessId(firstBlocker, &firstBlockerPid);
                    GetClassNameW(firstBlocker, firstBlockerClass, ARRAYSIZE(firstBlockerClass));
                }
            }
            // Never discard an acquired frame because attribution is ambiguous.
            return true;
        };
        LARGE_INTEGER frequency{}, began{}, first{};
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&began);
        if (!check(SetEvent(start) != FALSE,
                   "release target creation only after synchronous hooks and capture are ready"))
            return false;
        const auto end = GetTickCount64() + 2000;
        while (GetTickCount64() < end && !unavailable) {
            UINT updates{};
            LARGE_INTEGER presented{};
            PresentedStartup::ClientSample client;
            PresentedStartup::ClientSample retained{170, 10, 195, 35, 0x22aa99, 625};
            if (childTitle) {
                const auto dpi = GetDpiForSystem();
                retained.left = MulDiv(98, dpi, 96);
                retained.right = MulDiv(110, dpi, 96);
                retained.top = MulDiv(5, dpi, 96);
                retained.bottom = MulDiv(20, dpi, 96);
                retained.minimum = (retained.right - retained.left) * (retained.bottom - retained.top);
            }
            const auto frame =
                capture_.Sample(16, updates, &presented, &client, locate, originalTitle ? &retained : nullptr);
            missed += updates > 1 ? updates - 1 : 0;
            unavailable += frame == PresentedStartup::Frame::Unavailable;
            if (frame == PresentedStartup::Frame::Styled || frame == PresentedStartup::Frame::Changed) {
                styled += frame == PresentedStartup::Frame::Styled;
                unstyled += frame == PresentedStartup::Frame::Changed;
                blank += client.matched < client.minimum;
                overwrittenControls += originalTitle && retained.matched < retained.minimum;
                visible = true;
                if (!first.QuadPart)
                    first = presented;
            } else if (frame == PresentedStartup::Frame::Background && visible)
                ++disappeared;
            pump();
        }
        capture_.SaveChanged(output / L"compositor");
        std::cout << "styled=" << styled << "; unstyled=" << unstyled << "; blank-client=" << blank
                  << "; coalesced=" << missed << "; unavailable=" << unavailable << "; disappeared=" << disappeared
                  << "; occluded=" << occluded << "; misplaced=" << misplaced
                  << "; overwritten-controls=" << overwrittenControls << "; multiple-roots=" << multiple
                  << "; owned-appearance-transitions=" << appearances;
        if (first.QuadPart)
            std::cout << "; first-visible-ms=" << (first.QuadPart - began.QuadPart) * 1000.0 / frequency.QuadPart;
        std::cout << std::endl;
        if (firstBlocker)
            std::wcout << L"first-blocker=" << firstBlocker << L"; pid=" << firstBlockerPid << L"; class="
                       << firstBlockerClass << std::endl;
        const bool attributed =
            check(!occluded && !misplaced && !multiple,
                  "every acquired frame remains attributable to the owned fixture without occlusion");
        const bool complete =
            check(!unavailable && !missed, "capture has no unavailable or coalesced compositor updates");
        const bool styledAll = check(styled && !unstyled && !blank && !disappeared,
                                     "every visible compositor sample has the styled caption and blue client");
        const bool retainedAll =
            !originalTitle ||
            check(styled && !overwrittenControls,
                  "all observed original title-control pixels retain their color inside the original row");
        verified = attributed && complete && styledAll && retainedAll;
        std::ofstream pixels(output / L"pixels.json");
        pixels << std::boolalpha << "{\"styled\":" << styled << ",\"unstyled\":" << unstyled
               << ",\"blankClient\":" << blank << ",\"coalesced\":" << missed << ",\"unavailable\":" << unavailable
               << ",\"disappeared\":" << disappeared << ",\"occluded\":" << occluded << ",\"misplaced\":" << misplaced
               << ",\"overwrittenControls\":" << overwrittenControls << ",\"multipleRoots\":" << multiple
               << ",\"compositorFramesVerified\":" << verified << "}" << std::endl;
        return true;
    }
};
