#pragma once
#include "wms-mapped-art.h"
#include <atlcomcli.h>
#include <memory>

namespace macdows {
// Both commands use the script functions bound to the original elements.
// The owner supplies the elements themselves, not their ordinal or position.
struct WmsMappedKey {
    UINT id{};
    LPCWSTR label{};
    IDispatch *element{}, *action{};
};

class WmsMappedButtons final {
    friend class WmsSubviewTitle;
    std::shared_ptr<const WmsMappedArt> art;
    ATL::CComPtr<IDispatch> view, group, close, minimize, minimizeAction;
    UINT minimizeId{};
    std::wstring minimizeLabel;
    LONG total{}, closeAt{-1}, minimizeAt{-1};
    bool groupImage{};

    static bool value(IDispatch *object, LPCWSTR name, std::wstring &out) {
        ATL::CComVariant v;
        if (!object || FAILED(ATL::CComDispatchDriver(object).GetPropertyByName(name, &v)) || v.vt != VT_BSTR)
            return false;
        out.assign(v.bstrVal ? v.bstrVal : L"");
        return true;
    }
    static bool named(IDispatch *obj, LPCWSTR key, const std::wstring &expected) {
        std::wstring current;
        return value(obj, key, current) && current == expected;
    }
    static bool change(IDispatch *obj, LPCWSTR key, const std::wstring &from, const std::wstring &to) {
        std::wstring current;
        if (!value(obj, key, current))
            return false;
        if (current == to)
            return true;
        if (current != from)
            return false; // A different skin owns this layer now.
        ATL::CComVariant next(to.c_str());
        return SUCCEEDED(ATL::CComDispatchDriver(obj).PutPropertyByName(key, &next)) && named(obj, key, to);
    }
    static bool color(IDispatch *obj, DWORD &rgb) {
        std::wstring s;
        if (!value(obj, L"mappingColor", s) || s.size() != 7 || s[0] != L'#' ||
            s.find_first_not_of(L"0123456789abcdefABCDEF", 1) != std::wstring::npos)
            return false;
        rgb = wcstoul(s.c_str() + 1, nullptr, 16);
        return true;
    }
    LONG count() const {
        ATL::CComVariant n;
        return group && SUCCEEDED(ATL::CComDispatchDriver(group).GetPropertyByName(L"buttonCount", &n)) && n.vt == VT_I4
                   ? n.lVal
                   : 0;
    }
    ATL::CComPtr<IDispatch> item(LONG i) const {
        ATL::CComVariant index(i), v;
        if (i >= 0 && SUCCEEDED(ATL::CComDispatchDriver(group).Invoke1(L"getButton", &index, &v)) &&
            v.vt == VT_DISPATCH)
            return ATL::CComPtr<IDispatch>(v.pdispVal);
        return {};
    }
    bool bind(IDispatch *stage, IDispatch *buttons, std::shared_ptr<const WmsMappedArt> images, const WmsMappedKey &red,
              const WmsMappedKey &yellow) {
        if (!stage || !buttons || !images || images->closeColor == WmsMappedArt::absent || !red.element ||
            !red.action || !red.label || !*red.label || !red.id || red.id > 0xffff)
            return false;
        const bool two = images->minimizeColor != WmsMappedArt::absent;
        if (two ? !yellow.element || !yellow.action || !yellow.label || !*yellow.label || !yellow.id ||
                      yellow.id > 0xffff || yellow.id == red.id
                : yellow.id || yellow.element || yellow.action)
            return false;
        art = std::move(images);
        view = stage;
        group = buttons;
        close = red.element;
        minimize = yellow.element;
        minimizeId = yellow.id;
        minimizeAction = yellow.action;
        if (two)
            minimizeLabel = yellow.label;
        total = count();
        if (total <= (two ? 2 : 1) || total > 512)
            return false;
        std::wstring image;
        if (!value(group, L"image", image))
            return false;
        groupImage = !image.empty();
        for (LONG i = 0; i < total; ++i) {
            auto element = item(i);
            DWORD rgb{};
            if (!element || !color(element, rgb) || rgb == art->unused)
                return false;
            if (rgb == art->closeColor) {
                if (!close.IsEqualObject(element) || closeAt >= 0)
                    return false;
                closeAt = i;
            } else if (two && rgb == art->minimizeColor) {
                if (!minimize.IsEqualObject(element) || minimizeAt >= 0)
                    return false;
                minimizeAt = i;
            }
        }
        return closeAt >= 0 && (!two || minimizeAt >= 0) && layers(false);
    }
    bool same() const {
        DWORD rgb{};
        return total == count() && item(closeAt).IsEqualObject(close) && color(close, rgb) && rgb == art->closeColor &&
               (!minimize ||
                (item(minimizeAt).IsEqualObject(minimize) && color(minimize, rgb) && rgb == art->minimizeColor));
    }
    bool layers(bool hidden) const {
        const auto &surface = hidden ? art->cleanArt : art->oldArt;
        return named(view, L"backgroundImage", surface) &&
               named(group, L"mappingImage", hidden ? art->cleanMap : art->oldMap) &&
               named(group, L"image", groupImage ? surface : L"");
    }
    bool hide() {
        return change(group, L"mappingImage", art->oldMap, art->cleanMap) &&
               change(view, L"backgroundImage", art->oldArt, art->cleanArt) &&
               (!groupImage || change(group, L"image", art->oldArt, art->cleanArt));
    }
    void restore() {
        if (groupImage)
            change(group, L"image", art->cleanArt, art->oldArt);
        change(view, L"backgroundImage", art->cleanArt, art->oldArt);
        change(group, L"mappingImage", art->cleanMap, art->oldMap);
    }
};
} // namespace macdows
