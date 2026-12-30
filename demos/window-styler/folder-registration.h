#pragma once
#include <windows.h>
#include <ole2.h>
#include <exdisp.h>
#include <exdispid.h>
#include <ocidl.h>
#include <wrl/client.h>
#include <new>

namespace styler {
// The shell publishes folder registrations even for separate processes.
// Defer all lookup and layout work until the COM callback has returned.
class FolderRegistration final {
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    struct Sink final : IDispatch {
        LONG refs{1};
        HWND receiver{};
        UINT message{}, generation{};
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
            if (!out) return E_POINTER;
            *out = nullptr;
            if (iid != __uuidof(IUnknown) && iid != __uuidof(IDispatch) && iid != __uuidof(DShellWindowsEvents))
                return E_NOINTERFACE;
            *out = static_cast<IDispatch *>(this);
            AddRef();
            return S_OK;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
        ULONG STDMETHODCALLTYPE Release() override {
            const auto count = InterlockedDecrement(&refs);
            if (!count) delete this;
            return count;
        }
        HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT *count) override {
            if (!count) return E_POINTER;
            *count = 0;
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo **) override { return E_NOTIMPL; }
        HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *) override {
            return DISP_E_UNKNOWNNAME;
        }
        HRESULT STDMETHODCALLTYPE Invoke(DISPID id, REFIID, LCID, WORD, DISPPARAMS *args, VARIANT *,
                                          EXCEPINFO *, UINT *) override {
            if (receiver && id == DISPID_WINDOWREGISTERED && args && args->cArgs == 1 && args->rgvarg &&
                args->rgvarg->vt == VT_I4)
                PostMessageW(receiver, message, generation, 0);
            return S_OK;
        }
    };
    Ptr<IConnectionPoint> events;
    Ptr<Sink> sink;
    DWORD token{};
  public:
    FolderRegistration() = default;
    FolderRegistration(const FolderRegistration &) = delete;
    ~FolderRegistration() { Stop(); }
    void Stop() {
        if (sink) sink->receiver = nullptr;
        const auto cookie = token;
        token = 0;
        auto connection = events;
        events.Reset();
        sink.Reset();
        if (connection && cookie) connection->Unadvise(cookie);
    }
    HRESULT Start(HWND receiver, UINT message, UINT generation) {
        if (token) return S_FALSE;
        Ptr<IShellWindows> service;
        auto hr = CoCreateInstance(__uuidof(ShellWindows), nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&service));
        if (FAILED(hr)) return hr;
        Ptr<IConnectionPointContainer> source;
        if (FAILED(hr = service.As(&source))) return hr;
        Ptr<IConnectionPoint> point;
        if (FAILED(hr = source->FindConnectionPoint(__uuidof(DShellWindowsEvents), &point))) return hr;
        Ptr<Sink> target;
        target.Attach(new(std::nothrow) Sink());
        if (!target) return E_OUTOFMEMORY;
        target->receiver = receiver;
        target->message = message;
        target->generation = generation;
        DWORD cookie{};
        if (FAILED(hr = point->Advise(target.Get(), &cookie))) return hr;
        events = point;
        sink = target;
        token = cookie;
        return S_OK;
    }
    bool Active() const { return token != 0; }
};
}
