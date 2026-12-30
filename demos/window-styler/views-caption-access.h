#pragma once
#include <windows.h>
#include <commctrl.h>
#include <oleacc.h>
#include <UIAutomationCore.h>
#include <UIAutomationCoreApi.h>
#include <UIAutomationClient.h>
#include <winrt/base.h>
#include <wrl/implements.h>
#include <array>
#include <atomic>
#include <memory>
#include <string_view>

// Keep Chromium's window provider, document, and user controls. Only the
// verified, redundant Views caption subtree is omitted from client navigation.
namespace styler::views_access {
using winrt::com_ptr;
using Fragment = IRawElementProviderFragment;
using Root = IRawElementProviderFragmentRoot;
using Simple = IRawElementProviderSimple;
using Events = IRawElementProviderAdviseEvents;
using Ptr = com_ptr<Fragment>;

inline Ptr Step(const Ptr &from, NavigateDirection direction = NavigateDirection_FirstChild) noexcept {
    Ptr next;
    if (from && SUCCEEDED(from->Navigate(direction, next.put())))
        return next;
    return {};
}
inline bool Label(const com_ptr<Simple> &s, PROPERTYID id, std::wstring_view expected) noexcept {
    VARIANT v{};
    const bool ok = s && SUCCEEDED(s->GetPropertyValue(id, &v)) && v.vt == VT_BSTR && v.bstrVal &&
                    std::wstring_view(v.bstrVal, SysStringLen(v.bstrVal)) == expected;
    VariantClear(&v);
    return ok;
}
inline bool Named(const Ptr &f, std::wstring_view name, int type = UIA_PaneControlTypeId) noexcept {
    const auto s = f ? f.try_as<Simple>() : nullptr;
    VARIANT v{};
    const bool ok = s && SUCCEEDED(s->GetPropertyValue(UIA_ControlTypePropertyId, &v)) && v.vt == VT_I4 &&
                    v.lVal == type && Label(s, UIA_ClassNamePropertyId, name) &&
                    Label(s, UIA_FrameworkIdPropertyId, L"Chrome");
    VariantClear(&v);
    return ok;
}
inline bool Inside(const UiaRect &r, POINT p) noexcept {
    return r.left <= p.x && r.top <= p.y && p.x < r.left + r.width && p.y < r.top + r.height;
}
using Marks = std::array<POINT, 3>;
struct Path {
    std::atomic_bool active{true};
    com_ptr<Root> root;
    Ptr host, view, nc, frame, client, group;
    std::array<Ptr, 4> buttons;
    // Stop at the caption. Never traverse documents or search by localized text.
    bool build(const Ptr &start, const Marks &marks) noexcept {
        view = start;
        if (!Named(view, L"RootView"))
            return false;
        if (SUCCEEDED(view->get_FragmentRoot(root.put())) && root) {
            host = root.try_as<Fragment>();
            if (!host || Step(host) != view)
                return false;
        }
        if (!Named(nc = Step(view), L"NonClientView"))
            return false;
        // A second RootView can own the caption independently of the client frame.
        auto second = Step(nc, NavigateDirection_NextSibling);
        if (Named(second, L"RootView")) {
            frame = second;
            group = Step(frame);
            if (!Named(Step(nc), L"ChromeNodeFrameView") || Step(group, NavigateDirection_NextSibling))
                return false;
        } else {
            frame = Step(nc);
            if (!Named(frame, L"WinFrameView"))
                return false;
            group = Step(frame);
            client = Step(group, NavigateDirection_NextSibling);
            if (!Named(client, L"ClientView"))
                return false;
        }
        const bool win = Named(group, L"WinCaptionButtonContainer");
        if (!win && !Named(group, L"ChromeNodeCaptionButtonContainer"))
            return false;
        UiaRect box{};
        if (FAILED(group->get_BoundingRectangle(&box)) || box.height < 1 || box.width < box.height ||
            !(marks[1].x < marks[2].x && marks[2].x < marks[0].x))
            return false;
        for (auto p : marks)
            if (!Inside(box, p))
                return false;
        auto item = Step(group);
        unsigned seen = 0;
        for (size_t i = 0; i < buttons.size(); ++i) {
            if (!Named(item, win ? L"WinCaptionButton" : L"ChromeNodeCaptionButton", UIA_ButtonControlTypeId))
                return false;
            UiaRect r{};
            if (FAILED(item->get_BoundingRectangle(&r)))
                return false;
            // Maximize and restore may overlap, or the inactive one may be empty.
            const unsigned slot = i == 0 ? 1 : i == 3 ? 0 : 2;
            if (Inside(r, marks[slot])) {
                for (unsigned j = 0; j < 3; ++j)
                    if (slot != j && Inside(r, marks[j]))
                        return false;
                seen |= 1u << slot;
            } else if (slot != 2 || r.width != 0 || r.height != 0) {
                return false;
            }
            buttons[i] = item;
            item = Step(item, NavigateDirection_NextSibling);
        }
        return !item && seen == 7 && Step(group, NavigateDirection_LastChild) == buttons.back();
    }
    bool retired(const Ptr &p) const noexcept {
        if (!active || !p)
            return false;
        if (p == group)
            return true;
        for (const auto &b : buttons)
            if (p == b)
                return true;
        return false;
    }
    bool branch(const Ptr &p) const noexcept {
        return p && (p == view || p == nc || p == frame || p == client);
    }
};

namespace wrl = Microsoft::WRL;
template <class... Extra>
struct Provider : wrl::RuntimeClass<wrl::RuntimeClassFlags<wrl::ClassicCom>,
                                    wrl::ChainInterfaces<IRawElementProviderSimple2, Simple>, Fragment, Extra...> {
    std::shared_ptr<Path> tree;
    Ptr node;
    com_ptr<Simple> source;

    Provider(std::shared_ptr<Path> p, Ptr n) : tree(std::move(p)), node(std::move(n)), source(node.try_as<Simple>()) {}
    IFACEMETHODIMP get_ProviderOptions(ProviderOptions *v) override {
        return source->get_ProviderOptions(v);
    }
    IFACEMETHODIMP GetPropertyValue(PROPERTYID id, VARIANT *v) override {
        return source->GetPropertyValue(id, v);
    }
    IFACEMETHODIMP GetPatternProvider(PATTERNID id, IUnknown **v) override {
        return source->GetPatternProvider(id, v);
    }
    IFACEMETHODIMP get_HostRawElementProvider(Simple **v) override {
        return source->get_HostRawElementProvider(v);
    }
    IFACEMETHODIMP ShowContextMenu() override {
        auto more = source.try_as<IRawElementProviderSimple2>();
        return more ? more->ShowContextMenu() : UIA_E_NOTSUPPORTED;
    }
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY **v) override {
        return node->GetRuntimeId(v);
    }
    IFACEMETHODIMP get_BoundingRectangle(UiaRect *r) override {
        return node->get_BoundingRectangle(r);
    }
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY **v) override {
        return node->GetEmbeddedFragmentRoots(v);
    }
    IFACEMETHODIMP SetFocus() override {
        return node->SetFocus();
    }
    HRESULT route(Ptr p, Fragment **v) noexcept;
    IFACEMETHODIMP Navigate(NavigateDirection dir, Fragment **v) override {
        if (!v)
            return E_POINTER;
        *v = nullptr;
        Ptr p;
        auto hr = node->Navigate(dir, p.put());
        if (FAILED(hr) || !p)
            return hr;
        if (tree->retired(p)) {
            if (dir == NavigateDirection_Parent)
                return S_OK;
            auto next = (dir == NavigateDirection_FirstChild || dir == NavigateDirection_NextSibling)
                            ? NavigateDirection_NextSibling
                            : NavigateDirection_PreviousSibling;
            p = Step(p, next);
        }
        return route(p, v);
    }
};
struct Branch final : Provider<> {
    com_ptr<Root> outer;
    Branch(std::shared_ptr<Path> p, Ptr n, com_ptr<Root> r)
        : Provider(std::move(p), std::move(n)), outer(std::move(r)) {}
    IFACEMETHODIMP get_FragmentRoot(Root **v) override {
        if (!v)
            return E_POINTER;
        outer.copy_to(v);
        return S_OK;
    }
};
template <class... Extra> HRESULT Provider<Extra...>::route(Ptr p, Fragment **v) noexcept {
    if (!v)
        return E_POINTER;
    *v = nullptr;
    if (!p || tree->retired(p))
        return S_OK;
    if (tree->active && (tree->branch(p) || p == tree->host)) {
        com_ptr<Root> outer;
        auto hr = this->get_FragmentRoot(outer.put());
        if (FAILED(hr) || !outer)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (p == tree->host)
            return outer->QueryInterface(IID_PPV_ARGS(v));
        auto b = wrl::Make<Branch>(tree, p, outer);
        if (!b || !b->source)
            return E_OUTOFMEMORY;
        *v = static_cast<Fragment *>(b.Detach());
    } else {
        *v = p.detach();
    }
    return S_OK;
}
struct Window final : Provider<Root, Events, IItemContainerProvider> {
    explicit Window(std::shared_ptr<Path> p) : Provider(p, p->host) {}
    IFACEMETHODIMP get_FragmentRoot(Root **v) override {
        return QueryInterface(IID_PPV_ARGS(v));
    }
    IFACEMETHODIMP ElementProviderFromPoint(double x, double y, Fragment **v) override {
        if (!v)
            return E_POINTER;
        *v = nullptr;
        Ptr p;
        auto hr = tree->root->ElementProviderFromPoint(x, y, p.put());
        if (FAILED(hr))
            return hr;
        return route(tree->retired(p) ? tree->frame : p, v);
    }
    IFACEMETHODIMP GetFocus(Fragment **v) override {
        if (!v)
            return E_POINTER;
        *v = nullptr;
        Ptr p;
        auto hr = tree->root->GetFocus(p.put());
        return FAILED(hr) ? hr : route(p, v);
    }
    IFACEMETHODIMP AdviseEventAdded(EVENTID e, SAFEARRAY *ids) override {
        auto orig = tree->root.try_as<Events>();
        return orig ? orig->AdviseEventAdded(e, ids) : S_OK;
    }
    IFACEMETHODIMP AdviseEventRemoved(EVENTID e, SAFEARRAY *ids) override {
        auto orig = tree->root.try_as<Events>();
        return orig ? orig->AdviseEventRemoved(e, ids) : S_OK;
    }
    IFACEMETHODIMP GetPatternProvider(PATTERNID id, IUnknown **v) override {
        if (id == UIA_ItemContainerPatternId && tree->root.try_as<IItemContainerProvider>())
            return QueryInterface(__uuidof(IItemContainerProvider), reinterpret_cast<void **>(v));
        return source->GetPatternProvider(id, v);
    }
    IFACEMETHODIMP FindItemByProperty(Simple *after, PROPERTYID id, VARIANT value, Simple **v) override {
        if (!v)
            return E_POINTER;
        *v = nullptr;
        auto orig = tree->root.try_as<IItemContainerProvider>();
        if (!orig)
            return UIA_E_NOTSUPPORTED;
        com_ptr<Simple> item;
        auto hr = orig->FindItemByProperty(after, id, value, item.put());
        if (FAILED(hr) || !item)
            return hr;
        auto p = item.try_as<Fragment>();
        if (p && tree->retired(p))
            return S_OK;
        if (p && tree->branch(p)) {
            Ptr mapped;
            hr = route(p, mapped.put());
            if (FAILED(hr) || !mapped)
                return hr;
            return mapped->QueryInterface(IID_PPV_ARGS(v));
        }
        *v = item.detach();
        return S_OK;
    }
};
// Older Views builds expose the same frame via the MSAA bridge. Keep
// IAccessible2 services and the entire document on the original provider.
struct Legacy final : wrl::RuntimeClass<wrl::RuntimeClassFlags<wrl::ClassicCom>,
                                        wrl::ChainInterfaces<IAccessible, IDispatch>, IServiceProvider> {
    std::shared_ptr<Path> tree;
    Ptr node;
    com_ptr<IAccessible> orig;
    Legacy(std::shared_ptr<Path> p, Ptr n) : tree(std::move(p)), node(std::move(n)), orig(node.try_as<IAccessible>()) {}

    static VARIANT child(long id) noexcept {
        VARIANT v{};
        v.vt = VT_I4;
        v.lVal = id;
        return v;
    }
    Ptr target(VARIANT c) const noexcept {
        com_ptr<IDispatch> d;
        return SUCCEEDED(orig->get_accChild(c, d.put())) && d ? d.try_as<Fragment>() : nullptr;
    }
    bool skipFirst() const noexcept {
        return tree->active && node == tree->frame && target(child(1)) == tree->group;
    }
    bool map(VARIANT &c) const noexcept {
        if (!tree->active || c.vt != VT_I4 || !c.lVal)
            return true;
        if (c.lVal < 0)
            return !tree->retired(target(c));
        // Only the verified frame has a missing child. Its first child
        // is the caption container, so indexes after it move down one.
        if (skipFirst()) {
            if (c.lVal == LONG_MAX)
                return false;
            ++c.lVal;
        }
        return true;
    }
    HRESULT translate(IDispatch **v) noexcept {
        if (!v || !*v || !tree->active)
            return S_OK;
        com_ptr<IDispatch> d;
        d.attach(*v);
        *v = nullptr;
        auto p = d.try_as<Fragment>();
        if (tree->retired(p))
            return S_FALSE;
        if (!tree->branch(p)) {
            *v = d.detach();
        } else if (node == p) {
            return QueryInterface(IID_PPV_ARGS(v));
        } else {
            auto mapped = wrl::Make<Legacy>(tree, p);
            if (!mapped || !mapped->orig)
                return E_OUTOFMEMORY;
            *v = static_cast<IAccessible *>(mapped.Detach());
        }
        return S_OK;
    }
    HRESULT translate(VARIANT *v, HRESULT hr) noexcept {
        if (hr != S_OK || !v || v->vt != VT_DISPATCH)
            return hr;
        hr = translate(&v->pdispVal);
        if (!v->pdispVal)
            v->vt = VT_EMPTY;
        return hr;
    }
    IFACEMETHODIMP QueryService(REFGUID service, REFIID iid, void **v) override {
        if (!v)
            return E_POINTER;
        *v = nullptr;
        if (service == IID_IAccessible && (iid == IID_IAccessible || iid == IID_IDispatch || iid == IID_IUnknown))
            return QueryInterface(iid, v);
        auto s = orig.try_as<IServiceProvider>();
        return s ? s->QueryService(service, iid, v) : E_NOINTERFACE;
    }
    IFACEMETHODIMP GetTypeInfoCount(UINT *v) override {
        return orig->GetTypeInfoCount(v);
    }
    IFACEMETHODIMP GetTypeInfo(UINT i, LCID l, ITypeInfo **v) override {
        return orig->GetTypeInfo(i, l, v);
    }
    IFACEMETHODIMP GetIDsOfNames(REFIID iid, LPOLESTR *names, UINT count, LCID l, DISPID *out) override {
        return orig->GetIDsOfNames(iid, names, count, l, out);
    }
    IFACEMETHODIMP Invoke(DISPID id, REFIID iid, LCID l, WORD flags, DISPPARAMS *args, VARIANT *v, EXCEPINFO *ex,
                          UINT *err) override {
        // Chromium can expose an extended IA2 type library. Never call
        // those additional vtable slots on an IAccessible-only object.
        if (id > DISPID_ACC_PARENT || id < DISPID_ACC_DODEFAULTACTION)
            return orig->Invoke(id, iid, l, flags, args, v, ex, err);
        com_ptr<ITypeLib> lib;
        com_ptr<ITypeInfo> info;
        HRESULT hr = LoadRegTypeLib(LIBID_Accessibility, 1, 1, l, lib.put());
        if (SUCCEEDED(hr))
            hr = lib->GetTypeInfoOfGuid(IID_IAccessible, info.put());
        return info ? info->Invoke(static_cast<IAccessible *>(this), id, flags, args, v, ex, err)
                    : orig->Invoke(id, iid, l, flags, args, v, ex, err);
    }
    IFACEMETHODIMP get_accChildCount(long *count) override {
        auto hr = orig->get_accChildCount(count);
        if (hr == S_OK && count && *count > 0 && skipFirst())
            --*count;
        return hr;
    }
    IFACEMETHODIMP get_accChild(VARIANT c, IDispatch **v) override {
        if (!v)
            return E_POINTER;
        *v = nullptr;
        if (!map(c))
            return E_INVALIDARG;
        auto hr = orig->get_accChild(c, v);
        return hr == S_OK ? translate(v) : hr;
    }
    IFACEMETHODIMP get_accParent(IDispatch **v) override {
        auto hr = orig->get_accParent(v);
        return hr == S_OK ? translate(v) : hr;
    }
    IFACEMETHODIMP accNavigate(long dir, VARIANT c, VARIANT *v) override {
        if (!map(c))
            return E_INVALIDARG;
        auto hr = orig->accNavigate(dir, c, v);
        if (hr == S_OK && v && v->vt == VT_DISPATCH && v->pdispVal && tree->active) {
            Ptr d;
            v->pdispVal->QueryInterface(IID_PPV_ARGS(d.put()));
            if (tree->retired(d)) {
                VariantClear(v);
                if (dir != NAVDIR_FIRSTCHILD && dir != NAVDIR_NEXT)
                    return S_FALSE;
                auto src = d.try_as<IAccessible>();
                if (!src)
                    return S_FALSE;
                hr = src->accNavigate(NAVDIR_NEXT, child(0), v);
            }
        }
        return translate(v, hr);
    }
    IFACEMETHODIMP accHitTest(long x, long y, VARIANT *v) override {
        return translate(v, orig->accHitTest(x, y, v));
    }
    IFACEMETHODIMP get_accFocus(VARIANT *v) override {
        return translate(v, orig->get_accFocus(v));
    }
    IFACEMETHODIMP get_accSelection(VARIANT *v) override {
        return translate(v, orig->get_accSelection(v));
    }
    IFACEMETHODIMP accLocation(long *x, long *y, long *w, long *h, VARIANT c) override {
        return map(c) ? orig->accLocation(x, y, w, h, c) : E_INVALIDARG;
    }
    IFACEMETHODIMP get_accHelpTopic(BSTR *s, VARIANT c, long *id) override {
        return map(c) ? orig->get_accHelpTopic(s, c, id) : E_INVALIDARG;
    }
    IFACEMETHODIMP accSelect(long f, VARIANT c) override {
        return map(c) ? orig->accSelect(f, c) : E_INVALIDARG;
    }
    IFACEMETHODIMP accDoDefaultAction(VARIANT c) override {
        return map(c) ? orig->accDoDefaultAction(c) : E_INVALIDARG;
    }
#define STYLER_ACC_METHOD(name, type)                                                                                  \
    IFACEMETHODIMP name(VARIANT c, type v) override {                                                                  \
        return map(c) ? orig->name(c, v) : E_INVALIDARG;                                                               \
    }
    STYLER_ACC_METHOD(get_accName, BSTR *)
    STYLER_ACC_METHOD(get_accValue, BSTR *)
    STYLER_ACC_METHOD(get_accDescription, BSTR *)
    STYLER_ACC_METHOD(get_accRole, VARIANT *)
    STYLER_ACC_METHOD(get_accState, VARIANT *)
    STYLER_ACC_METHOD(get_accHelp, BSTR *)
    STYLER_ACC_METHOD(get_accKeyboardShortcut, BSTR *)
    STYLER_ACC_METHOD(get_accDefaultAction, BSTR *)
    STYLER_ACC_METHOD(put_accName, BSTR)
    STYLER_ACC_METHOD(put_accValue, BSTR)
#undef STYLER_ACC_METHOD
};

