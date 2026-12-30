// An isolated, local ActiveX site. No file arguments, player automation,
// media URL, skin installation or remote player session.
#include <atlbase.h>
#include <atlcom.h>
#include <atlhost.h>
#include <atlctl.h>
#include <wmp.h>
#include <oleacc.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include "../../startup-hook.h"
#include "../../wms-subview-title.h"

namespace fs = std::filesystem;
#ifdef WMS_PLAYLIST_FIXTURE
#include "playlist-part.inc"
#endif
#ifdef WMS_MAPPED_FIXTURE
#include "mapped-resources.inc"
static bool mainView{};
#ifdef WMS_COMPLETE_FIXTURE
static bool playlistView{}, testRestoredClose{};
#endif
#endif
struct Module : ATL::CAtlExeModuleT<Module> {} module;
static unsigned serviceRequests{}, layoutRequests{}, loaded{};

struct ATL_NO_VTABLE Site : CComObjectRootEx<CComSingleThreadModel>,
                             IServiceProvider, IWMPRemoteMediaServices, IDispatch {
    CComBSTR path;
    CComPtr<IDispatch> part, group, button, closeAction;
#ifdef WMS_MAPPED_FIXTURE
    CComPtr<IDispatch> minButton, minAction;
    unsigned minimizes{};
#endif
#ifdef WMS_COMPLETE_FIXTURE
    bool mainView{}, playlistView{}, requestedPlaylist{};
    CComPtr<IDispatch> volume;
    macdows::WmsOwnedRequest eq{L"vwEQ"}, playlist{L"vwPL"};
    macdows::WmsOwnedRequest::Ticket eqTicket, playlistTicket;
    unsigned views{}, toggles{}, opened{};
#endif
    unsigned saves{}, closes{}, invalid{}, business{};
    HWND subwindow{};
#ifdef WMS_PLAYLIST_FIXTURE
    unsigned calls{}, errors{}, prepared{}, readback{};
#endif
    BEGIN_COM_MAP(Site)
        COM_INTERFACE_ENTRY(IServiceProvider)
        COM_INTERFACE_ENTRY(IDispatch)
        COM_INTERFACE_ENTRY(IWMPRemoteMediaServices)
    END_COM_MAP()
    STDMETHOD(QueryService)(REFGUID service, REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != __uuidof(IWMPRemoteMediaServices) || service != __uuidof(WMPRemoteMediaServices))
            return E_NOINTERFACE;
        std::cout << "service-id=" << std::hex << service.Data1 << std::dec << std::endl;
        return static_cast<IServiceProvider *>(this)->QueryInterface(iid, out);
    }
    STDMETHOD(GetServiceType)(BSTR *out) override {
        ++serviceRequests;
        return CComBSTR(L"Local").CopyTo(out);
    }
    STDMETHOD(GetApplicationName)(BSTR *out) override {
        if (out) *out = nullptr;
        return E_NOTIMPL;
    }
    STDMETHOD(GetScriptableObject)(BSTR *name, IDispatch **object) override {
        if (!name || !object) return E_POINTER;
        std::cout << "local-script-site" << std::endl;
        *object = nullptr;
        if (FAILED(CComBSTR(L"observer").CopyTo(name))) return E_OUTOFMEMORY;
        return static_cast<IServiceProvider *>(this)->QueryInterface(IID_IDispatch, reinterpret_cast<void **>(object));
    }
    STDMETHOD(GetTypeInfoCount)(UINT *out) override { if (!out) return E_POINTER; *out = 0; return S_OK; }
    STDMETHOD(GetTypeInfo)(UINT, LCID, ITypeInfo **) override { return E_NOTIMPL; }
    STDMETHOD(GetIDsOfNames)(REFIID, LPOLESTR *names, UINT count, LCID, DISPID *ids) override {
        if (count != 1 || !names || !ids) return DISP_E_UNKNOWNNAME;
        if (!wcscmp(names[0], L"loaded")) ids[0] = 1;
        else if (!wcscmp(names[0], L"save")) ids[0] = 2;
        else if (!wcscmp(names[0], L"close")) ids[0] = 3;
        else if (!wcscmp(names[0], L"business")) ids[0] = 4;
#ifdef WMS_COMPLETE_FIXTURE
        else if (!wcscmp(names[0], L"watch")) ids[0] = 7;
        else if (!wcscmp(names[0], L"toggled")) ids[0] = 8;
        else if (!wcscmp(names[0], L"closed")) ids[0] = 9;
        else if (!wcscmp(names[0], L"viewChanged")) ids[0] = 10;
#endif
#ifdef WMS_MAPPED_FIXTURE
        else if (!wcscmp(names[0], L"minimize")) ids[0] = 6;
#endif
#ifdef WMS_PLAYLIST_FIXTURE
        else if (!wcscmp(names[0], L"step")) ids[0] = 5;
#endif
        else return DISP_E_UNKNOWNNAME;
        return S_OK;
    }
    STDMETHOD(Invoke)(DISPID id, REFIID, LCID, WORD flags, DISPPARAMS *args,
                      VARIANT *result, EXCEPINFO *, UINT *) override {
        if (!(flags & DISPATCH_METHOD) || !args) return DISP_E_MEMBERNOTFOUND;
#ifdef WMS_PLAYLIST_FIXTURE
        if (id == 5 && args->cArgs == 1) {
            CComVariant label(args->rgvarg[0]);
            if (FAILED(label.ChangeType(VT_I4))) return DISP_E_TYPEMISMATCH;
            const auto step = label.lVal;
            calls += step == 1;
            prepared += step == 3;
            readback += step == 5;
            errors += step < 0 || step > 6;
            std::cout << "playlist-step=" << step << " calls=" << calls << std::endl;
            return S_OK;
        }
#endif
#ifdef WMS_COMPLETE_FIXTURE
        if (id == 10 && mainView && args->cArgs == 3) {
            if (!args->rgvarg) return E_POINTER;
            auto &state=args->rgvarg[1], &key=args->rgvarg[2];
            const auto isList=key.vt==VT_BSTR && key.bstrVal && !wcscmp(key.bstrVal,L"vwPL");
            auto &slot=isList?playlist:eq;
            auto &ticket=isList?playlistTicket:eqTicket;
            const auto hr=slot.receive(*args,ticket);
            if (FAILED(hr)) return hr;
            ++toggles;
            requestedPlaylist=isList;
            if (slot.opening(ticket)) ++opened;
            std::wcout<<L"view request="<<key.bstrVal<<L" saved="<<state.bstrVal<<std::endl;
            return S_OK;
        }
        if (id == 9 && args->cArgs == 1) {
            auto &key = args->rgvarg[0];
            if (!subwindow || key.vt != VT_BSTR || !key.bstrVal ||
                wcscmp(key.bstrVal, playlistView ? L"vwPL" : L"vwEQ")) return DISP_E_TYPEMISMATCH;
            invalid += saves != closes + 1;
            ++closes;
            if (!PostMessageW(subwindow, WM_CLOSE, 0, 0)) ++invalid;
            return S_OK;
        }
        if (mainView && id == 1 && args->cArgs==4) {
            ++views;
            std::cout<<"secondary view loaded="<<views<<std::endl;
            return S_OK;
        }
        if (id == 8 && args->cArgs==2) {
            auto &v=args->rgvarg[0], &key=args->rgvarg[1];
            if (key.vt!=VT_BSTR || v.vt!=VT_BSTR) return DISP_E_TYPEMISMATCH;
            if (!mainView && (!key.bstrVal || wcscmp(key.bstrVal, playlistView ? L"vwPL" : L"vwEQ") ||
                !v.bstrVal || wcscmp(v.bstrVal, L"false"))) ++invalid;
            ++toggles;
            if (!wcscmp(v.bstrVal,L"true")) ++opened;
            std::wcout<<L"original action="<<key.bstrVal<<L" saved="<<v.bstrVal<<std::endl;
            return S_OK;
        }
        if (id == 7 && args->cArgs==1 && args->rgvarg[0].vt==VT_DISPATCH) {
            volume = args->rgvarg[0].pdispVal;
            return S_OK;
        }
#endif
        if (id == 4 && !args->cArgs) {
            ++business;
            return S_OK;
        }
        if (id == 2 && !args->cArgs) {
            invalid += saves != closes;
            ++saves;
            return S_OK;
        }
        if (id == 3 && !args->cArgs) {
#ifdef WMS_MAPPED_FIXTURE
            if (mainView) invalid += saves != 0;
            else
#endif
            invalid += saves != closes + 1;
            ++closes;
            if (subwindow && !PostMessageW(subwindow, WM_CLOSE, 0, 0)) ++invalid;
            return S_OK;
        }
        unsigned n = 4;
#ifdef WMS_MAPPED_FIXTURE
        if (id == 6 && !args->cArgs) { ++minimizes; return S_OK; }
        if (mainView) n = 6;
#endif
        if (id != 1 || args->cArgs != n) return DISP_E_BADPARAMCOUNT;
        for (unsigned i = 0; i < n; ++i)
            if (args->rgvarg[i].vt != VT_DISPATCH || !args->rgvarg[i].pdispVal) return DISP_E_TYPEMISMATCH;
        part = args->rgvarg[n-1].pdispVal;
        group = args->rgvarg[n-2].pdispVal;
        button = args->rgvarg[n-3].pdispVal;
        closeAction = args->rgvarg[n-4].pdispVal;
#ifdef WMS_MAPPED_FIXTURE
        if (mainView) {
            minButton = args->rgvarg[1].pdispVal;
            minAction = args->rgvarg[0].pdispVal;
        }
#endif
        if (result) VariantInit(result);
        ++loaded;
        std::cout << "view-loaded" << std::endl;
        return S_OK;
    }
    STDMETHOD(GetCustomUIMode)(BSTR *out) override {
        ++layoutRequests;
        return path.CopyTo(out);
    }
};

