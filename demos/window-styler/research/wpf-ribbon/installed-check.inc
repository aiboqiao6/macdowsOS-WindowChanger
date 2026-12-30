// Test-only observer. Match the three WPF accessibility peers in the single
// window owned by this probe. Never click a screen point or a business control.
struct WpfCaptionCheck {
    using Button = Microsoft::WRL::ComPtr<IUIAutomationElement>;
    using Invoke = Microsoft::WRL::ComPtr<IUIAutomationInvokePattern>;
    HWND window{};
    DWORD pid{};
    bool grouped{}, menuRow{};

    // The custom WindowChrome group has four WPF peers, including
    // alternative maximize and restore commands. Its native title is not
    // the restoration target. Inspect only those peers, never recent files.
    bool GroupActions(IUIAutomation *ui, IUIAutomationElement *root, bool restored, const RECT &last) const {
        // The system title and the group can both expose "Minimize" etc.
        // Inspect the group's own WPF buttons, including inactive peers.
        VARIANT value{};
        value.vt = VT_I4;
        value.lVal = UIA_ButtonControlTypeId;
        Microsoft::WRL::ComPtr<IUIAutomationCondition> match;
        Microsoft::WRL::ComPtr<IUIAutomationElementArray> peers;
        int count{};
        if (FAILED(ui->CreatePropertyCondition(UIA_ControlTypePropertyId, value, &match)) || !match ||
            FAILED(root->FindAll(TreeScope_Descendants, match.Get(), &peers)) || !peers ||
            FAILED(peers->get_Length(&count))) return false;
        unsigned seen{}, shown{}, interactive{}, enabledPeers{}, menuPeers{};
        const int icon = MulDiv(16, GetDpiForWindow(window), 96);
        RECT frame{};
        if (menuRow && !GetWindowRect(window, &frame)) return false;
        constexpr const wchar_t *ids[]{L"Minimize", L"Maximize", L"Restore", L"Close"};
        for (int i = 0; i < count; ++i) {
            Button peer;
            BSTR id{};
            if (FAILED(peers->GetElement(i, &peer)) || !peer || FAILED(peer->get_CurrentAutomationId(&id))) return false;
            unsigned bit{};
            for (unsigned j = 0; id && j < std::size(ids); ++j)
                if (!wcscmp(id, ids[j])) bit = 1u << j;
            SysFreeString(id);
            if (!bit) {
                // A three-column title keeps its separate 16-DIP system menu.
                // Only examine the native layout result, never invoke a
                // neighboring command based on its visual position.
                RECT r{};
                if (!menuRow || FAILED(peer->get_CurrentBoundingRectangle(&r)) ||
                    abs(r.right - r.left - icon) > 1 || abs(r.bottom - r.top - icon) > 1 ||
                    r.top < (restored ? frame.top : last.top) ||
                    r.bottom > (restored ? frame.top + 3 * icon : last.bottom)) continue;
                BSTR source{};
                if (FAILED(peer->get_CurrentFrameworkId(&source))) return false;
                const bool local = source && !wcscmp(source, L"WPF");
                SysFreeString(source);
                if (!local) continue;
                BOOL enabled{}, offscreen{};
                Invoke action;
                const auto hit = Hit(r);
                std::wcout << L"  wpf-menu; bounds=";
                WriteRect(r);
                std::wcout << L" hit=" << hit << std::endl;
                if (r.left < (restored ? frame.left : last.right) || hit != HTCLIENT ||
                    FAILED(peer->get_CurrentIsEnabled(&enabled)) || !enabled ||
                    FAILED(peer->get_CurrentIsOffscreen(&offscreen)) || offscreen ||
                    FAILED(peer->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&action))) ||
                    !action) return false;
                ++menuPeers;
                continue;
            }
            BSTR framework{};
            if (FAILED(peer->get_CurrentFrameworkId(&framework))) return false;
            const bool wpf = framework && !wcscmp(framework, L"WPF");
            SysFreeString(framework);
            std::wcout << L"  wpf-original; bit=" << bit << L" wpf=" << wpf << std::endl;
            if (!wpf) continue;
            if (seen & bit) return false;
            seen |= bit;
            int process{};
            BOOL offscreen{}, enabled{};
            RECT rect{};
            if (FAILED(peer->get_CurrentProcessId(&process)) || static_cast<DWORD>(process) != pid ||
                FAILED(peer->get_CurrentIsOffscreen(&offscreen)) || FAILED(peer->get_CurrentIsEnabled(&enabled)) ||
                FAILED(peer->get_CurrentBoundingRectangle(&rect))) return false;
            if (enabled) enabledPeers |= bit;
            if (!offscreen && !IsRectEmpty(&rect)) {
                shown |= bit;
                if (enabled && Hit(rect) == HTCLIENT) interactive |= bit;
            }
        }
        const unsigned expected = restored ? (IsZoomed(window) ? 13u : 11u) : 0u;
        std::wcout << L"  wpf-original-group; visible=" << shown << L" interactive=" << interactive
                   << L" enabled=" << enabledPeers << L" expected=" << expected << std::endl;
        return shown == expected && interactive == expected && (restored || !enabledPeers) &&
               (!menuRow || menuPeers == 1);
    }

    bool SameWindow(bool restored) const {
        DWORD current{};
        if (!window || !GetWindowThreadProcessId(window, &current) || current != pid ||
            !CurrentScope().Owns(pid) || !IsWindowVisible(window) || !IsWindowEnabled(window) ||
            GetWindow(window, GW_OWNER) || IsIconic(window)) return false;
        auto owner = GetPropW(window, styler::OwnerProperty);
        auto adapter = reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty));
        return restored ? !owner && !adapter : owner && adapter == 258;
    }
    LRESULT Hit(const RECT &r) const {
        if (IsRectEmpty(&r) || r.left < SHRT_MIN || r.top < SHRT_MIN ||
            r.right > SHRT_MAX || r.bottom > SHRT_MAX) return HTERROR;
        DWORD_PTR hit{};
        if (!SendMessageTimeoutW(window, WM_NCHITTEST, 0,
            MAKELPARAM((r.left + r.right)/2, (r.top + r.bottom)/2),
            SMTO_ABORTIFHUNG | SMTO_BLOCK, 400, &hit)) return HTERROR;
        return static_cast<LRESULT>(hit);
    }
    bool Native(bool restored) const {
        TITLEBARINFOEX info{sizeof(info)};
        DWORD_PTR ignored{};
        bool known = SendMessageTimeoutW(window, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&info),
            SMTO_ABORTIFHUNG | SMTO_BLOCK, 400, &ignored) != 0;
        bool valid = true;
        std::wcout << L"  wpf-native; restored=" << restored << L" query=" << known;
        for (int id : {2, 3, 5}) {
            const auto &r = info.rgrect[id];
            if (!known || IsRectEmpty(&r)) {
                std::wcout << L" missing=" << id;
                if (restored) valid = false;
                continue;
            }
            const auto hit = Hit(r);
            const auto expected = id == 2 ? HTMINBUTTON : id == 3 ? HTMAXBUTTON : HTCLOSE;
            std::wcout << L" role=" << id << L" hit=" << hit;
            if (restored ? hit != expected : (hit == HTERROR || hit == HTCLOSE ||
                hit == HTMAXBUTTON || hit == HTMINBUTTON)) valid = false;
        }
        std::wcout << std::endl;
        return valid;
    }
    bool Check(IUIAutomation *ui, bool restored, Invoke *green = nullptr, Invoke *yellow = nullptr) const {
        if (!SameWindow(restored)) return false;
        Button root;
        RECT frame{};
        if (FAILED(ui->ElementFromHandle(window, &root)) || !root || !GetWindowRect(window, &frame)) return false;
        const UINT dpi = GetDpiForWindow(window);
        if (!dpi) return false;
        const auto border = GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
        constexpr const wchar_t *names[]{L"Close window", L"Minimize window", L"Maximize or restore window"};
        std::wcout << L"  wpf-caption; restored=" << restored << L" zoomed=" << IsZoomed(window)
                   << L" dpi=" << dpi << L" border=" << border << L" frame=";
        WriteRect(frame);
        std::wcout << std::endl;
        RECT previous{};
        bool valid = true;
        for (int role = 0; role < 3; ++role) {
            VARIANT value{};
            value.vt = VT_BSTR;
            value.bstrVal = SysAllocString(names[role]);
            if (!value.bstrVal) return false;
            Microsoft::WRL::ComPtr<IUIAutomationCondition> match;
            HRESULT hr = ui->CreatePropertyCondition(UIA_NamePropertyId, value, &match);
            VariantClear(&value);
            Microsoft::WRL::ComPtr<IUIAutomationElementArray> peers;
            int count{};
            if (FAILED(hr) || !match || FAILED(root->FindAll(TreeScope_Descendants, match.Get(), &peers)) ||
                !peers || FAILED(peers->get_Length(&count))) return false;
            std::wcout << L"  wpf-action; role=" << role << L" count=" << count;
            if (restored || count != 1) {
                std::wcout << std::endl;
                if (!restored || count) valid = false;
                continue;
            }
            Button peer;
            int process{}, type{};
            BOOL offscreen{}, enabled{};
            RECT r{};
            if (FAILED(peers->GetElement(0, &peer)) || !peer || FAILED(peer->get_CurrentProcessId(&process)) ||
                static_cast<DWORD>(process) != pid || FAILED(peer->get_CurrentControlType(&type)) ||
                type != UIA_ButtonControlTypeId || FAILED(peer->get_CurrentBoundingRectangle(&r)) ||
                FAILED(peer->get_CurrentIsOffscreen(&offscreen)) ||
                FAILED(peer->get_CurrentIsEnabled(&enabled)) || offscreen || !enabled) {
                const auto menu = GetSystemMenu(window, FALSE);
                std::wcout << L" enabled=" << enabled << L" offscreen=" << offscreen
                           << L" min=" << GetMenuState(menu, SC_MINIMIZE, MF_BYCOMMAND)
                           << L" max=" << GetMenuState(menu, SC_MAXIMIZE, MF_BYCOMMAND)
                           << L" restore=" << GetMenuState(menu, SC_RESTORE, MF_BYCOMMAND) << std::endl;
                return false;
            }
            BSTR framework{};
            hr = peer->get_CurrentFrameworkId(&framework);
            bool wpf = SUCCEEDED(hr) && framework && !wcscmp(framework, L"WPF");
            SysFreeString(framework);
            Invoke command;
            if (!wpf || FAILED(peer->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&command))) ||
                !command) return false;
            auto hit = Hit(r);
            std::wcout << L" hit=" << hit << L" leftInset=" << r.left - frame.left << L" bounds=";
            WriteRect(r);
            std::wcout << std::endl;
            if (hit != HTCLIENT || r.left < frame.left || r.top < frame.top ||
                r.right > frame.right || r.bottom > frame.bottom ||
                abs(r.right - r.left - MulDiv(20, dpi, 96)) > 1 ||
                (role == 0 ? r.left - frame.left > border + 1 :
                 abs(r.left - previous.right) > 1 || r.top != previous.top || r.bottom != previous.bottom)) valid = false;
            if (role == 1 && yellow) *yellow = command;
            if (role == 2 && green) *green = command;
            previous = r;
        }
        return (grouped ? GroupActions(ui, root.Get(), restored, previous) : Native(restored)) &&
               valid && SameWindow(restored);
    }
    // Probe the system title bar separately from WPF's actual buttons.
    // Only the OS maximize action may be exercised and only by semantic id.
    bool NativeMaximize(IUIAutomation *ui, bool restored) const {
        if (!SameWindow(restored) || IsZoomed(window)) return false;
        auto children = [&](IUIAutomationElement *parent, int type,
                            Microsoft::WRL::ComPtr<IUIAutomationElementArray> &result) {
            VARIANT v{};
            v.vt = VT_I4;
            v.lVal = type;
            Microsoft::WRL::ComPtr<IUIAutomationCondition> condition;
            int count{};
            if (FAILED(ui->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &condition)) ||
                FAILED(parent->FindAll(TreeScope_Children, condition.Get(), &result)) ||
                !result || FAILED(result->get_Length(&count))) return -1;
            return count;
        };
        Button root, title, identified;
        Microsoft::WRL::ComPtr<IUIAutomationElementArray> titles, buttons;
        if (FAILED(ui->ElementFromHandle(window, &root)) || !root) return false;
        int bars = children(root.Get(), UIA_TitleBarControlTypeId, titles);
        std::wcout << L"  wpf-system; restored=" << restored << L" titleBars=" << bars << std::endl;
        if (!bars) return !restored;
        if (bars != 1 || FAILED(titles->GetElement(0, &title)) || !title) return false;
        int count = children(title.Get(), UIA_ButtonControlTypeId, buttons);
        std::wcout << L"  wpf-system; buttons=" << count << std::endl;
        if (count < 0 || count > 4) return false;
        bool inactive = true;
        std::set<int> parts;
        for (int i = 0; i < count; ++i) {
            Button button;
            int proc{};
            BOOL enabled{}, offscreen{};
            if (FAILED(buttons->GetElement(i, &button)) || !button ||
                FAILED(button->get_CurrentProcessId(&proc)) || static_cast<DWORD>(proc) != pid ||
                FAILED(button->get_CurrentIsOffscreen(&offscreen)) ||
                FAILED(button->get_CurrentIsEnabled(&enabled))) return false;
            // The non-client provider on Windows uses MSAA title-bar child
            // ids, not application automation ids or localized button text.
            Microsoft::WRL::ComPtr<IUIAutomationLegacyIAccessiblePattern> legacy;
            int child = -1;
            if (SUCCEEDED(button->GetCurrentPatternAs(UIA_LegacyIAccessiblePatternId, IID_PPV_ARGS(&legacy))) && legacy)
                legacy->get_CurrentChildId(&child);
            if (child > 0) parts.insert(child);
            const bool maximize = child == 3;
            Invoke action;
            auto callable = SUCCEEDED(button->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&action))) && action;
            std::wcout << L"  wpf-system; child=" << child << L" maximize=" << maximize << L" enabled=" << enabled
                       << L" offscreen=" << offscreen << L" invoke=" << callable << std::endl;
            if (!enabled || !callable) continue;
            inactive = false;
            if (maximize) {
                if (identified) return false;
                identified = button;
            }
        }
        if (inactive) return !restored;
        Invoke action;
        if (count != 3 || parts != std::set<int>{2, 3, 5} || !identified ||
            FAILED(identified->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&action))) ||
            !action || !SameWindow(restored) || IsZoomed(window)) return false;
        if (restored) return true; // Confirm the system action is back without changing the app.
        HRESULT hr = action->Invoke();
        Pump(540);
        const bool changed = IsZoomed(window) != FALSE;
        std::wcout << L"  wpf-system; invokeResult=" << hr << L" changed=" << changed << std::endl;
        if (changed && SameWindow(restored)) {
            ShowWindowAsync(window, SW_RESTORE);
            Pump(540);
            std::wcout << L"  wpf-system; reset=" << (SameWindow(restored) && !IsZoomed(window)) << std::endl;
        }
        return false; // An enabled legacy action is a failure even if the window vetoed it.
    }
    bool Cycle(IUIAutomation *ui) const {
        Invoke yellow;
        DWORD actual{};
        const auto thread = GetWindowThreadProcessId(window, &actual);
        const BOOL zoom = IsZoomed(window);
        if (!thread || actual != pid || !Check(ui, false, nullptr, &yellow) || !yellow ||
            FAILED(yellow->Invoke())) return false;
        Pump(480);
        const bool iconic = IsIconic(window) && GetWindowThreadProcessId(window, &actual) == thread && actual == pid;
        const bool theme = iconic && ReadMessage(window, WM_THEMECHANGED).received;
        if (iconic) PostMessageW(window, WM_SYSCOMMAND, SC_RESTORE, 0);
        Pump(480);
        const bool restored = SameWindow(false) && IsZoomed(window) == zoom && Check(ui, false);
        bool menu = false;
        GUITHREADINFO gui{sizeof(gui)};
        if (restored && PostMessageW(window, WM_SYSCOMMAND, SC_KEYMENU, VK_SPACE)) {
            Pump(240);
            menu = GetGUIThreadInfo(thread, &gui) && gui.hwndMenuOwner == window &&
                   (gui.flags & GUI_SYSTEMMENUMODE);
            PostMessageW(window, WM_CANCELMODE, 0, 0);
            Pump(240);
        }
        const bool returned = menu && GetGUIThreadInfo(thread, &gui) && !(gui.flags & GUI_INMENUMODE) &&
                              SameWindow(false) && IsZoomed(window) == zoom;
        std::wcout << L"  wpf-cycle; yellow=" << iconic << L" theme=" << theme << L" restored=" << restored
                   << L" systemMenu=" << menu << L" returned=" << returned << std::endl;
        return iconic && theme && restored && returned;
    }
    bool Run(bool restored, bool inspectNative = false, bool floating = false, bool cycle = false) const {
        if (!SameWindow(restored) || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return false;
        struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
        Microsoft::WRL::ComPtr<IUIAutomation> ui;
        Microsoft::WRL::ComPtr<IUIAutomation2> timed;
        if (FAILED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&ui))) || FAILED(ui.As(&timed)) || FAILED(timed->put_ConnectionTimeout(900)) ||
            FAILED(timed->put_TransactionTimeout(1200))) return false;
        styler::WindowGeometryScope geometry(window);
        if (cycle && !Cycle(ui.Get())) return false;
        if (inspectNative) return Check(ui.Get(), restored) && NativeMaximize(ui.Get(), restored);
        if (restored) return Check(ui.Get(), true);
        if (floating) return Check(ui.Get(), false) && EmbeddedViewCheck{ui.Get(), window, pid}.Run() &&
                             Check(ui.Get(), false);
        const bool initial = IsZoomed(window) != FALSE;
        RECT before{}, after{};
        Invoke green;
        if (!GetWindowRect(window, &before) || !Check(ui.Get(), false, &green) ||
            !green || FAILED(green->Invoke())) return false;
        Pump(520);
        bool changed = SameWindow(false) && (IsZoomed(window) != FALSE) != initial;
        Invoke reverse;
        bool usable = changed && Check(ui.Get(), false, &reverse);
        if (!usable || !reverse || FAILED(reverse->Invoke())) {
            if (changed && SameWindow(false)) ShowWindowAsync(window, initial ? SW_MAXIMIZE : SW_RESTORE);
            std::wcout << L"  wpf-roundtrip; changed=" << changed << L" usable=" << usable << std::endl;
            return false;
        }
        Pump(520);
        const bool returned = SameWindow(false) && (IsZoomed(window) != FALSE) == initial &&
                              GetWindowRect(window, &after) && EqualRect(&before, &after);
        const bool ready = Check(ui.Get(), false);
        std::wcout << L"  wpf-roundtrip; changed=" << changed << L" returned=" << returned
                   << L" ready=" << ready << std::endl;
        return ready && returned;
    }
};
