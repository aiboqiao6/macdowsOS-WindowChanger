#pragma once
#include <windows.h>
#include <cstring>
#include "pe-identity.h"

// MSVC x64, Unicode shared DuiLib. Use only the loaded kit's exported
// factories and methods. No vendor headers, private field offsets or codec.
namespace styler::dui {
using P = void *;
struct Kit {
    HMODULE module{};
    template <class T> bool get(T &field, const char *name) {
        field = reinterpret_cast<T>(GetProcAddress(module, name));
        return field != nullptr;
    }
    P horizontal{}, vertical{}, button{}, label{}, text{}, tabs{}, spacer{};
    P (*managers)();
    P (*resourceManager)();
    int (*scale)(P, P, int), (*restoreScale)(P, P, int);
    int (*size)(P);
    P (*object)(P, int);
    HWND (*window)(P);
    P (*root)(P);
    P (*getInterface)(P, LPCWSTR);
    P horizontalItems{}, verticalItems{}, tabItems{};
    int (*selected)(P);
    P (*findUnder)(P, P, LPCWSTR);
    P (*find)(P, LPCWSTR);
    P (*hit)(P, POINT);
    RECT &(*caption)(P);
    P (*manager)(P);
    int (*countItems)(P);
    P (*childItems)(P, int);
    P (*parent)(P);
    bool (*visible)(P), (*enabled)(P), (*floating)(P), (*mouse)(P), (*children)(P), (*owned)(P);
    const RECT &(*bounds)(P);
    // MSVC x64 member returns a 16-byte RECT via caller-provided storage.
    RECT *(*padding)(P, RECT *);
    RECT *(*inset)(P, RECT *);
    int (*minWidth)(P);
    void (*setMinWidth)(P, int);
    UINT (*align)(P);
    void (*setAlign)(P, UINT), (*setColumnWidth)(P, int);
    int (*width)(P), (*height)(P), (*spacing)(P);
    P (*factory)(), (*makeSpacer)();
    void (*setMouse)(P, bool);
    void (*cleanup)(P, P);
    void (*invalidate)(P);
    bool (*insertItems)(P, P, int), (*removeItems)(P, P);
    void (*setPad)(P, RECT), (*setRowPad)(P, RECT), (*setWidth)(P, int), (*setHeight)(P, int);
    void (*show)(P, bool), (*enable)(P, bool), (*keyboard)(P, bool);
    void (*setTag)(P, UINT_PTR);
    UINT_PTR (*tag)(P);
    void (*notify)(P, P, LPCWSTR, WPARAM, LPARAM, bool);
    bool load() {
        module = GetModuleHandleW(L"DuiLib.dll");
        constexpr GUID guid{0x237db014, 0x72ed, 0x4e13, {0x99, 0x7e, 0xb1, 0x31, 0xb2, 0x6c, 0xa2, 0xf0}};
        return MatchesPdb(module, guid) && get(horizontal, "??_7CHorizontalLayoutUI@DuiLib@@6BCControlUI@1@@") &&
               get(vertical, "??_7CVerticalLayoutUI@DuiLib@@6BCControlUI@1@@") &&
               get(getInterface, "?GetInterface@CContainerUI@DuiLib@@UEAAPEAXPEB_W@Z") &&
               get(horizontalItems, "??_7CHorizontalLayoutUI@DuiLib@@6BIContainerUI@1@@") &&
               get(verticalItems, "??_7CVerticalLayoutUI@DuiLib@@6BIContainerUI@1@@") &&
               get(button, "??_7CButtonUI@DuiLib@@6BCControlUI@1@@") &&
               get(label, "??_7CLabelUI@DuiLib@@6BCControlUI@1@@") &&
               get(text, "??_7CTextUI@DuiLib@@6BCControlUI@1@@") &&
               get(tabs, "??_7CTabLayoutUI@DuiLib@@6BCControlUI@1@@") && get(spacer, "??_7CControlUI@DuiLib@@6B@") &&
               get(tabItems, "??_7CTabLayoutUI@DuiLib@@6BIContainerUI@1@@") &&
               get(selected, "?GetCurSel@CTabLayoutUI@DuiLib@@QEAAHXZ") &&
               get(findUnder, "?FindSubControlByName@CPaintManagerUI@DuiLib@@QEBAPEAVCControlUI@2@PEAV32@PEB_W@Z") &&
               get(resourceManager, "?GetInstance@CResourceManager@DuiLib@@SAPEAV12@XZ") &&
               get(scale, "?Scale@CResourceManager@DuiLib@@QEAAHAEBVCPaintManagerUI@2@H@Z") &&
               get(restoreScale, "?RestoreScale@CResourceManager@DuiLib@@QEAAHAEBVCPaintManagerUI@2@H@Z") &&
               get(managers, "?GetPaintManagers@CPaintManagerUI@DuiLib@@SAPEAVCStdPtrArray@2@XZ") &&
               get(size, "?GetSize@CStdPtrArray@DuiLib@@QEAAHXZ") &&
               get(object, "?GetAt@CStdPtrArray@DuiLib@@QEAAPEAXH@Z") &&
               get(window, "?GetPaintWindow@CPaintManagerUI@DuiLib@@QEBAPEAUHWND__@@XZ") &&
               get(root, "?GetRoot@CPaintManagerUI@DuiLib@@QEBAPEAVCControlUI@2@XZ") &&
               get(caption, "?GetCaptionRect@CPaintManagerUI@DuiLib@@QEAAAEAUtagRECT@@XZ") &&
               get(find, "?FindControl@CPaintManagerUI@DuiLib@@QEBAPEAVCControlUI@2@PEB_W@Z") &&
               get(hit, "?FindControl@CPaintManagerUI@DuiLib@@QEBAPEAVCControlUI@2@UtagPOINT@@@Z") &&
               get(manager, "?GetManager@CControlUI@DuiLib@@UEBAPEAVCPaintManagerUI@2@XZ") &&
               get(countItems, "?GetCount@CContainerUI@DuiLib@@UEAAHXZ") &&
               get(childItems, "?GetItemAt@CContainerUI@DuiLib@@UEAAPEAVCControlUI@2@H@Z") &&
               get(parent, "?GetParent@CControlUI@DuiLib@@UEBAPEAV12@XZ") &&
               get(visible, "?IsVisible@CControlUI@DuiLib@@UEBA_NXZ") &&
               get(enabled, "?IsEnabled@CControlUI@DuiLib@@UEBA_NXZ") &&
               get(floating, "?IsFloat@CControlUI@DuiLib@@UEBA_NXZ") &&
               get(mouse, "?IsMouseEnabled@CControlUI@DuiLib@@UEBA_NXZ") &&
               get(children, "?IsMouseChildEnabled@CContainerUI@DuiLib@@UEBA_NXZ") &&
               get(owned, "?IsAutoDestroy@CContainerUI@DuiLib@@UEBA_NXZ") &&
               get(bounds, "?GetPos@CControlUI@DuiLib@@UEBAAEBUtagRECT@@XZ") &&
               get(padding, "?GetPadding@CControlUI@DuiLib@@UEBA?AUtagRECT@@XZ") &&
               get(inset, "?GetInset@CContainerUI@DuiLib@@UEBA?AUtagRECT@@XZ") &&
               get(minWidth, "?GetMinWidth@CControlUI@DuiLib@@UEBAHXZ") &&
               get(setMinWidth, "?SetMinWidth@CControlUI@DuiLib@@UEAAXH@Z") &&
               get(align, "?GetChildAlign@CContainerUI@DuiLib@@UEBAIXZ") &&
               get(setAlign, "?SetChildAlign@CContainerUI@DuiLib@@UEAAXI@Z") &&
               get(setColumnWidth, "?SetFixedWidth@CControlUI@DuiLib@@UEAAXH@Z") &&
               get(width, "?GetFixedWidth@CControlUI@DuiLib@@UEBAHXZ") &&
               get(height, "?GetFixedHeight@CControlUI@DuiLib@@UEBAHXZ") &&
               get(spacing, "?GetChildPadding@CContainerUI@DuiLib@@UEBAHXZ") &&
               get(makeSpacer, "?CreateControl@CControlUI@DuiLib@@SAPEAV12@XZ") &&
               get(setMouse, "?SetMouseEnabled@CControlUI@DuiLib@@UEAAX_N@Z") &&
               get(factory, "?CreateControl@CButtonUI@DuiLib@@SAPEAVCControlUI@2@XZ") &&
               get(invalidate, "?Invalidate@CPaintManagerUI@DuiLib@@QEAAXXZ") &&
               get(cleanup, "?AddDelayedCleanup@CPaintManagerUI@DuiLib@@QEAAXPEAVCControlUI@2@@Z") &&
               get(insertItems, "?AddAt@CContainerUI@DuiLib@@UEAA_NPEAVCControlUI@2@H@Z") &&
               get(removeItems, "?Remove@CContainerUI@DuiLib@@UEAA_NPEAVCControlUI@2@@Z") &&
               get(setRowPad, "?SetPadding@CControlUI@DuiLib@@UEAAXUtagRECT@@@Z") &&
               get(setPad, "?SetPadding@CLabelUI@DuiLib@@UEAAXUtagRECT@@@Z") &&
               get(setWidth, "?SetFixedWidth@CLabelUI@DuiLib@@UEAAXH@Z") &&
               get(setHeight, "?SetFixedHeight@CLabelUI@DuiLib@@UEAAXH@Z") &&
               get(show, "?SetVisible@CButtonUI@DuiLib@@UEAAX_N@Z") &&
               get(enable, "?SetEnabled@CButtonUI@DuiLib@@UEAAX_N@Z") &&
               get(keyboard, "?SetKeyboardEnabled@CControlUI@DuiLib@@UEAAX_N@Z") &&
               get(setTag, "?SetTag@CControlUI@DuiLib@@UEAAX_K@Z") && get(tag, "?GetTag@CControlUI@DuiLib@@UEBA_KXZ") &&
               get(notify, "?SendNotify@CPaintManagerUI@DuiLib@@QEAAXPEAVCControlUI@2@PEB_W_K_J_N@Z");
    }
    static bool is(P object, P table) {
        P actual{};
        if (object)
            std::memcpy(&actual, object, sizeof(actual));
        return actual && actual == table;
    }
    // These four exports implement the secondary IContainerUI base.
    // Let the framework perform the cast, including any base adjustment.
    P items(P owner) const {
        auto table = is(owner, horizontal) ? horizontalItems
                     : is(owner, vertical) ? verticalItems
                     : is(owner, tabs)     ? tabItems
                                           : nullptr;
        if (!table)
            return nullptr;
        auto list = getInterface(owner, L"IContainer");
        return is(list, table) ? list : nullptr;
    }
    int count(P owner) const {
        auto list = items(owner);
        return list ? countItems(list) : 0;
    }
    P child(P owner, int index) const {
        auto list = items(owner);
        return list ? childItems(list, index) : nullptr;
    }
    bool insert(P owner, P item, int index) const {
        auto list = items(owner);
        return list && insertItems(list, item, index);
    }
    bool remove(P owner, P item) const {
        auto list = items(owner);
        return list && removeItems(list, item);
    }
    RECT gap(P item) const {
        RECT pad{};
        padding(item, &pad);
        return pad;
    }
    P lookup(HWND h) const {
        if (GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId() || GetModuleHandleW(L"DuiLib.dll") != module)
            return nullptr;
        auto list = managers();
        if (!list)
            return nullptr;
        P result{};
        for (int i = 0, n = size(list); i < n; ++i) {
            auto current = object(list, i);
            if (current && window(current) == h) {
                if (result)
                    return nullptr;
                result = current;
            }
        }
        return result;
    }
};
} // namespace styler::dui