static void pump(unsigned interval = 400) {
    const auto stop = GetTickCount64() + interval;
    for (;;) {
        const auto now = GetTickCount64();
        if (now >= stop) break;
        MsgWaitForMultipleObjectsEx(0, nullptr, DWORD(stop-now), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT || GetTickCount64() >= stop) return;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}

// Read only the synthetic control's own surface. Count marker colors,
// without coordinates, screenshots or access to other desktop windows.
static int markers(HWND view, const char *phase, IViewObject *control, POINT *target = nullptr, POINT *other = nullptr) {
    RECT r{};
    if (!GetClientRect(view, &r) || r.right <= 0 || r.bottom <= 0) return -1;
    BITMAPINFO fmt{};
    fmt.bmiHeader = {sizeof(BITMAPINFOHEADER), r.right, -r.bottom, 1, 32, BI_RGB};
    void *bits{};
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bmp = CreateDIBSection(dc, &fmt, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp) { DeleteDC(dc); return -1; }
    auto saved = SelectObject(dc, bmp);
    const auto count = size_t(r.right) * r.bottom;
    ZeroMemory(bits, count * sizeof(DWORD));
    RECTL bounds{0, 0, r.right, r.bottom};
    HRESULT hr{};
    if (control) hr = control->Draw(DVASPECT_CONTENT, -1, nullptr, nullptr, nullptr, dc, &bounds, nullptr, nullptr, 0);
    else hr = PrintWindow(view, dc, PW_CLIENTONLY | PW_RENDERFULLCONTENT) ? S_OK : E_FAIL;
    std::cout << "draw=" << std::hex << static_cast<unsigned>(hr) << std::dec << " ";
    GdiFlush();
    int body{}, key{}, nonzero{}, red{}, preserved{};
    for (size_t i = 0; i < count; ++i) {
        const auto rgb = static_cast<DWORD *>(bits)[i] & 0xffffff;
        nonzero += rgb != 0;
        red += rgb == 0xff5f57;
        body += rgb == 0x136c83;
        if (rgb == 0x4352bc) {
            if (other) { other->x += LONG(i % r.right); other->y += LONG(i / r.right); }
            ++preserved;
        }
#ifdef WMS_PLAYLIST_FIXTURE
        // Only the playlist artwork, a flat test body and a solid business
        // button can be drawn in this local view. Include all artwork shades.
        if (control && rgb && rgb != 0x136c83 && rgb != 0x4352bc) {
#else
        if (rgb == 0xec6839) {
#endif
            if (target) { target->x += LONG(i % r.right); target->y += LONG(i / r.right); }
            ++key;
        }
    }
    SelectObject(dc, saved);
    DeleteObject(bmp);
    DeleteDC(dc);
    std::cout << phase << " pixels=" << count << " nonzero=" << nonzero << " body=" << body << " child=" << key << " business=" << preserved << " lamp=" << red << std::endl;
    if (!control) return SUCCEEDED(hr) && red > 0 ? 3 : -1;
    if (key && target) { target->x /= key; target->y /= key; }
    if (FAILED(hr)) return -1;
    if (preserved && other) { other->x /= preserved; other->y /= preserved; }
#ifdef WMS_PLAYLIST_FIXTURE
    if (key && (key < 180 || key > 240)) return -1;
#endif
    if (body + key + preserved == count && preserved == 1024) return key > 30 ? 1 : key == 0 ? 2 : -1;
    return nonzero ? -1 : 0;
}

#define CHECK(call) do { const HRESULT result=(call); if (FAILED(result)) { \
    std::cout << #call << " failed=" << std::hex << static_cast<unsigned>(result) << std::endl; return 3; } } while(false)

static LRESULT CALLBACK route(HWND w, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    if (message == WM_COMMAND && reinterpret_cast<macdows::WmsSubviewTitle *>(data)->handle(wp, lp)) return 0;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(w, route, id);
    return DefSubclassProc(w, message, wp, lp);
}

// Ask the toolbar for its native nonclient hit, then use the actual frame
// procedure to enter the move loop. End that loop from this fixture's queue.
// No pointer movement, SendInput, desktop switch or input outside this thread.
struct DragProbe {
    HWND frame{};
    int calls{}, moves{}, entered{}, left{};
    LPARAM seen{};
    static LRESULT CALLBACK trace(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
        auto &self = *reinterpret_cast<DragProbe *>(data);
        if (msg == WM_SYSCOMMAND && (wp & 0xfff0) == SC_MOVE) {
            ++self.calls;
            if (wp == (SC_MOVE | HTCAPTION)) ++self.moves;
            self.seen = lp;
        }
        if (msg == WM_ENTERSIZEMOVE) {
            ++self.entered;
            PostMessageW(w, WM_LBUTTONUP, 0, 0);
        }
        if (msg == WM_EXITSIZEMOVE) ++self.left;
        return DefSubclassProc(w, msg, wp, lp);
    }
    explicit DragProbe(HWND root) {
        if (SetWindowSubclass(root, trace, 1, DWORD_PTR(this))) frame = root;
    }
    ~DragProbe() { if (frame) RemoveWindowSubclass(frame, trace, 1); }
    bool check(HWND toolbar, const char *phase) {
        RECT key{}, client{};
        if (!frame || !SendMessageW(toolbar, TB_GETITEMRECT, 0, LPARAM(&key)) ||
            !GetClientRect(toolbar, &client) || client.right <= key.right) return false;
        POINT blank{(client.right + key.right) / 2, (key.top + key.bottom) / 2};
        POINT lamp{(key.left + key.right) / 2, blank.y};
        if (!ClientToScreen(toolbar, &blank) || !ClientToScreen(toolbar, &lamp)) return false;
        const auto empty = MAKELPARAM(blank.x, blank.y), red = MAKELPARAM(lamp.x, lamp.y);
        const auto clientHit = SendMessageW(toolbar, WM_NCHITTEST, 0, red);
        const auto hit = SendMessageW(toolbar, WM_NCHITTEST, 0, empty);
        // A stale caption message sent over the red key must not initiate
        // a move, even if it carries the former hit result.
        SendMessageW(toolbar, WM_NCLBUTTONDOWN, HTCAPTION, red);
        if (calls) return false;
        // SendMessage alone does not establish the queue's pressed-key
        // state. Keep the change inside this private test thread.
        SetActiveWindow(frame);
        BYTE saved[256]{}, held[256]{};
        if (!GetKeyboardState(saved)) return false;
        CopyMemory(held, saved, sizeof(held));
        held[VK_LBUTTON] |= 0x80;
        if (!SetKeyboardState(held)) return false;
        if (hit == HTCAPTION) SendMessageW(toolbar, WM_NCLBUTTONDOWN, hit, empty);
        if (!SetKeyboardState(saved)) return false;
        std::cout << "drag=" << phase << " key=" << clientHit << " empty=" << hit
                  << " sent=" << calls << " unchanged=" << (seen == empty) << " moves=" << moves
                  << " entered=" << entered << " returned=" << left << " free=" << !GetCapture() << std::endl;
        return clientHit == HTCLIENT && hit == HTCAPTION && seen == empty &&
               calls == 1 && moves == 1 && entered == 1 && left == 1 && !GetCapture();
    }
};

struct PaintCount {
    HWND window;
    unsigned paints{}, enableWrites{};
    static LRESULT CALLBACK capture(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
        if (msg == WM_PAINT && IsWindowVisible(w)) ++reinterpret_cast<PaintCount *>(data)->paints;
        if (msg == TB_ENABLEBUTTON) ++reinterpret_cast<PaintCount *>(data)->enableWrites;
        if (msg == WM_NCDESTROY) RemoveWindowSubclass(w, capture, id);
        return DefSubclassProc(w, msg, wp, lp);
    }
    explicit PaintCount(HWND w) : window(w) {
        if (!SetWindowSubclass(w, capture, 1, DWORD_PTR(this))) window = nullptr;
    }
    ~PaintCount() { if (window) RemoveWindowSubclass(window, capture, 1); }
};
static ULONGLONG cpu() {
    FILETIME start{}, end{}, kernel{}, user{};
    if (!GetThreadTimes(GetCurrentThread(), &start, &end, &kernel, &user)) return ~0ULL;
    return (ULONGLONG(kernel.dwHighDateTime) << 32) + kernel.dwLowDateTime +
           (ULONGLONG(user.dwHighDateTime) << 32) + user.dwLowDateTime;
}

struct Access {
    unsigned nodes{}, named{}, usable{}, failed{};
    CComPtr<IAccessible> savedObject;
    CComVariant savedId;
    void scan(IAccessible *object, const CComVariant &id, LPCWSTR label, int depth) {
        if (++nodes > 64 || depth > 8) { ++failed; return; }
        CComBSTR name;
        if (SUCCEEDED(object->get_accName(id, &name)) && name && !wcscmp(name, label)) {
            ++named;
            savedObject = object;
            savedId = id;
            CComVariant state;
            if (FAILED(object->get_accState(id, &state)) || state.vt != VT_I4) ++failed;
            else if (!(state.lVal & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE | STATE_SYSTEM_OFFSCREEN)))
                ++usable;
        }
        if (id.lVal != CHILDID_SELF) return;
        long n{};
        if (FAILED(object->get_accChildCount(&n)) || n < 0 || n > 64) { ++failed; return; }
        for (long i=0; i<n; ++i) {
            CComVariant child;
            long got{};
            if (FAILED(AccessibleChildren(object, i, 1, &child, &got)) || !got) { ++failed; continue; }
            if (child.vt == VT_I4 && child.lVal) scan(object, child, label, depth + 1);
            else if (child.vt == VT_DISPATCH) {
                CComQIPtr<IAccessible> item(child.pdispVal);
                if (item) scan(item, CComVariant(0L), label, depth + 1);
                else ++failed;
            } else ++failed;
        }
    }
    Access(IDispatch *control, LPCWSTR label, const char *phase) {
        CComQIPtr<IAccessible> object(control);
        if (object) scan(object, CComVariant(0L), label, 0);
        else ++failed;
        std::cout << phase << " direct-access=" << nodes << " named=" << named
                  << " usable=" << usable << " failed=" << failed << std::endl;
    }
    Access(HWND window, LPCWSTR label, const char *phase) {
        CComPtr<IAccessible> object;
        if (SUCCEEDED(AccessibleObjectFromWindow(window, OBJID_CLIENT, IID_PPV_ARGS(&object))) && object)
            scan(object, CComVariant(0L), label, 0);
        else ++failed;
        std::cout << phase << " accessible=" << nodes << " named=" << named
                  << " usable=" << usable << " failed=" << failed << std::endl;
    }
};

#ifdef WMS_MAPPED_FIXTURE
#include "mapped-check.h"
#ifdef WMS_COMPLETE_FIXTURE
static int check(HWND, const fs::path &, bool, bool, bool);
#ifdef WMS_INLINE_FIXTURE
#include "inline-check.h"
#else
#include "complete-check.h"
#endif
#endif
#endif

#ifndef WMS_MAPPED_FIXTURE
#include "owned-check.h"
#endif
static int check(HWND root, const fs::path &skin, bool mirror, bool rebuild, bool owned) {
#ifdef WMS_COMPLETE_FIXTURE
    const bool mainView=skin.filename()==L"vwPlayer.wms";
    const bool playlistView=skin.filename()==L"vwPL.wms";
#endif
    INITCOMMONCONTROLSEX init{sizeof(init), ICC_COOL_CLASSES | ICC_BAR_CLASSES};
    if (!InitCommonControlsEx(&init)) return 2;
    auto bands = CreateWindowExW(0, REBARCLASSNAMEW, nullptr, WS_VISIBLE | WS_CHILD |
            WS_CLIPCHILDREN | RBS_VARHEIGHT | RBS_AUTOSIZE | CCS_NODIVIDER,
            0, 0, 0, 0, root, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!bands) return 2;
    CAxWindow view;
    RECT rc{};
    if (!view.Create(bands, rc, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN)) return 2;
    REBARBANDINFOW content{REBARBANDINFOW_V6_SIZE};
    content.fMask = RBBIM_STYLE | RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_ID;
    content.fStyle = RBBS_BREAK | RBBS_NOGRIPPER;
    content.hwndChild = view;
    content.wID = 1;
#ifdef WMS_MAPPED_FIXTURE
    content.cxMinChild = Sheet::width;
    content.cyMinChild = Sheet::height;
#ifdef WMS_COMPLETE_FIXTURE
    if (playlistView) content.cyMinChild = 260;
#endif
#else
    content.cxMinChild = 320;
    content.cyMinChild = 160;
#endif
    if (!SendMessageW(bands, RB_INSERTBANDW, 0, LPARAM(&content))) return 2;
    // Change the host direction after the original view is already present.
    // A later toolbar will inherit RTL, but the existing view keeps its layout.
    const auto nativeStyle = GetWindowLongW(view, GWL_EXSTYLE);
    const auto bandStyle = GetWindowLongW(bands, GWL_EXSTYLE);
    auto direction = [&](bool rtl) {
        SetWindowLongW(bands, GWL_EXSTYLE, bandStyle | (rtl ? WS_EX_LAYOUTRTL : 0));
        return bool(GetWindowLongW(bands, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) == rtl &&
               GetWindowLongW(view, GWL_EXSTYLE) == nativeStyle;
    };
    if (mirror && !direction(true)) return 2;
    CComPtr<IAxWinHostWindow> host;
    CHECK(view.QueryHost(&host));
    CComQIPtr<IObjectWithSite> owner(host);
    if (!owner) return 2;
    CComObject<Site> *site{};
    CHECK(CComObject<Site>::CreateInstance(&site));
    CComPtr<IServiceProvider> keep(site);
#ifdef WMS_COMPLETE_FIXTURE
    site->mainView=mainView;
    site->playlistView=playlistView;
#endif
    if (!skin.is_absolute() || skin.root_name().native().size() != 2 ||
        skin.root_name().native()[1] != L':' || GetDriveTypeW(skin.root_path().c_str()) != DRIVE_FIXED)
        return 2;
    const auto url = L"file://" + skin.native();
    site->path = url.c_str();
    CHECK(owner->SetSite(keep));
    CHECK(host->CreateControl(CComBSTR(L"{6BF52A52-394A-11d3-B153-00C04F79FAA6}"), view, nullptr));
    CComPtr<IWMPPlayer> player;
    CHECK(view.QueryControl(&player));
    CComQIPtr<IOleObject> object(player);
    CComPtr<IOleClientSite> client;
    if (!object) return 3;
    CHECK(object->GetClientSite(&client));
    CComQIPtr<IServiceProvider> services(client);
    if (!services) return 3;
    CComPtr<IWMPRemoteMediaServices> bound;
    std::cout << "validate-site" << std::endl;
    CHECK(services->QueryService(__uuidof(WMPRemoteMediaServices), IID_PPV_ARGS(&bound)));
    if (bound.p != static_cast<IWMPRemoteMediaServices *>(site)) return 3;
    std::cout << "site-confirmed" << std::endl;
    CComBSTR version;
    CHECK(player->get_versionInfo(&version));
    std::wcout << L"runtime=" << version.m_str << std::endl;
    CHECK(player->put_uiMode(CComBSTR(L"none")));
    pump();
    CComQIPtr<IViewObject> drawable(player);
    if (!drawable) return 3;
    const auto before = markers(view, "before", drawable);
    PaintCount viewPaints(view);
    const auto loadStart=loaded;
    const HRESULT applied = player->put_uiMode(CComBSTR(L"custom"));
    pump();
    CComBSTR mode;
    CHECK(player->get_uiMode(&mode));
    const bool custom = mode && !_wcsicmp(mode, L"custom");
    std::cout << "custom-result=" << std::hex << static_cast<unsigned>(applied) << std::dec
              << " custom-mode=" << custom << " local-requests=" << serviceRequests
              << " layout-requests=" << layoutRequests << std::endl;
    CComPtr<IWMPError> errors;
    long count{};
    if (SUCCEEDED(player->get_error(&errors)) && errors && SUCCEEDED(errors->get_errorCount(&count))) {
        std::cout << "errors=" << count << " load-count=" << loaded << std::endl;
        for (long i = 0; i < count; ++i) {
            CComPtr<IWMPErrorItem> item;
            long code{};
            if (SUCCEEDED(errors->get_item(i, &item)) && item && SUCCEEDED(item->get_errorCode(&code)))
                std::cout << "error=" << std::hex << code << std::dec << std::endl;
        }
    }
#ifdef WMS_MAPPED_FIXTURE
    const bool passed = loaded == loadStart + 1 && !count && site->part && site->group && site->button &&
#ifdef WMS_COMPLETE_FIXTURE
#ifdef WMS_INLINE_FIXTURE
        checkInline(root,view,site,drawable,skin.parent_path(),mainView,playlistView);
#else
        (mainView ? checkComplete(root, bands, view, site, player, drawable, skin.parent_path()) :
                    checkCompleteChild(root, bands, view, site, skin.parent_path(), playlistView));
#endif
    site->eq.reset();
    site->playlist.reset();
    site->volume.Release();
#else
        checkShared(root, bands, view, site, player, drawable, skin.parent_path(), mainView);
#endif
    site->minAction.Release();
    site->minButton.Release();
#else
    POINT original{}, other{};
    const auto after = markers(view, "custom", drawable, &original, &other);
    bool passed = false;
    if (owned && loaded == 1 && !count && after == 1) {
        passed = checkOwned(root, bands, view, site, drawable, original, other);
    } else if (!owned && loaded == 1 && !count && after == 1 && site->part && site->group && site->button) {
        ATL::CComDispatchDriver part(site->part), group(site->group), button(site->button);
        auto inspect = [](ATL::CComDispatchDriver &element, LPCOLESTR property) {
            CComVariant value;
            auto result = element.GetPropertyByName(property, &value);
            if (FAILED(result) || value.vt != VT_BOOL) return -1;
            return int(value.boolVal != VARIANT_FALSE);
        };
        auto status = [&] {
            std::cout << "part=" << inspect(part,L"visible") << "/" << inspect(part,L"enabled")
                      << " group=" << inspect(group,L"visible") << "/" << inspect(group,L"enabled")
                      << " button=" << inspect(button,L"enabled") << " saved=" << site->saves
                      << " closed=" << site->closes << " business-calls=" << site->business << " invalid=" << site->invalid << std::endl;
        };
        auto click = [&](POINT at) {
            // Test-only input on the original color-keyed control in our own fixture.
            const auto testPoint = MAKELPARAM(at.x, at.y);
            SendMessageW(view, WM_MOUSEMOVE, 0, testPoint);
            SendMessageW(view, WM_LBUTTONDOWN, MK_LBUTTON, testPoint);
            SendMessageW(view, WM_LBUTTONUP, 0, testPoint);
            pump(80);
            status();
        };
        auto leftEdge = [&](HWND toolbar) {
            RECT key{}, window{}, container{};
            if (!SendMessageW(toolbar, TB_GETITEMRECT, 0, LPARAM(&key)) ||
                !GetWindowRect(root, &window) || !GetWindowRect(bands, &container)) return false;
            MapWindowPoints(toolbar, nullptr, reinterpret_cast<POINT *>(&key), 2);
            POINT hit{key.left, (key.top + key.bottom)/2};
            ScreenToClient(toolbar, &hit);
            const auto at = SendMessageW(toolbar, TB_HITTEST, 0, LPARAM(&hit));
            std::cout << "mirror=" << bool(GetWindowLongW(bands,GWL_EXSTYLE)&WS_EX_LAYOUTRTL)
                      << " toolbar-rtl=" << bool(GetWindowLongW(toolbar,GWL_EXSTYLE)&WS_EX_LAYOUTRTL)
                      << " edge=" << key.left-window.left << " hit=" << at << std::endl;
            return key.left == window.left && key.top == container.top && at == 0 &&
                   GetWindowLongW(view, GWL_EXSTYLE) == nativeStyle;
        };
        macdows::WmsSubviewTitle title;
        if (!SetWindowSubclass(root, route, 1, DWORD_PTR(&title))) return 7;
        struct RouteLifetime {
            HWND window;
            ~RouteLifetime() { RemoveWindowSubclass(window, route, 1); }
        } guard{root};
        if (!viewPaints.window || IsWindowVisible(view) || viewPaints.paints ||
            !title.attach(bands, 17, L"Close", part, group, button, site->closeAction)) return 9;
        {
            PaintCount first(title.toolbar());
            if (!first.window || title.handle(17, LPARAM(title.toolbar())) || site->closes ||
                markers(view, "prepared", drawable) != 2) return 9;
            ShowWindow(root, SW_SHOWNOACTIVATE);
            pump(300);
            const bool ready = first.paints && viewPaints.paints && inspect(part,L"visible") == 0 &&
                               inspect(group,L"enabled") == 0 && inspect(button,L"enabled") == 0 &&
                               markers(view, "shown", drawable) == 2 && markers(first.window, "first-light", nullptr) == 3;
            std::cout << "startup-ready=" << ready << " view-paints=" << viewPaints.paints
                      << " title-paints=" << first.paints << std::endl;
            if (!ready || !leftEdge(first.window)) return 9;
            if (rebuild) {
                // Replace the entire control tree, not just the original flags.
                const auto initial = title.toolbar();
                if (!DragProbe(root).check(initial, "initial")) return 20;
                const UINT flags = SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;
                const auto baseStyle = GetWindowLongW(root, GWL_STYLE);
                auto frameStyle = [&](bool system, int height) {
                    const LONG next = system ? baseStyle | WS_CAPTION : baseStyle;
                    return SetWindowLongW(root, GWL_STYLE, next) &&
                           SetWindowPos(root, nullptr, 0, 0, 320, height, flags | SWP_FRAMECHANGED);
                };
                RECT originalKey{};
                if (!SendMessageW(initial, TB_GETITEMRECT, 0, LPARAM(&originalKey))) return 21;
                const auto heldKey = MAKELPARAM((originalKey.left + originalKey.right) / 2,
                                               (originalKey.top + originalKey.bottom) / 2);
                SendMessageW(initial, WM_LBUTTONDOWN, MK_LBUTTON, heldKey);
                if (GetCapture() != initial || !frameStyle(true, 260)) return 21;
                const auto releasedFrame = [&] {
                    return !title.toolbar() && !GetCapture() && SendMessageW(bands, RB_GETBANDCOUNT, 0, 0) == 1 &&
                           inspect(part, L"visible") == 1 && inspect(group, L"enabled") == 1 &&
                           inspect(button, L"enabled") == 1;
                };
                std::cout << "native-frame=" << releasedFrame() << " old-alive=" << IsWindow(initial) << std::endl;
                if (!releasedFrame() || IsWindow(initial) || title.handle(17, LPARAM(initial)) ||
                    !SetWindowPos(root, nullptr, 0, 0, 320, 160, flags) || !releasedFrame() ||
                    !frameStyle(false, 160) || !releasedFrame()) return 21;
                if (!SetWindowPos(root, nullptr, 0, 0, 320, 220, flags)) return 21;
                const auto previous = title.toolbar();
                if (!previous || previous == initial || !leftEdge(previous) ||
                    inspect(part, L"visible") != 0 || inspect(button, L"enabled") != 0) return 21;
                SendMessageW(previous, WM_LBUTTONUP, 0, heldKey);
                std::cout << "caption-return=1 short-suspended=1 stale=" << site->closes << std::endl;
                if (site->closes || site->saves || site->business) return 21;
                RECT r{};
                if (!SendMessageW(previous, TB_GETITEMRECT, 0, LPARAM(&r))) return 10;
                const auto point = MAKELPARAM((r.left+r.right)/2,(r.top+r.bottom)/2);
                SendMessageW(previous, WM_MOUSEMOVE, 0, point);
                SendMessageW(previous, WM_LBUTTONDOWN, MK_LBUTTON, point);
                const bool held = GetCapture() == previous;
                // Resize the owner only. There is no explicit refresh or detach
                // between the two sizes. No synthetic input in product code.
                if (!SetWindowPos(root, nullptr, 0, 0, 320, 200, flags) || GetCapture() ||
                    title.toolbar() != previous) return 19;
                SendMessageW(previous, WM_LBUTTONUP, 0, point);
                if (site->closes || site->saves) return 19;
                SendMessageW(previous, WM_LBUTTONDOWN, MK_LBUTTON, point);
                if (GetCapture() != previous || !SetWindowPos(root, nullptr, 0, 0, 320, 160, flags) ||
                    title.refresh()) return 19;
                const bool released = !IsWindow(previous) && !GetCapture() &&
                                      SendMessageW(bands, RB_GETBANDCOUNT,0,0) == 1;
                std::cout << "held=" << held << " released=" << released << std::endl;
                if (!held || !released || title.toolbar() || inspect(part, L"visible") != 1 ||
                    inspect(button, L"enabled") != 1 || inspect(group, L"enabled") != 1 ||
                    markers(view, "short-owner", drawable) != 1) return 19;
                if (!SetWindowPos(root, nullptr, 0, 0, 320, 220, flags)) return 19;
                const auto resumed = title.toolbar();
                if (!resumed || resumed == previous || !leftEdge(resumed) ||
                    title.handle(17, LPARAM(previous)) || inspect(part, L"visible") != 0 ||
                    inspect(button, L"enabled") != 0 || inspect(group, L"enabled") != 0 ||
                    markers(view, "resumed", drawable) != 2) return 19;
                SendMessageW(resumed, WM_LBUTTONUP, 0, point);
                std::cout << "resize-return=1 stale=" << site->closes << std::endl;
                if (site->closes || site->saves || site->business) return 19;
                SendMessageW(resumed, WM_LBUTTONDOWN, MK_LBUTTON, point);
                if (GetCapture() != resumed) return 19;
                if (!SetWindowPos(root, nullptr, 0, 0, 320, 160, flags) || GetCapture()) return 19;
                title.detach();
                if (!SetWindowPos(root, nullptr, 0, 0, 320, 220, flags) || IsWindow(resumed) ||
                    title.toolbar() || SendMessageW(bands, RB_GETBANDCOUNT, 0, 0) != 1) return 19;
                std::cout << "roomy-press-cancelled=1 short-detach=1" << std::endl;
                part.Release();
                group.Release();
                button.Release();
                site->part.Release();
                site->group.Release();
                site->button.Release();
                site->closeAction.Release();
                const auto start = viewPaints.paints;
                CHECK(player->put_uiMode(CComBSTR(L"none")));
                CHECK(player->put_uiMode(CComBSTR(L"custom")));
                std::cout << "sync-load=" << loaded << " intervening-paints=" << viewPaints.paints-start << std::endl;
                if (loaded != 2 || !site->part || !site->group || !site->button || !site->closeAction ||
                    viewPaints.paints != start || !direction(true)) return 10;
                part = site->part;
                group = site->group;
                button = site->button;
#ifdef WMS_PLAYLIST_FIXTURE
                // Use the resource's accessible label, never a guessed caption.
                CComVariant playlistLabel;
                const auto labelResult = button.GetPropertyByName(L"accName", &playlistLabel);
                wchar_t localized[128]{};
                const auto localeCount = LoadStringW(GetModuleHandleW(L"wmp.dll"), 1812, localized, 128);
                const auto name = playlistLabel.vt == VT_BSTR && SysStringLen(playlistLabel.bstrVal)
                        ? playlistLabel.bstrVal : localized;
                std::cout << "label-result=" << std::hex << unsigned(labelResult) << std::dec
                          << " property-type=" << playlistLabel.vt << " localized-size=" << localeCount
                          << " label-size=" << wcslen(name) << std::endl;
                if (!name[0]) return 16;
                Access cachedResource(player.p, name, "resource-before");
                if (cachedResource.named != 1 || cachedResource.failed || !cachedResource.savedObject) return 16;
#endif
                if (!title.attach(bands, 17, L"Close", part, group, button, site->closeAction)) return 10;
                const auto current = title.toolbar();
                PaintCount next(current);
                if (!next.window || current == previous || title.handle(17, LPARAM(previous))) return 10;
                SendMessageW(current, WM_LBUTTONUP, 0, point);
                pump(180);
                std::cout << "new-title-paints=" << next.paints << " new-view-paints=" << viewPaints.paints-start
                          << " old-closes=" << site->closes << std::endl;
                if (!next.paints || viewPaints.paints == start || site->closes || site->saves ||
                    !leftEdge(current) || markers(view, "rebuilt", drawable) != 2) return 10;
                // A modal owner can be disabled and re-enabled during one press.
                SendMessageW(current, WM_LBUTTONDOWN, MK_LBUTTON, point);
                if (GetCapture() != current) return 11;
                EnableWindow(root, FALSE);
                EnableWindow(root, TRUE);
                const bool freed = !GetCapture();
                // After capture was lost, the old button-up may never arrive.
                if (!DragProbe(root).check(current, "rebuilt-mirror-after-cancel")) return 20;
                SendMessageW(current, WM_LBUTTONUP, 0, point);
                pump(80);
                std::cout << "modal-stale=" << site->closes << " released=" << freed << std::endl;
                if (site->closes || site->saves || !freed) return 11;
                SendMessageW(current, WM_LBUTTONDOWN, MK_LBUTTON, point);
                if (GetCapture() != current || !direction(false)) return 12;
                const bool changed = !GetCapture();
                SendMessageW(current, WM_LBUTTONUP, 0, point);
                std::cout << "direction-stale=" << site->closes << " released=" << changed << std::endl;
                if (site->closes || site->saves || !changed || !leftEdge(current)) return 12;
                SendMessageW(current, WM_LBUTTONDOWN, MK_LBUTTON, point);
                if (GetCapture() != current) return 13;
                EnableWindow(bands, FALSE);
                EnableWindow(bands, TRUE);
                const bool freeBand = !GetCapture();
                SendMessageW(current, WM_LBUTTONUP, 0, point);
                std::cout << "band-stale=" << site->closes << " released=" << freeBand << std::endl;
                if (site->closes || site->saves || !freeBand) return 13;
                for (HWND target : {root, bands, current}) {
                    SendMessageW(current, WM_LBUTTONDOWN, MK_LBUTTON, point);
                    constexpr UINT keep = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;
                    if (GetCapture() != current ||
                        !SetWindowPos(target, nullptr, 0,0,0,0, keep | SWP_HIDEWINDOW) || IsWindowVisible(current) ||
                        !SetWindowPos(target, nullptr, 0,0,0,0, keep | SWP_SHOWWINDOW) || !IsWindowVisible(current))
                        return 21;
                    const bool released = !GetCapture();
                    SendMessageW(current, WM_LBUTTONUP, 0, point);
                    std::cout << "visibility-target=" << (target==root?"frame":target==bands?"band":"toolbar")
                              << " stale=" << site->closes << " released=" << released << std::endl;
                    if (!released || site->closes || site->saves || !leftEdge(current)) return 21;
                }
#ifdef WMS_PLAYLIST_FIXTURE
                Access hiddenResource(player.p, name, "resource-hidden");
                Access currentLamp(current, L"Close", "resource-lamp");
                if (hiddenResource.usable || hiddenResource.failed || currentLamp.usable != 1 ||
                    currentLamp.failed) return 17;
                const auto cachedResult = cachedResource.savedObject->accDoDefaultAction(cachedResource.savedId);
                pump(80);
                std::cout << "cached-resource-result=" << std::hex << unsigned(cachedResult) << std::dec
                          << " cached-calls=" << site->calls << std::endl;
                if (site->calls || site->closes || site->saves || site->business || site->invalid) return 18;
                click(original);
                if (site->calls || site->closes || site->saves || site->business || site->invalid) return 14;
                std::cout << "hidden-map-calls=0" << std::endl;
#endif
                SendMessageW(current, WM_LBUTTONDOWN, MK_LBUTTON, point);
                SendMessageW(current, WM_LBUTTONUP, 0, point);
                click(other);
#ifdef WMS_PLAYLIST_FIXTURE
                std::cout << "lamp-actions=" << site->calls << " readback=" << site->readback << std::endl;
                if (site->calls != 1 || site->business != 1) return 15;
#else
                if (site->closes != 1 || site->saves != 1 || site->business != 1 || site->invalid) return 10;
#endif
                const auto paintsBeforeReturn = viewPaints.paints;
                title.detach();
                // Deliver only the pending player paint before the first click.
                UpdateWindow(view);
                std::cout << "return-paints=" << viewPaints.paints - paintsBeforeReturn << std::endl;
                POINT restoredKey{}, restoredBusiness{};
                if (markers(view, "after-rebuild", drawable, &restoredKey, &restoredBusiness) != 1) return 10;
                std::cout << "same-targets=" << (restoredKey.x == original.x && restoredKey.y == original.y &&
                             restoredBusiness.x == other.x && restoredBusiness.y == other.y) << std::endl;
#ifdef WMS_PLAYLIST_FIXTURE
                Access restoredResource(player.p, name, "resource-restored");
                if (restoredResource.usable != 1 || restoredResource.failed) return 19;
#endif
                click(restoredKey);
                click(restoredBusiness);
                passed = site->closes == 2 && site->saves == 2 && site->business == 2 &&
                         !site->invalid && !IsWindow(current) && SendMessageW(bands, RB_GETBANDCOUNT,0,0) == 1;
#ifdef WMS_PLAYLIST_FIXTURE
                std::cout << "playlist-actions=" << site->calls << " prepared=" << site->prepared
                          << " readback=" << site->readback << " errors=" << site->errors << std::endl;
                passed = passed && site->calls == 2 && site->prepared == 2 && site->readback == 2 && !site->errors;
#endif
            } else {
                const auto v = viewPaints.paints, t = first.paints;
                const auto start = GetTickCount64(), cost = cpu();
                pump(2200);
                const auto used = cpu();
                std::cout << "idle-ms=" << (GetTickCount64()-start) << " gui-100ns=" << (used-cost)
                          << " view-paints=" << viewPaints.paints-v << " title-paints=" << first.paints-t << std::endl;
                if (cost == ~0ULL || used == ~0ULL || first.paints != t) return 9;
            }
        }
        if (!rebuild) {
            title.detach();
            pump(80);
            status();
            Access initialPlayer(player.p, L"SampleClose", "original-player");
            Access initial(view, L"SampleClose", "initial");
            click(original);
            click(other);
            if (site->business != 1 || site->closes != 1) return 6;
            auto reportBands = [&] {
                RECT client{};
                GetClientRect(root, &client);
                REBARBANDINFOW info{REBARBANDINFOW_V6_SIZE};
                info.fMask = RBBIM_CHILD | RBBIM_STYLE;
                SendMessageW(bands, RB_GETBANDINFOW, SendMessageW(bands, RB_GETBANDCOUNT, 0, 0)-1, LPARAM(&info));
                std::cout << "root=" << std::hex << GetWindowLongW(root,GWL_STYLE) << " bands=" << GetWindowLongW(bands,GWL_STYLE)
                          << " child-style=" << info.fStyle << std::dec << " visible=" << IsWindowVisible(info.hwndChild)
                          << " height=" << SendMessageW(bands, RB_GETBARHEIGHT, 0, 0) << "/" << client.bottom << std::endl;
                return info.hwndChild == view && (info.fStyle & RBBS_BREAK);
            };
            if (!reportBands()) return 7;
            // This deliberately undersized frame must keep its original content and input.
            const UINT fixtureFlags = SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;
            if (!SetWindowPos(root, nullptr, 0, 0, 320, 160, fixtureFlags)) return 7;
            const bool deferred = title.attach(bands, 17, L"Close", part, group, button, site->closeAction) &&
                                  !title.toolbar() && reportBands() && SendMessageW(bands, RB_GETBANDCOUNT, 0, 0) == 1 &&
                                  inspect(part,L"visible") == 1 && inspect(button,L"enabled") == 1 &&
                                  inspect(group,L"enabled") == 1 && markers(view, "too-short", drawable) == 1;
            std::cout << "compact-binding-deferred=" << deferred << std::endl;
            if (!deferred || !SetWindowPos(root, nullptr, 0, 0, 320, 220, fixtureFlags)) return 7;
            const bool attached = title.toolbar() && SendMessageW(bands, RB_GETBANDCOUNT, 0, 0) == 2;
            reportBands();
            std::cout << "attached=" << attached << " bands=" << SendMessageW(bands, RB_GETBANDCOUNT,0,0) << std::endl;
            if (!attached) return 7;
            pump(80);
            const auto hidden = markers(view, "hidden", drawable);
            click(original);
            click(other);
            const bool suppressed = site->closes == 1 && hidden == 2 && site->business == 2;
            CComVariant first(0L);
            CHECK(group.Invoke1(L"click", &first));
            pump(80);
            status();
            if (site->closes != 1 || !site->closeAction) return 6;
            HWND light = title.toolbar();
            Access oldPlayer(player.p, L"SampleClose", "retired-player");
            if (!initialPlayer.savedObject) return 6;
            auto cached = initialPlayer.savedObject->accDoDefaultAction(initialPlayer.savedId);
            pump(80);
            std::cout << "cached-action=" << std::hex << unsigned(cached) << std::dec
                      << " cached-closes=" << site->closes - 1 << std::endl;
            Access old(view, L"SampleClose", "retired");
            Access lamp(light, L"Close", "lamp");
            const auto lit = markers(light, "red", nullptr);
            RECT key{}, container{}, frame{}, body{};
            GetWindowRect(bands, &container);
            GetWindowRect(root, &frame);
            GetWindowRect(view, &body);
            if (!SendMessageW(light, TB_GETITEMRECT, 0, LPARAM(&key))) return 8;
            RECT screen = key;
            MapWindowPoints(light, nullptr, reinterpret_cast<POINT *>(&screen), 2);
            const auto point = MAKELPARAM((key.left+key.right)/2, (key.top+key.bottom)/2);
            std::cout << "left=" << screen.left - container.left << " row=" << screen.top - container.top
                      << " separation=" << body.top - screen.bottom << " bottom-space=" << frame.bottom - body.bottom
                      << std::endl;
            SendMessageW(light, WM_MOUSEMOVE, 0, point);
            SendMessageW(light, WM_LBUTTONDOWN, MK_LBUTTON, point);
            CComVariant yes(true);
            CHECK(part.PutPropertyByName(L"visible", &yes));
            CHECK(group.PutPropertyByName(L"enabled", &yes));
            CHECK(button.PutPropertyByName(L"enabled", &yes));
            if (mirror && !direction(false)) return 7;
            const bool refused = !title.handle(17, LPARAM(light));
            const bool refreshed = title.refresh();
            std::cout << "rejected=" << refused << " reapplied=" << refreshed
                      << " closes-before-release=" << site->closes << std::endl;
            SendMessageW(light, WM_LBUTTONUP, 0, point);
            pump(80);
            const bool fresh = refused && refreshed && title.toolbar() == light && site->closes == 1 &&
                               markers(view, "refreshed", drawable) == 2 && inspect(group,L"enabled") == 0 &&
                               inspect(button,L"enabled") == 0 && inspect(part,L"visible") == 0;
            if (!leftEdge(light)) return 7;
            if (mirror && (!direction(true) || !title.refresh() || !leftEdge(light))) return 7;
            std::cout << "refresh=" << fresh << " stale-closes=" << site->closes - 1 << std::endl;
            SendMessageW(light, WM_MOUSEMOVE, 0, point);
            SendMessageW(light, WM_LBUTTONDOWN, MK_LBUTTON, point);
            SendMessageW(light, WM_LBUTTONUP, 0, point);
            pump(80);
            status();
            click(other);
            if (site->business != 3 || site->closes != 2 || !lamp.savedObject) return 6;
            auto invoked = lamp.savedObject->accDoDefaultAction(lamp.savedId);
            pump(100);
            std::cout << "lamp-action=" << std::hex << unsigned(invoked) << std::dec
                      << " lamp-access-closes=" << site->closes - 2 << std::endl;
            title.detach();
            const bool stale = title.handle(17, LPARAM(light));
            pump(80);
            const bool originalRow = reportBands();
            const auto returned = markers(view, "returned", drawable);
            Access restoredPlayer(player.p, L"SampleClose", "returned-player");
            Access restore(view, L"SampleClose", "restored");
            click(original);
            click(other);
            passed = site->business == 4 && SUCCEEDED(invoked) && initialPlayer.named == 1 && initialPlayer.usable == 1 && !initialPlayer.failed &&
                     oldPlayer.named == 1 && !oldPlayer.failed && originalRow && screen.top == container.top &&
                     restoredPlayer.named == 1 && restoredPlayer.usable == 1 && !restoredPlayer.failed &&
                     suppressed && fresh && !stale && lit == 3 && lamp.usable == 1 && !lamp.failed &&
                     !old.usable && !oldPlayer.usable && screen.left == container.left && body.top >= screen.bottom &&
                     body.bottom <= frame.bottom && SendMessageW(bands, RB_GETBANDCOUNT,0,0) == 1 &&
                     !IsWindow(light) && site->saves == 4 && site->closes == 4 && !site->invalid && returned == 1;
        }
    }
#endif
    site->closeAction.Release();
    site->button.Release();
    site->group.Release();
    site->part.Release();
    CHECK(player->put_uiMode(CComBSTR(L"none")));
    pump();
    const auto released = markers(view, "released", drawable);
    CHECK(player->close());
    view.DestroyWindow();
    return SUCCEEDED(applied) && custom && serviceRequests && layoutRequests &&
#ifndef WMS_MAPPED_FIXTURE
           after == 1 &&
#endif
           passed && before == 0 && released == 0 ? 0 : 4;
}

static bool solid(const fs::path &file, LONG width, LONG height, DWORD rgb) {
    const DWORD size = width * height * sizeof(DWORD);
    BITMAPFILEHEADER data{0x4d42, sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + size,
                          0, 0, sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
    BITMAPINFOHEADER info{sizeof(BITMAPINFOHEADER), width, height, 1, 32, BI_RGB, size};
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char *>(&data), sizeof data);
    out.write(reinterpret_cast<const char *>(&info), sizeof info);
    for (int i = 0; i < width * height; ++i) out.write(reinterpret_cast<const char *>(&rgb), sizeof rgb);
    out.close();
    return bool(out);
}

int wmain(int argc, wchar_t **argv) {
    if (argc > 1 && !wcscmp(argv[1], L"--per-monitor")) {
        if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) return 2;
        std::cout << "per-monitor-v2=1 system-dpi=" << GetDpiForSystem() << std::endl;
        --argc;
        ++argv;
    }
    bool owned = argc == 2 && !wcscmp(argv[1], L"--owned");
    const bool mirror = argc == 2 && !wcscmp(argv[1], L"--mirror");
    const bool rebuild = argc == 2 && !wcscmp(argv[1], L"--rebuild");
#ifdef WMS_MAPPED_FIXTURE
    mainView = argc == 2 && !wcscmp(argv[1], L"--player");
#ifdef WMS_COMPLETE_FIXTURE
    playlistView = argc == 2 && !wcscmp(argv[1], L"--playlist");
    owned = !mainView;
#else
    constexpr bool playlistView = false;
#endif
    if (!mainView && !playlistView && (argc != 2 || wcscmp(argv[1], L"--eq"))) return 2;
#else
    if (argc != 1 && !mirror && !rebuild && !owned) return 2;
#endif
#ifdef WMS_PLAYLIST_FIXTURE
    if (!rebuild) return 2;
    std::cout << "playlist-resource=1" << std::endl;
#endif
    std::cout << "mirror-test=" << mirror << std::endl;
    wchar_t desktop[144]{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof desktop, nullptr) ||
        !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix)) return 2;
    wchar_t temp[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, temp)) return 2;
    const auto name = L"WindowChanger-Skin-" + std::to_wstring(GetCurrentProcessId()) +
                      L"-" + std::to_wstring(GetTickCount64());
    const auto profile = fs::path(temp) / name;
    if (!fs::create_directory(profile)) return 2;
    for (auto key : {L"APPDATA", L"LOCALAPPDATA", L"USERPROFILE", L"TEMP", L"TMP"})
        if (!SetEnvironmentVariableW(key, profile.c_str())) return 2;
