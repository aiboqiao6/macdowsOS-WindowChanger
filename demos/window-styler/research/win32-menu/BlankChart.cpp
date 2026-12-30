#include <windows.h>
#include <ole2.h>
#include <cstdio>
#include <cwchar>

struct ChartSite final : IOleClientSite {
    ULONG references{1};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **result) override {
        *result = nullptr;
        if (id != IID_IUnknown && id != IID_IOleClientSite) return E_NOINTERFACE;
        *result = this;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
    ULONG STDMETHODCALLTYPE Release() override { return --references; }
    HRESULT STDMETHODCALLTYPE SaveObject() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetMoniker(DWORD, DWORD, IMoniker **m) override { *m = nullptr; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetContainer(IOleContainer **c) override { *c = nullptr; return E_NOINTERFACE; }
    HRESULT STDMETHODCALLTYPE ShowObject() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnShowWindow(BOOL) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE RequestNewObjectLayout() override { return E_NOTIMPL; }
};

int wmain() {
    wchar_t name[256]{};
    DWORD needed{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, name, sizeof(name), &needed)
        || wcsstr(name, L"WindowChanger-StartupTest-Capture-") != name || FAILED(OleInitialize(nullptr))) return 2;
    ChartSite site;
    CLSID cls{0x00020803,0,0,{0xc0,0,0,0,0,0,0,0x46}};
    ILockBytes *bytes{};
    IStorage *storage{};
    IOleObject *chart{};
    HWND host = CreateWindowExW(0,L"STATIC",L"Blank chart host",WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    RECT bounds{};
    if (!host || !GetClientRect(host, &bounds)) { OleUninitialize(); return 3; }
    // The Open verb uses a separate editor. No document is loaded or saved.
    HRESULT hr = CreateILockBytesOnHGlobal(nullptr, TRUE, &bytes);
    if (SUCCEEDED(hr)) hr = StgCreateDocfileOnILockBytes(bytes, STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE,
                                                      0, &storage);
    if (SUCCEEDED(hr)) hr = OleCreate(cls, IID_IOleObject, OLERENDER_NONE, nullptr, &site, storage,
                                     reinterpret_cast<void **>(&chart));
    printf("create=%08lx\n",hr);
    fflush(stdout);
    if (SUCCEEDED(hr)) {
        chart->SetHostNames(L"Test", L"Blank");
        OleSetContainedObject(chart, TRUE);
        hr = chart->DoVerb(1,nullptr,&site,0,host,&bounds);
        printf("open=%08lx\n",hr);
        fflush(stdout);
        MSG msg{};
        const auto deadline = GetTickCount64() + 16000;
        while (SUCCEEDED(hr) && GetTickCount64()<deadline && IsWindow(host)) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 500, QS_ALLINPUT);
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        const auto closed = chart->Close(OLECLOSE_NOSAVE);
        if (SUCCEEDED(hr)) hr = closed;
        printf("close=%08lx\n",closed);
        chart->SetClientSite(nullptr);
        chart->Release();
    }
    if (storage) storage->Release();
    if (bytes) bytes->Release();
    if (IsWindow(host)) DestroyWindow(host);
    OleUninitialize();
    return FAILED(hr);
}
