// Local WMS child window. The real rebar owns layout. Test input uses
// the toolbar's published button rectangle and the synthetic skin's keys.
static bool checkOwned(HWND frame, HWND bands, HWND view, Site *site, IViewObject *drawable,
                       POINT original, POINT business) {
#define OWNED_CHECK(test) do { if (!(test)) { std::cout<<"FAIL "<<#test<<std::endl; return false; } } while(false)
    const auto parent = GetWindow(frame, GW_OWNER);
    OWNED_CHECK(parent && IsWindowVisible(parent) && site->button && site->closeAction);
    struct Host {
        HWND bands;
        unsigned requests{};
        static LRESULT CALLBACK receive(HWND root, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
            auto &host = *reinterpret_cast<Host *>(data);
            if (msg == WM_SIZE) SendMessageW(host.bands, WM_SIZE, wp, lp);
            if (msg == WM_CLOSE) {
                if (++host.requests != 1) ShowWindow(root, SW_HIDE); // first close vetoed by owner
                return 0;
            }
            return DefSubclassProc(root, msg, wp, lp);
        }
    } host{bands};
    macdows::WmsSubviewTitle title;
    OWNED_CHECK(SetWindowSubclass(frame, Host::receive, 1, DWORD_PTR(&host)));
    struct Remove {
        HWND frame;
        ~Remove() {
            RemoveWindowSubclass(frame, route, 1);
            RemoveWindowSubclass(frame, Host::receive, 1);
        }
    } remove{frame};
    OWNED_CHECK(SetWindowSubclass(frame, route, 1, DWORD_PTR(&title)));
    site->subwindow = frame;
    const auto attach = [&] {
        return title.attach(bands, 17, L"Close", site->part, site->group, site->button, site->closeAction);
    };
    const auto resize = [&](int width, int height) {
        return SetWindowPos(frame, nullptr, 0, 0, width, height, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOMOVE);
    };
    auto visible = [&] { return IsWindowVisible(frame) && IsWindowVisible(parent) && IsWindowEnabled(parent); };
    auto active = [&](bool expected, bool parked = false) {
        const auto bar = title.toolbar();
        if (!!bar != expected || SendMessageW(bands, RB_GETBANDCOUNT, 0, 0) != (expected || parked ? 2 : 1)) return false;
        for (auto object : {site->button.p, site->group.p, site->part.p}) {
            CComVariant state;
            const auto key = object == site->part.p ? L"visible" : L"enabled";
            if (!object || FAILED(CComDispatchDriver(object).GetPropertyByName(key, &state)) ||
                state.vt != VT_BOOL || (state.boolVal != VARIANT_FALSE) == expected) return false;
        }
        if (!expected) return true;
        RECT item{}, outer{};
        if (!GetWindowRect(frame, &outer) || !SendMessageW(bar, TB_GETITEMRECT, 0, LPARAM(&item))) return false;
        MapWindowPoints(bar, nullptr, reinterpret_cast<POINT *>(&item), 2);
        return item.left == outer.left && item.right <= outer.right && !IsRectEmpty(&item);
    };
    auto click = [](HWND window, LPARAM pt) {
        SendMessageW(window, WM_MOUSEMOVE, 0, pt);
        SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, pt);
        SendMessageW(window, WM_LBUTTONUP, 0, pt);
        pump(100);
    };
    auto redPoint = [&] {
        RECT item{};
        SendMessageW(title.toolbar(), TB_GETITEMRECT, 0, LPARAM(&item));
        return MAKELPARAM((item.left+item.right)/2, (item.top+item.bottom)/2);
    };
    OWNED_CHECK(attach() && active(false));
    ShowWindow(frame, SW_SHOWNOACTIVATE);
    pump(100);
    OWNED_CHECK(visible() && active(false) && markers(view, "compact", drawable) == 1);
    OWNED_CHECK(resize(320, 220) && active(true) && markers(view, "expanded", drawable) == 2);
    const auto old = title.toolbar();
    SIZE size{};
    OWNED_CHECK(SendMessageW(old, TB_GETMAXSIZE, 0, LPARAM(&size)) && size.cx > 1);
    const auto held = redPoint();
    SendMessageW(old, WM_LBUTTONDOWN, MK_LBUTTON, held);
    OWNED_CHECK(GetCapture() == old && resize(size.cx - 1, 220));
    OWNED_CHECK(!GetCapture() && !IsWindow(old) && active(false));
    OWNED_CHECK(resize(320, 160) && active(false) && resize(320, 220) && active(true));
    SendMessageW(title.toolbar(), WM_LBUTTONUP, 0, held);
    OWNED_CHECK(!title.handle(17, LPARAM(old)) && !site->closes && !site->saves && !host.requests);
    std::cout<<"compact-first=1 narrow-handoff=1 old-actions=0 restored-left=1"<<std::endl;

    // A skin reload can remove both bands, then recreate just the body
    // in a later dispatch. The existing WMS view stays alive throughout.
    REBARBANDINFOW content{REBARBANDINFOW_V6_SIZE};
    content.fMask = RBBIM_STYLE | RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_ID;
    OWNED_CHECK(SendMessageW(bands, RB_GETBANDINFOW, 1, LPARAM(&content)) && content.hwndChild == view);
    const auto removed = title.toolbar();
    SendMessageW(removed, WM_LBUTTONDOWN, MK_LBUTTON, redPoint());
    OWNED_CHECK(GetCapture() == removed && SendMessageW(bands, RB_DELETEBAND, 0, 0));
    OWNED_CHECK(!GetCapture() && !IsWindow(removed) && active(false));
    OWNED_CHECK(SendMessageW(bands, RB_DELETEBAND, 0, 0));
    pump(60);
    OWNED_CHECK(!title.toolbar() && !SendMessageW(bands, RB_GETBANDCOUNT, 0, 0));
    OWNED_CHECK(SendMessageW(bands, RB_INSERTBANDW, 0, LPARAM(&content)));
    ShowWindow(view, SW_SHOWNOACTIVATE);
    pump(80);
    std::cout<<"restored-style="<<content.fStyle<<" rows="<<SendMessageW(bands,RB_GETBANDCOUNT,0,0)
             <<" original="<<active(false)<<" visible="<<IsWindowVisible(view)<<" bar="<<title.toolbar()<<std::endl;
    OWNED_CHECK(active(true) && !title.handle(17, LPARAM(removed)));
    SendMessageW(title.toolbar(), WM_LBUTTONUP, 0, held);
    OWNED_CHECK(!host.requests && !site->saves && !site->closes);
    std::cout<<"band-removed=1 deferred-body=1 rebound=1 stale-close=0"<<std::endl;

    const auto current = title.toolbar();
    // The body alone may also be reinserted while the title remains.
    SendMessageW(current, WM_LBUTTONDOWN, MK_LBUTTON, redPoint());
    OWNED_CHECK(GetCapture() == current && SendMessageW(bands, RB_DELETEBAND, 1, 0));
    OWNED_CHECK(!GetCapture() && SendMessageW(bands, RB_INSERTBANDW, 1, LPARAM(&content)));
    ShowWindow(view, SW_SHOWNOACTIVATE);
    pump(80);
    SendMessageW(current, WM_LBUTTONUP, 0, held);
    OWNED_CHECK(title.toolbar() == current && active(true) && !host.requests && !site->saves);
    std::cout<<"body-only=1 same-toolbar=1 stale-close=0"<<std::endl;

    // The host can restore an order and row style without deleting any band.
    for (bool move : {true, false}) {
        SendMessageW(current, WM_LBUTTONDOWN, MK_LBUTTON, redPoint());
        OWNED_CHECK(GetCapture() == current);
        if (move) {
            OWNED_CHECK(SendMessageW(bands, RB_MOVEBAND, 0, 1));
        } else {
            REBARBANDINFOW style{REBARBANDINFOW_V6_SIZE};
            style.fMask = RBBIM_STYLE;
            OWNED_CHECK(SendMessageW(bands, RB_GETBANDINFOW, 1, LPARAM(&style)));
            style.fStyle &= ~RBBS_BREAK;
            OWNED_CHECK(SendMessageW(bands, RB_SETBANDINFOW, 1, LPARAM(&style)));
        }
        pump(70);
        const bool released = GetCapture() != current;
        SendMessageW(current, WM_LBUTTONUP, 0, held);
        auto first = SendMessageW(bands, RB_IDTOINDEX, 17, 0);
        auto rows = SendMessageW(bands, RB_GETROWCOUNT, 0, 0);
        std::cout<<(move ? "reordered" : "restyled")<<" first="<<first<<" rows="<<rows
                 <<" released="<<released<<" stale-close="<<host.requests<<std::endl;
        OWNED_CHECK(first == 0 && rows == 2 && released && title.toolbar() == current &&
                    active(true) && !host.requests && !site->saves && !site->closes);
    }

    // A skin can temporarily hide just our band. Keep both band slots
    // in place so its later show request cannot target the content.
    for (bool direct : {true, false}) {
        auto showTitle = [&](bool show) {
            if (direct) return SendMessageW(bands, RB_SHOWBAND, 0, show) != 0;
            REBARBANDINFOW style{REBARBANDINFOW_V6_SIZE};
            style.fMask = RBBIM_STYLE;
            if (!SendMessageW(bands, RB_GETBANDINFOW, 0, LPARAM(&style))) return false;
            if (show) style.fStyle &= ~RBBS_HIDDEN;
            else style.fStyle |= RBBS_HIDDEN;
            return SendMessageW(bands, RB_SETBANDINFOW, 0, LPARAM(&style)) != 0;
        };
        SendMessageW(current, WM_LBUTTONDOWN, MK_LBUTTON, redPoint());
        OWNED_CHECK(GetCapture() == current && showTitle(false));
        pump(70);
        std::cout<<"hide-direct="<<direct<<" parked="<<active(false,true)<<" toolbar-visible="
                 <<IsWindowVisible(current)<<" body-visible="<<IsWindowVisible(view)<<std::endl;
        OWNED_CHECK(active(false,true) && !IsWindowVisible(current) && IsWindowVisible(view) &&
                    !GetCapture() && !title.handle(17, LPARAM(current)) &&
                    !SendMessageW(current, TB_ISBUTTONENABLED, 17, 0));
        OWNED_CHECK(showTitle(true));
        pump(70);
        SendMessageW(current, WM_LBUTTONUP, 0, held);
        OWNED_CHECK(title.toolbar() == current && active(true) && IsWindowVisible(current) &&
                    !host.requests && !site->saves && !site->closes);
        std::cout<<"show-direct="<<direct<<" resumed=1 same-toolbar=1 stale-close=0"<<std::endl;
    }

    // A page switch hides the content band first. Its index must not
    // shift even if a whole layout dispatch elapses before the return.
    OWNED_CHECK(SendMessageW(bands, RB_SHOWBAND, 1, FALSE));
    REBARBANDINFOW hidden{REBARBANDINFOW_V6_SIZE};
    hidden.fMask = RBBIM_CHILD | RBBIM_STYLE;
    auto read = SendMessageW(bands, RB_GETBANDINFOW, 1, LPARAM(&hidden));
    std::cout<<"body-immediate="<<read<<" style="<<hidden.fStyle<<" view="<<(hidden.hwndChild==view)
             <<" bands="<<SendMessageW(bands, RB_GETBANDCOUNT, 0, 0)<<std::endl;
    pump(70);
    const bool found = SendMessageW(bands, RB_GETBANDINFOW, 1, LPARAM(&content)) && content.hwndChild == view;
    std::cout<<"body-hidden="<<!IsWindowVisible(view)<<" found="<<found<<" style="<<content.fStyle
             <<" parked="<<active(false,true)<<" bands="<<SendMessageW(bands, RB_GETBANDCOUNT, 0, 0)<<std::endl;
    OWNED_CHECK(active(false,true) && !IsWindowVisible(view) && found);
    OWNED_CHECK(SendMessageW(bands, RB_SHOWBAND, 1, TRUE));
    pump(70);
    OWNED_CHECK(title.toolbar() == current && IsWindowVisible(view) && active(true));
    std::cout<<"body-show=1 body-index=1 same-toolbar=1"<<std::endl;

    // ReBar IDs belong to the host. Keep the command and remove only the
    // original toolbar on the final compact transition, even with a new ID.
    REBARBANDINFOA renamed{REBARBANDINFOA_V6_SIZE};
    renamed.fMask = RBBIM_ID;
    renamed.wID = 117;
    OWNED_CHECK(SendMessageW(bands, RB_SETBANDINFOA, 0, LPARAM(&renamed)));
    pump(70);
    OWNED_CHECK(active(true) && title.toolbar() == current && SendMessageW(bands, RB_IDTOINDEX, 117, 0) == 0 &&
                SendMessageW(current, TB_COMMANDTOINDEX, 17, 0) == 0);
    std::cout<<"renumber=117 toolbar-command=17 same-toolbar=1"<<std::endl;

    // Switch between the real owner and its popup on this desktop. Neither
    // the geometry nor the visibility of the toolbar needs to change.
    SetActiveWindow(frame);
    OWNED_CHECK(GetActiveWindow() == frame);
    const auto down = redPoint();
    SendMessageW(current, WM_LBUTTONDOWN, MK_LBUTTON, down);
    OWNED_CHECK(GetCapture() == current);
    SetActiveWindow(parent);
    OWNED_CHECK(GetActiveWindow() == parent);
    const bool released = GetCapture() != current;
    SetActiveWindow(frame);
    SendMessageW(current, WM_LBUTTONUP, 0, down);
    std::cout<<"activation-return="<<(GetActiveWindow()==frame)<<" released="<<released
             <<" stale-close="<<host.requests<<" saves="<<site->saves<<std::endl;
    OWNED_CHECK(GetActiveWindow() == frame && released && !host.requests && !site->saves &&
                !site->closes && title.toolbar() == current && active(true));

    for (UINT change : {WM_SYSCOLORCHANGE, WM_SETTINGCHANGE, WM_DPICHANGED,
                        WM_DISPLAYCHANGE, WM_DWMCOMPOSITIONCHANGED, WM_DWMCOLORIZATIONCOLORCHANGED}) {
        SendMessageW(current, WM_LBUTTONDOWN, MK_LBUTTON, down);
        OWNED_CHECK(GetCapture() == current);
        RECT bounds{};
        GetWindowRect(frame, &bounds);
        const auto dpi = GetDpiForWindow(frame);
        SendMessageW(frame, change, change == WM_SETTINGCHANGE ? SPI_SETHIGHCONTRAST :
                     change == WM_DPICHANGED ? MAKELONG(dpi, dpi) : 0, change == WM_DPICHANGED ? LPARAM(&bounds) : 0);
        const bool dropped = GetCapture() != current;
        SendMessageW(current, WM_LBUTTONUP, 0, down);
        std::cout<<"appearance="<<change<<" released="<<dropped<<" stale-close="<<host.requests
                 <<" saves="<<site->saves<<std::endl;
        OWNED_CHECK(dropped && !host.requests && !site->saves && !site->closes && title.toolbar() == current && active(true));
    }

    // The host can move without entering a modal move loop. Exercise
    // this independently of plain Esc on the frame and on the toolbar.
    for (int mode = 0; mode != 3; ++mode) {
        SendMessageW(current, WM_LBUTTONDOWN, MK_LBUTTON, down);
        OWNED_CHECK(GetCapture() == current);
        if (mode == 0) {
            RECT before{}, during{}, after{};
            constexpr UINT flags = SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;
            OWNED_CHECK(GetWindowRect(frame, &before));
            OWNED_CHECK(SetWindowPos(frame, nullptr, before.left + GetSystemMetrics(SM_CXSIZE), before.top, 0, 0, flags));
            OWNED_CHECK(GetWindowRect(frame, &during) && during.left != before.left);
            OWNED_CHECK(SetWindowPos(frame, nullptr, before.left, before.top, 0, 0, flags));
            OWNED_CHECK(GetWindowRect(frame, &after) && EqualRect(&before, &after));
        } else {
            HWND target = mode == 1 ? frame : current;
            SendMessageW(target, WM_KEYDOWN, VK_ESCAPE, 1);
            SendMessageW(target, WM_KEYUP, VK_ESCAPE, 0xc0000001);
        }
        const bool clear = GetCapture() != current;
        std::cout<<"interruption="<<mode<<" released="<<clear<<std::endl;
        OWNED_CHECK(clear);
        SendMessageW(current, WM_LBUTTONUP, 0, down);
        OWNED_CHECK(!host.requests && !site->saves && !site->closes && title.toolbar() == current && active(true));
    }

    for (bool menu : {true, false}) {
        SendMessageW(current, WM_LBUTTONDOWN, MK_LBUTTON, down);
        OWNED_CHECK(GetCapture() == current);
        SendMessageW(frame, menu ? WM_ENTERMENULOOP : WM_ENTERSIZEMOVE, menu, 0);
        SendMessageW(frame, menu ? WM_EXITMENULOOP : WM_EXITSIZEMOVE, menu, 0);
        OWNED_CHECK(GetCapture() != current);
        SendMessageW(current, WM_LBUTTONUP, 0, down);
        OWNED_CHECK(!host.requests && !site->saves && !site->closes && title.toolbar() == current && active(true));
        std::cout<<(menu ? "menu" : "move")<<"-return=1 released=1 stale-close=0 saves=0"<<std::endl;
    }

    // Theme propagation can include every descendant, even the existing
    // toolbar. Only its layout direction is owned by the title binding.
    const auto oldStyle = GetWindowLongW(current, GWL_EXSTYLE);
    const auto viewStyle = GetWindowLongW(view, GWL_EXSTYLE);
    SendMessageW(current, WM_LBUTTONDOWN, MK_LBUTTON, redPoint());
    OWNED_CHECK(GetCapture() == current);
    SetWindowLongW(current, GWL_EXSTYLE, (oldStyle ^ WS_EX_RTLREADING) | WS_EX_LAYOUTRTL);
    const auto newStyle = GetWindowLongW(current, GWL_EXSTYLE);
    const bool leading = active(true);
    SetWindowLongW(current, GWL_EXSTYLE, oldStyle);
    SendMessageW(current, WM_LBUTTONUP, 0, down);
    std::cout<<"live-mirror-left="<<leading<<" text-style="<<(newStyle == (oldStyle ^ WS_EX_RTLREADING))
             <<" same-toolbar="<<(title.toolbar()==current)<<" stale-saves="<<site->saves<<std::endl;
    OWNED_CHECK(leading && newStyle == (oldStyle ^ WS_EX_RTLREADING) && title.toolbar() == current &&
                active(true) && GetWindowLongW(view, GWL_EXSTYLE) == viewStyle && !GetCapture() &&
                !site->saves && !site->closes && !host.requests);

    struct Release {
        HWND frame;
        unsigned trips{};
        bool appSwitch{};
        static LRESULT CALLBACK observe(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
            auto &self = *reinterpret_cast<Release *>(data);
            if (msg == WM_CAPTURECHANGED && !self.trips) {
                ++self.trips;
                if (self.appSwitch) {
                    SendMessageW(self.frame, WM_ACTIVATEAPP, FALSE, 0);
                    SendMessageW(self.frame, WM_ACTIVATEAPP, TRUE, 0);
                } else {
                    EnableWindow(self.frame, FALSE);
                    EnableWindow(self.frame, TRUE);
                }
            }
            return DefSubclassProc(w, msg, wp, lp);
        }
    } release{frame};
    for (bool appSwitch : {false, true}) {
        release = {frame, 0, appSwitch};
        OWNED_CHECK(SetWindowSubclass(current, Release::observe, 1, DWORD_PTR(&release)));
        click(current, redPoint());
        RemoveWindowSubclass(current, Release::observe, 1);
        std::cout<<(appSwitch ? "release-activation=" : "release-modal=")<<release.trips
                 <<" stale-close="<<host.requests<<std::endl;
        OWNED_CHECK(release.trips == 1 && !host.requests && !site->saves && !site->closes && active(true));
    }
    click(view, MAKELPARAM(business.x, business.y));
    click(current, redPoint());
    OWNED_CHECK(host.requests == 1 && site->business == 1 && visible() && active(true));
    click(current, redPoint());
    OWNED_CHECK(host.requests == 2 && !IsWindowVisible(frame) && IsWindowVisible(parent));
    OWNED_CHECK(!title.handle(17, LPARAM(current)) && site->closes == 2);
    ShowWindow(frame, SW_SHOWNOACTIVATE);
    pump(80);
    OWNED_CHECK(visible() && active(true) && title.toolbar() == current);
    click(view, MAKELPARAM(business.x, business.y));
    OWNED_CHECK(site->business == 2 && resize(320, 160) && active(false));
    OWNED_CHECK(SendMessageW(bands, RB_IDTOINDEX, 117, 0) < 0 &&
                SendMessageW(bands, RB_GETBANDINFOW, 0, LPARAM(&content)) && content.hwndChild == view);
    std::cout<<"renumber-removed=1 body-retained=1"<<std::endl;
    title.detach();
    OWNED_CHECK(resize(320, 220) && active(false) && !IsWindow(current));
    pump(100);
    click(view, MAKELPARAM(original.x, original.y));
    std::cout<<"owned-close="<<host.requests<<" visible="<<IsWindowVisible(frame)
             <<" owner="<<IsWindowVisible(parent)<<" saved="<<site->saves<<" business="<<site->business<<std::endl;
    OWNED_CHECK(!site->invalid && host.requests == 3 && site->saves == 3 && site->closes == 3 &&
                !IsWindowVisible(frame) && IsWindowVisible(parent) && IsWindowEnabled(parent));
    site->subwindow = nullptr;
    return true;
#undef OWNED_CHECK
}