#ifdef WMS_COMPLETE_FIXTURE
    const auto file = profile / (mainView ? L"vwPlayer.wms" : playlistView ? L"vwPL.wms" : L"vwEQ.wms");
#else
    const auto file = profile / L"sample.wms";
#endif
#ifdef WMS_MAPPED_FIXTURE
    if (!writeSharedSkin(profile, mainView)) return 2;
#ifndef WMS_COMPLETE_FIXTURE
    std::ofstream script(profile / L"sample.js");
    // Keep the verified window commands in shared callbacks. The business
    // actions are only counted; no media or settings in the real profile.
    if (mainView) {
        script << R"JS(function closeCurrent(){view.close(); observer.close();}
function minCurrent(){view.minimize(); observer.minimize();})JS";
    } else {
        script << R"JS(function closeCurrent(){
    theme.savePreference('vwEQ','false');
    if (theme.loadPreference('vwEQ') != 'false') return;
    observer.save();
    view.close();
    observer.close();
})JS";
    }
    script.close();
    if (!script) return 2;
#endif
#else
    if (!solid(profile / L"body.bmp", 320, 160, 0xff136c83) ||
        !solid(profile / L"part.bmp", 32, 32, 0xffec6839) ||
        !solid(profile / L"business.bmp", 32, 32, 0xff4352bc) ||
        !solid(profile / L"map.bmp", 32, 32, 0xff246834)) return 2;
    std::ofstream script(profile / L"sample.js");