struct Session {
    std::shared_ptr<Path> path;
    wrl::ComPtr<Window> proxy;
    wrl::ComPtr<Legacy> legacy;
    bool busy{}, declined{}, dirty{};
    // Layout changes invalidate a failed match. Recheck a live match only
    // when another accessibility client requests it, never on a timer.
    void layout() noexcept {
        ++epoch;
        declined = false;
        dirty = true;
    }
    unsigned epoch{};
    void reset() noexcept {
        ++epoch;
        declined = false;
        dirty = false;
        if (path)
            path->active = false;
        path.reset();
        proxy.Reset();
        legacy.Reset();
    }
    ~Session() {
        reset();
    }
    LRESULT reply(HWND h, WPARAM token, LPARAM id, const Marks &marks) noexcept {
        if (busy || declined || (LONG(id) != LONG(OBJID_CLIENT) && LONG(id) != UiaRootObjectId))
            return 0;
        busy = true;
        struct Done {
            bool &flag;
            ~Done() {
                flag = false;
            }
        } done{busy};
        try {
            if (!path || dirty) {
                const auto start = epoch;
                auto candidate = std::make_shared<Path>();
                com_ptr<IAccessible> original;
                // Consume a separate, private token exactly once. The caller's
                // request still goes to the framework if anything fails.
                auto code = DefSubclassProc(h, WM_GETOBJECT, 0, OBJID_CLIENT);
                if (code <= 0 || FAILED(ObjectFromLresult(code, IID_IAccessible, 0, original.put_void())) ||
                    !original || !candidate->build(original.try_as<Fragment>(), marks)) {
                    if (start == epoch) {
                        reset();
                        declined = true;
                    }
                    return 0;
                }
                if (start != epoch)
                    return 0;
                if (path && path->view == candidate->view && path->host == candidate->host &&
                    path->group == candidate->group && path->buttons == candidate->buttons &&
                    path->nc == candidate->nc && path->frame == candidate->frame && path->client == candidate->client) {
                    dirty = false;
                } else {
                    reset();
                    path = std::move(candidate);
                }
            }
            auto hold = path;
            if (LONG(id) == LONG(OBJID_CLIENT)) {
                if (!legacy) {
                    auto obj = wrl::Make<Legacy>(hold, hold->view);
                    if (!obj || !obj->orig || !hold->active)
                        return 0;
                    legacy = std::move(obj);
                }
                auto keep = legacy;
                auto res = LresultFromObject(IID_IAccessible, token, static_cast<IAccessible *>(keep.Get()));
                return res > 0 ? res : 0;
            }
            if (!hold->root || LONG(id) != UiaRootObjectId)
                return 0;
            auto module = GetModuleHandleW(L"UIAutomationCore.dll");
            auto send = module ? reinterpret_cast<decltype(&UiaReturnRawElementProvider)>(
                                     GetProcAddress(module, "UiaReturnRawElementProvider"))
                               : nullptr;
            if (!send)
                return 0;
            if (!proxy) {
                auto w = wrl::Make<Window>(hold);
                if (!w || !w->source || !hold->active)
                    return 0;
                proxy = std::move(w);
            }
            auto keep = proxy;
            return send(h, token, id, keep.Get());
        } catch (...) {
            return 0;
        }
    }
};
} // namespace styler::views_access
