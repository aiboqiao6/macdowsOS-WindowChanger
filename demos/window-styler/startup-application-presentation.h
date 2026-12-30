#pragma once
#include "caption-geometry.h"
#include "startup-caption-signature.h"
#include "startup-native-caption-proof.h"
#include "startup-presentation-tests.h"
#include "startup-owned-windows.h"
#include "startup-region-attribution.h"
#include <iomanip>
#include <iostream>
#include <locale>
#include <map>
#include <optional>
#include <span>

// Manual real-application caption observation. The full-screen owned backdrop
// prevents exporting unrelated desktop pixels; only the owned 200x160 caption
// region is read back. Optional client evidence uses a patch inside the same crop.
class OriginApplicationPresentation {
    PresentedStartup capture_;
    styler::testing::CaptionSignature signature_;
    HWND backdrop_{};
    HBRUSH brush_{};
    HINSTANCE instance_{GetModuleHandleW(nullptr)};
    static constexpr wchar_t Name[] = L"WindowChanger.ActualCaption.Backdrop";
    static LRESULT CALLBACK BackdropProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_SETCURSOR) {
            SetCursor(nullptr);
            return TRUE;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
    struct SurfacePosition {
        HWND hwnd{};
        RECT bounds{};
        DWORD applicationCenter{}, applicationRoles{};
        int physicalWidth{1}, logicalWidth{1};
        int ToPhysical(int logical) const {
            return MulDiv(logical, physicalWidth, logicalWidth);
        }
    };
    struct TitleObservation {
        UINT_PTR placement{};
        HWND publishedSurface{}, acceptedSurface{};
        DWORD lookupError{};
        int rootAwareness{DPI_AWARENESS_INVALID}, surfaceAwareness{DPI_AWARENESS_INVALID};
        UINT surfaceDpi{};
        std::array<LONG, 4> publishedBounds{};
        std::array<wchar_t, 256> caption{};
        bool operator==(const TitleObservation &) const = default;
    };
    static void WriteTitleChildren(std::wofstream &out, HWND root, DWORD rootThread, DWORD pid, UINT dpi,
                                   const RECT &outer, bool inspectInput) {
        const auto edge = [&](LONG x, LONG y) {
            return POINT{outer.left + MulDiv(x, dpi, 96), outer.top + MulDiv(y, dpi, 96)};
        };
        const std::array points{edge(16, 16), edge(36, 16), edge(56, 16), edge(36, 36)};
        const auto deadline = GetTickCount64() + 35;
        unsigned count{};
        for (auto child = GetWindow(root, GW_CHILD); child && count < 64; child = GetWindow(child, GW_HWNDNEXT)) {
            ++count;
            RECT rect{};
            if (!GetWindowRect(child, &rect))
                continue;
            DWORD childPid{};
            const auto childThread = GetWindowThreadProcessId(child, &childPid);
            const auto visible = IsWindowVisible(child);
            const auto style = GetWindowLongPtrW(child, GWL_STYLE);
            const auto extended = GetWindowLongPtrW(child, GWL_EXSTYLE);
            wchar_t type[128]{};
            GetClassNameW(child, type, ARRAYSIZE(type));
            out << L"  child=" << child << L" visible=" << !!visible << L" sameThread=" << (rootThread == childThread)
                << L" bounds=" << rect.left - outer.left << L',' << rect.top - outer.top << L','
                << rect.right - outer.left << L',' << rect.bottom - outer.top << L" style=" << style << L" ex="
                << extended << L" class=" << type;
            if (inspectInput && childPid == pid && childThread == rootThread && visible &&
                std::any_of(points.begin(), points.end(), [&](POINT point) { return PtInRect(&rect, point); })) {
                const auto region = CreateRectRgn(0, 0, 0, 0);
                const auto kind = region ? GetWindowRgn(child, region) : ERROR;
                const bool known = kind != ERROR && !(extended & WS_EX_LAYOUTRTL) &&
                                   AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(root),
                                                                GetWindowDpiAwarenessContext(child));
                out << L" region=" << kind;
                for (const auto point : points) {
                    if (!PtInRect(&rect, point))
                        continue;
                    out << L" point=" << point.x - outer.left << L',' << point.y - outer.top;
                    const bool inside = !known || PtInRegion(region, point.x - rect.left, point.y - rect.top);
                    out << L':' << (known ? (inside ? L"in" : L"out") : L"unknown") << L':';
                    DWORD_PTR hit{};
                    const auto now = GetTickCount64();
                    if (inside && now < deadline && point.x >= SHRT_MIN && point.x <= SHRT_MAX && point.y >= SHRT_MIN &&
                        point.y <= SHRT_MAX &&
                        SendMessageTimeoutW(child, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y),
                                            SMTO_ABORTIFHUNG | SMTO_BLOCK, static_cast<UINT>(deadline - now), &hit)) {
                        out << static_cast<LRESULT>(hit);
                    } else {
                        out << L'?';
                    }
                }
                RECT after{};
                out << L" stable="
                    << (GetWindowThreadProcessId(child, &childPid) == childThread && childPid == pid &&
                        GetParent(child) == root && GetWindowLongPtrW(child, GWL_STYLE) == style &&
                        GetWindowLongPtrW(child, GWL_EXSTYLE) == extended && GetWindowRect(child, &after) &&
                        EqualRect(&rect, &after));
                if (region)
                    DeleteObject(region);
            }
            out << L'\n';
        }
        out.flush();
    }
    SurfacePosition LocateCaptionSurface(HWND root, DWORD thread, DWORD pid, UINT dpi,
                                         TitleObservation *observed = nullptr) const {
        const auto surface = static_cast<HWND>(GetPropW(root, styler::testing::LegacyCaptionSurfaceProperty));
        if (observed) {
            observed->placement = reinterpret_cast<UINT_PTR>(GetPropW(root, styler::chrome::OriginalTitleProperty));
            observed->publishedSurface = surface;
            GetWindowTextW(root, observed->caption.data(), static_cast<int>(observed->caption.size()));
        }
        const auto reject = [observed](DWORD reason) {
            if (observed)
                observed->lookupError = reason;
            return SurfacePosition{};
        };
        const auto awareness = GetAwarenessFromDpiAwarenessContext(GetWindowDpiAwarenessContext(root));
        // Record actual geometry even when the DPI space is unsupported.
        if (observed) {
            observed->rootAwareness = awareness;
            DWORD surfacePid{};
            RECT physical{};
            if (surface && GetWindowThreadProcessId(surface, &surfacePid) == thread && surfacePid == pid &&
                GetWindow(surface, GW_OWNER) == root && GetWindowRect(surface, &physical)) {
                observed->surfaceAwareness = GetAwarenessFromDpiAwarenessContext(GetWindowDpiAwarenessContext(surface));
                observed->surfaceDpi = GetDpiForWindow(surface);
                observed->publishedBounds = {physical.left, physical.top, physical.right, physical.bottom};
            }
        }
        const bool unscaledSystemWindow =
            awareness == DPI_AWARENESS_SYSTEM_AWARE && dpi == GetDpiForWindow(backdrop_) &&
            MonitorFromWindow(root, MONITOR_DEFAULTTONULL) == MonitorFromWindow(backdrop_, MONITOR_DEFAULTTONULL);
        const bool virtualizedWindow = awareness == DPI_AWARENESS_UNAWARE;
        if (!thread || !pid || !dpi ||
            (awareness != DPI_AWARENESS_PER_MONITOR_AWARE && !unscaledSystemWindow && !virtualizedWindow))
            return reject(ERROR_INVALID_PARAMETER);
        if (!surface)
            return reject(ERROR_NOT_FOUND);
        DWORD surfacePid{}, cloaked{};
        RECT bounds{};
        if (GetWindowThreadProcessId(surface, &surfacePid) != thread || surfacePid != pid ||
            GetWindow(surface, GW_OWNER) != root)
            return reject(ERROR_INVALID_WINDOW_HANDLE);
        if (!IsWindowVisible(surface) ||
            FAILED(DwmGetWindowAttribute(surface, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || cloaked)
            return reject(ERROR_INVALID_STATE);
        if ((unscaledSystemWindow && GetDpiForWindow(surface) != dpi) || !GetWindowRect(surface, &bounds) ||
            IsRectEmpty(&bounds))
            return reject(ERROR_INVALID_DATA);
        SurfacePosition position{surface, bounds,
                                 static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(
                                     GetPropW(surface, styler::testing::LegacyCaptionCenterProperty))),
                                 static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(
                                     GetPropW(surface, styler::testing::LegacyCaptionRolesProperty)))};
        if (virtualizedWindow) {
            const auto rootContext = GetWindowDpiAwarenessContext(root);
            const auto monitor = MonitorFromWindow(root, MONITOR_DEFAULTTONULL);
            if (!monitor || monitor != MonitorFromWindow(surface, MONITOR_DEFAULTTONULL) ||
                !AreDpiAwarenessContextsEqual(rootContext, GetWindowDpiAwarenessContext(surface)))
                return reject(ERROR_INVALID_DATA);
            RECT logical{};
            {
                const styler::WindowGeometryScope logicalScope(surface);
                if (!AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(), rootContext) ||
                    !GetWindowRect(surface, &logical) || IsRectEmpty(&logical))
                    return reject(ERROR_INVALID_DATA);
            }
            position.physicalWidth = bounds.right - bounds.left;
            position.logicalWidth = logical.right - logical.left;
            const int expectedHeight = position.ToPhysical(logical.bottom - logical.top);
            const int physicalHeight = bounds.bottom - bounds.top;
            if (expectedHeight < physicalHeight - 1 || expectedHeight > physicalHeight + 1)
                return reject(ERROR_INVALID_DATA);
        }
        if (observed)
            observed->acceptedSurface = surface;
        return position;
    }
    static constexpr size_t MaxSampledRoots = 8;

    bool UpdateExposedBackdrop(std::span<const RECT> windows, bool alternate) const {
        RECT client{};
        POINT origin{};
        if (!GetClientRect(backdrop_, &client) || !ClientToScreen(backdrop_, &origin))
            return false;
        constexpr LONG size = 8;
        if (client.right < size || client.bottom < size)
            return false;
        for (const LONG y : {0L, client.bottom - size})
            for (const LONG x : {0L, client.right - size}) {
                const RECT patch{x, y, x + size, y + size};
                RECT screen = patch, overlap{};
                OffsetRect(&screen, origin.x, origin.y);
                if (std::any_of(
                        windows.begin(), windows.end(),
                        [&](const RECT &window) { return IntersectRect(&overlap, &screen, &window) != FALSE; }) ||
                    !styler::testing::UncoveredStartupRegion(backdrop_, screen, nullptr, false))
                    continue;
                const auto dc = GetDC(backdrop_);
                if (!dc)
                    return false;
                SetDCBrushColor(dc, alternate ? RGB(121, 82, 191) : RGB(198, 84, 46));
                const bool painted = FillRect(dc, &patch, static_cast<HBRUSH>(GetStockObject(DC_BRUSH))) != 0;
                const bool flushed = GdiFlush() != FALSE;
                ReleaseDC(backdrop_, dc);
                return painted && flushed;
            }
        return false;
    }

    HWND hostedStartupWindow_{};
    DWORD hostedStartupPid_{};
    styler::startup_native_caption::Geometry hostedStartupGeometry_{};

  public:
    bool verified{};
    bool firstOwnedCaptionVerified{};
    bool MatchesHostedStartup(HWND window, DWORD pid) const {
        if (!hostedStartupWindow_ || hostedStartupWindow_ != window || hostedStartupPid_ != pid)
            return false;
        DWORD currentPid{};
        RECT bounds{};
        return GetWindowThreadProcessId(window, &currentPid) && currentPid == pid && GetWindowRect(window, &bounds) &&
               styler::startup_native_caption::Read(window, bounds, GetDpiForWindow(window)) == hostedStartupGeometry_;
    }
    ~OriginApplicationPresentation() {
        if (backdrop_)
            DestroyWindow(backdrop_);
        UnregisterClassW(Name, instance_);
        if (brush_)
            DeleteObject(brush_);
    }
    template <class Check, class Pump> bool Begin(Check check, Pump pump) {
        if (!check(SUCCEEDED(capture_.Initialize()),
                   "initialize actual-application compositor observation before any application instructions"))
            return false;
        if (!check(SUCCEEDED(capture_.EnableWholeBackgroundProof()),
                   "enable full owned-background proof before locating the first application window"))
            return false;
        brush_ = CreateSolidBrush(PresentedStartup::Background);
        WNDCLASSW cls{};
        cls.hInstance = instance_;
        cls.lpfnWndProc = BackdropProcedure;
        cls.lpszClassName = Name;
        cls.hbrBackground = brush_;
        if (!check(brush_ && RegisterClassW(&cls), "register only the observation's owned background"))
            return false;
        backdrop_ = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, Name, L"", WS_POPUP, 0, 0,
                                    GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), nullptr, nullptr,
                                    instance_, nullptr);
        if (!check(backdrop_ != nullptr, "create a temporary owned background behind the launched application"))
            return false;
        // Keep the backdrop below windows even when they open without activation.
        if (!check(SetWindowPos(backdrop_, HWND_BOTTOM, 0, 0, 0, 0,
                                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW),
                   "show the backdrop at the bottom without taking focus"))
            return false;
        // A software-composited cursor would change the verified background pixels.
        SendMessageW(backdrop_, WM_SETCURSOR, reinterpret_cast<WPARAM>(backdrop_), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
        // A desktop switch can leave the first captured image at the system backdrop color.
        // Invalidate the entire owned background and submit its brush before sampling.
        const auto painted = RedrawWindow(backdrop_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
        if (!check(painted && GdiFlush() && SUCCEEDED(DwmFlush()), "submit the owned backdrop before sampling"))
            return false;
        // Let desktop switching settle before any target instruction.
        bool background{};
        const auto started = GetTickCount64(), until = started + 4000;
        ULONGLONG stableSince{};
        while (!background && GetTickCount64() < until) {
            UINT count{};
            const auto frame = capture_.Sample(16, count, nullptr, nullptr, {}, nullptr, {}, [] { return true; });
            pump();
            if (frame == PresentedStartup::Frame::Background) {
                if (!stableSince)
                    stableSince = GetTickCount64();
            } else if (frame != PresentedStartup::Frame::NoUpdate)
                stableSince = 0;
            background = stableSince && GetTickCount64() - stableSince >= 300 && GetTickCount64() - started >= 1000;
            if (frame == PresentedStartup::Frame::Unavailable)
                break;
        }
        std::cout << "prelaunch-background-wait-ms=" << GetTickCount64() - started << std::endl;
        if (!check(background, "confirm the entire owned background is stable before normal startup"))
            return false;
        return check(capture_.RetainVerifiedBackground(), "retain the exact pre-launch GPU background for attribution");
    }
    template <class Check, class Pump> bool PrepareVisiblePopupOwner(Check check, Pump pump) {
        if (!check(SUCCEEDED(capture_.CaptureOwnerReference()),
                   "capture the composed popup owner before issuing the command"))
            return false;
        auto stableSince = GetTickCount64();
        const auto deadline = stableSince + 2500;
        while (GetTickCount64() < deadline) {
            UINT updates{};
            const auto frame = capture_.Sample(16, updates, nullptr, nullptr, {}, nullptr, {}, [] { return true; });
            if (frame == PresentedStartup::Frame::Unavailable)
                break;
            if (frame == PresentedStartup::Frame::Changed) {
                if (FAILED(capture_.RetainOwnerReference()))
                    break;
                stableSince = GetTickCount64();
            } else if (updates > 1) {
                stableSince = GetTickCount64();
            }
            pump();
            if (GetTickCount64() - stableSince >= 300)
                return check(true, "confirm the composed owner reference stays stable");
        }
        return check(false, "confirm the composed owner reference stays stable");
    }
    bool InitializeVisibleCommandCapture() {
        return SUCCEEDED(capture_.Initialize());
    }

    // Manual evidence only. Both edges are copied from the same acquired update.
    // Keep rejected and merged updates in the ledger instead of bridging gaps.
    template <class Begin, class Finished>
    bool ObserveHostedCommandFrames(HWND window, DWORD pid, const std::filesystem::path &output, Begin begin,
                                    Finished finished) {
        constexpr LONG width = PresentedStartup::Right - PresentedStartup::Left;
        constexpr LONG height = PresentedStartup::Bottom - PresentedStartup::Top;
        using Frame = PresentedStartup::Frame;
        struct Snapshot {
            RECT outer{};
            POINT left{}, right{};
            bool visible{}, zoomed{}, iconic{}, found{};
            UINT dpi{};
            UINT_PTR adapter{};
            ULONG_PTR style{};
            HANDLE lease{};
            bool Same(const Snapshot &other) const {
                return visible == other.visible && zoomed == other.zoomed && iconic == other.iconic &&
                       found == other.found && dpi == other.dpi && adapter == other.adapter && style == other.style &&
                       lease == other.lease && EqualRect(&outer, &other.outer);
            }
        };
        DWORD initialPid{};
        const auto thread = GetWindowThreadProcessId(window, &initialPid);
        if (!thread || initialPid != pid)
            return false;

        const auto read = [&] {
            Snapshot state{};
            DWORD actualPid{}, cloak{};
            const auto actualThread = GetWindowThreadProcessId(window, &actualPid);
            state.found = actualThread == thread && actualPid == pid;
            if (!state.found)
                return state;
            state.iconic = IsIconic(window) != FALSE;
            state.zoomed = IsZoomed(window) != FALSE;
            state.adapter = reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty));
            state.style = static_cast<ULONG_PTR>(GetWindowLongPtrW(window, GWL_STYLE));
            state.lease = GetPropW(window, styler::OwnerLeaseProperty);
            state.dpi = GetDpiForWindow(window);
            state.visible = IsWindowVisible(window) && !state.iconic && state.dpi &&
                            SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak, sizeof(cloak))) && !cloak &&
                            GetWindowRect(window, &state.outer) && capture_.VisibleCropOrigin(state.outer, state.left);
            if (state.visible)
                state.right = {std::min(state.outer.right - width, capture_.OutputWidth() - width), state.left.y};
            return state;
        };
        const auto uncovered = [&](POINT origin, HWND &blocker) {
            const RECT region{origin.x, origin.y, origin.x + width, origin.y + height};
            return capture_.ContainsCrop(origin) &&
                   styler::testing::UncoveredStartupRegion(window, region, &blocker, false);
        };
        std::ofstream ledger(output / L"frames.jsonl");
        std::ofstream raw(output / L"edges.bgra", std::ios::binary);
        if (!ledger || !raw)
            return false;
        PresentedStartup::EdgePixels leftPixels{}, rightPixels{};
        unsigned retained{}, updatesSeen{}, merged{}, rejected{}, unavailable{};
        bool started{};
        LARGE_INTEGER start{};
        const auto beginAfter = GetTickCount64() + 160;
        const auto deadline = beginAfter + 14000;
        ULONGLONG stop{};
        while (GetTickCount64() < deadline && (!stop || GetTickCount64() < stop) && updatesSeen < 400 && raw &&
               ledger) {
            if (!started && GetTickCount64() >= beginAfter) {
                QueryPerformanceCounter(&start);
                begin();
                started = true;
            }
            if (started && !stop && finished())
                stop = GetTickCount64() + 450;
            const auto before = read();
            Snapshot sample{};
            const char *rejection = "capture-unavailable";
            HWND blocker{};
            LARGE_INTEGER present{};
            UINT updates{};
            const auto frame = capture_.SampleEdgePair(
                12, updates, present,
                [&](POINT &left, POINT &right) {
                    sample = read();
                    if (!sample.visible) {
                        rejection = "root-not-visible";
                        return false;
                    }
                    if (!uncovered(sample.left, blocker)) {
                        rejection = "left-edge-not-attributable";
                        return false;
                    }
                    if (!uncovered(sample.right, blocker)) {
                        rejection = "right-edge-not-attributable";
                        return false;
                    }
                    rejection = nullptr;
                    left = sample.left;
                    right = sample.right;
                    return true;
                },
                leftPixels, rightPixels);
            if (frame == Frame::Unavailable) {
                ++unavailable;
                if (!updates)
                    break;
            }
            if (!updates)
                continue;
            ++updatesSeen;
            merged += updates - 1;
            const auto after = read();
            if (!rejection) {
                if (!before.Same(sample) || !sample.Same(after))
                    rejection = "root-changed-during-sample";
                else if (frame != Frame::Changed)
                    rejection = frame == Frame::Background ? "background-only" : "capture-unavailable";
                else if (!uncovered(sample.left, blocker))
                    rejection = "left-edge-changed-attribution";
                else if (!uncovered(sample.right, blocker))
                    rejection = "right-edge-changed-attribution";
            }
            const bool accepted = !rejection;
            rejected += !accepted;
            const auto &r = sample.outer;
            ledger << "{\"presentedQpc\":" << present.QuadPart << ",\"commandStartQpc\":" << start.QuadPart
                   << ",\"updates\":" << updates << ",\"visible\":" << sample.visible << ",\"iconic\":" << sample.iconic
                   << ",\"zoomed\":" << sample.zoomed << ",\"found\":" << sample.found
                   << ",\"adapter\":" << sample.adapter << ",\"style\":" << sample.style
                   << ",\"lease\":" << reinterpret_cast<UINT_PTR>(sample.lease) << ",\"dpi\":" << sample.dpi
                   << ",\"accepted\":" << accepted << ",\"bounds\":[" << r.left << ',' << r.top << ',' << r.right << ','
                   << r.bottom << "],\"left\":[" << sample.left.x << ',' << sample.left.y << "],\"right\":["
                   << sample.right.x << ',' << sample.right.y << ']';
            if (accepted) {
                ledger << ",\"offset\":" << retained++ * 2ull * leftPixels.size();
                raw.write(reinterpret_cast<const char *>(leftPixels.data()), leftPixels.size());
                raw.write(reinterpret_cast<const char *>(rightPixels.data()), rightPixels.size());
            } else {
                ledger << ",\"rejection\":\"" << rejection << "\"";
                if (blocker)
                    ledger << ",\"blockingHwnd\":" << reinterpret_cast<UINT_PTR>(blocker);
            }
            ledger << "}\n";
        }
        ledger.flush();
        raw.flush();
        std::ofstream summary(output / L"capture.json");
        summary << "{\"window\":" << reinterpret_cast<UINT_PTR>(window) << ",\"pid\":" << pid << ",\"width\":" << width
                << ",\"height\":" << height << ",\"commandStartQpc\":" << start.QuadPart
                << ",\"updates\":" << updatesSeen << ",\"retained\":" << retained << ",\"merged\":" << merged
                << ",\"rejected\":" << rejected << ",\"unavailable\":" << unavailable
                << ",\"completed\":" << (started && finished()) << ",\"filesWritten\":" << (raw.good() && ledger.good())
                << "}\n";
        return started && finished() && retained && raw.good() && ledger.good() && summary.good();
    }

    // Lock the root identities before starting the phase, then read each unobscured
    // crop from the same acquired update. Restoration can change pixels while the
    // controller's synchronous reply is pending.
    template <class Pump, class Begin>
    void ObserveSettledCrops(styler::testing::StartupWindowScope scope, const std::filesystem::path &output, Pump pump,
                             bool styled, Begin begin) {
        constexpr LONG width = PresentedStartup::Right - PresentedStartup::Left;
        constexpr LONG height = PresentedStartup::Bottom - PresentedStartup::Top;
        constexpr size_t bytes = width * height * 3;
        constexpr unsigned maxCropsPerWindow = 128;
        using Frame = PresentedStartup::Frame;
        struct Root {
            HWND hwnd{};
            DWORD pid{}, thread{};
            unsigned retained{}, rejected{};
        };
        struct Crop {
            RECT bounds{}, clientPatch{};
            POINT origin{};
            UINT dpi{};
            size_t rootIndex{};
            bool Matches(const Crop &other) const {
                return dpi == other.dpi && origin.x == other.origin.x && origin.y == other.origin.y &&
                       EqualRect(&bounds, &other.bounds) && EqualRect(&clientPatch, &other.clientPatch);
            }
        };

        bool enumerated{};
        auto windows = styler::testing::OwnedVisibleWindows(scope, &enumerated);
        styler::testing::RemoveCloakedStartupWindows(windows);
        const bool windowLimitReached = windows.size() > MaxSampledRoots;
        std::vector<Root> roots;
        if (enumerated && !windowLimitReached) {
            for (const auto hwnd : windows) {
                DWORD pid{};
                const auto thread = GetWindowThreadProcessId(hwnd, &pid);
                roots.push_back({hwnd, pid, thread});
            }
        }
        const auto locate = [&](const Root &root, Crop &crop) {
            DWORD pid{}, cloaked{};
            const auto thread = GetWindowThreadProcessId(root.hwnd, &pid);
            if (!thread || thread != root.thread || pid != root.pid || !scope.Owns(pid) ||
                !IsWindowVisible(root.hwnd) || IsIconic(root.hwnd) || GetAncestor(root.hwnd, GA_ROOT) != root.hwnd ||
                FAILED(DwmGetWindowAttribute(root.hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || cloaked)
                return false;
            const bool owned = GetPropW(root.hwnd, styler::OwnerProperty) != nullptr;
            if (styled != owned || !GetWindowRect(root.hwnd, &crop.bounds) ||
                !capture_.VisibleCropOrigin(crop.bounds, crop.origin))
                return false;
            if (styled) {
                const bool nativeFrame =
                    GetPropW(root.hwnd, styler::AdapterProperty) == reinterpret_cast<HANDLE>(styler::Adapter::Native) &&
                    !GetPropW(root.hwnd, styler::chrome::OriginalTitleProperty);
                if (!nativeFrame && !GetPropW(root.hwnd, styler::testing::LegacyCaptionSurfaceProperty))
                    return false;
            } else if (GetPropW(root.hwnd, styler::AttachTimingProperty) ||
                       GetPropW(root.hwnd, styler::SynchronousStartupProperty)) {
                return false;
            }

            crop.dpi = GetDpiForWindow(root.hwnd);
            const auto [x, y] = crop.origin;
            const RECT region{x, y, x + width, y + height};
            const RECT clientPatch{x + 40, y + 88, x + 168, y + 144};
            return crop.dpi && styler::testing::UncoveredStartupRegion(root.hwnd, region, nullptr, styled) &&
                   (styled ||
                    styler::testing::ReadStartupClientPatch(root.hwnd, crop.bounds, clientPatch, crop.clientPatch));
        };

        std::ofstream ledger(output / (styled ? L"styled-crop-frames.jsonl" : L"restored-crop-frames.jsonl"));
        std::ofstream raw(output / (styled ? L"styled-crops.bgr" : L"restored-crops.bgr"), std::ios::binary);
        LARGE_INTEGER phaseStart{};
        QueryPerformanceCounter(&phaseStart);
        begin(phaseStart);
        unsigned retained{}, rejected{}, predates{}, coalesced{}, unavailable{}, backdropUpdates{};
        std::vector<Crop> candidates;
        std::vector<PresentedStartup::AdditionalCrop> additional;
        candidates.reserve(roots.size());
        additional.reserve(roots.size());
        std::array<char, bytes> bgr{};
        const auto copyBgr = [&](const void *pixels, UINT pitch) {
            const auto *base = static_cast<const BYTE *>(pixels);
            for (size_t y = 0; y < height; ++y)
                for (size_t x = 0; x < width; ++x)
                    for (size_t channel = 0; channel < 3; ++channel)
                        bgr[(y * width + x) * 3 + channel] = static_cast<char>(base[y * pitch + x * 4 + channel]);
        };
        auto nextUpdate = GetTickCount64() + 400;
        const auto until = nextUpdate + 2100;
        const auto needsSamples = [](const Root &root) { return root.retained < 2; };
        const auto hasCapacity = [](const Root &root) { return root.retained < maxCropsPerWindow; };
        while (GetTickCount64() < until && std::any_of(roots.begin(), roots.end(), hasCapacity) && !unavailable &&
               ledger && raw) {
            const auto now = GetTickCount64();
            if (backdropUpdates < 4 && now >= nextUpdate && std::any_of(roots.begin(), roots.end(), needsSamples)) {
                nextUpdate = now + 400;
                // Perturb only exposed backdrop pixels outside every captured root.
                std::array<RECT, MaxSampledRoots> bounds{};
                size_t count{};
                for (const auto &root : roots)
                    if (GetWindowRect(root.hwnd, &bounds[count]))
                        ++count;
                if (UpdateExposedBackdrop(std::span(bounds).first(count), (backdropUpdates % 2) != 0))
                    ++backdropUpdates;
            }

            candidates.clear();
            additional.clear();
            LARGE_INTEGER presented{};
            UINT updates{};
            const auto frame = capture_.Sample(
                16, updates, &presented, nullptr,
                [&](POINT &origin) {
                    if (presented.QuadPart <= phaseStart.QuadPart)
                        return false;
                    for (size_t index = 0; index < roots.size(); ++index) {
                        auto &root = roots[index];
                        if (!hasCapacity(root))
                            continue;
                        Crop candidate{};
                        if (!locate(root, candidate)) {
                            ++root.rejected;
                            continue;
                        }
                        candidate.rootIndex = index;
                        if (candidates.empty())
                            origin = candidate.origin;
                        else
                            additional.push_back({candidate.origin});
                        candidates.push_back(candidate);
                    }
                    return !candidates.empty();
                },
                nullptr,
                [&](const void *pixels, UINT pitch) {
                    copyBgr(pixels, pitch);
                    return Frame::Changed;
                },
                {}, nullptr, nullptr, &additional);

            unavailable += frame == Frame::Unavailable;
            if (updates && presented.QuadPart <= phaseStart.QuadPart)
                ++predates;
            if (updates && presented.QuadPart > phaseStart.QuadPart) {
                coalesced += updates - 1;
                bool retainedUpdate{};
                for (size_t index = 0; index < candidates.size(); ++index) {
                    const auto &candidate = candidates[index];
                    auto &root = roots[candidate.rootIndex];
                    const auto cropFrame = index ? additional[index - 1].frame : frame;
                    if (index && cropFrame == Frame::Unavailable)
                        ++unavailable;
                    Crop after;
                    if (cropFrame != Frame::Changed || !locate(root, after) || !candidate.Matches(after)) {
                        ++root.rejected;
                        continue;
                    }
                    const auto &r = candidate.bounds;
                    const auto &p = candidate.clientPatch;
                    if (index)
                        copyBgr(additional[index - 1].pixels.data(), width * 4);
                    raw.write(bgr.data(), bgr.size());
                    ledger << "{\"presentedQpc\":" << presented.QuadPart
                           << ",\"window\":" << reinterpret_cast<UINT_PTR>(root.hwnd) << ",\"pid\":" << root.pid
                           << ",\"thread\":" << root.thread << ",\"dpi\":" << candidate.dpi << ",\"bounds\":[" << r.left
                           << ',' << r.top << ',' << r.right << ',' << r.bottom << "],\"captureOrigin\":["
                           << candidate.origin.x << ',' << candidate.origin.y << "],\"clientPatch\":[" << p.left << ','
                           << p.top << ',' << p.right << ',' << p.bottom << "],\"offset\":" << retained++ * bytes
                           << "}\n";
                    ++root.retained;
                    retainedUpdate = true;
                }
                rejected += !retainedUpdate;
            }
            pump();
        }

        // Flush the samples and ledger before publishing their counts.
        ledger.close();
        raw.close();
        std::ofstream summary(output / (styled ? L"styled-crop.json" : L"restored-crop.json"));
        const bool sampleLimitReached =
            std::any_of(roots.begin(), roots.end(), [&](const Root &root) { return !hasCapacity(root); });
        summary << std::boolalpha << "{\"phaseStartQpc\":" << phaseStart.QuadPart << ",\"retained\":" << retained
                << ",\"rejected\":" << rejected << ",\"predatesPhase\":" << predates << ",\"coalesced\":" << coalesced
                << ",\"unavailable\":" << unavailable << ",\"backdropUpdates\":" << backdropUpdates
                << ",\"sampleLimitReached\":" << sampleLimitReached << ",\"expectedWindows\":" << windows.size()
                << ",\"windowLimitReached\":" << windowLimitReached << ",\"enumeratedWindows\":" << enumerated
                << ",\"windowCoverage\":[";
        for (size_t index = 0; index < roots.size(); ++index) {
            if (index)
                summary << ',';
            const auto &root = roots[index];
            summary << "{\"window\":" << reinterpret_cast<UINT_PTR>(root.hwnd) << ",\"pid\":" << root.pid
                    << ",\"thread\":" << root.thread << ",\"retained\":" << root.retained
                    << ",\"rejected\":" << root.rejected << '}';
        }
        summary << "],\"width\":" << width << ",\"height\":" << height
                << ",\"format\":\"BGR24\",\"filesWritten\":" << (ledger.good() && raw.good()) << "}\n";
        std::cout << (styled ? "styled" : "restored") << "-crop-samples=" << retained << "; rejected=" << rejected
                  << "; unavailable=" << unavailable << "; expected-windows=" << windows.size() << std::endl;
    }

    template <class Check, class Pump, class Start>
    void Observe(styler::testing::StartupWindowScope scope, Start start, const std::filesystem::path &output,
                 Check check, Pump pump, DWORD observationMs = 6500, bool clientPixels = false, bool traceTitle = false,
                 bool traceChildInput = false, std::optional<POINT> clientCropOrigin = {},
                 bool applicationCloakEvidence = false) {
        struct PopupSnapshot {
            struct Window {
                HWND hwnd{};
                DWORD cloak{};
                RECT bounds{};
                bool cloakKnown{}, boundsKnown{};
            };
            std::vector<Window> windows;
            LARGE_INTEGER began{}, ended{};
            bool enumerated{}, overflow{};
        };
        struct StartupOwner {
            HWND window{};
            DWORD pid{};
            bool visible{}, unownedRoot{};
            bool operator==(const StartupOwner &) const = default;

            static StartupOwner Read(HWND popup) {
                StartupOwner result;
                result.window = GetWindow(popup, GW_OWNER);
                if (result.window && GetWindowThreadProcessId(result.window, &result.pid)) {
                    result.visible = IsWindowVisible(result.window) != FALSE;
                    result.unownedRoot =
                        GetAncestor(result.window, GA_ROOT) == result.window && !GetWindow(result.window, GW_OWNER);
                }
                return result;
            }
        };
        struct Sample {
            PresentedStartup::Frame frame{PresentedStartup::Frame::NoUpdate};
            HWND window{}, popupOwner{};
            DWORD pid{};
            RECT bounds{};
            POINT origin{};
            UINT dpi{}, updates{};
            LARGE_INTEGER presented{};
            bool clientAttributed{}, unsupportedGeometry{}, surfaceGeometryChanged{}, blocked{};
            HWND blocker{};
            styler::testing::StartupAuxiliarySnapshot auxiliary{};
            const char *auxiliaryRejection{}, *auxiliaryRecheck{};
            int physicalButtonDiameter{};
            std::optional<PresentedStartup::SampleDiagnostics> captureGap;
            RECT ownerReferenceDifference{}, desktopUpdateBounds{};
            bool desktopUpdateRectsCoalesced{}, fullBackdropMatched{};
            PopupSnapshot popupsBeforeReadback, popupsAfterReadback;
            SurfacePosition surface{};
            styler::startup_native_caption::Geometry nativeCaption{};
            StartupOwner startupOwner{};
            RECT clientPatch{}, cropPatch{};
            std::vector<BYTE> clientCropPixels;
            std::vector<BYTE> pixels;
        };
        constexpr UINT width = PresentedStartup::Right - PresentedStartup::Left,
                       height = PresentedStartup::Bottom - PresentedStartup::Top;
        const size_t patchBytes = clientCropOrigin ? size_t(width) * height * 3
                                                   : styler::testing::StartupClientSampleWidth *
                                                         styler::testing::StartupClientSampleHeight * 3;
        struct WindowCrop {
            Sample sample;
            DWORD thread{};
            SurfacePosition before{};
            TitleObservation titleBefore{};
            RECT screenClientPatch{};
            size_t additionalIndex{};
            std::optional<size_t> clientCropIndex;
        };
        using Frame = PresentedStartup::Frame;
        constexpr size_t maxUpdates = 512, maxPixelCrops = 512, maxRoots = MaxSampledRoots;
        std::vector<Sample> samples;
        std::vector<WindowCrop> windows;
        std::vector<PresentedStartup::AdditionalCrop> additional;
        std::vector<HWND> roots;
        samples.reserve(maxUpdates);
        windows.reserve(maxRoots);
        additional.reserve(maxRoots - 1);
        roots.reserve(maxRoots);
        unsigned styled{}, unstyled{}, ownedUnstyled{}, missed{}, unavailable{}, disappeared{}, multiple{}, occluded{},
            invalidGeometry{}, ambiguous{}, background{};
        unsigned presentedFrames{}, changedRootSets{};
        size_t retainedCrops{};
        HWND firstBlocker{};
        std::wofstream titleTrace;
        std::map<HWND, TitleObservation> lastTitle;
        if (traceTitle) {
            titleTrace.imbue(std::locale(std::locale(".UTF-8"), std::locale::classic(), std::locale::numeric));
            titleTrace.open(output / L"title-transitions.txt");
            if (!check(titleTrace.is_open(), "open the requested original-title transition trace"))
                return;
            titleTrace << L"states: placement,published HWND,validated HWND,lookup error,caption\n";
        }
        bool overflow{}, observedRoot{}, rootsKnown{};
        size_t primary{};
        styler::testing::StartupAuxiliarySnapshot auxiliary{};
        const char *auxiliaryRejection{};
        const RECT outputBounds{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        auto regionOf = [&](POINT origin) {
            return RECT{origin.x, origin.y, origin.x + LONG(width), origin.y + LONG(height)};
        };
        auto recordBlocker = [&](HWND blocker) {
            ++occluded;
            if (firstBlocker || !blocker)
                return;
            firstBlocker = blocker;
            // The HWND may be destroyed by the time startup observation ends.
            DWORD pid{};
            wchar_t type[256]{};
            GetWindowThreadProcessId(blocker, &pid);
            GetClassNameW(blocker, type, ARRAYSIZE(type));
            std::wcout << L"actual-caption-first-blocker=" << blocker << L"; pid=" << pid << L"; class=" << type
                       << L"; owned-backdrop=" << (blocker == backdrop_) << std::endl;
            RECT bounds{};
            GetWindowRect(firstBlocker, &bounds);
            BYTE alpha{};
            DWORD flags{};
            const auto layered = GetLayeredWindowAttributes(firstBlocker, nullptr, &alpha, &flags);
            std::wcout << L"actual-caption-blocker-operands=" << firstBlocker << L"; style="
                       << GetWindowLongPtrW(firstBlocker, GWL_STYLE) << L"; extended="
                       << GetWindowLongPtrW(firstBlocker, GWL_EXSTYLE) << L"; layeredKnown=" << !!layered << L"; alpha="
                       << unsigned(alpha) << L"; flags=" << flags << L"; rect=" << bounds.left << L"," << bounds.top
                       << L"," << bounds.right << L"," << bounds.bottom << std::endl;
        };
        auto snapshotPopups = [&](PopupSnapshot &snapshot, const std::vector<HWND> &windows, bool enumerated) {
            snapshot.enumerated = enumerated;
            snapshot.overflow = windows.size() > maxRoots;
            for (const auto window : windows) {
                if (snapshot.windows.size() == maxRoots)
                    break;
                auto &popup = snapshot.windows.emplace_back();
                popup.hwnd = window;
                popup.cloakKnown =
                    SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &popup.cloak, sizeof(popup.cloak)));
                popup.boundsKnown = GetWindowRect(window, &popup.bounds) != FALSE;
            }
            QueryPerformanceCounter(&snapshot.ended);
        };
        auto locate = [&](POINT &origin, Sample &frame) {
            if (scope.popupOwner || applicationCloakEvidence)
                QueryPerformanceCounter(&frame.popupsBeforeReadback.began);
            const auto rawRoots = styler::testing::OwnedVisibleWindows(scope, &rootsKnown);
            roots = rawRoots;
            styler::testing::RemoveCloakedStartupWindows(roots);
            if (!rootsKnown)
                return false;
            if (roots.size() > maxRoots || presentedFrames >= maxUpdates) {
                overflow = true;
                return false;
            }
            if (roots.empty()) {
                if (scope.popupOwner || applicationCloakEvidence)
                    snapshotPopups(frame.popupsBeforeReadback, rawRoots, rootsKnown);
                frame.origin = origin;
                frame.blocked = !styler::testing::UncoveredStartupRegion(backdrop_, outputBounds, &frame.blocker);
                if (!frame.blocked)
                    return true;
                if (observedRoot) {
                    auxiliaryRejection = "after-first-root";
                    return true;
                }
                auxiliary =
                    styler::testing::ReadStartupAuxiliary(frame.blocker, scope, outputBounds, &auxiliaryRejection);
                if (auxiliary.window && !styler::testing::StartupRootsClearOfAuxiliary(rawRoots, auxiliary.bounds)) {
                    auxiliary = {};
                    auxiliaryRejection = "root-overlaps-auxiliary";
                }
                return true;
            }

            observedRoot = true;
            if (roots.size() > 1)
                ++multiple;
            for (const auto root : roots) {
                auto &window = windows.emplace_back();
                auto &sample = window.sample;
                sample.window = root;
                if (scope.popupOwner)
                    sample.popupOwner = GetWindow(root, GW_OWNER);
                window.thread = GetWindowThreadProcessId(root, &sample.pid);
                sample.dpi = GetDpiForWindow(root);
                if (!window.thread || !sample.dpi || !GetWindowRect(root, &sample.bounds) ||
                    !capture_.VisibleCropOrigin(sample.bounds, sample.origin)) {
                    sample.unsupportedGeometry = true;
                    continue;
                }
                if (applicationCloakEvidence) {
                    sample.nativeCaption = styler::startup_native_caption::Read(root, sample.bounds, sample.dpi);
                    sample.startupOwner = StartupOwner::Read(root);
                }
                window.before = LocateCaptionSurface(root, window.thread, sample.pid, sample.dpi,
                                                     titleTrace.is_open() ? &window.titleBefore : nullptr);
                if (window.before.hwnd &&
                    (window.before.applicationCenter || window.before.bounds.right > sample.origin.x + LONG(width))) {
                    const auto &surface = window.before;
                    const auto center =
                        surface.applicationCenter
                            ? surface.bounds.left +
                                  surface.ToPhysical(LOWORD(surface.applicationCenter) + MulDiv(32, sample.dpi, 96) -
                                                     MulDiv(12, sample.dpi, 96))
                            : surface.bounds.left + (surface.bounds.right - surface.bounds.left) / 2;
                    const auto left =
                        std::clamp(center - LONG(width) / 2, sample.origin.x, sample.bounds.right - LONG(width));
                    if (capture_.ContainsCrop({left, sample.origin.y}))
                        sample.origin.x = left;
                }
                const auto crop = regionOf(sample.origin);
                sample.blocked = !styler::testing::UncoveredStartupRegion(root, crop, &sample.blocker);
                if (sample.blocked)
                    continue;
                if (clientPixels && roots.size() == 1) {
                    RECT client{};
                    if (styler::GetScreenClientRect(root, client)) {
                        if (clientCropOrigin) {
                            const POINT position{sample.bounds.left + clientCropOrigin->x,
                                                 sample.bounds.top + clientCropOrigin->y};
                            if (capture_.ContainsCrop(position))
                                window.screenClientPatch = regionOf(position);
                        } else {
                            window.screenClientPatch = styler::testing::StartupClientSampleRect(crop, client);
                        }
                        if (!IsRectEmpty(&window.screenClientPatch)) {
                            if (!styler::testing::ReadStartupClientPatch(root, sample.bounds, window.screenClientPatch,
                                                                         sample.clientPatch)) {
                                window.screenClientPatch = {};
                            } else if (clientCropOrigin) {
                                window.clientCropIndex = additional.size();
                                additional.push_back({{window.screenClientPatch.left, window.screenClientPatch.top}});
                            }
                        }
                    }
                }
                if (primary == maxRoots) {
                    primary = windows.size() - 1;
                    origin = sample.origin;
                } else {
                    window.additionalIndex = additional.size();
                    additional.push_back({sample.origin});
                }
            }
            if (primary == maxRoots)
                return false;
            // Obscured roots consume ledger entries but do not retain pixel data.
            if (retainedCrops + 1 + additional.size() > maxPixelCrops) {
                overflow = true;
                return false;
            }
            return true;
        };
        // Let the application choose its normal show and activation behavior.
        if (!check(start(), "start the application after hooks and capture are ready"))
            return;
        const auto until = GetTickCount64() + observationMs;
        while (GetTickCount64() < until && !unavailable && !overflow) {
            Sample frame;
            windows.clear();
            additional.clear();
            roots.clear();
            primary = maxRoots;
            rootsKnown = false;
            auxiliary = {};
            auxiliaryRejection = nullptr;
            // Retain every unobscured root crop from the same acquired update.
            // No synchronous target messages are sent during acquisition.
            auto retain = [&](const void *pixels, UINT pitch) {
                auto &bytes = windows[primary].sample.pixels;
                bytes.resize(size_t(width) * height * 4);
                for (UINT y = 0; y < height; ++y)
                    std::memcpy(bytes.data() + size_t(y) * width * 4,
                                static_cast<const BYTE *>(pixels) + size_t(y) * pitch, size_t(width) * 4);
                return Frame::Changed;
            };
            PresentedStartup::SampleDiagnostics diagnostics{};
            frame.frame = capture_.Sample(
                16, frame.updates, &frame.presented, nullptr, [&](POINT &origin) { return locate(origin, frame); },
                nullptr, retain, [&] { return roots.empty(); }, &diagnostics, &auxiliary.bounds, &additional,
                !scope.popupOwner && !observedRoot);
            if (frame.updates > 1)
                frame.captureGap = diagnostics;
            frame.ownerReferenceDifference = diagnostics.ownerReferenceDifference;
            frame.desktopUpdateBounds = diagnostics.desktopUpdateBounds;
            frame.desktopUpdateRectsCoalesced = diagnostics.desktopUpdateRectsCoalesced;
            if (!frame.updates) {
                if (frame.frame == Frame::Unavailable) {
                    ++unavailable;
                    samples.push_back(std::move(frame));
                }
                pump();
                continue;
            }
            if (overflow)
                break;
            ++presentedFrames;
            missed += frame.updates > 1 ? frame.updates - 1 : 0;
            if (!rootsKnown) {
                ++changedRootSets;
                frame.frame = Frame::Changed;
                samples.push_back(std::move(frame));
                pump();
                continue;
            }
            if (roots.empty()) {
                if ((scope.popupOwner && frame.frame == Frame::Changed) || applicationCloakEvidence) {
                    auto &snapshot = frame.popupsAfterReadback;
                    bool enumerated{};
                    QueryPerformanceCounter(&snapshot.began);
                    const auto windowsAfter = styler::testing::OwnedVisibleWindows(scope, &enumerated);
                    snapshotPopups(snapshot, windowsAfter, enumerated);
                }
                // The full output can still match the backdrop after the
                // auxiliary HWND has entered z-order. Prove its identity
                // around this update even when it contributes no pixels yet.
                const bool auxiliaryPixels = frame.frame == Frame::Auxiliary;
                if (auxiliaryPixels || (frame.frame == Frame::Background && frame.updates == 1 && auxiliary.window)) {
                    bool knownAfter{};
                    const auto afterRoots = styler::testing::OwnedVisibleWindows(scope, &knownAfter);
                    const auto after = styler::testing::ReadStartupAuxiliary(auxiliary.window, scope, outputBounds,
                                                                             &frame.auxiliaryRecheck);
                    const bool clear =
                        knownAfter && styler::testing::StartupRootsClearOfAuxiliary(afterRoots, auxiliary.bounds);
                    if (clear && styler::testing::SameStartupAuxiliary(auxiliary, after)) {
                        frame.auxiliary = auxiliary;
                    } else {
                        if (auxiliaryPixels)
                            frame.frame = Frame::Changed;
                        auxiliaryRejection = !knownAfter ? "root-enumeration-after-capture"
                                             : !clear    ? "root-overlaps-auxiliary-after-capture"
                                                         : "auxiliary-changed-after-capture";
                    }
                } else if (auxiliary.window && frame.frame == Frame::Changed) {
                    auxiliaryRejection = frame.updates == 1 ? "pixel-change-outside-auxiliary" : "non-single-update";
                }
                if (frame.blocked && !frame.auxiliary.window) {
                    frame.auxiliaryRejection = auxiliaryRejection;
                    if (frame.frame != Frame::Background)
                        recordBlocker(frame.blocker);
                }
                unavailable += frame.frame == Frame::Unavailable;
                samples.push_back(std::move(frame));
                pump();
                continue;
            }

            bool knownAfter{};
            auto afterRoots = styler::testing::OwnedVisibleWindows(scope, &knownAfter);
            styler::testing::RemoveCloakedStartupWindows(afterRoots);
            const bool sameRoots =
                knownAfter && std::is_permutation(roots.begin(), roots.end(), afterRoots.begin(), afterRoots.end());
            changedRootSets += !sameRoots;
            for (size_t index = 0; index < windows.size(); ++index) {
                const auto &window = windows[index];
                auto &sample = windows[index].sample;
                sample.updates = frame.updates;
                sample.presented = frame.presented;
                if (sample.unsupportedGeometry) {
                    ++invalidGeometry;
                } else if (sample.blocked) {
                    recordBlocker(sample.blocker);
                } else {
                    if (index == primary) {
                        sample.captureGap = frame.captureGap;
                        sample.frame = frame.frame;
                    } else {
                        auto &crop = additional[window.additionalIndex];
                        sample.frame = crop.frame;
                        sample.pixels = std::move(crop.pixels);
                    }
                    DWORD pid{};
                    RECT bounds{};
                    const bool sameWindow = sameRoots &&
                                            GetWindowThreadProcessId(sample.window, &pid) == window.thread &&
                                            pid == sample.pid && GetDpiForWindow(sample.window) == sample.dpi &&
                                            GetWindowRect(sample.window, &bounds) && EqualRect(&bounds, &sample.bounds);
                    if (sameWindow) {
                        sample.blocked = !styler::testing::UncoveredStartupRegion(
                            sample.window, regionOf(sample.origin), &sample.blocker);
                        if (sample.blocked)
                            recordBlocker(sample.blocker);
                    }
                    TitleObservation titleAfter{};
                    const auto surface =
                        sameWindow ? LocateCaptionSurface(sample.window, window.thread, sample.pid, sample.dpi,
                                                          titleTrace.is_open() ? &titleAfter : nullptr)
                                   : SurfacePosition{};
                    if (sameWindow && titleTrace.is_open()) {
                        const auto last = lastTitle.find(sample.window);
                        if (last == lastTitle.end() || last->second != titleAfter || window.titleBefore != titleAfter) {
                            LARGE_INTEGER observed{};
                            QueryPerformanceCounter(&observed);
                            const auto writeState = [&](const TitleObservation &state) {
                                titleTrace << state.placement << L',' << state.publishedSurface << L','
                                           << state.acceptedSurface << L',' << state.lookupError << L','
                                           << std::quoted(state.caption.data()) << L",rootAwareness="
                                           << state.rootAwareness << L",surfaceAwareness=" << state.surfaceAwareness
                                           << L",surfaceDpi=" << state.surfaceDpi << L",surfaceRect="
                                           << state.publishedBounds[0] << L',' << state.publishedBounds[1] << L','
                                           << state.publishedBounds[2] << L',' << state.publishedBounds[3];
                            };
                            titleTrace << L"presented=" << frame.presented.QuadPart << L" observed="
                                       << observed.QuadPart << L" root=" << sample.window << L" pid=" << sample.pid
                                       << L" updates=" << frame.updates << L" before=";
                            writeState(window.titleBefore);
                            titleTrace << L" after=";
                            writeState(titleAfter);
                            titleTrace << L'\n';
                            const bool surfaceLost =
                                !titleAfter.acceptedSurface && last != lastTitle.end() && last->second.acceptedSurface;
                            WriteTitleChildren(titleTrace, sample.window, window.thread, sample.pid, sample.dpi,
                                               sample.bounds, surfaceLost && traceChildInput);
                            lastTitle.insert_or_assign(sample.window, titleAfter);
                        }
                    }
                    const auto &before = window.before;
                    sample.surfaceGeometryChanged =
                        !sameWindow || (scope.popupOwner && GetWindow(sample.window, GW_OWNER) != sample.popupOwner) ||
                        surface.hwnd != before.hwnd ||
                        (applicationCloakEvidence &&
                         (sample.nativeCaption !=
                              styler::startup_native_caption::Read(sample.window, sample.bounds, sample.dpi) ||
                          sample.startupOwner != StartupOwner::Read(sample.window))) ||
                        surface.applicationCenter != before.applicationCenter ||
                        surface.applicationRoles != before.applicationRoles ||
                        surface.physicalWidth != before.physicalWidth || surface.logicalWidth != before.logicalWidth ||
                        !EqualRect(&surface.bounds, &before.bounds);
                    if (sample.surfaceGeometryChanged || sample.blocked) {
                        sample.pixels.clear();
                        ++invalidGeometry;
                        if (sample.frame != Frame::Unavailable)
                            sample.frame = Frame::NoUpdate;
                    } else {
                        sample.surface = surface;
                        sample.fullBackdropMatched = index == primary && sameRoots && roots.size() == 1 &&
                                                     !surface.hwnd && diagnostics.fullBackdropMatched;
                        RECT after{};
                        if (sample.frame == Frame::Changed && !IsRectEmpty(&window.screenClientPatch) &&
                            styler::testing::ReadStartupClientPatch(sample.window, sample.bounds,
                                                                    window.screenClientPatch, after) &&
                            EqualRect(&sample.clientPatch, &after)) {
                            sample.clientAttributed = true;
                            if (clientCropOrigin) {
                                auto &extra = additional[*window.clientCropIndex];
                                sample.clientAttributed = extra.frame == Frame::Changed;
                                if (sample.clientAttributed) {
                                    sample.clientCropPixels = std::move(extra.pixels);
                                    sample.cropPatch = {0, 0, LONG(width), LONG(height)};
                                }
                            } else {
                                sample.cropPatch = window.screenClientPatch;
                                OffsetRect(&sample.cropPatch, -sample.origin.x, -sample.origin.y);
                            }
                        }
                    }
                    retainedCrops += !sample.pixels.empty();
                    retainedCrops += !sample.clientCropPixels.empty();
                    unavailable += sample.frame == Frame::Unavailable;
                }
                samples.push_back(std::move(sample));
            }
            pump();
        }
        struct Geometry {
            bool ready{}, viewsButtons{}, hostedWinUIButtons{};
            DWORD pid{};
            RECT bounds{};
            UINT dpi{};
            int logicalDiameter{}, physicalDiameter{};
            std::array<POINT, 3> screen{};
        };
        std::map<HWND, Geometry> geometry;
        bool visible{};
        std::ofstream frames{output / L"caption-frames.jsonl"};
        std::ofstream clientFile;
        if (clientPixels)
            clientFile.open(output / L"client-patches.bgr", std::ios::binary);
        std::vector<char> clientBgr(clientPixels ? patchBytes : 0);
        size_t clientSamples{};
        const Sample *firstHostedWinUICaption{}, *lastHostedWinUICaption{}, *firstStyledCaption{};
        unsigned clientRejected{}, backgroundWithBlocker{}, auxiliaryFrames{};
        for (auto &sample : samples) {
            if (sample.frame == PresentedStartup::Frame::Changed) {
                if (!sample.window) {
                    ++ambiguous;
                } else if (sample.surfaceGeometryChanged)
                    ++invalidGeometry;
                else if (sample.nativeCaption.paint) {
                    const auto &caption = sample.nativeCaption;
                    std::array<POINT, 3> centers{};
                    for (size_t i = 0; i < centers.size(); ++i)
                        centers[i] = {caption.centers[2 * i] - sample.origin.x,
                                      caption.centers[2 * i + 1] - sample.origin.y};
                    sample.physicalButtonDiameter = caption.diameter;
                    const bool scaled = caption.hostedWinUI || caption.diameter != MulDiv(12, sample.dpi, 96);
                    const bool built = scaled ? signature_.BuildCompositorScaled(centers, caption.diameter, width,
                                                                                 height, 0b111, caption.hostedWinUI)
                                              : signature_.Build(centers, caption.diameter, width, height);
                    if (built && signature_.Matches(sample.pixels.data(), width * 4, width, height))
                        sample.frame = PresentedStartup::Frame::Styled;
                    if (caption.hostedWinUI) {
                        if (!firstHostedWinUICaption)
                            firstHostedWinUICaption = &sample;
                        lastHostedWinUICaption = &sample;
                    }
                } else if (sample.surface.hwnd) {
                    const auto &surface = sample.surface;
                    const auto &bounds = surface.bounds;
                    const int logicalDiameter = MulDiv(12, sample.dpi, 96);
                    const int diameter = surface.ToPhysical(logicalDiameter);
                    const LONG centerY = bounds.top + (bounds.bottom - bounds.top - diameter) / 2 + diameter / 2;
                    std::array<POINT, 3> centers{};
                    const unsigned roles = sample.surface.applicationRoles ? sample.surface.applicationRoles : 0b111;
                    int ordinal{};
                    for (int i = 0; i < 3; ++i) {
                        if (!(roles & (1u << i)))
                            continue;
                        const auto center = sample.surface.applicationCenter;
                        if (center)
                            centers[i] = {bounds.left +
                                              surface.ToPhysical(LOWORD(center) +
                                                                 MulDiv(12 + ordinal * 20, sample.dpi, 96) -
                                                                 logicalDiameter) -
                                              sample.origin.x,
                                          bounds.top + surface.ToPhysical(HIWORD(center)) - sample.origin.y};
                        else
                            centers[i] = {bounds.left +
                                              surface.ToPhysical(MulDiv(12 + ordinal * 20, sample.dpi, 96) +
                                                                 logicalDiameter / 2) -
                                              sample.origin.x,
                                          centerY - sample.origin.y};
                        ++ordinal;
                    }
                    const bool validGeometry =
                        diameter > 0 && bounds.bottom - bounds.top >= diameter &&
                        bounds.right - bounds.left >=
                            surface.ToPhysical(MulDiv(12 + (ordinal - 1) * 20, sample.dpi, 96) + logicalDiameter) &&
                        styler::testing::ContainsStartupRect(sample.bounds, bounds);
                    if (validGeometry) {
                        const bool scaled = surface.physicalWidth != surface.logicalWidth;
                        const bool built =
                            scaled ? signature_.BuildCompositorScaled(centers, diameter, width, height, roles)
                                   : signature_.Build(centers, diameter, width, height, roles);
                        sample.physicalButtonDiameter = diameter;
                        if (built && signature_.Matches(sample.pixels.data(), width * 4, width, height))
                            sample.frame = PresentedStartup::Frame::Styled;
                    }
                } else {
                    auto [entry, inserted] = geometry.try_emplace(sample.window);
                    auto &g = entry->second;
                    if (inserted) {
                        GetWindowThreadProcessId(sample.window, &g.pid);
                        g.dpi = GetDpiForWindow(sample.window);
                        g.ready = g.pid == sample.pid && GetWindowRect(sample.window, &g.bounds) &&
                                  GetPropW(sample.window, styler::OwnerProperty);
                        const auto lease = GetPropW(sample.window, styler::OwnerLeaseProperty);
                        // These messages run after frame acquisition. Allow a busy
                        // startup thread to finish its callbacks without coalescing frames.
                        constexpr UINT metricsTimeoutMs = 500;
                        if (g.ready && lease) {
                            DWORD_PTR kind{};
                            if (SendMessageTimeoutW(sample.window, styler::DiagnosticMessage(),
                                                    WPARAM(styler::Metric::InlineKind), 0,
                                                    SMTO_ABORTIFHUNG | SMTO_BLOCK, metricsTimeoutMs, &kind)) {
                                g.viewsButtons = kind == 9;
                                g.hostedWinUIButtons = kind == styler::HostedWinUIAdapter;
                            }
                        }
                        const auto readCenters = [&] {
                            for (unsigned i = 0; i < g.screen.size(); ++i) {
                                DWORD_PTR x{}, y{};
                                constexpr auto flags = SMTO_ABORTIFHUNG | SMTO_BLOCK;
                                if (!SendMessageTimeoutW(sample.window, styler::DiagnosticMessage(),
                                                         WPARAM(styler::Metric::ButtonCenterX), i, flags,
                                                         metricsTimeoutMs, &x) ||
                                    !SendMessageTimeoutW(sample.window, styler::DiagnosticMessage(),
                                                         WPARAM(styler::Metric::ButtonCenterY), i, flags,
                                                         metricsTimeoutMs, &y))
                                    return false;
                                g.screen[i] = {LONG(x), LONG(y)};
                            }
                            return true;
                        };
                        if (g.ready && !readCenters()) {
                            // Retry the whole snapshot after the busy thread has
                            // had a chance to finish opening the project.
                            g.ready =
                                lease && lease == GetPropW(sample.window, styler::OwnerLeaseProperty) && readCenters();
                            std::cout << "actual-caption-metrics-retry; hwnd=" << sample.window << "; ready=" << g.ready
                                      << std::endl;
                        }
                        if (g.ready) {
                            g.logicalDiameter = MulDiv(12, g.dpi, 96);
                            auto anchor = g.screen[1];
                            g.ready = PhysicalToLogicalPointForPerMonitorDPI(sample.window, &anchor) != FALSE;
                            POINT end{anchor.x + g.logicalDiameter, anchor.y + g.logicalDiameter};
                            g.ready = g.ready && LogicalToPhysicalPointForPerMonitorDPI(sample.window, &anchor) &&
                                      LogicalToPhysicalPointForPerMonitorDPI(sample.window, &end);
                            g.physicalDiameter = end.x - anchor.x;
                            const auto heightOnScreen = end.y - anchor.y;
                            g.ready = g.ready && g.physicalDiameter > 0 && heightOnScreen > 0 &&
                                      heightOnScreen >= g.physicalDiameter - 1 &&
                                      heightOnScreen <= g.physicalDiameter + 1;
                            if (!g.ready) {
                                // A virtualized HWND can reject a cross-process point conversion.
                                // Use matching physical and host-logical window extents to recover scale.
                                RECT logical{};
                                {
                                    const styler::WindowGeometryScope hostCoordinates(sample.window);
                                    g.ready = GetWindowRect(sample.window, &logical) && !IsRectEmpty(&logical);
                                }
                                if (g.ready) {
                                    const auto physicalWidth = MulDiv(g.logicalDiameter, g.bounds.right - g.bounds.left,
                                                                      logical.right - logical.left);
                                    const auto physicalHeight =
                                        MulDiv(g.logicalDiameter, g.bounds.bottom - g.bounds.top,
                                               logical.bottom - logical.top);
                                    g.ready = physicalWidth >= 8 && physicalWidth <= 64 &&
                                              physicalHeight >= physicalWidth - 1 &&
                                              physicalHeight <= physicalWidth + 1;
                                    g.physicalDiameter = physicalWidth;
                                }
                            }
                        }
                        RECT currentBounds{};
                        DWORD currentPid{};
                        GetWindowThreadProcessId(sample.window, &currentPid);
                        g.ready = g.ready && lease && lease == GetPropW(sample.window, styler::OwnerLeaseProperty) &&
                                  currentPid == g.pid && GetDpiForWindow(sample.window) == g.dpi &&
                                  GetWindowRect(sample.window, &currentBounds) && EqualRect(&g.bounds, &currentBounds);
                        if (!g.ready || !EqualRect(&sample.bounds, &g.bounds))
                            std::cout << "actual-caption-metrics-geometry; hwnd=" << sample.window
                                      << "; ready=" << g.ready << "; dpi=" << g.dpi << "; bounds=" << g.bounds.left
                                      << ',' << g.bounds.top << ',' << g.bounds.right << ',' << g.bounds.bottom
                                      << std::endl;
                    }
                    const bool known =
                        g.ready && sample.pid == g.pid && sample.dpi == g.dpi && EqualRect(&sample.bounds, &g.bounds);
                    auto relative = g.screen;
                    for (auto &point : relative) {
                        point.x -= sample.origin.x;
                        point.y -= sample.origin.y;
                    }
                    if (known) {
                        const bool scaled =
                            g.viewsButtons || g.hostedWinUIButtons || g.logicalDiameter != g.physicalDiameter;
                        sample.physicalButtonDiameter = g.physicalDiameter;
                        const bool built = scaled
                                               ? signature_.BuildCompositorScaled(relative, g.physicalDiameter, width,
                                                                                  height, 0b111, g.hostedWinUIButtons)
                                               : signature_.Build(relative, g.physicalDiameter, width, height);
                        if (built && signature_.Matches(sample.pixels.data(), width * 4, width, height))
                            sample.frame = PresentedStartup::Frame::Styled;
                    } else
                        ++invalidGeometry;
                }
            }
            if (sample.frame == Frame::Styled) {
                ++styled;
                visible = true;
                if (!firstStyledCaption && sample.window && !sample.pixels.empty())
                    firstStyledCaption = &sample;
            } else if (sample.frame == Frame::Changed) {
                ++unstyled;
                if (sample.window)
                    ++ownedUnstyled;
            } else if (sample.frame == PresentedStartup::Frame::Background) {
                ++background;
                if (visible)
                    ++disappeared;
            } else if (sample.frame == PresentedStartup::Frame::Auxiliary)
                ++auxiliaryFrames;
            else if (sample.frame == PresentedStartup::Frame::NoUpdate && sample.updates && visible && !sample.window &&
                     !sample.blocked)
                ++disappeared;
            frames << "{\"presentedQpc\":" << sample.presented.QuadPart << ",\"accumulated\":" << sample.updates
                   << ",\"hwnd\":" << reinterpret_cast<UINT_PTR>(sample.window) << ",\"pid\":" << sample.pid
                   << ",\"dpi\":" << sample.dpi << ",\"bounds\":[" << sample.bounds.left << "," << sample.bounds.top
                   << "," << sample.bounds.right << "," << sample.bounds.bottom << "],\"captureOrigin\":["
                   << sample.origin.x << "," << sample.origin.y << "],\"frame\":" << unsigned(sample.frame);
            if (sample.captureGap) {
                using UpdateRegion = PresentedStartup::UpdateRegion;
                const auto &gap = *sample.captureGap;
                const char *region = gap.updateRegion == UpdateRegion::IntersectsCrop ? "intersects"
                                     : gap.updateRegion == UpdateRegion::OutsideCrop  ? "outside"
                                                                                      : "unknown";
                frames << ",\"coalescedCrop\":\"" << region << "\",\"acquireQpcTicks\":" << gap.acquireTicks
                       << ",\"cropMapQpcTicks\":" << gap.mapTicks;
            }
            if (sample.blocked) {
                frames << ",\"overlappingWindow\":" << reinterpret_cast<UINT_PTR>(sample.blocker);
                if (!sample.window && sample.frame == PresentedStartup::Frame::Background)
                    ++backgroundWithBlocker;
            }
            if (!IsRectEmpty(&sample.ownerReferenceDifference)) {
                const auto &rect = sample.ownerReferenceDifference;
                frames << ",\"ownerReferenceDifference\":[" << rect.left << ',' << rect.top << ',' << rect.right << ','
                       << rect.bottom << ']';
            }
            if (sample.fullBackdropMatched)
                frames << ",\"fullBackdropMatched\":true";
            if (sample.nativeCaption.paint)
                frames << ",\"startupNativeCaptionPaint\":" << sample.nativeCaption.paint;
            if (sample.nativeCaption.hostedWinUI) {
                const auto &centers = sample.nativeCaption.centers;
                frames << ",\"hostedWinUIButtonCenters\":[";
                for (size_t i = 0; i < centers.size(); i += 2)
                    frames << (i ? "," : "") << '[' << centers[i] - sample.origin.x << ','
                           << centers[i + 1] - sample.origin.y << ']';
                frames << ']';
            }
            if (sample.startupOwner.window) {
                const auto &owner = sample.startupOwner;
                frames << ",\"startupOwner\":{\"hwnd\":" << reinterpret_cast<UINT_PTR>(owner.window)
                       << ",\"pid\":" << owner.pid << ",\"visible\":" << (owner.visible ? "true" : "false")
                       << ",\"unownedRoot\":" << (owner.unownedRoot ? "true" : "false") << '}';
            }
            if (!IsRectEmpty(&sample.desktopUpdateBounds)) {
                const auto &rect = sample.desktopUpdateBounds;
                frames << ",\"desktopUpdateBounds\":[" << rect.left << ',' << rect.top << ',' << rect.right << ','
                       << rect.bottom << ']' << ",\"desktopUpdateRectsCoalesced\":"
                       << (sample.desktopUpdateRectsCoalesced ? "true" : "false");
            }
            if (sample.popupsAfterReadback.began.QuadPart) {
                auto writeSnapshot = [&](const char *key, const PopupSnapshot &snapshot) {
                    frames << ",\"" << key << "\":{\"beganQpc\":" << snapshot.began.QuadPart
                           << ",\"endedQpc\":" << snapshot.ended.QuadPart
                           << ",\"enumerated\":" << (snapshot.enumerated ? "true" : "false")
                           << ",\"overflow\":" << (snapshot.overflow ? "true" : "false") << ",\"windows\":[";
                    bool first = true;
                    for (const auto &popup : snapshot.windows) {
                        if (!first)
                            frames << ',';
                        first = false;
                        frames << "{\"hwnd\":" << reinterpret_cast<UINT_PTR>(popup.hwnd);
                        if (popup.cloakKnown)
                            frames << ",\"cloak\":" << popup.cloak;
                        if (popup.boundsKnown) {
                            const auto &rect = popup.bounds;
                            frames << ",\"bounds\":[" << rect.left << ',' << rect.top << ',' << rect.right << ','
                                   << rect.bottom << ']';
                        }
                        frames << '}';
                    }
                    frames << "]}";
                };
                writeSnapshot(applicationCloakEvidence ? "visibleRootsBeforeReadback" : "visiblePopupsBeforeReadback",
                              sample.popupsBeforeReadback);
                writeSnapshot(applicationCloakEvidence ? "visibleRootsAfterReadback" : "visiblePopupsAfterReadback",
                              sample.popupsAfterReadback);
            }
            if (sample.auxiliaryRejection)
                frames << ",\"auxiliaryRejection\":\"" << sample.auxiliaryRejection << '"';
            if (sample.auxiliaryRecheck)
                frames << ",\"auxiliaryRecheck\":\"" << sample.auxiliaryRecheck << '"';
            if (sample.auxiliary.window) {
                const auto &rect = sample.auxiliary.bounds;
                frames << ",\"verifiedAuxiliary\":" << reinterpret_cast<UINT_PTR>(sample.auxiliary.window)
                       << ",\"auxiliaryBounds\":[" << rect.left << "," << rect.top << "," << rect.right << ","
                       << rect.bottom << "]";
            }
            if (sample.physicalButtonDiameter)
                frames << ",\"physicalButtonDiameter\":" << sample.physicalButtonDiameter;
            if (sample.unsupportedGeometry)
                frames << ",\"unsupportedGeometry\":true";
            if (sample.surfaceGeometryChanged)
                frames << ",\"captionSurfaceGeometryChanged\":true";
            if (sample.popupOwner || (scope.ownerlessDialogClass && sample.window))
                frames << ",\"popupOwnerHwnd\":" << reinterpret_cast<UINT_PTR>(sample.popupOwner);
            if (sample.surface.hwnd) {
                const auto &rect = sample.surface.bounds;
                frames << ",\"captionSurface\":" << reinterpret_cast<UINT_PTR>(sample.surface.hwnd)
                       << ",\"captionSurfaceBounds\":[" << rect.left << "," << rect.top << "," << rect.right << ","
                       << rect.bottom << "]"
                       << ",\"captionSurfaceRoles\":" << sample.surface.applicationRoles;
            }
            if (clientPixels &&
                (sample.frame == PresentedStartup::Frame::Styled || sample.frame == PresentedStartup::Frame::Changed)) {
                if (sample.clientAttributed) {
                    auto &bgr = clientBgr;
                    const auto &source = clientCropOrigin ? sample.clientCropPixels : sample.pixels;
                    size_t index{};
                    for (LONG y = sample.cropPatch.top; y < sample.cropPatch.bottom; ++y)
                        for (LONG x = sample.cropPatch.left; x < sample.cropPatch.right; ++x)
                            for (size_t channel = 0; channel < 3; ++channel)
                                bgr[index++] = static_cast<char>(source[(size_t(y) * width + x) * 4 + channel]);
                    clientFile.write(bgr.data(), bgr.size());
                    const auto &rc = sample.clientPatch;
                    frames << ",\"clientPatch\":[" << rc.left << "," << rc.top << "," << rc.right << "," << rc.bottom
                           << "],\"clientPixelOffset\":" << clientSamples++ * patchBytes;
                } else
                    ++clientRejected;
            }
            frames << "}" << std::endl;
        }
        const auto save = [&](const Sample &sample, const wchar_t *name) {
            BITMAPFILEHEADER file{};
            file.bfType = 0x4d42;
            file.bfOffBits = sizeof(file) + sizeof(BITMAPINFOHEADER);
            file.bfSize = file.bfOffBits + static_cast<DWORD>(sample.pixels.size());
            BITMAPINFOHEADER info{};
            info.biSize = sizeof(info);
            info.biWidth = width;
            info.biHeight = -static_cast<LONG>(height);
            info.biPlanes = 1;
            info.biBitCount = 32;
            std::ofstream bitmap(output / name, std::ios::binary);
            bitmap.write(reinterpret_cast<const char *>(&file), sizeof(file));
            bitmap.write(reinterpret_cast<const char *>(&info), sizeof(info));
            bitmap.write(reinterpret_cast<const char *>(sample.pixels.data()), sample.pixels.size());
            return bitmap.good();
        };
        if (firstHostedWinUICaption)
            check(save(*firstHostedWinUICaption, L"first-hosted-winui-caption.bmp") &&
                      save(*lastHostedWinUICaption, L"last-hosted-winui-caption.bmp"),
                  "retain the first and last WinUI title crops");
        const bool firstStyledSaved =
            firstStyledCaption && check(save(*firstStyledCaption, L"first-owned-styled-caption.bmp"),
                                        "retain the first attributed styled title crop");
        capture_.SaveChanged(output / L"owned-actual-caption");
        check(styled && !ownedUnstyled,
              "all attributed window caption samples contain their expected spatially verified circular controls");
        check(unstyled == ownedUnstyled, "no changed caption samples lack window attribution");
        check(!missed && !unavailable && !overflow,
              "actual caption observation contains no coalesced, inaccessible or overflowed compositor updates");
        check(!occluded && !changedRootSets && !invalidGeometry && !disappeared && !ambiguous,
              "all actual caption frames have an unambiguous owned, uncovered, stable region");
        std::ofstream record{output / L"caption-pixels.json"};
        if (clientPixels)
            clientFile.close();
        const bool clientWritable =
            !clientPixels || check(clientFile.good(), "retain exact RGB bytes of attributed client patches");
        frames.flush();
        const bool writable =
            check(frames.good() && record.good(), "retain the complete frame ledger and pixel verdict");
        verified = styled && !unstyled && !missed && !unavailable && !overflow && !occluded && !changedRootSets &&
                   !invalidGeometry && !disappeared && !ambiguous && writable && clientWritable;

        // Later gaps still invalidate the full interval. The first update is
        // independently attributable only with a complete, proven prefix.
        const auto firstOwned = std::find_if(samples.begin(), samples.end(), [](const Sample &sample) {
            return sample.window != nullptr && !sample.fullBackdropMatched;
        });
        const auto firstPresent = firstOwned == samples.end() ? 0 : firstOwned->presented.QuadPart;
        const auto endFirstUpdate = std::find_if(firstOwned, samples.end(), [firstPresent](const Sample &sample) {
            return sample.presented.QuadPart != firstPresent;
        });
        const auto prefixFailure = std::find_if_not(samples.begin(), firstOwned, [](const Sample &sample) {
            return PresentedStartup::ProvenCaptionPrefix(sample.frame, sample.updates, sample.blocked,
                                                         sample.auxiliary.window != nullptr);
        });
        const bool firstOwnedUpdateVerified =
            firstPresent > 0 && std::all_of(firstOwned, endFirstUpdate, [](const Sample &sample) {
                return sample.window && sample.updates == 1 && sample.frame == Frame::Styled && !sample.blocked &&
                       !sample.unsupportedGeometry && !sample.surfaceGeometryChanged;
            });
        firstOwnedCaptionVerified = writable && firstOwnedUpdateVerified && prefixFailure == firstOwned;
        hostedStartupWindow_ = nullptr;
        // The first proven frame can demonstrate a live renderer even if later
        // updates leave the full startup interval unverified.
        if (firstOwnedCaptionVerified && firstOwned->nativeCaption.hostedWinUI) {
            hostedStartupWindow_ = firstOwned->window;
            hostedStartupPid_ = firstOwned->pid;
            hostedStartupGeometry_ = firstOwned->nativeCaption;
        }
        record << std::boolalpha << "{\"styled\":" << styled << ",\"unstyled\":" << unstyled
               << ",\"coalesced\":" << missed << ",\"unavailable\":" << unavailable << ",\"overflow\":" << overflow
               << ",\"disappeared\":" << disappeared << ",\"multipleRoots\":" << multiple
               << ",\"presentedFrames\":" << presentedFrames << ",\"changedRootSets\":" << changedRootSets
               << ",\"occluded\":" << occluded << ",\"invalidGeometry\":" << invalidGeometry
               << ",\"unattributed\":" << ambiguous << ",\"background\":" << background
               << ",\"auxiliaryFrames\":" << auxiliaryFrames << ",\"sampleCount\":" << samples.size()
               << ",\"diagnosticGeometryQueriedAfterCapture\":true,\"captionPixelsVerified\":" << verified
               << ",\"clientContentVerified\":false";
        record << ",\"ownedUnstyled\":" << ownedUnstyled << ",\"changedWithoutWindow\":" << unstyled - ownedUnstyled
               << ",\"firstOwnedCaptionVerified\":" << firstOwnedCaptionVerified
               << ",\"firstOwnedUpdateVerified\":" << firstOwnedUpdateVerified
               << ",\"firstOwnedCaptionQpc\":" << firstPresent;
        if (firstStyledSaved)
            record << ",\"firstStyledCaptionEvidence\":{\"presentedQpc\":" << firstStyledCaption->presented.QuadPart
                   << ",\"hwnd\":" << reinterpret_cast<UINT_PTR>(firstStyledCaption->window)
                   << ",\"file\":\"first-owned-styled-caption.bmp\"}";
        if (prefixFailure != firstOwned)
            record << ",\"firstOwnedPrefixFailure\":{\"presentedQpc\":" << prefixFailure->presented.QuadPart
                   << ",\"frame\":" << unsigned(prefixFailure->frame) << ",\"accumulated\":" << prefixFailure->updates
                   << ",\"overlappingWindow\":" << reinterpret_cast<UINT_PTR>(prefixFailure->blocker) << '}';
        if (clientPixels)
            record << ",\"clientPixelFormat\":\"BGR24\",\"clientPatchBytes\":" << patchBytes
                   << ",\"clientPixelSamples\":" << clientSamples << ",\"clientPixelRejected\":" << clientRejected
                   << ",\"clientPixelFileWritten\":" << clientWritable;
        if (clientCropOrigin)
            record << ",\"clientCropWindowOffset\":[" << clientCropOrigin->x << ',' << clientCropOrigin->y << ']'
                   << ",\"clientPatchWidth\":" << width << ",\"clientPatchHeight\":" << height;
        record << ",\"backgroundWithOverlappingWindow\":" << backgroundWithBlocker
               << ",\"naturalStartupAccepted\":false}" << std::endl;
        std::cout << "actual-caption-first-owned=" << firstOwnedCaptionVerified << "; presentedQpc=" << firstPresent
                  << std::endl;
        std::cout << "actual-caption-styled=" << styled << "; unstyled=" << unstyled << "; coalesced=" << missed
                  << "; unavailable=" << unavailable << "; overflow=" << overflow << "; disappeared=" << disappeared
                  << "; multiple=" << multiple << "; changed-root-sets=" << changedRootSets << "; occluded=" << occluded
                  << "; invalid-geometry=" << invalidGeometry << "; unattributed=" << ambiguous
                  << "; verified=" << verified << std::endl;
    }
};