#ifdef WMS_PLAYLIST_FIXTURE
    if (!writePlaylistArt(profile)) return 2;
    // Check the transition on each invocation rather than accepting a
    // previously stored value. The process uses a private volatile HKCU.
    script << R"JS(function closeCurrent() {
        function state(value, expected, pass) {
            if (value == expected) observer.step(pass);
            else if (value === '') observer.step(20+pass);
            else if (value === null) observer.step(30+pass);
            else if (typeof(value) == 'undefined') observer.step(40+pass);
            else observer.step(50+pass);
        }
        observer.step(1);
        try {
            theme.savePreference('vwPL','true');
            observer.step(2);
            state(theme.loadPreference('vwPL'),'true',3);
        } catch (e) { observer.step(e.number || 11); }
        try {
            theme.savePreference( 'vwPL', 'false' );
            observer.save();
            observer.step(4);
            state(theme.loadPreference('vwPL'),'false',5);
            view.close();
            observer.close();
            observer.step(6);
        } catch (e) { observer.step(e.number || 14); }
    })JS";
#else
    script << "function closeCurrent() { observer.save(); observer.close(); }";
#endif
    script.close();
    if (!script) return 2;
    std::ofstream skin(file);
#ifdef WMS_PLAYLIST_FIXTURE
    skin << R"XML(<THEME author="Local">
