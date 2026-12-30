#pragma once
#include "original-title-layout.h"
#include "startup-owned-windows.h"
namespace styler::testing {
inline HWND StartupFixtureControl(HWND root, int id) {
    struct Search {
        int id;
        HWND found{};
        unsigned visited{};
    } search{id};
    EnumChildWindows(
        root,
        [](HWND child, LPARAM value) -> BOOL {
            auto &item = *reinterpret_cast<Search *>(value);
            if (++item.visited > 512)
                return FALSE;
            if (GetDlgCtrlID(child) == item.id) {
                item.found = child;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.found;
}
inline RECT StartupFixtureBounds(HWND control, HWND root) {
    RECT bounds{};
    GetWindowRect(control, &bounds);
    MapWindowPoints(nullptr, root, reinterpret_cast<POINT *>(&bounds), 2);
    return bounds;
}
template <class Check> HWND InspectOriginFixture(HANDLE job, HWND owner, const std::wstring &kind, Check check) {
    const auto windows = OwnedVisibleWindows(job);
    auto window = windows.size() == 1 ? windows.front() : nullptr;
    if (!check(window && GetPropW(window, SampleProperty) && GetPropW(window, OwnerProperty) == owner &&
                   GetPropW(window, AttachTimingProperty) == reinterpret_cast<HANDLE>(1),
               "the real system message route prepared the exact owned fixture before its first show"))
        return window;
    RECT outer{}, client{};
    POINT origin{};
    GetWindowRect(window, &outer);
    GetClientRect(window, &client);
    ClientToScreen(window, &origin);
    check(outer.left == 260 && outer.top == 220 && outer.right == 860 && outer.bottom == 580 &&
              origin.x == outer.left && origin.y == outer.top && client.right == 600 && client.bottom == 360,
          "the original title row, outer bounds and complete client size remain unchanged");
    DWORD_PTR paints{};
    const bool queried = SendMessageTimeoutW(window, DiagnosticMessage(), static_cast<WPARAM>(Metric::CaptionPaints), 0,
                                             SMTO_BLOCK | SMTO_ABORTIFHUNG, 2000, &paints) != 0;
    check(queried && paints > 0 && GetPropW(window, chrome::OriginalTitleProperty) == reinterpret_cast<HANDLE>(1),
          "ownership is backed by successful button rendering inside the original title row");
    const bool children =
        kind == L"composition-title-child-controls" ||
        (kind == L"composition-title-nested-controls" || kind == L"composition-title-mirrored-controls");
    if (children) {
        const auto first = StartupFixtureBounds(StartupFixtureControl(window, 71), window),
                   second = StartupFixtureBounds(StartupFixtureControl(window, 72), window);
        const auto dpi = GetDpiForWindow(window);
        check(first.left == MulDiv(92, dpi, 96) && second.left == MulDiv(132, dpi, 96) && first.top == 0 &&
                  second.top == 0 && first.right - first.left == MulDiv(30, dpi, 96),
              "both original HWND controls remain in their original row to the right of the injected buttons");
    }
    if ((kind == L"composition-title-nested-controls" || kind == L"composition-title-mirrored-controls")) {
        const auto container = StartupFixtureControl(window, 70);
        const auto bounds = StartupFixtureBounds(container, window);
        RECT clientBounds{};
        GetClientRect(container, &clientBounds);
        check(container && bounds.left == 0 && bounds.top == 0 && bounds.right == 600 && bounds.bottom == 360 &&
                  clientBounds.right == 600 && clientBounds.bottom == 360,
              "the nested title container retains its complete original client and window geometry");
    }
    return window;
}
template <class Check> void RestoreOriginFixture(HWND window, HWND owner, const std::wstring &kind, Check check) {
    DWORD_PTR detached{};
    check(window &&
              SendMessageTimeoutW(window, DetachMessage(), reinterpret_cast<WPARAM>(owner), 0,
                                  SMTO_BLOCK | SMTO_ABORTIFHUNG, 2000, &detached) &&
              detached == Acknowledged && !GetPropW(window, OwnerProperty),
          "the system-message fixture restores explicitly before the hooks are removed");
    if (window && (kind == L"composition-title-child-controls" ||
                   (kind == L"composition-title-nested-controls" || kind == L"composition-title-mirrored-controls"))) {
        const auto first = StartupFixtureBounds(StartupFixtureControl(window, 71), window),
                   second = StartupFixtureBounds(StartupFixtureControl(window, 72), window);
        check(first.left == 0 && second.left == MulDiv(40, GetDpiForWindow(window), 96),
              "detach restores both original title-control positions exactly");
    }
}
} // namespace styler::testing
