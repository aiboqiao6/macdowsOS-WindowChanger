#pragma once
// Include the generated UICC and .session.h headers after this file.
// One session per Ribbon HWND. Keep it on the original apartment.
#include "windows-ribbon-title.h"

namespace styler::windows_ribbon {
template <UINT ToolbarId, UINT CloseId, bool GeneratedToolbar = false, UINT ContextId = 0> class Session final {
    static_assert(CloseId && CloseId <= UINT_MAX - 2 && (ToolbarId < CloseId || ToolbarId - CloseId >= 3),
                  "Reserved Ribbon commands");
    static_assert(!ContextId || (ContextId != ToolbarId && (ContextId < CloseId || ContextId - CloseId >= 3)),
                  "Reserved help command");
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    struct Application final
        : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IUIApplication,
                                       IUICommandHandler> {
        Ptr<IUIApplication> original;
        MaximizedTitle title;
        HWND window{};
        bool attached{};
        static bool Reserved(UINT id) {
            return (id >= CloseId && id - CloseId < 3) || (ContextId && id == ContextId);
        }
        HRESULT STDMETHODCALLTYPE OnViewChanged(UINT id, UI_VIEWTYPE type, IUnknown *view, UI_VIEWVERB verb,
                                                INT reason) override {
            auto host = original;
            if (!host)
                return E_UNEXPECTED;
            const auto hr = host->OnViewChanged(id, type, view, verb, reason);
            if (id == 0 && type == UI_VIEWTYPE_RIBBON && attached)
                title.ViewChanged(verb);
            return hr;
        }
        HRESULT STDMETHODCALLTYPE OnCreateUICommand(UINT id, UI_COMMANDTYPE type,
                                                    IUICommandHandler **handler) override {
            if (!handler)
                return E_POINTER;
            *handler = nullptr;
            if (!original)
                return E_UNEXPECTED;
            // A synthesized toolbar has no application handler. Do not send
            // an unknown command ID to a host with a closed command table.
            if (GeneratedToolbar && id == ToolbarId)
                return QueryInterface(IID_PPV_ARGS(handler));
            if (!Reserved(id))
                return original->OnCreateUICommand(id, type, handler);
            if (type != UI_COMMANDTYPE_ACTION)
                return E_INVALIDARG;
            return QueryInterface(IID_PPV_ARGS(handler));
        }
        HRESULT STDMETHODCALLTYPE OnDestroyUICommand(UINT id, UI_COMMANDTYPE type,
                                                     IUICommandHandler *handler) override {
            if (Reserved(id) || (GeneratedToolbar && id == ToolbarId))
                return S_OK;
            return original ? original->OnDestroyUICommand(id, type, handler) : E_UNEXPECTED;
        }
        HRESULT STDMETHODCALLTYPE Execute(UINT id, UI_EXECUTIONVERB verb, const PROPERTYKEY *, const PROPVARIANT *,
                                          IUISimplePropertySet *) override {
            // SC_CLOSE can synchronously destroy the host and its owning session.
            Ptr<IUICommandHandler> keepAlive(this);
            return attached && Reserved(id) ? title.Execute(id, verb) : S_FALSE;
        }
        HRESULT STDMETHODCALLTYPE UpdateProperty(UINT id, REFPROPERTYKEY key, const PROPVARIANT *,
                                                 PROPVARIANT *out) override {
            if (!out)
                return E_POINTER;
            if (!Reserved(id) || !window)
                return E_NOTIMPL;
            return title.CommandImage(window, id == ContextId ? 3 : id - CloseId, key, out);
        }
    };
    Ptr<Application> app;
    Ptr<IUIFramework> frame;
    bool changing{};
    struct Guard {
        bool &flag;
        explicit Guard(bool &f) : flag(f) {
            flag = true;
        }
        ~Guard() {
            flag = false;
        }
    };
    HRESULT Release(bool initialized) {
        app->attached = false;
        app->title.Detach();
        const auto result = initialized ? frame->Destroy() : S_OK;
        app->window = nullptr;
        app->original.Reset();
        app.Reset();
        frame.Reset();
        return result;
    }
    HRESULT Settings(IStream *stream, bool save) {
        if (changing || !app || !stream)
            return E_INVALIDARG;
        Guard guard(changing);
        if (app->attached)
            return app->title.Settings(stream, save);
        Ptr<IUIRibbon> view;
        auto hr = frame->GetView(0, IID_PPV_ARGS(&view));
        if (FAILED(hr))
            return hr;
        return save ? view->SaveSettingsToStream(stream) : view->LoadSettingsFromStream(stream);
    }

  public:
    static constexpr UINT ToolsId = ToolbarId;
    Session() = default;
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;
    ~Session() {
        Destroy();
    }

    // A successfully loaded native Ribbon is usable even if it cannot
    // currently host lights. In that case Active() is false.
    HRESULT Load(HWND h, IUIApplication *host, HINSTANCE instance, LPCWSTR resource = L"APPLICATION_RIBBON") {
        if (changing || frame)
            return E_UNEXPECTED;
        if (!host || !instance || !resource || !h || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId())
            return E_INVALIDARG;
        const auto ex = GetWindowLongW(h, GWL_EXSTYLE);
        const bool palette = (ex & WS_EX_TOOLWINDOW) != 0;
        if (palette) {
            const DWORD style = GetWindowLongW(h, GWL_STYLE);
            if ((style & (WS_CHILD | WS_VISIBLE | WS_CAPTION | WS_SYSMENU)) != (WS_CAPTION | WS_SYSMENU) ||
                (ex & WS_EX_LAYOUTRTL))
                return E_INVALIDARG;
        }
        Guard guard(changing);
        auto hr = CoCreateInstance(CLSID_UIRibbonFramework, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&frame));
        if (FAILED(hr))
            return hr;
        app = Microsoft::WRL::Make<Application>();
        if (!app) {
            frame.Reset();
            return E_OUTOFMEMORY;
        }
        app->window = h;
        app->original = host;
        // The SDK rejects a tool window at Initialize. Restoring the flag
        // before LoadUI builds an offscreen toolbar. Only borrow this bit
        // while the original window is hidden, through the first layout.
        if (palette) {
            SetWindowLongW(h, GWL_EXSTYLE, ex & ~WS_EX_TOOLWINDOW);
            if (!IsWindow(h) || (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
                Release(false);
                return E_FAIL;
            }
        }
        hr = frame->Initialize(h, app.Get());
        const bool initialized = SUCCEEDED(hr);
        if (initialized)
            hr = frame->LoadUI(instance, resource);
        if (SUCCEEDED(hr))
            hr = frame->FlushPendingInvalidations();
        if (SUCCEEDED(hr))
            app->attached = app->title.Attach(h, frame.Get(), ToolbarId, CloseId, ContextId, palette);
        if (palette) {
            // Keep any unrelated extended styles set by the host during LoadUI.
            if (GetWindowThreadProcessId(h, nullptr) == GetCurrentThreadId())
                SetWindowLongW(h, GWL_EXSTYLE, GetWindowLongW(h, GWL_EXSTYLE) | WS_EX_TOOLWINDOW);
            if (!(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
                hr = E_FAIL;
        }
        if (FAILED(hr))
            Release(initialized);
        return hr;
    }
    IUIFramework *Get() const {
        return frame.Get();
    }
    bool Active() const {
        return app && app->attached && app->title.Active();
    }
    bool Refresh() {
        if (changing || !app || !app->attached)
            return false;
        Guard guard(changing);
        return app->title.Refresh();
    }
    HRESULT SaveSettings(IStream *stream) {
        return Settings(stream, true);
    }
    HRESULT LoadSettings(IStream *stream) {
        return Settings(stream, false);
    }
    HRESULT Destroy() {
        if (changing)
            return E_UNEXPECTED;
        if (!app)
            return S_FALSE;
        Guard guard(changing);
        return Release(true);
    }
};
} // namespace styler::windows_ribbon