<VIEW id="vwPL" width="320" height="160" titleBar="false" scriptFile="sample.js" onLoad="observer.loaded(part,commands,originalKey,closeCurrent);" backgroundImage="body.bmp">
)XML" << playlistPart;
#else
    skin << R"XML(<THEME author="Local">
<VIEW id="stage" width="320" height="160" titleBar="false" scriptFile="sample.js" onLoad="observer.loaded(part,commands,originalKey,closeCurrent);" backgroundImage="body.bmp">
<SUBVIEW id="part" width="32" height="32">
<BUTTONGROUP id="commands" width="32" height="32" mappingImage="map.bmp"
             image="part.bmp" downImage="part.bmp" hoverImage="part.bmp">
<BUTTONELEMENT id="originalKey" mappingColor="#246834" accName="SampleClose"
               onClick="closeCurrent();"/>
</BUTTONGROUP>
</SUBVIEW>)XML";
#endif
    skin << R"XML(
<BUTTONGROUP id="businessGroup" left="100" top="64" width="32" height="32" mappingImage="map.bmp"
             image="business.bmp" downImage="business.bmp" hoverImage="business.bmp">
<BUTTONELEMENT id="businessKey" mappingColor="#246834" accName="IndependentAction" onClick="observer.business();"/>
</BUTTONGROUP>
</VIEW>
</THEME>)XML";
    skin.close();
    if (!skin) return 2;
