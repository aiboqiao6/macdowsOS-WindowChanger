// Test-only UI Automation for an embedded PlatformUI work area.
// All input uses the template's commands in the new, job-owned process.
struct EmbeddedViewCheck {
    using Element = Microsoft::WRL::ComPtr<IUIAutomationElement>;
    using Invoke = Microsoft::WRL::ComPtr<IUIAutomationInvokePattern>;
    IUIAutomation *ui;
    HWND main;
    DWORD pid;

    bool Own(HWND window) const {
        DWORD current{};
        return window && GetWindowThreadProcessId(window, &current) && current == pid &&
               CurrentScope().Owns(pid) && IsWindowVisible(window) && IsWindowEnabled(window);
    }
    std::vector<HWND> Surfaces() const {
        std::vector<HWND> top;
        struct Search { const EmbeddedViewCheck *check; std::vector<HWND> *list; } match{this, &top};
        EnumWindows([](HWND h, LPARAM args) -> BOOL {
            auto &m = *reinterpret_cast<Search *>(args);
            if (h != m.check->main && m.check->Own(h)) m.list->push_back(h);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&match));
        return top;
    }
    struct Peer { RECT rect{}; Invoke action; };
    std::vector<Peer> Find(HWND h, const wchar_t *id, int role, const wchar_t *name = nullptr) const {
        std::vector<Peer> result;
        Element root;
        if (!Own(h) || FAILED(ui->ElementFromHandle(h, &root)) || !root) return result;
        VARIANT key{};
        key.vt = VT_BSTR;
        key.bstrVal = SysAllocString(id);
        if (!key.bstrVal) return result;
        Microsoft::WRL::ComPtr<IUIAutomationCondition> match;
        const HRESULT hr = ui->CreatePropertyCondition(UIA_AutomationIdPropertyId, key, &match);
        VariantClear(&key);
        Microsoft::WRL::ComPtr<IUIAutomationElementArray> peers;
        int count{};
        if (FAILED(hr) || !match || FAILED(root->FindAll(TreeScope_Descendants, match.Get(), &peers)) ||
            !peers || FAILED(peers->get_Length(&count))) return result;
        for (int i = 0; i < count; ++i) {
            int process{}, type{};
            Element item;
            Peer found;
            BOOL enabled{}, offscreen{};
            if (FAILED(peers->GetElement(i, &item)) || !item ||
                FAILED(item->get_CurrentProcessId(&process)) || static_cast<DWORD>(process) != pid ||
                FAILED(item->get_CurrentControlType(&type)) || type != role ||
                FAILED(item->get_CurrentIsEnabled(&enabled)) || !enabled ||
                FAILED(item->get_CurrentIsOffscreen(&offscreen)) || offscreen ||
                FAILED(item->get_CurrentBoundingRectangle(&found.rect)) || IsRectEmpty(&found.rect)) continue;
            BSTR text{};
            if (FAILED(item->get_CurrentFrameworkId(&text))) continue;
            bool valid = text && !wcscmp(text, L"WPF");
            SysFreeString(text);
            if (name && valid) {
                text = nullptr;
                if (FAILED(item->get_CurrentName(&text))) continue;
                valid = text && !wcscmp(text, name);
                SysFreeString(text);
            }
            if (!valid || FAILED(item->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&found.action))) ||
                !found.action) continue;
            result.push_back(found);
        }
        return result;
    }
    std::vector<Peer> Menus(HWND h) const {
        return Find(h, L"MenuButton", UIA_ButtonControlTypeId, L"Window Position Menu");
    }
    bool Switch(HWND parent, const Peer &menu, bool floating) const {
        const wchar_t *id = floating ? L"floatMenuItem" : L"dockMenuItem";
        const auto prior = Surfaces();
        if (!Own(parent) || FAILED(menu.action->Invoke())) return false;
        const auto deadline = GetTickCount64() + 2000;
        while (GetTickCount64() < deadline && Own(parent)) {
            Pump(70);
            for (auto h : Surfaces()) {
                if (std::find(prior.begin(), prior.end(), h) != prior.end()) continue;
                auto choices = Find(h, id, UIA_MenuItemControlTypeId);
                if (choices.size() != 1 || !Own(h)) continue;
                const auto hr = choices.front().action->Invoke();
                std::wcout << L"  view-menu; button=" << id << L" popup=" << h << L" result=" << hr << std::endl;
                Pump(250);
                return SUCCEEDED(hr);
            }
        }
        std::wcout << L"  view-menu; unavailable=" << id << std::endl;
        return false;
    }
    bool Bound(HWND h) const {
        return Own(h) && OwnedByActiveController(h) &&
               reinterpret_cast<UINT_PTR>(GetPropW(h, styler::AdapterProperty)) == 258 &&
               GetPropW(h, styler::OwnerProperty) == GetPropW(main, styler::OwnerProperty);
    }
    static LRESULT Hit(HWND h, const RECT &rect) {
        const auto reply = ReadMessage(h, WM_NCHITTEST, 0,
            MAKELPARAM((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2));
        return reply.received ? static_cast<LRESULT>(reply.value) : HTERROR;
    }
    bool Layout(HWND h, Invoke &zoom) const {
        if (!Own(h)) return false;
        const auto menu = Menus(h);
        const auto red = Find(h, L"HideView", UIA_ButtonControlTypeId, L"Hide view");
        const auto green = Find(h, L"MaximizeRestoreFloatingWindow", UIA_ButtonControlTypeId,
                                L"Maximize or restore window");
        const auto value = [h](styler::Metric key) {
            auto r = ReadMessage(h, styler::DiagnosticMessage(), WPARAM(key));
            return r.received ? int(r.value) : -1;
        };
        const auto timing = reinterpret_cast<UINT_PTR>(GetPropW(h, styler::AttachTimingProperty));
        const auto visible = value(styler::Metric::InlineOriginalButtonsVisible);
        const auto enabled = value(styler::Metric::InlineOriginalButtonsEnabled);
        std::wcout << L"  view-layout; hwnd=" << h << L" parent=" << GetWindow(h, GW_OWNER)
                   << L" bound=" << Bound(h) << L" timing=" << timing << L" menu=" << menu.size()
                   << L" red=" << red.size() << L" green=" << green.size()
                   << L" originals=" << visible << L"/" << enabled << L" zoom=" << IsZoomed(h) << std::endl;
        if (!Bound(h) || timing != 1 || visible || enabled || menu.size()!=1 || red.size()!=1 || green.size()!=1)
            return false;
        RECT frame{};
        if (!GetWindowRect(h, &frame)) return false;
        const auto &r = red.front().rect, &g = green.front().rect, &m = menu.front().rect;
        const UINT dpi = GetDpiForWindow(h);
        const int edge = GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
        const auto a = Hit(h, r), b = Hit(h, g), c = Hit(h, m);
        std::wcout << L"  view-hits; inset=" << r.left-frame.left << L" gap=" << g.left-r.right
                   << L" red=" << a << L" green=" << b << L" menu=" << c << std::endl;
        zoom = green.front().action;
        return r.left >= frame.left && r.left - frame.left <= edge+1 && abs(g.left-r.right) <= 1 &&
               r.top == g.top && r.bottom == g.bottom && g.right <= m.left &&
               a == HTCLIENT && b == HTCLIENT && c == HTCLIENT;
    }
    bool Run() const {
        const auto initial = Menus(main);
        const auto prior = Surfaces();
        const BOOL mainZoom = IsZoomed(main);
        std::wcout << L"  view-start; main=" << main << L" menus=" << initial.size() << std::endl;
        if (!Bound(main) || initial.size()!=1 || !Switch(main, initial.front(), true)) return false;
        HWND view{};
        const auto deadline = GetTickCount64()+3500;
        do {
            Pump(80);
            for (auto h : Surfaces()) {
                if (std::find(prior.begin(), prior.end(), h) != prior.end()) continue;
                if (GetWindow(h, GW_OWNER)==main && Menus(h).size()==1) { view=h; break; }
            }
        } while (!view && GetTickCount64()<deadline);
        if (!view) { std::wcout << L"  view-not-found" << std::endl; return false; }

        const auto entry = live.find(view);
        const bool shown = entry != live.end() && results[entry->second].layoutAtShow;
        const BOOL before = IsZoomed(view);
        Invoke first, reverse, returned;
        bool ok = Layout(view, first) && shown && SUCCEEDED(first->Invoke());
        if (ok) {
            Pump(450);
            ok = IsZoomed(view)!=before && IsZoomed(main)==mainZoom && Layout(view, reverse) &&
                 SUCCEEDED(reverse->Invoke());
            Pump(450);
            ok = ok && IsZoomed(view)==before && IsZoomed(main)==mainZoom && Layout(view, returned);
        }
        if (Own(view) && IsZoomed(view)!=before) {
            ShowWindowAsync(view, before ? SW_MAXIMIZE : SW_RESTORE);
            Pump(350);
        }
        // Restore the original view using its own docking command, including
        // on a failed layout check. Do not close the view to simulate docking.
        auto back = Menus(view);
        bool docked = back.size()==1 && Switch(view, back.front(), false);
        Pump(200);
        docked = docked && !IsWindowVisible(view) && Bound(main) && Menus(main).size()==initial.size();
        std::wcout << L"  view-end; readyAtShow=" << shown << L" roundTrip=" << ok << L" docked=" << docked
                   << L" mainUnchanged=" << (IsZoomed(main)==mainZoom) << std::endl;
        return ok && docked && IsZoomed(main)==mainZoom;
    }
};
