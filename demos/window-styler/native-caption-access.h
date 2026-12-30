#pragma once
#include <unknwn.h>
#include <oleacc.h>
#include <winrt/base.h>

// WS_CAPTION can outlive the framework's own native caption renderer.
// Return a non-actionable leaf for OBJID_TITLEBAR only. No HWND or borrowed
// framework object may escape into an accessibility client's cached reference.
namespace styler {
struct HiddenCaption : winrt::implements<HiddenCaption, IAccessible, winrt::non_agile> {
    // Call only for OBJID_TITLEBAR while the native commands are retired.
    // Marshaling can re-enter window code and release the owner's cache.
    static LRESULT Reply(WPARAM token, winrt::com_ptr<IAccessible> &cache) noexcept {
        try {
            if (!cache)
                cache = winrt::make<HiddenCaption>();
            auto keepAlive = cache;
            const auto result = ::LresultFromObject(IID_IAccessible, token, keepAlive.get());
            return result > 0 ? result : 0;
        } catch (...) {
            return 0;
        }
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT *n) noexcept override {
        if (!n)
            return E_POINTER;
        *n = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo **) noexcept override {
        return DISP_E_BADINDEX;
    }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *) noexcept override {
        return DISP_E_UNKNOWNNAME;
    }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS *, VARIANT *, EXCEPINFO *,
                                     UINT *) noexcept override {
        return DISP_E_MEMBERNOTFOUND;
    }
    static HRESULT Empty(VARIANT *result) noexcept {
        if (!result)
            return E_POINTER;
        VariantInit(result);
        return S_FALSE;
    }
    static HRESULT Missing(BSTR *result) noexcept {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        return S_FALSE;
    }
    static HRESULT Info(VARIANT child, VARIANT *result, LONG value) noexcept {
        if (!result)
            return E_POINTER;
        VariantInit(result);
        if (child.vt != VT_I4 || child.lVal != CHILDID_SELF)
            return E_INVALIDARG;
        result->vt = VT_I4;
        result->lVal = value;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accRole(VARIANT child, VARIANT *result) noexcept override {
        return Info(child, result, ROLE_SYSTEM_TITLEBAR);
    }
    HRESULT STDMETHODCALLTYPE get_accState(VARIANT child, VARIANT *result) noexcept override {
        return Info(child, result, STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE);
    }
    HRESULT STDMETHODCALLTYPE get_accChildCount(long *count) noexcept override {
        if (!count)
            return E_POINTER;
        *count = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_accParent(IDispatch **parent) noexcept override {
        if (!parent)
            return E_POINTER;
        *parent = nullptr;
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE get_accChild(VARIANT, IDispatch **child) noexcept override {
        if (!child)
            return E_POINTER;
        *child = nullptr;
        return E_INVALIDARG;
    }
    HRESULT STDMETHODCALLTYPE get_accName(VARIANT, BSTR *s) noexcept override {
        return Missing(s);
    }
    HRESULT STDMETHODCALLTYPE get_accValue(VARIANT, BSTR *s) noexcept override {
        return Missing(s);
    }
    HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT, BSTR *s) noexcept override {
        return Missing(s);
    }
    HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT, BSTR *s) noexcept override {
        return Missing(s);
    }
    HRESULT STDMETHODCALLTYPE get_accHelpTopic(BSTR *s, VARIANT, long *topic) noexcept override {
        if (!topic)
            return E_POINTER;
        *topic = 0;
        return Missing(s);
    }
    HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT, BSTR *s) noexcept override {
        return Missing(s);
    }
    HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT *v) noexcept override {
        return Empty(v);
    }
    HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT *v) noexcept override {
        return Empty(v);
    }
    HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT, BSTR *s) noexcept override {
        return Missing(s);
    }
    HRESULT STDMETHODCALLTYPE accSelect(long, VARIANT) noexcept override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE accLocation(long *x, long *y, long *w, long *h, VARIANT) noexcept override {
        if (!x || !y || !w || !h)
            return E_POINTER;
        *x = *y = *w = *h = 0;
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE accNavigate(long, VARIANT, VARIANT *v) noexcept override {
        return Empty(v);
    }
    HRESULT STDMETHODCALLTYPE accHitTest(long, long, VARIANT *v) noexcept override {
        return Empty(v);
    }
    HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT) noexcept override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE put_accName(VARIANT, BSTR) noexcept override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE put_accValue(VARIANT, BSTR) noexcept override {
        return E_NOTIMPL;
    }
};
} // namespace styler