#endif
    HKEY isolated{};
    DWORD disposition{};
    auto reg = L"Software\\" + name;
#if defined(WMS_PLAYLIST_FIXTURE) || defined(WMS_MAPPED_FIXTURE)
    // WMP creates ordinary subkeys for preferences. Check the default
    // test hive policy before mounting a dedicated writable test key.
    auto canCreate = [](HKEY key) {
        HKEY test{};
        const auto status = RegCreateKeyExW(key, L"StorageCheck", 0, nullptr, REG_OPTION_NON_VOLATILE,
                                            KEY_READ, nullptr, &test, nullptr);
        if (!status) { RegCloseKey(test); RegDeleteKeyW(key, L"StorageCheck"); }
        return status;
    };
    HKEY ephemeral{};
    const auto control = reg + L"-control";
    if (RegCreateKeyExW(HKEY_CURRENT_USER, control.c_str(), 0, nullptr, REG_OPTION_VOLATILE,
                        KEY_ALL_ACCESS, nullptr, &ephemeral, &disposition)) return 2;
    if (disposition != REG_CREATED_NEW_KEY) { RegCloseKey(ephemeral); return 2; }
    std::cout << "volatile-child=" << canCreate(ephemeral) << std::endl;
    RegCloseKey(ephemeral);
    if (RegDeleteKeyW(HKEY_CURRENT_USER, control.c_str())) return 2;
    const DWORD storage = REG_OPTION_NON_VOLATILE;
