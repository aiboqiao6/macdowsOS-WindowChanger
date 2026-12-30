#pragma once
// Host-side integration for the Windows SDK Ribbon. Declare three consecutive
// action IDs first in QuickAccessToolbar.ApplicationDefaults, unchecked.
// The host must reserve them for this window and forward its Ribbon callbacks.
// Keep the binding alive on the HWND thread until Detach, before Destroy().
#include "win32-mdi-title.h"
#include "native-caption-frame.h"
#include "native-dwm-caption.h"
#include "native-ribbon-surface.h"
#include <uiribbon.h>
#include <ocidl.h>
#include <wrl.h>

namespace styler::windows_ribbon {
class MaximizedTitle final {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    struct Action final : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                       IUISimplePropertySet> {
        UINT id{};
        HRESULT STDMETHODCALLTYPE GetValue(REFPROPERTYKEY key, PROPVARIANT *value) override {
            if (key != UI_PKEY_CommandId && key != UI_PKEY_CommandType)
                return E_NOTIMPL;
            value->vt = VT_UI4;
            value->ulVal = key == UI_PKEY_CommandId ? id : UINT(UI_COMMANDTYPE_ACTION);
            return S_OK;
        }
    };
    HWND window{};
    UINT first{}, contextId{};
    UINT Slots() const {
        return contextId ? 4 : 3;
    }
    UINT Slot(UINT id) const {
        if (contextId && id == contextId)
            return 3;
        return id >= first && id - first < 3 ? id - first : Slots();
    }
    Ptr<IUIFramework> framework;
    Ptr<IPropertyStore> view;
    Ptr<IUIRibbon> ribbonView;
    Ptr<IUICollection> items;
    Ptr<Action> lamps[4];
    bool busy{}, active{}, pending{}, dirty{}, closeBlocked{}, palette{};
    // The host keeps its native system menu while the caption is retired. Never cache the handle across a host menu
    // reset.
    UINT CloseState() const {
        if (GetClassLongPtrW(window, GCL_STYLE) & CS_NOCLOSE)
            return UINT(-1);
        auto menu = GetSystemMenu(window, FALSE);
        return menu ? GetMenuState(menu, SC_CLOSE, MF_BYCOMMAND) : UINT(-1);
    }
    bool SetCloseBlocked(bool blocked) {
        if (blocked == closeBlocked)
            return true;
        PROPVARIANT value{};
        value.vt = VT_BOOL;
        value.boolVal = blocked ? VARIANT_FALSE : VARIANT_TRUE;
        if (FAILED(framework->SetUICommandProperty(first, UI_PKEY_Enabled, value)))
            return false;
        closeBlocked = blocked;
        return true;
    }
    // A host can save our retired frame, remove its caption for full
    // screen, then write the saved style back. Keep ownership of just that
    // frame until its caption returns, never of a newly attached popup.
    DWORD suspendedFrame{};
    static UINT LayoutMessage() {
        static const UINT message = RegisterWindowMessageW(L"Macdows.WindowChanger.Ribbon.Layout.v1");
        return message;
    }
    void Schedule() {
        // The collection is still notifying other consumers. Never change
        // it on that stack, and coalesce a batch of changes into one pass.
        if (!busy && !pending && window)
            pending = !!PostMessageW(window, LayoutMessage(), WPARAM(this), 0);
    }
    struct Changes final : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                        IUICollectionChangedEvent> {
        MaximizedTitle *owner{};
        HRESULT STDMETHODCALLTYPE OnChanged(UI_COLLECTIONCHANGE, UINT32, IUnknown *, UINT32, IUnknown *) override {
            if (owner && !owner->busy) {
                owner->dirty = true;
                owner->Schedule();
            }
            return S_OK;
        }
    };
    Ptr<Changes> changes;
    Ptr<IConnectionPoint> point;
    DWORD cookie{};
    void StopChanges() {
        pending = false;
        if (changes)
            changes->owner = nullptr;
        if (point && cookie)
            point->Unadvise(cookie);
        cookie = 0;
        changes.Reset();
        point.Reset();
    }
    struct Guard {
        bool &flag;
        explicit Guard(bool &f) : flag(f) {
            flag = true;
        }
        ~Guard() {
            flag = false;
        }
    };
    bool Top() const {
        PROPVARIANT v{};
        const bool top = view && SUCCEEDED(view->GetValue(UI_PKEY_QuickAccessToolbarDock, &v)) && v.vt == VT_UI4 &&
                         v.ulVal == UI_CONTROLDOCK_TOP;
        PropVariantClear(&v);
        if (!top)
            return false;
        // Viewable stays true when the SDK has collapsed to the caption
        // alone. Require room for both the caption and a command row.
        UINT32 height{};
        HWND dock{};
        const auto surface = TitleSurface(window, true, &dock);
        RECT band{}, pane{}, intersection{};
        return ribbonView && SUCCEEDED(ribbonView->GetHeight(&height)) && height &&
               surface && GetWindowRect(dock, &band) && GetWindowRect(surface, &pane) &&
               IntersectRect(&intersection, &band, &pane) && pane.top < band.top;
    }
    // IDs stay fixed as either size command comes and goes. Only the
    // collection is compacted. A retired ID never runs a different action.
    DWORD sizeCommands{};
    DWORD SizeCommands() const {
        const DWORD style = GetWindowLongW(window, GWL_STYLE);
        // A zoomed frame may withdraw future maximize permission. Its
        // current restore action still belongs to the same green slot.
        const DWORD sizes = (style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) | ((style & WS_MAXIMIZE) ? WS_MAXIMIZEBOX : 0);
        // USER32 never offers context help together with size buttons.
        return sizes ? sizes : (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_CONTEXTHELP);
    }
    bool Included(UINT slot) const {
        if (slot == 3)
            return contextId && (sizeCommands & WS_EX_CONTEXTHELP);
        return slot == 0 || (sizeCommands & (slot == 1 ? WS_MINIMIZEBOX : WS_MAXIMIZEBOX));
    }
    // The framework owns the top QAT, including monitor and snap placement.
    static constexpr DWORD frameMask = WS_CHILD | WS_CAPTION | WS_SYSMENU;
    static constexpr DWORD retained = WS_BORDER | WS_SYSMENU;
    static constexpr DWORD stock = WS_CAPTION | WS_SYSMENU;
    bool Eligible() const {
        const auto style = GetWindowLongW(window, GWL_STYLE);
        return window && !IsIconic(window) && (style & frameMask) == (active ? retained : stock) &&
               // A dialog border removes the icon but does not change the
               // QAT contract. Older hosts reserve no separate Help command.
               !(GetWindowLongW(window, GWL_EXSTYLE) &
                 (WS_EX_LAYOUTRTL | (palette ? 0 : WS_EX_TOOLWINDOW) | (contextId ? 0 : WS_EX_CONTEXTHELP))) &&
               Top();
    }
    // LoadSettingsFromStream recreates the property sets, even for the
    // same command. Only the host's three exclusive IDs belong to us.
    bool RemoveReserved(bool keepLive) {
        UINT count{}, retained{};
        if (FAILED(items->GetCount(&count)))
            return false;
        bool ok = true;
        while (count) {
            Ptr<IUnknown> item;
            if (FAILED(items->GetItem(--count, &item)) || !item) {
                ok = false;
                continue;
            }
            UINT slot = 0;
            while (slot < Slots() && lamps[slot].Get() != item.Get())
                ++slot;
            if (slot < Slots()) {
                if (keepLive && Included(slot) && !(retained & (1u << slot))) {
                    retained |= 1u << slot;
                    continue;
                }
            } else {
                Ptr<IUISimplePropertySet> props;
                if (FAILED(item.As(&props)))
                    continue;
                PROPVARIANT id{};
                const bool reserved =
                    SUCCEEDED(props->GetValue(UI_PKEY_CommandId, &id)) && id.vt == VT_UI4 && Slot(id.ulVal) < Slots();
                PropVariantClear(&id);
                if (!reserved)
                    continue;
            }
            if (FAILED(items->RemoveAt(count)))
                ok = false;
        }
        return ok;
    }
    bool Ordered() const {
        UINT index{};
        for (UINT i = 0; i < Slots(); ++i) {
            if (!Included(i))
                continue;
            Ptr<IUnknown> item;
            if (!lamps[i] || FAILED(items->GetItem(index++, &item)) || item.Get() != lamps[i].Get())
                return false;
        }
        return true;
    }
    // Reuse surviving commands. Keep the system caption suppressed during
    // repair, including a complete row rebuild or a business item moving in.
    bool Repair() {
        UINT count{};
        if (FAILED(items->GetCount(&count)))
            return false;
        UINT index{};
        for (UINT i = 0; i < Slots(); ++i) {
            if (!Included(i))
                continue;
            const UINT target = index++;
            UINT pos = target;
            for (; pos < count; ++pos) {
                Ptr<IUnknown> item;
                if (FAILED(items->GetItem(pos, &item)))
                    return false;
                if (item.Get() == lamps[i].Get())
                    break;
            }
            if (pos == target && pos < count)
                continue;
            if (pos < count) {
                if (FAILED(items->RemoveAt(pos)))
                    return false;
                --count;
            }
            if (FAILED(items->Insert(target, lamps[i].Get())))
                return false;
            ++count;
        }
        return SUCCEEDED(framework->FlushPendingInvalidations()) && Ordered() && Eligible();
    }
    // The SDK suppresses the leading toolbar when a dialog frame excludes
    // the system icon. Keep ownership and modality unchanged. Restore the
    // requested border bit, including updates from the host, on handback.
    DwmCaption border;
    bool dialogBorder{};
    bool Caption(bool show) {
        const auto ex = GetWindowLongPtrW(window, GWL_EXSTYLE);
        if (!show && (ex & WS_EX_DLGMODALFRAME)) {
            dialogBorder = true;
            SetWindowLongPtrW(window, GWL_EXSTYLE, ex & ~LONG_PTR(WS_EX_DLGMODALFRAME));
            if (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME)
                return false;
        }
        if (show && dialogBorder) {
            dialogBorder = false;
            SetWindowLongPtrW(window, GWL_EXSTYLE, ex | WS_EX_DLGMODALFRAME);
        }
        const auto before = GetWindowLongPtrW(window, GWL_STYLE);
        if (!!(before & WS_DLGFRAME) == show)
            return true;
        SetWindowLongPtrW(window, GWL_STYLE, show ? before | WS_DLGFRAME : before & ~LONG_PTR(WS_DLGFRAME));
        return !!(GetWindowLongW(window, GWL_STYLE) & WS_DLGFRAME) == show &&
               SetWindowPos(window, nullptr, 0, 0, 0, 0,
                            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    void ReleaseRow() {
        const bool restore = active && (GetWindowLongW(window, GWL_STYLE) & frameMask) == retained;
        active = false;
        border.Update(window, false);
        BindSurface(nullptr);
        if (restore && IsWindow(window))
            Caption(true);
        else if (dialogBorder && IsWindow(window)) {
            dialogBorder = false;
            SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) | WS_EX_DLGMODALFRAME);
        }
        dirty = !RemoveReserved(false);
        SetCloseBlocked(false);
        for (auto &lamp : lamps)
            lamp.Reset();
    }
    // The SDK paints its NetUI caption above the dock. Ask the actual
    // provider about the unchanged input event. Never infer a drag region
    // from the toolbar height, sibling bounds or screen position.
    // NetUI extends above its dock. With the stock caption retired USER32
    // clips that portion out of the child's paint DC. Replay its own client
    // paint into the uncovered parent DC. USER32 clips the entire dock and
    // all siblings. Only translate DC origins, never measure or place items.
    HWND paintedSurface{};
    bool painting{}, hot{}, down{};
    // NetUI keeps the pressed/hover background and selects the command.
    // Reveal the three marks together when the caption forwards pointer input.
    void Feedback(bool hover, bool pressed, bool refresh = false) {
        if (!Active() || !framework || (!refresh && hover == hot && pressed == down)) return;
        hot = hover;
        down = pressed;
        auto ui = framework;
        const auto base = first;
        for (UINT i = 0; i < 3; ++i) {
            ui->InvalidateUICommand(base + i, UI_INVALIDATIONS_PROPERTY, &UI_PKEY_SmallImage);
            ui->InvalidateUICommand(base + i, UI_INVALIDATIONS_PROPERTY, &UI_PKEY_SmallHighContrastImage);
        }
    }
    void PaintRow(HWND source) {
        if (!source || painting || !Active() || IsIconic(window) || !IsWindowVisible(source))
            return;
        auto root = window;
        const auto id = UINT_PTR(this);
        painting = true;
        PaintSurface(root, source, [this, root, source, id] {
            DWORD_PTR live{};
            return GetWindowSubclass(root, Hook, id, &live) && live == id && Active() && source == paintedSurface;
        });
        DWORD_PTR live{};
        if (GetWindowSubclass(root, Hook, id, &live) && live == id)
            painting = false;
    }
    static LRESULT CALLBACK SurfaceHook(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto self = reinterpret_cast<MaximizedTitle *>(data);
        if (msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE) self->Feedback(false, false);
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(h, SurfaceHook, id);
            self->paintedSurface = nullptr;
        }
        const auto result = DefSubclassProc(h, msg, w, l);
        DWORD_PTR live{};
        if ((msg == WM_PAINT || (msg == WM_SHOWWINDOW && w)) && GetWindowSubclass(h, SurfaceHook, id, &live) &&
            live == data)
            self->PaintRow(h);
        return result;
    }
    void BindSurface(HWND next) {
        if (next == paintedSurface)
            return;
        if (paintedSurface)
            RemoveWindowSubclass(paintedSurface, SurfaceHook, UINT_PTR(this));
        paintedSurface = next && SetWindowSubclass(next, SurfaceHook, UINT_PTR(this), DWORD_PTR(this)) ? next : nullptr;
    }
    bool hitTesting{};
    static LRESULT CALLBACK Hook(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto self = reinterpret_cast<MaximizedTitle *>(data);
        if (msg == WM_ACTIVATE || msg == WM_CANCELMODE || msg == WM_MOUSELEAVE)
            self->Feedback(false, false, msg == WM_ACTIVATE);
        const bool firstShow =
            msg == WM_WINDOWPOSCHANGED && l && (reinterpret_cast<const WINDOWPOS *>(l)->flags & SWP_SHOWWINDOW);
        if ((msg == WM_PAINT || firstShow) && self->Active() && !self->painting) {
            const auto result = DefSubclassProc(h, msg, w, l);
            DWORD_PTR live{};
            if (GetWindowSubclass(h, Hook, id, &live) && live == data && self->Active()) {
                auto surface = TitleSurface(h, true);
                if (!surface && msg == WM_PAINT) {
                    // Some docks defer creating NetUI until their own paint.
                    // Finish that pending paint in this same presentation.
                    for (HWND dock{}; (dock = FindWindowExW(h, dock, L"UIRibbonCommandBarDock", nullptr));) {
                        if (IsWindowVisible(dock))
                            RedrawWindow(dock, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
                    }
                    if (!GetWindowSubclass(h, Hook, id, &live) || live != data)
                        return result;
                    surface = TitleSurface(h, true);
                }
                self->BindSurface(surface);
                self->PaintRow(surface);
            }
            return result;
        }
        if (msg == WM_GETMINMAXINFO && l && self->active) {
            NativeCaptionFrame frame{h, true};
            return frame.AfterLimits(h, w, l, Hook, id, data);
        }
        if (msg == WM_NCHITTEST && self->Active() && !self->hitTesting) {
            const auto result = DefSubclassProc(h, msg, w, l);
            DWORD_PTR live{};
            if (!GetWindowSubclass(h, Hook, id, &live) || live != data || !self->Active())
                return result;
            if (DwmCaption::RetiredHit(h, w, l, result))
                return HTCAPTION;
            if (result != HTCLIENT)
                return result;
            if (auto surface = TitleSurface(h)) {
                self->hitTesting = true;
                const auto hit = SendMessageW(surface, msg, w, l);
                if (GetWindowSubclass(h, Hook, id, &live) && live == data) {
                    self->hitTesting = false;
                    if (hit == HTCAPTION && self->Active())
                        return HTCAPTION;
                }
            }
            return result;
        }
        // Above the dock, USER32 delivers client input to the outer frame.
        // Translate only the incoming event between HWND spaces. NetUI owns
        // the hit test, capture, hover, press and invocation of every item.
        if (msg >= WM_MOUSEMOVE && msg <= WM_MBUTTONDBLCLK && self->Active() && !self->hitTesting) {
            const auto capture = GetCapture();
            if (auto surface = TitleSurface(h); surface && (!capture || capture == surface)) {
                POINT input{short(LOWORD(l)), short(HIWORD(l))};
                if (ClientToScreen(h, &input)) {
                    DWORD_PTR live{};
                    self->hitTesting = true;
                    const auto hit = SendMessageW(surface, WM_NCHITTEST, 0, MAKELPARAM(input.x, input.y));
                    if (!GetWindowSubclass(h, Hook, id, &live) || live != data)
                        return 0;
                    self->hitTesting = false;
                    if ((hit == HTCLIENT || capture == surface) && self->Active() && IsChild(h, surface) &&
                        ScreenToClient(surface, &input)) {
                        if (!self->hot) {
                            TRACKMOUSEEVENT leave{sizeof(leave), TME_LEAVE, h};
                            TrackMouseEvent(&leave);
                        }
                        self->Feedback(true, (w & MK_LBUTTON) != 0);
                        return SendMessageW(surface, msg, w, MAKELPARAM(input.x, input.y));
                    }
                    self->Feedback(false, false);
                }
            }
        }
        if (msg == LayoutMessage() && w == id) {
            if (self->pending) {
                self->pending = false;
                self->Refresh();
            }
            return 0;
        }
        if ((msg == WM_INITMENU || msg == WM_INITMENUPOPUP) && self->Active()) {
            // The original handler may change permissions or close the window.
            const auto result = DefSubclassProc(h, msg, w, l);
            DWORD_PTR current{};
            if (GetWindowSubclass(h, Hook, id, &current) && current == data)
                self->Refresh();
            return result;
        }
        LRESULT reply{};
        if (self->active && (msg != WM_GETTITLEBARINFOEX || (GetWindowLongW(h, GWL_STYLE) & frameMask) == retained) &&
            caption_input::RetiredMessage(h, msg, w, l, reply))
            return reply;
        if (!self->busy && self->active && msg == WM_STYLECHANGING && w == WPARAM(GWL_EXSTYLE) && l) {
            return NativeCaptionFrame::AfterStyle(h, w, l, Hook, id, data, [self](STYLESTRUCT &style) {
                if (style.styleNew & WS_EX_DLGMODALFRAME) {
                    self->dialogBorder = true;
                    style.styleNew &= ~WS_EX_DLGMODALFRAME;
                } else if (style.styleNew == style.styleOld) {
                    self->dialogBorder = false;
                }
            });
        }
        // The host can complete WS_DLGFRAME in its own WM_STYLECHANGING.
        // Honor its final frame and command bits before USER32 commits them.
        // active is set only after Repair, including the initial handoff.
        if (msg == WM_STYLECHANGING && w == WPARAM(GWL_STYLE) && l && (self->active || self->suspendedFrame)) {
            return NativeCaptionFrame::AfterStyle(h, w, l, Hook, id, data, [self](STYLESTRUCT &style) {
                const auto next = style.styleNew;
                if ((next & frameMask) != stock)
                    return;
                const bool resuming = self->suspendedFrame && !((next ^ self->suspendedFrame) & WS_POPUP);
                if (self->active || resuming)
                    style.styleNew &= ~WS_DLGFRAME;
            });
        }
        if (msg == WM_STYLECHANGED && w == WPARAM(GWL_STYLE) && l && self->Active()) {
            const auto &style = *reinterpret_cast<const STYLESTRUCT *>(l);
            if ((style.styleOld & frameMask) == retained && !(style.styleNew & (WS_CHILD | WS_BORDER)))
                self->suspendedFrame = style.styleOld;
        }
        if (msg == WM_NCDESTROY) {
            self->BindSurface(nullptr);
            RemoveWindowSubclass(h, Hook, id);
            self->border.Forget(h);
            self->StopChanges();
            self->suspendedFrame = 0;
            self->window = nullptr;
            self->active = self->dirty = false;
        } else if (!self->busy && (msg == WM_SIZE || msg == WM_THEMECHANGED || msg == WM_STYLECHANGED ||
                                   msg == WM_DPICHANGED || msg == WM_DISPLAYCHANGE || msg == WM_DWMCOMPOSITIONCHANGED ||
                                   msg == WM_DWMCOLORIZATIONCOLORCHANGED || (msg == WM_SHOWWINDOW && w))) {
            self->Refresh();
        }
        const auto result = DefSubclassProc(h, msg, w, l);
        DWORD_PTR live{};
        if (DwmCaption::RefreshMessage(msg) && GetWindowSubclass(h, Hook, id, &live) && live == data && self->Active())
            self->border.Refresh(h, (GetWindowLongW(h, GWL_STYLE) & frameMask) == retained);
        return result;
    }

  public:
    MaximizedTitle() = default;
    MaximizedTitle(const MaximizedTitle &) = delete;
    MaximizedTitle &operator=(const MaximizedTitle &) = delete;
    ~MaximizedTitle() {
        Detach();
    }

    // Call after LoadUI and before first show. Keep WS_SYSMENU so the SDK
    // can lay out the top toolbar in every window position.
    bool Attach(HWND h, IUIFramework *ribbon, UINT tools, UINT red, UINT help = 0, bool initializedPalette = false) {
        if (!h || framework || !ribbon || !red || red > UINT_MAX - 2 ||
            (help && (help == tools || (help >= red && help - red < 3))) ||
            GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId())
            return false;
        Ptr<IUIRibbon> current;
        Ptr<IPropertyStore> properties;
        if (FAILED(ribbon->GetView(0, IID_PPV_ARGS(&current))) || FAILED(current.As(&properties)))
            return false;
        PROPVARIANT v{};
        Ptr<IUICollection> collection;
        if (SUCCEEDED(ribbon->GetUICommandProperty(tools, UI_PKEY_ItemsSource, &v)) && v.vt == VT_UNKNOWN && v.punkVal)
            v.punkVal->QueryInterface(IID_PPV_ARGS(&collection));
        PropVariantClear(&v);
        // An undeclared command can be inserted successfully yet never
        // create a visible button. Check the registered actions first.
        for (UINT i = 0; i < (help ? 4u : 3u); ++i) {
            const bool ready = SUCCEEDED(ribbon->GetUICommandProperty(i == 3 ? help : red + i, UI_PKEY_Enabled, &v)) &&
                               v.vt == VT_BOOL && v.boolVal == VARIANT_TRUE;
            PropVariantClear(&v);
            if (!ready)
                return false;
        }
        Ptr<IConnectionPointContainer> container;
        if (!collection || !LayoutMessage() || FAILED(collection.As(&container)) ||
            FAILED(container->FindConnectionPoint(__uuidof(IUICollectionChangedEvent), &point)))
            return false;
        changes = Microsoft::WRL::Make<Changes>();
        if (!changes || FAILED(point->Advise(changes.Get(), &cookie)) ||
            !SetWindowSubclass(h, Hook, UINT_PTR(this), DWORD_PTR(this))) {
            StopChanges();
            return false;
        }
        changes->owner = this;
        window = h;
        first = red;
        contextId = help;
        // Only a session that built the QAT before restoring the tool style
        // can rely on it. An ordinary tool HWND can have an invisible QAT.
        palette = initializedPalette && !(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW);
        framework = ribbon;
        items = collection;
        view = properties;
        ribbonView = current;
        dirty = true;
        Refresh();
        return true;
    }
    void Detach() {
        if (!framework || busy)
            return;
        Guard guard(busy);
        BindSurface(nullptr);
        painting = false;
        if (window)
            RemoveWindowSubclass(window, Hook, UINT_PTR(this));
        StopChanges();
        suspendedFrame = 0;
        if (active || dirty || closeBlocked)
            ReleaseRow();
        window = nullptr;
        items.Reset();
        view.Reset();
        ribbonView.Reset();
        framework.Reset();
    }
    // Forward IUIApplication::OnViewChanged. Docking changes the height
    // of the Ribbon, but may leave the HWND size and the collection intact.
    void ViewChanged(UI_VIEWVERB verb) {
        if (verb == UI_VIEWVERB_SIZE)
            Schedule();
    }
    bool Refresh() {
        if (busy || !window)
            return false;
        Guard guard(busy);
        if (suspendedFrame) {
            const DWORD style = GetWindowLongW(window, GWL_STYLE);
            if (!(style & (WS_CHILD | WS_BORDER))) {
                // Withdraw only our items. Keep their identities for the
                // return trip and leave the host's borderless style intact.
                if (active || dirty) {
                    active = false;
                    border.Update(window, false);
                    dirty = !RemoveReserved(false);
                }
                return false;
            }
            constexpr DWORD frameKind = WS_CHILD | WS_POPUP | WS_CAPTION | WS_SYSMENU;
            active = (style & frameKind) == (suspendedFrame & frameKind);
            suspendedFrame = 0;
            dirty = true;
            // If the restored frame lost its top toolbar, the
            // ordinary release path must restore the missing dialog frame.
        }
        // An iconic window has no usable toolbar bounds. Keep its existing
        // row until restore instead of briefly restoring the system buttons
        // and rebuilding all commands. Execute still requires Eligible().
        if (active && IsIconic(window) && (GetWindowLongW(window, GWL_STYLE) & frameMask) == retained)
            return false;
        if (!Eligible()) {
            if (active || dirty)
                ReleaseRow();
            return false;
        }
        const auto commands = SizeCommands();
        if (commands != sizeCommands) {
            sizeCommands = commands;
            dirty = true;
        }
        if (dirty) {
            if (!RemoveReserved(active)) {
                ReleaseRow();
                return false;
            }
            dirty = false;
        }
        if (active && (GetWindowLongW(window, GWL_STYLE) & frameMask) == retained) {
            if (SetCloseBlocked(!!(CloseState() & (MF_DISABLED | MF_GRAYED))) && (Ordered() || Repair())) {
                if (!border.holding)
                    border.Update(window, true);
                return true;
            }
            ReleaseRow();
            return false;
        }
        if (active)
            ReleaseRow();
        if (!(GetWindowLongW(window, GWL_STYLE) & WS_SYSMENU))
            return false;
        const UINT close = CloseState();
        if (close == UINT(-1) || !SetCloseBlocked(!!(close & (MF_DISABLED | MF_GRAYED))))
            return false;
        for (UINT i = 0; i < Slots(); ++i) {
            lamps[i] = Microsoft::WRL::Make<Action>();
            if (!lamps[i]) {
                ReleaseRow();
                return false;
            }
            lamps[i]->id = i == 3 ? contextId : first + i;
        }
        if (!Repair()) {
            ReleaseRow();
            return false;
        }
        active = true;
        if (!Caption(false)) {
            ReleaseRow();
            return false;
        }
        border.Update(window, true);
        BindSurface(TitleSurface(window, true));
        return true;
    }
    // Persist only business commands. Retain the frame and live command
    // objects across the SDK call. No synthetic caption or delayed remount.
    HRESULT Settings(IStream *stream, bool save) {
        if (!stream)
            return E_POINTER;
        if (!window || !ribbonView || busy)
            return E_UNEXPECTED;
        HRESULT result;
        {
            Guard guard(busy);
            dirty = true;
            if (save) {
                result = RemoveReserved(false) ? ribbonView->SaveSettingsToStream(stream) : E_FAIL;
            } else {
                result = ribbonView->LoadSettingsFromStream(stream);
            }
        }
        // Also repair after a partial load or a failing stream. An iconic
        // frame defers the actual row layout until the native restore.
        Refresh();
        return result;
    }
    bool Active() const {
        return active && !busy;
    }
    HRESULT Execute(UINT id, UI_EXECUTIONVERB verb) {
        const auto slot = Slot(id);
        if (slot >= Slots() || verb != UI_EXECUTIONVERB_EXECUTE || !Active() || !Eligible() ||
            sizeCommands != SizeCommands() || !Included(slot) || !Ordered() || !IsWindowVisible(window) ||
            !IsWindowEnabled(window) || (GetWindowLongW(window, GWL_STYLE) & frameMask) != retained)
            return S_FALSE;
        // A queued action can arrive before the host reports the change.
        if (id == first && (closeBlocked || (CloseState() & (MF_DISABLED | MF_GRAYED))))
            return S_FALSE;
        const UINT actions[]{SC_CLOSE, SC_MINIMIZE, UINT(IsZoomed(window) ? SC_RESTORE : SC_MAXIMIZE), SC_CONTEXTHELP};
        SendMessageW(window, WM_SYSCOMMAND, actions[slot], 0);
        return S_OK;
    }
    // May be requested during LoadUI, before Attach.
    HRESULT CommandImage(HWND h, UINT index, REFPROPERTYKEY key, PROPVARIANT *out) const {
        return Image(h, index, key, out, hot, down, index || !closeBlocked);
    }
    static HRESULT Image(HWND h, UINT index, REFPROPERTYKEY key, PROPVARIANT *out,
                         bool hover = false, bool pressed = false, bool enabled = true) {
        if (index >= 4 || (key != UI_PKEY_SmallImage && key != UI_PKEY_SmallHighContrastImage))
            return E_NOTIMPL;
        Ptr<IUIImageFromBitmap> factory;
        HRESULT hr = CoCreateInstance(CLSID_UIRibbonImageFromBitmapFactory, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&factory));
        if (FAILED(hr))
            return hr;
        const auto dpi = GetDpiForWindow(h);
        HBITMAP dot{};
        if (index == 3) {
            // Keep Help distinct from the three caption actions. Use the
            // system's question icon and let the toolbar choose its slot.
            const int size = win32_mdi::LampHeight(dpi);
            auto icon = static_cast<HICON>(
                LoadImageW(nullptr, MAKEINTRESOURCEW(32514), IMAGE_ICON, size, size, 0)); // IDI_QUESTION
            ICONINFO info{};
            if (!icon)
                return E_FAIL;
            const BOOL ok = GetIconInfo(icon, &info);
            DestroyIcon(icon);
            if (!ok)
                return E_FAIL;
            DeleteObject(info.hbmMask);
            dot = info.hbmColor;
        } else {
            // The SDK stretches SmallImage to its small-icon cell. Pad
            // the shared 12-DIP glyph to that cell to avoid enlargement.
            const light::Face face{index, enabled, GetForegroundWindow() == h, hover, pressed};
            dot = win32_mdi::DotInSlot(dpi, face.fill(), GetSystemMetricsForDpi(SM_CXSMICON, dpi),
                                       GetSystemMetricsForDpi(SM_CYSMICON, dpi), 0, &face);
        }
        if (!dot)
            return E_OUTOFMEMORY;
        Ptr<IUIImage> image;
        hr = factory->CreateImage(dot, UI_OWNERSHIP_COPY, &image);
        DeleteObject(dot);
        if (FAILED(hr))
            return hr;
        out->vt = VT_UNKNOWN;
        out->punkVal = image.Detach();
        return S_OK;
    }
};
} // namespace styler::windows_ribbon
