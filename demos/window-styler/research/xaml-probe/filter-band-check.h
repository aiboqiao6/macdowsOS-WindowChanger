// Real DesktopWindowXamlSource search row with a separate body source and
// three transparent input siblings. Exercise the installed adapter contract.
void CheckFilterBand(wchar_t const* library, std::wstring_view mode) {
    const bool joint = mode == L"--filter-joint";
    const bool root = mode == L"--filter-root";
    const bool content = mode == L"--filter-content";
    auto module = GetModuleHandleW(nullptr);
    auto plugin = LoadLibraryExW(library, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    auto probe = reinterpret_cast<styler::AdapterProbeV1>(GetProcAddress(plugin, "MacdowsTitleLayoutProbeV1"));
    auto attach = reinterpret_cast<styler::AdapterAttachV1>(GetProcAddress(plugin, "MacdowsTitleLayoutAttachV1"));
    auto controller = CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,0,0,nullptr,nullptr,module,nullptr);
    Require(plugin && probe && attach && controller, "filter production adapter");
    for (auto name : {L"BandPane", L"BandField", L"BandFrame"}) {
        WNDCLASSW cls{};
        cls.hInstance = module;
        cls.lpszClassName = name;
        cls.lpfnWndProc = [](HWND h, UINT msg, WPARAM w, LPARAM l) -> LRESULT {
            if (msg == WM_NCHITTEST) return HTCAPTION;
            return DefWindowProcW(h,msg,w,l);
        };
        winrt::check_bool(RegisterClassW(&cls) != 0);
    }
    HWND parent{};
    for (DWORD style : {DWORD(WS_OVERLAPPEDWINDOW),DWORD(WS_POPUP | WS_CAPTION | WS_SYSMENU),
                         DWORD(WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX),
                         DWORD(WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MAXIMIZEBOX),
                         DWORD(WS_OVERLAPPEDWINDOW)}) {
        const bool owned = !!parent;
        // Exercise the opposite stale command without losing the initially
        // restored frame or changing the other filter-band scenarios.
        const bool startZoomed = owned && style == WS_OVERLAPPEDWINDOW;
        if (startZoomed && mode != L"--filter-commands") continue;
        HWND window = CreateWindowExW(0,L"BandFrame",L"Search",style,0,0,850,360,parent,nullptr,module,nullptr);
        winrt::check_bool(window != nullptr);
        int closes{};
        winrt::check_bool(SetWindowSubclass(window,CancelDesktopClose,1,DWORD_PTR(&closes)));
        x::Hosting::DesktopWindowXamlSource source, body;
        auto setup = [&](auto const& island, int top, int height) {
            auto native = island.template as<IDesktopWindowXamlSourceNative>();
            winrt::check_hresult(native->AttachToWindow(window));
            HWND child{};
            winrt::check_hresult(native->get_WindowHandle(&child));
            winrt::check_bool(SetWindowPos(child,nullptr,top ? 0 : 37,top,850,height,SWP_SHOWWINDOW | SWP_NOZORDER));
            return child;
        };
        auto bridge = setup(source,0,54);
        setup(body,54,250);
        c::TextBox document;
        document.Text(L"Keep document");
        document.Select(2,3);
        body.Content(document);
        c::UserControl wrapper;
        c::Grid row, alternate;
        c::Button toggle;
        c::TextBlock label;
        c::TextBox field;
        using Unit = x::GridUnitType;
        c::ColumnDefinition spacer{nullptr};
        auto mount = [&] {
            field.Text(L"Keep search");
            label.Text(L"Search");
            for(auto unit : {Unit::Pixel,Unit::Auto,Unit::Star}) {
                c::ColumnDefinition cell;
                cell.Width({unit == Unit::Pixel ? 16.0 : 1.0,unit});
                row.ColumnDefinitions().Append(cell);
            }
            spacer = row.ColumnDefinitions().GetAt(0);
            alternate.Children().Append(toggle);
            alternate.Visibility(x::Visibility::Collapsed);
            c::Grid::SetColumn(label,1);
            c::Grid::SetColumn(alternate,1);
            c::Grid::SetColumn(field,2);
            row.Children().Append(label);
            row.Children().Append(alternate);
            row.Children().Append(field);
            if (owned) row.FlowDirection(x::FlowDirection::RightToLeft);
            wrapper.Content(row);
            if (source.Content()!=wrapper) source.Content(wrapper);
        };
        mount();
        auto pane = [&](bool proxy, bool quiet=false) {
            HWND h = CreateWindowExW(WS_EX_LAYERED | (quiet ? WS_EX_NOPARENTNOTIFY : 0),
                proxy ? L"BandField" : L"BandPane",L"",WS_CHILD | WS_VISIBLE,0,0,100,54,window,nullptr,module,nullptr);
            winrt::check_bool(h != nullptr);
            return h;
        };
        HWND first=pane(false), second=pane(false), proxy=pane(true);
        styler::AdapterContextV1 ctx;
        ctx.window=window;
        ctx.owner=controller;
        ctx.adapterId=296;
        auto native = [&]{return (GetWindowLongW(window,GWL_STYLE)&WS_CAPTION)==WS_CAPTION;};
        auto group = [&]() -> c::StackPanel {
            return row.Children().Size()==4 ? row.Children().GetAt(3).try_as<c::StackPanel>() : nullptr;
        };
        auto inset = [&] {
            POINT origin{};
            winrt::check_bool(ClientToScreen(bridge,&origin) && ScreenToClient(window,&origin));
            return origin.x;
        };
        auto point = [&](unsigned i) {
            auto button=group().Children().GetAt(i).as<c::Button>();
            auto r=x::Automation::Peers::ButtonAutomationPeer(button).GetBoundingRectangle();
            POINT hit{LONG(r.X+r.Width/2),LONG(r.Y+r.Height/2)};
            winrt::check_bool(ClientToScreen(bridge,&hit));
            return hit;
        };
        auto sendMouse = [&](HWND h, UINT msg, unsigned i) {
            auto hit=point(i);
            if (msg==WM_LBUTTONDOWN)
                Require(SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(hit.x,hit.y))==HTCLIENT,
                        "button owns a client press even over the native drag target");
            winrt::check_bool(ScreenToClient(h,&hit));
            SendMessageW(h,msg,msg==WM_LBUTTONDOWN ? MK_LBUTTON : 0,MAKELPARAM(hit.x,hit.y));
        };
        auto click = [&](HWND h, unsigned i) {
            sendMouse(h,WM_LBUTTONDOWN,i);
            Require(GetCapture()==h,"native input captured by the original receiver");
            sendMouse(h,WM_LBUTTONUP,i);
            Require(GetCapture()!=h,"native input capture released");
        };
        if (mode == L"--filter-commands") {
            DWM_WINDOW_CORNER_PREFERENCE initial{};
            auto readCorner = [&](auto &v) {
                return SUCCEEDED(DwmGetWindowAttribute(window,DWMWA_WINDOW_CORNER_PREFERENCE,&v,sizeof(v)));
            };
            const bool checkCorner=readCorner(initial) && initial==DWMWCP_DEFAULT && (style & WS_THICKFRAME);
            DWM_WINDOW_CORNER_PREFERENCE corner{};
            if (startZoomed) {
                ShowWindow(window,SW_MAXIMIZE);
                Require(IsZoomed(window), "attach to maximized frame");
                EnableMenuItem(GetSystemMenu(window,FALSE),SC_MAXIMIZE,MF_BYCOMMAND | MFS_DISABLED);
            } else if (!owned && (style & WS_MAXIMIZEBOX))
                EnableMenuItem(GetSystemMenu(window,FALSE),SC_RESTORE,MF_BYCOMMAND | MFS_DISABLED);
            SendMessageW(window,WM_SETICON,ICON_SMALL,LPARAM(LoadIconW(nullptr,IDI_INFORMATION)));
            Require(SetPropW(window,styler::RequestProperty,controller) && attach(&ctx)==ERROR_SUCCESS &&
                    !native() && group(), "command surface ready before show");
            RemovePropW(window,styler::RequestProperty);
            auto lease=GetPropW(window,styler::OwnerLeaseProperty);
            Require(!checkCorner || (readCorner(corner) && corner==DWMWCP_ROUND),"glass frame rounded");
            auto render = [&]{ RenderFrame(source,window,row); row.UpdateLayout(); };
            render();
            auto live = [&]{
                return GetPropW(window,styler::OwnerLeaseProperty)==lease && !native() && group() &&
                    field.Text()==L"Keep search" && document.SelectionStart()==2 && document.SelectionLength()==3;
            };
            auto key = [&](unsigned i){ return group().Children().GetAt(i).as<c::Button>(); };
            if (startZoomed) {
                for (int round=0; round<5; ++round) {
                    for (bool zoom : {true,false}) {
                        Require(live() && !!IsZoomed(window)==zoom, "round trip window state");
                        Require(key(0).IsEnabled() && key(1).IsEnabled() && key(2).IsEnabled(), "all three commands available");
                        click(round%2 ? window : first,2);
                        render();
                    }
                }
                Require(IsZoomed(window) && live(), "five native round trips");
                click(window,2);
                render();
                Require(!IsZoomed(window) && live(), "back to normal");
                auto sys=GetSystemMenu(window,FALSE);
                for (auto cmd : {SC_MAXIMIZE,SC_MINIMIZE,SC_CLOSE}) {
                    EnableMenuItem(sys,cmd,MF_BYCOMMAND|MF_ENABLED);
                    SendMessageW(window,WM_THEMECHANGED,0,0);
                    render();
                    EnableMenuItem(sys,cmd,MF_BYCOMMAND|MFS_DISABLED);
                    SendMessageW(window,WM_THEMECHANGED,0,0);
                    render();
                    Require(key(0).IsEnabled()==(cmd!=SC_CLOSE) && key(1).IsEnabled()==(cmd!=SC_MINIMIZE)
                        && key(2).IsEnabled()==(cmd!=SC_MAXIMIZE), "live disable isolated to one command");
                    click(first,cmd==SC_CLOSE ? 0 : cmd==SC_MINIMIZE ? 1 : 2);
                    render();
                    Require(!IsZoomed(window) && !IsIconic(window) && !closes && live(), "blocked command not invoked");
                    EnableMenuItem(sys,cmd,MF_BYCOMMAND|MF_ENABLED);
                    SendMessageW(window,WM_THEMECHANGED,0,0);
                    render();
                }
            }
            auto image=group().Children().GetAt(3).as<c::Image>();
            Require(image.Source() && image.ActualWidth()==16 && !image.IsHitTestVisible(),
                    "original window icon follows the three command slots");
            auto original=image.Source();
            SendMessageW(window,WM_SETICON,ICON_SMALL,LPARAM(LoadIconW(nullptr,IDI_WARNING)));
            Require(image.Source() && image.Source()!=original,"host icon replacement retained");
            Require(inset()==0,"title aligned to frame, not the inset island");
            SetWindowPos(bridge,nullptr,49,0,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER);
            Require(inset()==0,"host layout rewrite stays docked");
            auto menu=GetSystemMenu(window,FALSE);
            auto close=key(0);
            EnableMenuItem(menu,SC_CLOSE,MF_BYCOMMAND | MF_GRAYED);
            SendMessageW(window,WM_THEMECHANGED,0,0);
            render();
            Require(live() && !key(0).IsEnabled(),"theme refresh respects disabled close");
            click(first,0);
            Require(!closes,"disabled close cannot drag or invoke");
            if (style & WS_MAXIMIZEBOX) {
                sendMouse(first,WM_LBUTTONDOWN,2);
                sendMouse(first,WM_LBUTTONUP,0);
                Require(!IsZoomed(window) && !closes && !GetCapture(),"cross-light release cancels");
                sendMouse(first,WM_LBUTTONDOWN,2);
                SendMessageW(first,WM_CANCELMODE,0,0);
                sendMouse(first,WM_LBUTTONUP,2);
                Require(!IsZoomed(window) && !GetCapture(),"cancelled gesture ignored");
                sendMouse(bridge,WM_LBUTTONDOWN,2);
                SendMessageW(window,WM_THEMECHANGED,0,0);
                sendMouse(bridge,WM_LBUTTONUP,2);
                Require(!IsZoomed(window) && !GetCapture(),"refresh cancels held bridge press");
                Require(key(2).ActualHeight() == row.ActualHeight(), "search lights own full row height");
                // USER32 filters synthetic WM_POINTER messages with no live pointer ID.
                // Exercise the installed window procedure directly, keeping its subclass chain.
                auto pointer = [first](UINT msg, WPARAM w, LPARAM l) {
                    return CallWindowProcW(reinterpret_cast<WNDPROC>(GetWindowLongPtrW(first,GWLP_WNDPROC)),first,msg,w,l);
                };
                auto pointerHit=point(2);
                auto packed=MAKELPARAM(pointerHit.x,pointerHit.y);
                auto down=MAKEWPARAM(17, POINTER_MESSAGE_FLAG_PRIMARY | POINTER_MESSAGE_FLAG_FIRSTBUTTON);
                pointer(WM_POINTERDOWN,down,packed);
                pointer(WM_POINTERCAPTURECHANGED,17,0);
                pointer(WM_POINTERUP,17,packed);
                Require(!IsZoomed(window),"lost pointer capture cancels");
                pointer(WM_POINTERDOWN,down,packed);
                pointer(WM_POINTERUP,18,packed);
                Require(!IsZoomed(window),"other pointer cannot commit");
                pointer(WM_POINTERUP,17,packed);
                render();
                Require(IsZoomed(window),"green maximizes search frame");
                Require(live(),"maximize keeps search title, lease and selection");
                if (owned) {
                    EnableMenuItem(menu,SC_RESTORE,MF_BYCOMMAND | MF_GRAYED);
                    SendMessageW(window,WM_THEMECHANGED,0,0);
                    render();
                    Require(!key(2).IsEnabled(),"live host disable respected");
                    EnableMenuItem(menu,SC_RESTORE,MF_BYCOMMAND | MF_ENABLED);
                    SendMessageW(window,WM_THEMECHANGED,0,0);
                    render();
                }
                Require(key(2).IsEnabled(),"stale pre-attach menu cannot block restore");
                click(window,2);
                render();
                Require(!IsZoomed(window) && live(),"green restores search frame");
            }
            if (style & WS_MINIMIZEBOX) {
                click(bridge,1);
                MSG msg{};
                while (!IsIconic(window) && GetMessageW(&msg,nullptr,0,0)>0) {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                Require(IsIconic(window),"yellow minimizes search frame");
                ShowWindow(window,SW_RESTORE);
                render();
                Require(!IsIconic(window) && live(),"restore retains search input and document");
            }
            EnableMenuItem(menu,SC_CLOSE,MF_BYCOMMAND | MF_ENABLED);
            SendMessageW(window,WM_THEMECHANGED,0,0);
            row.FlowDirection(owned ? x::FlowDirection::LeftToRight : x::FlowDirection::RightToLeft);
            render();
            Require(live() && key(0).IsEnabled() && c::Grid::GetColumn(group())==(owned ? 0 : 3),
                    "live direction and theme switch keep left lights");
            close.IsEnabled(true);
            Invoke(close);
            render();
            Require(!closes && live(),"disabled generation cannot deliver after re-enable");
            click(window,0);
            Require(closes==1 && live(),"native red press honors close veto exactly once");
            c::Grid unrelated;
            wrapper.Content(unrelated);
            render();
            Require(!GetPropW(window,styler::OwnerLeaseProperty) && native() && !group() &&
                    inset()==49 && unrelated.Children().Size()==0 && row.ColumnDefinitions().GetAt(0)==spacer,
                    "different template restores commands and releases title");
            Require(!checkCorner || (readCorner(corner) && corner==initial),"glass frame restores corner preference");
            RemoveWindowSubclass(window,CancelDesktopClose,1);
            source.Close();
            body.Close();
            if (!owned) parent=window;
            else DestroyWindow(window);
            continue;
        }
        if (mode != L"--filter-band") {
            Require(SetPropW(window,styler::RequestProperty,controller) && attach(&ctx)==ERROR_SUCCESS &&
                    !native() && group(),"multi-bridge initial binding");
            RemovePropW(window,styler::RequestProperty);
            auto lease=GetPropW(window,styler::OwnerLeaseProperty);
            RenderFrame(source,window,row);
            std::cout << "filter dpi=" << GetDpiForWindow(window)
                      << " scale=" << row.XamlRoot().RasterizationScale() << std::endl;
            auto before=group();
            auto retired=before.Children().GetAt(0).as<c::Button>();
            auto drain=[] {
                MSG message{};
                while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }
            };
            if (joint) DestroyWindow(proxy);
            if (content) wrapper.Content(nullptr);
            else {
                source.Content(nullptr);
                if (!root) source.Close();
            }
            if (joint) {
                DestroyWindow(first);
                DestroyWindow(second);
            }
            drain();
            Require(lease && GetPropW(window,styler::OwnerLeaseProperty)==lease &&
                    native() && !group() && row.ColumnDefinitions().GetAt(0)==spacer,
                    "native commands and lease retained while title is absent");
            if (root) {
                wrapper=c::UserControl();
                document.InvalidateMeasure();
                document.UpdateLayout();
                drain();
                Require(native() && !group() && GetPropW(window,styler::OwnerLeaseProperty)==lease,
                        "body layout cannot claim an empty title source");
                if (owned && !(style & WS_MAXIMIZEBOX)) {
                    source.Content(wrapper);
                    wrapper.UpdateLayout();
                    drain();
                    Require(native() && GetPropW(window,styler::OwnerLeaseProperty)==lease,
                            "empty replacement user control waits for its row");
                }
            }
            else if (!content) {
                source=x::Hosting::DesktopWindowXamlSource();
                bridge=setup(source,0,54);
                wrapper=c::UserControl();
            }
            row=c::Grid();
            alternate=c::Grid();
            toggle=c::Button();
            label=c::TextBlock();
            field=c::TextBox();
            mount();
            if (joint) {
                drain();
                Require(GetPropW(window,styler::OwnerLeaseProperty)==lease && native() && !group(),
                        "mounted island waits for all three missing input layers");
                first=pane(false,true);
                drain();
                proxy=pane(true);
                drain();
                Require(GetPropW(window,styler::OwnerLeaseProperty)==lease && native() && !group(),
                        "two input layers do not activate a partial title");
                second=pane(false,true);
            }
            drain();
            RenderFrame(source,window,row);
            Require(GetPropW(window,styler::OwnerLeaseProperty)==lease && !native() && group() &&
                    group()!=before && document.SelectionStart()==2 && document.SelectionLength()==3 &&
                    SendMessageW(window,styler::DiagnosticMessage(),WPARAM(styler::Metric::InlineKind),0)==296,
                    "separate dispatcher turn rebinds only the new title and retains body selection");
            retired.IsEnabled(true);
            Invoke(retired);
            drain();
            Require(!closes,"old island command is retired");
            Invoke(group().Children().GetAt(0).as<c::Button>());
            drain();
            Require(closes==1 && !native() && group(),"replacement uses original close command");
            if (content) wrapper.Content(nullptr);
            else {
                source.Content(nullptr);
                if (!root) source.Close();
            }
            drain();
            Require(SendMessageW(window,styler::DetachMessage(),WPARAM(controller),0)==styler::Acknowledged &&
                    native() && !GetPropW(window,styler::OwnerLeaseProperty),
                    "detach in the title gap releases request");
            if (content || root) {
                if (root) { source.Content(wrapper); RenderFrame(source,window,row); }
                else wrapper.Content(row);
                drain();
                Require(native() && !group() && row.ColumnDefinitions().GetAt(0)==spacer,
                        "remount after detach leaves native commands intact");
                source.Close();
            }
            RemoveWindowSubclass(window,CancelDesktopClose,1);
            body.Close();
            if (!owned) parent=window;
            else DestroyWindow(window);
            continue;
        }
        HWND extra = pane(true);
        Require(probe(&ctx)==ERROR_NOT_SUPPORTED && native() && !group(), "ambiguous fourth pane stays native");
        DestroyWindow(extra);
        Require(probe(&ctx)==ERROR_SUCCESS && native() && !group(),"unique multi-island filter before show");
        Require(SetPropW(window,styler::RequestProperty,controller) && attach(&ctx)==ERROR_SUCCESS &&
                !native() && group(), "filter installed before first show");
        RemovePropW(window,styler::RequestProperty);
        auto lease=GetPropW(window,styler::OwnerLeaseProperty);
        auto bound = [&]{
            return lease && GetPropW(window,styler::OwnerLeaseProperty)==lease && !native() && group() &&
                SendMessageW(window,styler::DiagnosticMessage(),WPARAM(styler::Metric::InlineKind),0)==296;
        };
        auto render = [&]{ RenderFrame(source,window,row); row.UpdateLayout(); };
        render();
        auto lights=group();
        const int count=1+!!(style&WS_MINIMIZEBOX)+!!(style&WS_MAXIMIZEBOX);
        Require(bound() && lights.ActualWidth()==8+20*count && c::Grid::GetColumn(lights)==(owned ? 3 : 0),
                "visible slot count and physical left in both directions");
        bool palette=true;
        for (unsigned i=0; i<3; ++i) {
            auto light=lights.Children().GetAt(i).as<c::Button>();
            auto dot=styler::island::XamlLight::Dot(light);
            auto color=dot.Fill().as<x::Media::SolidColorBrush>().Color();
            const unsigned expected[]{0xff5f57,0xffbd2e,0x28c840};
            palette &= dot.Width()==12 && dot.Height()==12 && light.Width()==20 &&
                (light.Visibility()==x::Visibility::Visible)==(!i || (style&(i==1?WS_MINIMIZEBOX:WS_MAXIMIZEBOX))) &&
                (light.Visibility()!=x::Visibility::Visible ||
                    (light.IsEnabled() && color.A==255 && unsigned(color.R<<16 | color.G<<8 | color.B)==
                        (GetForegroundWindow()==window ? expected[i] : 0xb5b5b5u)));
        }
        Require(palette,"uniform lamp slots, colors and optional commands");
        auto metric = [&](styler::Metric m, unsigned role) {
            return SendMessageW(window,styler::DiagnosticMessage(),WPARAM(m),role);
        };
        POINT origin{};
        winrt::check_bool(ClientToScreen(bridge,&origin));
        const auto scale=row.XamlRoot().RasterizationScale();
        RECT visible{};
        winrt::check_hresult(DwmGetWindowAttribute(window,DWMWA_EXTENDED_FRAME_BOUNDS,&visible,sizeof(visible)));
        Require(origin.x>=visible.left && origin.x-visible.left<=8*scale,"bridge starts inside the visible frame");
        unsigned slot=0;
        for (unsigned role=0; role<3; ++role) {
            const auto cx=metric(styler::Metric::ButtonCenterX,role);
            const auto cy=metric(styler::Metric::ButtonCenterY,role);
            if (lights.Children().GetAt(role).Visibility()!=x::Visibility::Visible) {
                Require(!cx && !cy,"absent role has no reported center");
                continue;
            }
            auto peer=point(role);
            std::cout << "lamp role=" << role << " x=" << cx-visible.left << " border=" << origin.x-visible.left << " y=" << cy-origin.y
                      << " scale=" << scale << " rtl=" << owned << std::endl;
            Require(std::abs(cx-visible.left-(18+20*slot)*scale)<=.5 && std::abs(cx-peer.x)<=1 &&
                    std::abs(cy-peer.y)<=1,"physical leading dot agrees with native input and automation");
            ++slot;
        }
        auto keep = [&]{ return bound() && group()==lights && document.Text()==L"Keep document" &&
            document.SelectionStart()==2 && document.SelectionLength()==3 && field.Text()==L"Keep search"; };
        row.ColumnDefinitions().GetAt(1).Width({1,Unit::Star});
        row.ColumnDefinitions().GetAt(2).Width({1,Unit::Auto});
        c::Grid::SetColumn(field,1);
        label.Visibility(x::Visibility::Collapsed);
        alternate.Visibility(x::Visibility::Visible);
        SendMessageW(window,WM_THEMECHANGED,0,0);
        render();
        Require(keep(),"compact filter preserves light identity, input and body selection");
        auto routes = [&](HWND h) {
            auto button=lights.Children().GetAt(0).as<c::Button>();
            auto r=x::Automation::Peers::ButtonAutomationPeer(button).GetBoundingRectangle();
            POINT hit{LONG(r.X+r.Width/2),LONG(r.Y+r.Height/2)};
            return ClientToScreen(bridge,&hit) &&
                SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(hit.x,hit.y))==HTCLIENT;
        };
        Require(routes(proxy) && routes(window) && inset()==0,"glass and frame route to title");
        Require(SendMessageW(proxy,WM_NCHITTEST,0,MAKELPARAM(-12,-15))==HTCAPTION,
                "outside lights preserves original drag");
        auto oldStyle=GetWindowLongW(window,GWL_STYLE);
        SetWindowLongW(window,GWL_STYLE,oldStyle|WS_CAPTION);
        Require(keep() && !native(),"style rewrite keeps filter active");
        DestroyWindow(proxy);
        render();
        Require(keep(),"delayed proxy rebuild never restores original caption");
        proxy=pane(true,true);
        render();
        Require(keep() && routes(proxy),"quiet proxy recreated without losing filter or lease");
        auto next=pane(false);
        DestroyWindow(first);
        first=next;
        render();
        Require(keep() && routes(first),"replacement first, destruction second");
        DestroyWindow(first);
        DestroyWindow(second);
        DestroyWindow(proxy);
        render();
        first=pane(false);
        render();
        second=pane(false,true);
        proxy=pane(true);
        render();
        Require(keep() && routes(first) && routes(second) && routes(proxy),"three panes rebuilt over separate dispatcher turns");
        ShowWindow(bridge,SW_HIDE);
        Require(native() && !group() && inset()==37,"hidden title bridge yields native frame");
        ShowWindow(bridge,SW_SHOWNOACTIVATE);
        render();
        Require(keep() && inset()==0 && routes(proxy),"reveal reuses current bridge and lights");
        auto red=lights.Children().GetAt(0).as<c::Button>();
        Invoke(red);
        render();
        Require(closes==1 && keep(),"red invokes cancellable close on correct frame");
        DestroyWindow(second);
        Require(SendMessageW(window,styler::DetachMessage(),WPARAM(controller),0)==styler::Acknowledged &&
                native() && !group() && row.ColumnDefinitions().Size()==3 && row.ColumnDefinitions().GetAt(0)==spacer,
                "detach with missing pane restores exact spacer and frame");
        second=pane(false,true);
        render();
        Require(!GetPropW(window,styler::OwnerLeaseProperty) && native() && !group() && closes==1,
                "late creation cannot reacquire released frame");
        RemoveWindowSubclass(window,CancelDesktopClose,1);
        source.Close();
        body.Close();
        if (!owned) parent=window;
        else DestroyWindow(window);
    }
    DestroyWindow(parent);
    DestroyWindow(controller);
}