#else
    const DWORD storage = REG_OPTION_VOLATILE;
#endif
    if (RegCreateKeyExW(HKEY_CURRENT_USER, reg.c_str(), 0, nullptr, storage, KEY_ALL_ACCESS,
                        nullptr, &isolated, &disposition)) return 2;
    if (disposition != REG_CREATED_NEW_KEY) { RegCloseKey(isolated); return 2; }
#if defined(WMS_PLAYLIST_FIXTURE) || defined(WMS_MAPPED_FIXTURE)
    std::cout << "private-child=" << canCreate(isolated) << std::endl;
#endif
    if (RegOverridePredefKey(HKEY_CURRENT_USER, isolated)) {
        RegCloseKey(isolated);
        RegDeleteTreeW(HKEY_CURRENT_USER, reg.c_str());
        return 2;
    }
    int result = 2;
    if (SUCCEEDED(OleInitialize(nullptr))) {
        if (AtlAxWinInit()) {
            WNDCLASSW wc{};
            wc.lpfnWndProc = DefWindowProcW;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpszClassName = L"WindowChanger.LocalSkinTest";
            const auto atom = RegisterClassW(&wc);
#ifdef WMS_MAPPED_FIXTURE
            SIZE initial{Sheet::width, 190};
#ifdef WMS_COMPLETE_FIXTURE
            if (playlistView) initial.cy = 320;
#endif
#else
            const SIZE initial{320, owned ? 160 : 220};
#endif
            HWND parent = atom && owned ? CreateWindowW(wc.lpszClassName, L"Local owner", WS_OVERLAPPEDWINDOW,
                                      0, 0, 500, 350, nullptr, nullptr, wc.hInstance, nullptr) : nullptr;
            if (parent) ShowWindow(parent, SW_SHOWNOACTIVATE);
            auto runWindow = [&]() {
                HWND root = atom && (!owned || parent) ? CreateWindowW(wc.lpszClassName, L"Local skin test",
                                      WS_POPUP | WS_CLIPCHILDREN, 0, 0, initial.cx, initial.cy,
                                      parent, nullptr, wc.hInstance, nullptr) : nullptr;
                if (!root) return 2;
                loaded = serviceRequests = layoutRequests = 0;
                int status = check(root, file, mirror, rebuild, owned);
                DestroyWindow(root);
                return status;
            };
            result = runWindow();
#if defined(WMS_COMPLETE_FIXTURE) && !defined(WMS_INLINE_FIXTURE)
            if (owned && !result && IsWindowVisible(parent)) {
                std::cout << "reopen with original close key" << std::endl;
                testRestoredClose = true;
                result = runWindow();
            }
#endif
            if (parent) DestroyWindow(parent);
            if (atom) UnregisterClassW(wc.lpszClassName, wc.hInstance);
            AtlAxWinTerm();
        }
        OleUninitialize();
    }
    RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
    RegCloseKey(isolated);
    const auto cleanup = RegDeleteTreeW(HKEY_CURRENT_USER, reg.c_str());
    std::cout << "registry-cleanup=" << cleanup << " status=" << result << std::endl;
    return cleanup ? 5 : result;
}
