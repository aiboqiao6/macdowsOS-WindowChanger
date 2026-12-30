#pragma once
#include <algorithm>
#define VERIFY(test)                                                                                                   \
    do {                                                                                                               \
        if (!(test)) {                                                                                                 \
            printf("FAIL line %d %s\n", __LINE__, #test);                                                              \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

static int closes{};
static LRESULT CALLBACK Veto(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (msg == WM_CLOSE) {
        ++closes;
        return 0;
    }
    return DefSubclassProc(h, msg, w, l);
}
int TestSlot(HWND h, IUICollection *items) {
    using namespace styler;
    wchar_t path[4096]{};
    VERIFY(GetEnvironmentVariableW(L"TITLE_TOOLBAR_MODULE", path, 4096));
    auto library = LoadLibraryW(path);
    VERIFY(library);
    auto probe = reinterpret_cast<AdapterProbeV1>(GetProcAddress(library, "MacdowsTitleLayoutProbeV1"));
    auto attach = reinterpret_cast<AdapterAttachV1>(GetProcAddress(library, "MacdowsTitleLayoutAttachV1"));
#if defined(_M_IX86)
    if (!probe)
        probe = reinterpret_cast<AdapterProbeV1>(GetProcAddress(library, "_MacdowsTitleLayoutProbeV1@4"));
    if (!attach)
        attach = reinterpret_cast<AdapterAttachV1>(GetProcAddress(library, "_MacdowsTitleLayoutAttachV1@4"));
#endif
    VERIFY(probe && attach);
    auto controller = CreateWindowExW(0, L"STATIC", L"Owner", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr);
    VERIFY(controller && SetWindowSubclass(h, Veto, 1, 0));
    auto before = business;
    auto style = GetWindowLongW(h, GWL_STYLE);
    HWND dock{};
    auto surface = windows_ribbon::ExtendedSurface(h, dock);
    RECT original{}, pane{};
    VERIFY(surface && GetWindowRect(dock, &original) && GetWindowRect(surface, &pane));
    auto point = [](RECT r) { return MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2); };
    auto describe = [&] {
        RECT d{}, n{};
        POINT client{};
        GetWindowRect(dock, &d);
        GetWindowRect(surface, &n);
        ClientToScreen(h, &client);
        printf("dpi=%u style=%lx root=%ld,%ld surface=%ld,%ld dockTop=%ld firstBusiness=%ld,%ld\n", GetDpiForWindow(h),
               GetWindowLongW(h, GWL_STYLE), client.x, client.y, n.left, n.top, d.top, business.left, business.top);
        for (int x : {0, 16, 23, 28, 31, 32, 34, 36, 40}) {
            auto pos = MAKELPARAM(n.left + MulDiv(x, GetDpiForWindow(h), 96), (n.top + d.top) / 2);
            printf("%d:%d/%d ", x, int(SendMessageW(h, WM_NCHITTEST, 0, pos)),
                   int(SendMessageW(surface, WM_NCHITTEST, 0, pos)));
        }
        puts("");
    };
    describe();
    VERIFY(!IsRectEmpty(&before) && before.top < original.top);
    AdapterContextV1 ctx;
    ctx.window = h;
    ctx.owner = controller;
    ctx.adapterId = 301;
    VERIFY(SetPropW(h, RequestProperty, controller));
    VERIFY(probe(&ctx) == ERROR_SUCCESS);
    auto status = attach(&ctx);
    RemovePropW(h, RequestProperty);
    printf("attach=%lu\n", status);
    describe();
    VERIFY(status == ERROR_SUCCESS);
    auto bar = FindWindowExW(h, nullptr, TOOLBARCLASSNAMEW, nullptr);
    VERIFY(bar && IsWindowVisible(bar) && !GetMenu(h) && SendMessageW(bar, TB_BUTTONCOUNT, 0, 0) == 3);
    business = {};
    VERIFY(!Snapshot(h));
    describe();
    RECT box{}, after{};
    VERIFY(GetWindowRect(bar, &box) && GetWindowRect(dock, &after));
    printf("lights=%ld,%ld,%ld,%ld dockDelta=%ld businessDelta=%ld,%ld\n", box.left, box.top, box.right, box.bottom,
           after.top - original.top, business.left - before.left, business.top - before.top);
    VERIFY(EqualRect(&original, &after) && EqualRect(&business, &before));
    const auto dpi = GetDpiForWindow(h);
    const int pitch = MulDiv(20, dpi, 96);
    const int indent = box.right - box.left - 3 * pitch;
    VERIFY(indent >= 0 && indent <= MulDiv(8, dpi, 96));
    VERIFY(box.left == after.left && box.bottom <= after.top);

    // UIA still reports NetUI source coordinates. The visible toolbar
    // occupies the former system icon cell and the QAT is on its right.
    RECT presented = business;
    // Probe the visible command, independently of icon size and padding.
    int visible = box.right;
    while (visible < after.right && SendMessageW(h, WM_NCHITTEST, 0,
           MAKELPARAM(visible, (business.top + business.bottom) / 2)) == HTCAPTION)
        ++visible;
    VERIFY(visible < after.right);
    OffsetRect(&presented, visible - business.left, 0);
    VERIFY(presented.left >= box.right && SendMessageW(h, WM_NCHITTEST, 0, point(presented)) == HTCLIENT);
    for (int i = 0; i < 3; ++i) {
        RECT rc{};
        VERIFY(SendMessageW(bar, TB_GETITEMRECT, i, LPARAM(&rc)) && rc.right - rc.left == pitch &&
               rc.left == indent + i * pitch);
    }
    VERIFY(GetPropW(h, InlineProperty) == HANDLE(301) && GetPropW(h, DwmCaption::borderKey));
    VERIFY(!(GetWindowLongW(h, GWL_STYLE) & WS_DLGFRAME));
    TITLEBARINFOEX info{sizeof(info)};
    SendMessageW(h, WM_GETTITLEBARINFOEX, 0, LPARAM(&info));
    for (int i : {2, 3, 5})
        VERIFY(IsRectEmpty(&info.rgrect[i]) && (info.rgstate[i] & STATE_SYSTEM_INVISIBLE) &&
               (info.rgstate[i] & STATE_SYSTEM_UNAVAILABLE));
    UINT count = 0;
    CHECK(items->GetCount(&count));
    VERIFY(count == 2);
    auto click = [&](int index) {
        RECT slot{};
        if (!SendMessageW(bar, TB_GETITEMRECT, index, LPARAM(&slot)))
            return false;
        auto where = point(slot);
        MapWindowPoints(bar, nullptr, reinterpret_cast<POINT *>(&slot), 2);
        if (SendMessageW(h, WM_NCHITTEST, 0, point(slot)) != HTCLIENT)
            return false;
        SendMessageW(bar, WM_LBUTTONDOWN, MK_LBUTTON, where);
        SendMessageW(bar, WM_LBUTTONUP, 0, where);
        return true;
    };
    auto drag = MAKELPARAM((box.right + box.left + after.right) / 3, (box.top + box.bottom) / 2);
    const auto dragHit = SendMessageW(h, WM_NCHITTEST, 0, drag);
    printf("drag hit=%lld business hit=%lld\n", (long long)dragHit,
           (long long)SendMessageW(h, WM_NCHITTEST, 0, point(presented)));
    VERIFY(dragHit == HTCAPTION);
    RedrawWindow(h, nullptr, nullptr, RDW_UPDATENOW | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
    const auto painted = [&](const char *phase) {
        RECT frame{}, tile{};
        if (!GetWindowRect(h, &frame) || !GetWindowRect(bar, &tile))
            return false;
        RECT visible{}, firstCell{};
        if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &visible, sizeof(visible))) ||
            !SendMessageW(bar, TB_GETITEMRECT, 0, LPARAM(&firstCell)))
            return false;
        const int padding = firstCell.left;
        printf("visible inset %s=%ld padding=%d center=%ld\n", phase, tile.left - visible.left, padding,
               tile.left - visible.left + padding + pitch / 2);
        if (tile.left - visible.left + padding != MulDiv(8, GetDpiForWindow(h), 96))
            return false;
        const int width = tile.right - tile.left, height = tile.bottom - tile.top;
        auto real = GetWindowDC(h);
        auto dc = CreateCompatibleDC(real);
        auto bm = CreateCompatibleBitmap(real, width, height);
        auto prior = SelectObject(dc, bm);
        BitBlt(dc, 0, 0, width, height, real, tile.left - frame.left, tile.top - frame.top, SRCCOPY);
        GdiFlush();
        // A private desktop can be inactive. Check each cell separately so
        // three grey faces cannot all be counted from the same button.
        const bool focused = GetForegroundWindow() == h;
        const COLORREF palette[]{RGB(255,95,87), RGB(255,189,46), RGB(40,200,64)};
        int pixels[3]{};
        bool centered = true;
        for (int i = 0; i < 3; ++i) {
            const auto expected = focused ? palette[i] : RGB(181,181,181);
            const int start = padding + i * pitch;
            centered &= GetPixel(dc, start + pitch / 2, height / 2) == expected;
            for (int x = start; x < start + pitch; ++x)
                for (int y = 0; y < height; ++y)
                    pixels[i] += GetPixel(dc, x, y) == expected;
        }
        printf("lamp pixels %s=%d,%d,%d focused=%d centered=%d\n", phase, pixels[0], pixels[1], pixels[2],
               focused, centered);
        SelectObject(dc, prior);
        DeleteObject(bm);
        DeleteDC(dc);
        ReleaseDC(h, real);
        const int target = MulDiv(12, GetDpiForWindow(h), 96);
        const int minimum = target * target * 3 / 5;
        return centered && target > 0 && pixels[0] >= minimum && pixels[1] >= minimum && pixels[2] >= minimum;
    };
    // Inspect the pixels the custom toolbar actually prints. The common
    // control can hold four correct image lists and still draw the wrong one.
    const auto face = [&](int index, int dx = 0, int dy = 0) {
        RECT r{}, cell{};
        GetClientRect(bar, &r);
        SendMessageW(bar, TB_GETITEMRECT, index, LPARAM(&cell));
        auto screen = GetDC(bar);
        auto dc = CreateCompatibleDC(screen);
        auto bitmap = CreateCompatibleBitmap(screen, r.right, r.bottom);
        auto old = SelectObject(dc, bitmap);
        SendMessageW(bar, WM_PRINTCLIENT, WPARAM(dc), PRF_CLIENT);
        auto color = GetPixel(dc, (cell.left + cell.right) / 2 + dx, (cell.top + cell.bottom) / 2 + dy);
        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);
        ReleaseDC(bar, screen);
        return color;
    };
    const int sample = MulDiv(3, dpi, 96);
    for (auto activation : {WA_INACTIVE, WA_ACTIVE}) {
        SendMessageW(h, WM_ACTIVATE, activation, 0);
        for (int i = 0; i < 3; ++i) {
            TBBUTTON button{};
            RECT cell{};
            VERIFY(SendMessageW(bar, TB_GETBUTTON, i, LPARAM(&button)) && (button.fsState & TBSTATE_ENABLED));
            VERIFY(SendMessageW(bar, TB_GETITEMRECT, i, LPARAM(&cell)));
            SendMessageW(bar, TB_SETHOTITEM, -1, 0);
            const auto plain = face(i);
            if (activation == WA_INACTIVE)
                VERIFY(plain == RGB(181,181,181));
            SendMessageW(bar, WM_MOUSEMOVE, 0, point(cell));
            const auto mark = face(i);
            const auto fill = face(i, sample, sample / 2 + 1);
            printf("active=%d role=%d plain=%06lx hot=%06lx fill=%06lx\n", activation, i, plain, mark, fill);
            VERIFY(mark != plain && mark != CLR_INVALID && face((i + 1) % 3) != mark);
            VERIFY(SendMessageW(bar, TB_PRESSBUTTON, button.idCommand, TRUE));
            VERIFY(face(i, sample, sample / 2 + 1) != fill);
            VERIFY(SendMessageW(bar, TB_PRESSBUTTON, button.idCommand, FALSE));
            SendMessageW(bar, WM_MOUSELEAVE, 0, 0);
            VERIFY(face(i) == plain);
        }
    }
    SendMessageW(h, WM_ACTIVATE, GetForegroundWindow() == h ? WA_ACTIVE : WA_INACTIVE, 0);
    RedrawWindow(bar, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    VERIFY(painted("frame"));
    RedrawWindow(surface, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    VERIFY(painted("source"));
    RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOCHILDREN);
    VERIFY(painted("root"));
    auto target = presented;
    MapWindowPoints(nullptr, h, reinterpret_cast<POINT *>(&target), 2);
    SendMessageW(h, WM_MOUSEMOVE, 0, point(target));
    SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, point(target));
    SendMessageW(h, WM_LBUTTONUP, 0, point(target));
    VERIFY(!Snapshot(h) && invoked == 1);
    VERIFY(click(0) && closes == 1);
    VERIFY(click(2) && IsZoomed(h));
    business = {};
    VERIFY(!Snapshot(h));
    describe();
    VERIFY(painted("maximized"));
    VERIFY(IsWindowVisible(bar) && click(2) && !IsZoomed(h));
    VERIFY(click(1) && IsIconic(h));
    ShowWindow(h, SW_RESTORE);
    SendMessageW(h, WM_THEMECHANGED, 0, 0);
    VERIFY(IsWindowVisible(bar) && GetPropW(h, DwmCaption::borderKey));
    VERIFY(!Snapshot(h) && painted("theme"));
    auto flushLayout = [&] {
        MSG msg{};
        const auto reconcile = RegisterWindowMessageW(L"Macdows.WindowStyler.RibbonLayout.v1");
        for (int i = 0; i < 8 && PeekMessageW(&msg, h, reconcile, reconcile, PM_REMOVE); ++i)
            DispatchMessageW(&msg);
        return !PeekMessageW(&msg, h, reconcile, reconcile, PM_NOREMOVE);
    };
    ShowWindow(surface, SW_HIDE);
    VERIFY(flushLayout());
    VERIFY(!IsWindow(bar) && !GetPropW(h, DwmCaption::borderKey) && !GetPropW(h, InlineProperty));
    VERIFY((GetWindowLongW(h, GWL_STYLE) & WS_CAPTION) == (style & WS_CAPTION));
    ShowWindow(surface, SW_SHOWNOACTIVATE);
    VERIFY(flushLayout());
    bar = FindWindowExW(h, nullptr, TOOLBARCLASSNAMEW, nullptr);
    VERIFY(bar && IsWindowVisible(bar) && GetPropW(h, InlineProperty) == HANDLE(301));
    ShowWindow(bar, SW_HIDE);
    VERIFY(flushLayout());
    bar = FindWindowExW(h, nullptr, TOOLBARCLASSNAMEW, nullptr);
    VERIFY(bar && IsWindowVisible(bar) && GetPropW(h, InlineProperty) == HANDLE(301));
    VERIFY(DestroyWindow(bar) && flushLayout());
    bar = FindWindowExW(h, nullptr, TOOLBARCLASSNAMEW, nullptr);
    VERIFY(bar && IsWindowVisible(bar) && GetPropW(h, InlineProperty) == HANDLE(301));
    EnableWindow(h, FALSE);
    for (int i = 0; i < 3; ++i) {
        TBBUTTON button{};
        VERIFY(SendMessageW(bar, TB_GETBUTTON, i, LPARAM(&button)) && !(button.fsState & TBSTATE_ENABLED));
    }
    EnableWindow(h, TRUE);
    RedrawWindow(h, nullptr, nullptr, RDW_UPDATENOW | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
    VERIFY(painted("rebuilt") && click(0) && closes == 2);
    VERIFY(SendMessageW(h, DetachMessage(), WPARAM(controller), 0) == Acknowledged);
    VERIFY(!IsWindow(bar) && !GetPropW(h, DwmCaption::borderKey) && !GetPropW(h, InlineProperty));
    VERIFY((GetWindowLongW(h, GWL_STYLE) & WS_CAPTION) == (style & WS_CAPTION));
    RemoveWindowSubclass(h, Veto, 1);
    DestroyWindow(controller);
    puts("PASS native toolbar on original Quick Access row, veto, maximize, restore, minimize, theme and detach");
    return 0;
}
