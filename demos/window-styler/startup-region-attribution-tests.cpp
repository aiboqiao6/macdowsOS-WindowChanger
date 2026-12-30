#include "startup-region-attribution.h"
#include "startup-presentation-tests.h"
#include <iostream>
#include <string>
using styler::testing::AttributeStartupRegion;
int wmain() {
    unsigned checks{}, failures{};
    auto check = [&](bool value, const char *text) {
        ++checks;
        failures += !value;
        std::cout << (value ? "PASS " : "FAIL ") << text << std::endl;
    };
    {
        const RECT crop{228, 228, 428, 388}, client{344, 228, 3108, 1700};
        const RECT expected{356, 316, 420, 372};
        const auto shifted = styler::testing::StartupClientSampleRect(crop, client);
        const auto outside = styler::testing::StartupClientSampleRect(crop, RECT{360, 228, 3108, 1700});
        check(EqualRect(&shifted, &expected) && IsRectEmpty(&outside),
              "sample the shifted client and reject a crop too narrow to contain the whole patch");
    }
    const auto old = GetThreadDesktop(GetCurrentThreadId());
    const auto name = L"WindowChanger.RegionAttribution." + std::to_wstring(GetCurrentProcessId());
    auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop))
        return 2;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = L"WindowChanger.RegionAttribution.Fixture";
    RegisterClassW(&cls);
    auto create = [&](HWND owner, int x = 260) {
        return CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName,
                               L"Owned metadata fixture", WS_POPUP, x, 220, 600, 360, owner, nullptr, cls.hInstance,
                               nullptr);
    };
    auto backdrop = create(nullptr), fixture = create(nullptr), surface = create(fixture), foreign = create(nullptr),
         extra = create(nullptr);
    check(backdrop && fixture && surface && foreign && extra,
          "create only private-desktop windows for real attribution transitions");
    SetPropW(fixture, styler::SampleProperty, reinterpret_cast<HANDLE>(1));
    SetPropW(extra, styler::SampleProperty, reinterpret_cast<HANDLE>(1));
    SetPropW(fixture, styler::testing::LegacyCaptionSurfaceProperty, surface);
    const RECT region{260, 220, 460, 380};
    ShowWindow(backdrop, SW_SHOWNOACTIVATE);
    unsigned queries{};
    auto owned = [&] {
        ++queries;
        return IsWindowVisible(fixture) ? std::vector<HWND>{fixture} : std::vector<HWND>{};
    };
    auto result = AttributeStartupRegion(backdrop, region, owned);
    check(result.uncovered && result.target == backdrop && !result.appearanceAttempted && queries == 1,
          "an empty stable snapshot attributes the owned backdrop without retry");
    queries = 0;
    auto appearing = [&] {
        ++queries;
        if (queries == 1) {
            ShowWindow(fixture, SW_SHOWNOACTIVATE);
            ShowWindow(surface, SW_SHOWNOACTIVATE);
            return std::vector<HWND>{};
        }
        return std::vector<HWND>{fixture};
    };
    result = AttributeStartupRegion(backdrop, region, appearing);
    check(result.uncovered && result.appearanceResolved && result.target == fixture && queries == 2,
          "resolve an actual owned caption-surface appearance between enumeration and z-order observation with one "
          "ownership requery");
    check(!result.blocker && result.appearanceBlocker == surface && result.windows.size() == 1,
          "retain the initial appearance identity while validating the new single owned root");
    queries = 0;
    result = AttributeStartupRegion(backdrop, region, owned);
    check(result.uncovered && !result.appearanceAttempted && queries == 1,
          "a stable owned root keeps the one-query path");
    auto popup = create(fixture);
    ShowWindow(popup, SW_SHOWNOACTIVATE);
    queries = 0;
    auto unknownOwned = [&] {
        ++queries;
        return queries == 1 ? std::vector<HWND>{} : std::vector<HWND>{fixture};
    };
    result = AttributeStartupRegion(backdrop, region, unknownOwned);
    check(!result.uncovered && result.blocker == popup && !result.appearanceAttempted && queries == 1,
          "an unrelated owned popup cannot masquerade as the registered caption surface during first appearance");
    DestroyWindow(popup);
    ShowWindow(foreign, SW_SHOWNOACTIVATE);
    queries = 0;
    result = AttributeStartupRegion(backdrop, region, owned);
    check(!result.uncovered && result.blocker == foreign && !result.appearanceAttempted && queries == 1,
          "a real unrelated top-level blocker remains an occlusion even in the same process");
    queries = 0;
    auto empty = [&] {
        ++queries;
        return std::vector<HWND>{};
    };
    result = AttributeStartupRegion(backdrop, region, empty);
    check(!result.uncovered && result.blocker == foreign && queries == 1,
          "never retry away a foreign blocker above an initially empty snapshot");
    SetPropW(foreign, styler::SampleProperty, reinterpret_cast<HANDLE>(1));
    queries = 0;
    auto mismatched = [&] {
        ++queries;
        return queries == 1 ? std::vector<HWND>{} : std::vector<HWND>{fixture};
    };
    result = AttributeStartupRegion(backdrop, region, mismatched);
    check(!result.uncovered && !result.appearanceResolved && result.blocker == foreign && queries == 2,
          "a sample marker alone cannot replace exact fresh owned-root membership");
    RemovePropW(foreign, styler::SampleProperty);
    ShowWindow(foreign, SW_HIDE);
    ShowWindow(fixture, SW_HIDE);
    ShowWindow(surface, SW_HIDE);
    queries = 0;
    auto twoRoots = [&] {
        ++queries;
        if (queries == 1) {
            ShowWindow(fixture, SW_SHOWNOACTIVATE);
            ShowWindow(surface, SW_SHOWNOACTIVATE);
            return std::vector<HWND>{};
        }
        return std::vector<HWND>{fixture, extra};
    };
    result = AttributeStartupRegion(backdrop, region, twoRoots);
    check(!result.uncovered && !result.appearanceResolved && result.windows.size() == 2 && queries == 2,
          "multiple owned roots remain ambiguous during first appearance");
    ShowWindow(fixture, SW_HIDE);
    ShowWindow(surface, SW_HIDE);
    SetWindowPos(fixture, nullptr, 261, 220, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    queries = 0;
    result = AttributeStartupRegion(backdrop, region, appearing);
    check(!result.uncovered && result.misplaced && !result.appearanceResolved && queries == 2,
          "an appearing owned root at the wrong capture origin is never accepted");
    ShowWindow(fixture, SW_HIDE);
    ShowWindow(surface, SW_HIDE);
    SetWindowPos(fixture, nullptr, 260, 220, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    queries = 0;
    auto lateForeign = [&] {
        ++queries;
        if (queries == 1) {
            ShowWindow(fixture, SW_SHOWNOACTIVATE);
            ShowWindow(surface, SW_SHOWNOACTIVATE);
            return std::vector<HWND>{};
        }
        ShowWindow(foreign, SW_SHOWNOACTIVATE);
        return std::vector<HWND>{fixture};
    };
    result = AttributeStartupRegion(backdrop, region, lateForeign);
    check(!result.uncovered && result.blocker == foreign && !result.appearanceResolved && queries == 2,
          "the second z-order check still rejects a foreign blocker introduced during ownership revalidation");
    using styler::testing::ReadStartupClientPatch;
    ShowWindow(foreign, SW_HIDE);
    ShowWindow(surface, SW_HIDE);
    const RECT bounds{260, 220, 860, 580}, patch{300, 308, 428, 364}, expected{40, 88, 168, 144};
    RECT client{};
    check(ReadStartupClientPatch(fixture, bounds, patch, client) && EqualRect(&client, &expected),
          "an unobstructed real client patch has exact client-relative coordinates");
    const RECT moved{261, 220, 861, 580}, outside{259, 308, 428, 364};
    check(!ReadStartupClientPatch(fixture, moved, patch, client) &&
              !ReadStartupClientPatch(fixture, bounds, outside, client),
          "reject a stale window origin or a patch extending beyond its window");
    ShowWindow(surface, SW_SHOWNOACTIVATE);
    check(!ReadStartupClientPatch(fixture, bounds, patch, client),
          "an owned caption surface intersecting client pixels blocks attribution");
    ShowWindow(surface, SW_HIDE);
    const auto clip = CreateRectRgn(0, 0, 100, 360);
    const bool clipped = clip && SetWindowRgn(fixture, clip, TRUE);
    if (clip && !clipped)
        DeleteObject(clip);
    check(clipped && !ReadStartupClientPatch(fixture, bounds, patch, client),
          "reject a patch that is only partially inside the real window region");
    SetWindowRgn(fixture, nullptr, TRUE);
    const auto ex = GetWindowLongPtrW(fixture, GWL_EXSTYLE);
    SetWindowLongPtrW(fixture, GWL_EXSTYLE, ex | WS_EX_LAYERED);
    check(!ReadStartupClientPatch(fixture, bounds, patch, client), "reject a layered target without provable opacity");
    check(SetLayeredWindowAttributes(fixture, 0, 255, LWA_ALPHA) &&
              ReadStartupClientPatch(fixture, bounds, patch, client) && EqualRect(&client, &expected),
          "attribute a fully opaque uniformly layered target");
    check(SetLayeredWindowAttributes(fixture, 0, 254, LWA_ALPHA) &&
              !ReadStartupClientPatch(fixture, bounds, patch, client),
          "reject a uniformly translucent target");
    check(SetLayeredWindowAttributes(fixture, RGB(1, 2, 3), 255, LWA_ALPHA | LWA_COLORKEY) &&
              !ReadStartupClientPatch(fixture, bounds, patch, client),
          "reject a color-keyed target even at full uniform opacity");
    SetWindowLongPtrW(fixture, GWL_EXSTYLE, ex);
    constexpr LONG_PTR auxiliaryEx = WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP;
    const RECT auxiliaryBounds{3717, 2037, 3792, 2112};
    check(styler::testing::HasStartupAuxiliaryShape(WS_POPUP, auxiliaryEx, auxiliaryBounds, 144),
          "an isolated small nonactivating composition popup can be a background exception");
    check(
        !styler::testing::HasStartupAuxiliaryShape(WS_POPUP | WS_CAPTION, auxiliaryEx, auxiliaryBounds, 144) &&
            !styler::testing::HasStartupAuxiliaryShape(WS_POPUP, auxiliaryEx | WS_EX_APPWINDOW, auxiliaryBounds, 144) &&
            !styler::testing::HasStartupAuxiliaryShape(WS_POPUP, auxiliaryEx, {0, 0, 200, 200}, 144),
        "a captioned, explicit application or oversized popup cannot qualify");
    const HWND roots[]{fixture};
    const HWND invalidRoots[]{nullptr};
    check(styler::testing::StartupRootsClearOfAuxiliary(roots, auxiliaryBounds) &&
              !styler::testing::StartupRootsClearOfAuxiliary(roots, bounds) &&
              !styler::testing::StartupRootsClearOfAuxiliary(invalidRoots, auxiliaryBounds),
          "require every startup root to have known bounds disjoint from the auxiliary pixels");
    styler::testing::StartupBackgroundCoverage covered(&auxiliaryBounds), whole(nullptr);
    check(!covered.Changed() && covered.AcceptDifference({3717, 2037}) && covered.Changed() &&
              covered.AcceptDifference({3791, 2111}) && !covered.AcceptDifference({3792, 2056}) &&
              !whole.AcceptDifference({3717, 2037}),
          "reject a single changed pixel outside the exact auxiliary bounds");
    styler::testing::StartupAuxiliarySnapshot before{foreign, 11, 12, auxiliaryBounds};
    auto after = before;
    check(styler::testing::SameStartupAuxiliary(before, after), "retain a stable auxiliary identity and rectangle");
    ++after.bounds.right;
    check(!styler::testing::SameStartupAuxiliary(before, after) &&
              !styler::testing::ReadStartupAuxiliary(foreign, nullptr, {0, 0, 3840, 2160}).window,
          "reject stale auxiliary geometry and missing isolated job ownership");
    {
        const auto emptyJob = CreateJobObjectW(nullptr, nullptr);
        HANDLE verifiedProcess =
            OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, GetCurrentProcessId());
        styler::testing::StartupWindowScope scope{emptyJob, &verifiedProcess};
        const auto root = CreateWindowExW(0, cls.lpszClassName, L"Verified shortcut fixture", WS_OVERLAPPEDWINDOW, 260,
                                          220, 600, 360, nullptr, nullptr, cls.hInstance, nullptr);
        ShowWindow(root, SW_SHOWNOACTIVATE);
        bool enumerated{};
        auto windows = styler::testing::OwnedVisibleWindows(emptyJob, &enumerated);
        check(emptyJob && root && enumerated && windows.empty(),
              "an empty job cannot claim an unrelated private-desktop root");
        windows = styler::testing::OwnedVisibleWindows(scope, &enumerated);
        check(verifiedProcess && root && enumerated &&
                  std::find(windows.begin(), windows.end(), root) != windows.end() &&
                  scope.Owns(GetCurrentProcessId()) && !scope.Owns(0),
              "only the explicitly held process can add its eligible root to an empty job scope");
        if (verifiedProcess)
            CloseHandle(verifiedProcess);
        verifiedProcess = nullptr;
        windows = styler::testing::OwnedVisibleWindows(scope, &enumerated);
        check(enumerated && windows.empty() && !scope.Owns(GetCurrentProcessId()),
              "removing the verified handle revokes window attribution");
        if (root)
            DestroyWindow(root);
        if (emptyJob)
            CloseHandle(emptyJob);
    }
    using Frame = PresentedStartup::Frame;
    check(PresentedStartup::ProvenCaptionPrefix(Frame::Background, 1, false, false),
          "retain an unobstructed full-background startup update");
    check(PresentedStartup::ProvenCaptionPrefix(Frame::Background, 1, true, true) &&
              PresentedStartup::ProvenCaptionPrefix(Frame::Auxiliary, 1, true, true),
          "retain a single update with an independently verified auxiliary window");
    check(!PresentedStartup::ProvenCaptionPrefix(Frame::Background, 1, true, false) &&
              !PresentedStartup::ProvenCaptionPrefix(Frame::Auxiliary, 1, true, false),
          "reject a startup prefix blocked by an unverified window");
    check(!PresentedStartup::ProvenCaptionPrefix(Frame::Background, 2, true, true) &&
              !PresentedStartup::ProvenCaptionPrefix(Frame::Auxiliary, 2, true, true) &&
              !PresentedStartup::ProvenCaptionPrefix(Frame::Changed, 1, true, true),
          "reject coalesced or unexplained pixel changes despite auxiliary ownership");
    for (auto window : {foreign, extra, surface, fixture, backdrop})
        DestroyWindow(window);
    UnregisterClassW(cls.lpszClassName, cls.hInstance);
    check(SetThreadDesktop(old) && CloseDesktop(desktop),
          "release the private attribution desktop after all its windows close");
    std::cout << "checks=" << checks << "; failures=" << failures << "; compositor-frames-verified=false" << std::endl;
    return failures ? 1 : 0;
}
