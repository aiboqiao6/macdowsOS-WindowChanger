// Build in an empty output directory using the x64 Native Tools prompt:
// uicc path\layout.xml layout.bml /header:layout.h /res:layout.rc
// rc layout.rc && cl /EHsc /std:c++17 /I. path\probe.cpp layout.res ole32.lib user32.lib uuid.lib
#include <windows.h>
#include <uiribbon.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <cstring>
#pragma comment(lib, "uxtheme")
#include <wrl.h>
#include <cstdio>
#include <clocale>
#include <UIAutomation.h>
#include <thread>
#pragma comment(lib, "oleaut32")
#include "layout.h"
#ifdef CHECK_NATIVE_TOOLBAR
#include "adapter-api.h"
#include "native-dwm-caption.h"
#include "native-ribbon-surface.h"
#include <commctrl.h>
static RECT business{};
static int invoked{};
#endif
using namespace Microsoft::WRL;

struct Handler final : RuntimeClass<RuntimeClassFlags<ClassicCom>, IUIApplication, IUICommandHandler> {
    ComPtr<IUICollection> items;
    HRESULT STDMETHODCALLTYPE OnViewChanged(UINT, UI_VIEWTYPE, IUnknown*, UI_VIEWVERB, INT) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnCreateUICommand(UINT id, UI_COMMANDTYPE type, IUICommandHandler** h) override {
        printf("command %u type %u\n", id, type);
        return QueryInterface(IID_PPV_ARGS(h));
    }
    HRESULT STDMETHODCALLTYPE OnDestroyUICommand(UINT, UI_COMMANDTYPE, IUICommandHandler*) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Execute(UINT command, UI_EXECUTIONVERB verb, const PROPERTYKEY*, const PROPVARIANT*,
                                      IUISimplePropertySet*) override {
#ifdef CHECK_NATIVE_TOOLBAR
        if(command==Extra && verb==UI_EXECUTIONVERB_EXECUTE) ++invoked;
#endif
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE UpdateProperty(UINT id, REFPROPERTYKEY key, const PROPVARIANT* old,
                                             PROPVARIANT*) override {
        if (id == Tools) {
            printf("tools key %lu vt %u\n", key.fmtid.Data1, old ? old->vt : 0);
            if (key == UI_PKEY_ItemsSource && old && old->vt == VT_UNKNOWN && old->punkVal)
                old->punkVal->QueryInterface(IID_PPV_ARGS(items.ReleaseAndGetAddressOf()));
        }
        return E_NOTIMPL;
    }
};

#define CHECK(call) do { HRESULT hr = (call); if (FAILED(hr)) { printf(#call " failed %08lx\n", hr); return 1; } } while (0)
struct Item final : RuntimeClass<RuntimeClassFlags<ClassicCom>, IUISimplePropertySet> {
    HRESULT STDMETHODCALLTYPE GetValue(REFPROPERTYKEY key, PROPVARIANT* out) override {
        if (key != UI_PKEY_CommandId && key != UI_PKEY_CommandType) return E_NOTIMPL;
        out->vt = VT_UI4;
        out->ulVal = key == UI_PKEY_CommandId ? Extra : UI_COMMANDTYPE_ACTION;
        return S_OK;
    }
};

// Bounds are read only after the framework has laid out the toolbar.
int Inspect(HWND window) {
    ComPtr<IUIAutomation> uia;
    CHECK(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia)));
    ComPtr<IUIAutomationElement> root;
    CHECK(uia->ElementFromHandle(window, &root));
    ComPtr<IUIAutomationCondition> all;
    CHECK(uia->CreateTrueCondition(&all));
    ComPtr<IUIAutomationElementArray> nodes;
    CHECK(root->FindAll(TreeScope_Descendants, all.Get(), &nodes));
    int n;
    CHECK(nodes->get_Length(&n));
    for (int i=0; i<n; ++i) {
        ComPtr<IUIAutomationElement> node;
        CHECK(nodes->GetElement(i, &node));
        CONTROLTYPEID kind{};
        node->get_CurrentControlType(&kind);
        if (kind != UIA_ButtonControlTypeId && kind != UIA_MenuBarControlTypeId &&
            kind != UIA_ToolBarControlTypeId && kind != UIA_TitleBarControlTypeId) continue;
        RECT r{};
        node->get_CurrentBoundingRectangle(&r);
        if (IsRectEmpty(&r)) continue;
        BSTR name{};
        node->get_CurrentName(&name);
        printf("%d (%ld,%ld) %ls\n", kind, r.left, r.top, name ? name : L"");
#ifdef CHECK_NATIVE_TOOLBAR
        if (name && !wcscmp(name,L"Extra action") && (IsRectEmpty(&business) || r.top<business.top)) business=r;
#endif
        SysFreeString(name);
    }
    return 0;
}
int Snapshot(HWND window) {
    // Allow one deferred Ribbon layout pass before reading the native tree.
    UINT_PTR tick = SetTimer(nullptr, 0, 120, nullptr);
    if (!tick) return 1;
    MSG pending;
    while (GetMessageW(&pending, nullptr, 0, 0) > 0) {
        if (!pending.hwnd && pending.message == WM_TIMER && pending.wParam == tick) break;
        DispatchMessageW(&pending);
    }
    KillTimer(nullptr, tick);
    auto desktop = GetThreadDesktop(GetCurrentThreadId());
    int result = 1;
    std::thread worker([&] {
#ifdef CHECK_NATIVE_TOOLBAR
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
        if (!SetThreadDesktop(desktop) || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
        result = Inspect(window);
        CoUninitialize();
    });
    HANDLE done = worker.native_handle();
    while (MsgWaitForMultipleObjects(1, &done, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0+1) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    worker.join();
    return result;
}
#ifdef CHECK_NATIVE_TOOLBAR
#include "toolbar-check.h"
#endif
int Probe(bool modalFrame, bool ordinary) {
    const wchar_t* cls=L"STATIC";
#ifdef CHECK_NATIVE_TOOLBAR
    cls=L"RibbonSurfaceCheck";
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.hbrBackground=GetSysColorBrush(COLOR_WINDOW);
    wc.lpszClassName=cls;
    wc.lpfnWndProc=DefWindowProcW;
    if (!RegisterClassW(&wc)) return 1;
#endif
    HWND window = CreateWindowExW(modalFrame ? WS_EX_DLGMODALFRAME : 0, cls, L"Ribbon probe", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!window) return 1;
    auto handler = Make<Handler>();
    ComPtr<IUIFramework> frame;
    CHECK(CoCreateInstance(CLSID_UIRibbonFramework, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&frame)));
    CHECK(frame->Initialize(window, handler.Get()));
    CHECK(frame->LoadUI(GetModuleHandleW(nullptr), L"APPLICATION_RIBBON"));
    ShowWindow(window, SW_SHOW);
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    CHECK(frame->FlushPendingInvalidations());
    ComPtr<IPropertyStore> view;
    ComPtr<IUIRibbon> ribbon;
    CHECK(frame->GetView(0, IID_PPV_ARGS(&ribbon)));
    CHECK(ribbon.As(&view));
    PROPVARIANT v{};
    CHECK(view->GetValue(UI_PKEY_QuickAccessToolbarDock, &v));
    printf("dock %lu\n", v.ulVal);
    PropVariantClear(&v);
    HRESULT result = frame->GetUICommandProperty(Tools, UI_PKEY_ItemsSource, &v);
    printf("ItemsSource %08lx vt %u callback %d\n", result, v.vt, !!handler->items);
    if (v.vt == VT_UNKNOWN && v.punkVal)
        CHECK(v.punkVal->QueryInterface(IID_PPV_ARGS(handler->items.ReleaseAndGetAddressOf())));
    PropVariantClear(&v);
    if (!handler->items) return 1;
    {
        UINT count;
        CHECK(handler->items->GetCount(&count));
        if (count != 1) return 1;
        auto items = handler->items;
        ComPtr<IUnknown> original, after;
        CHECK(items->GetItem(0, &original));
        auto extra = Make<Item>();
        CHECK(items->Insert(0, extra.Get()));
        CHECK(frame->FlushPendingInvalidations());
        CHECK(items->GetCount(&count));
        CHECK(items->GetItem(1, &after));
        printf("inserted count %u original shifted %d\n", count, original.Get()==after.Get());
        if (Snapshot(window)) return 1;
#ifdef CHECK_NATIVE_TOOLBAR
        if (TestSlot(window,items.Get())) return 1;
#endif
        if (ordinary) {
            const auto originalStyle = GetWindowLongPtrW(window, GWL_STYLE);
            const auto refresh = [&](LONG_PTR style, DWORD flags, const char* phase) -> int {
                printf("phase=%s\n", phase);
                WTA_OPTIONS options{flags, WTNCA_NODRAWICON | WTNCA_NOSYSMENU};
                CHECK(SetWindowThemeAttribute(window, WTA_NONCLIENT, &options, sizeof(options)));
                SetWindowLongPtrW(window, GWL_STYLE, style);
                if (!SetWindowPos(window, nullptr, 0,0,0,0,
                        SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED)) return 1;
                CHECK(frame->FlushPendingInvalidations());
                if (Snapshot(window)) return 1;
                TITLEBARINFOEX title{};
                title.cbSize = sizeof(title);
                SendMessageW(window, WM_GETTITLEBARINFOEX, 0, LPARAM(&title));
                RECT client{};
                GetClientRect(window, &client);
                MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&client), 2);
                printf("client=%ld,%ld system=%lx,%lx,%lx style=%lx\n", client.left, client.top,
                       title.rgstate[2], title.rgstate[3], title.rgstate[5], GetWindowLongW(window, GWL_STYLE));
                return 0;
            };
            if (refresh(originalStyle, WTNCA_NODRAWICON | WTNCA_NOSYSMENU, "theme") ||
                refresh(originalStyle & ~WS_SYSMENU, 0, "without-system-menu") ||
                refresh(originalStyle & ~WS_CAPTION, 0, "without-caption") ||
                refresh(originalStyle, 0, "restored")) return 1;
        }
        if (modalFrame) {
            auto style = GetWindowLongPtrW(window, GWL_STYLE);
            for (auto mask : {WS_SYSMENU, WS_CAPTION}) {
                printf("without %lx\n", mask);
                SetWindowLongPtrW(window, GWL_STYLE, style & ~mask);
                SetWindowPos(window, nullptr, 0,0,0,0, SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);
                CHECK(frame->FlushPendingInvalidations());
                if (Snapshot(window)) return 1;
            }
            SetWindowLongPtrW(window, GWL_STYLE, style);
            SetWindowPos(window, nullptr, 0,0,0,0, SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);
        }
        v.vt = VT_UI4;
        v.ulVal = UI_CONTROLDOCK_BOTTOM;
        CHECK(view->SetValue(UI_PKEY_QuickAccessToolbarDock, v));
        CHECK(view->Commit());
        CHECK(frame->FlushPendingInvalidations());
        puts("bottom");
        if (Snapshot(window)) return 1;
        CHECK(items->RemoveAt(0));
        CHECK(items->GetCount(&count));
        CHECK(items->GetItem(0, after.ReleaseAndGetAddressOf()));
        printf("restored count %u same object %d\n", count, original.Get()==after.Get());
        if (count != 1 || original.Get()!=after.Get()) return 1;
    }
    CHECK(frame->Destroy());
    DestroyWindow(window);
    return 0;
}
int main(int argc, char** argv) {
    setlocale(LC_ALL, ".UTF8");
    wchar_t name[64];
    swprintf_s(name, L"RibbonProbe%lu", GetCurrentProcessId());
    auto desk = CreateDesktopW(name, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) return 2;
#ifdef CHECK_NATIVE_TOOLBAR
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
    CHECK(OleInitialize(nullptr));
    int status = Probe(argc > 1 && !strcmp(argv[1], "modal"), argc > 1 && !strcmp(argv[1], "ordinary"));
    OleUninitialize();
    return status;
}
