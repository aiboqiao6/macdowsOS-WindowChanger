// Private, single-instance comparison on an inactive test desktop. Never
// register this observer in the general runtime. It requires a new host
// started by observe-document.py, with an already merged native document.
#include <cstdio>
#include "../../adapter-api.h"
#include "../../adapter-owner-watch.h"
#include "../../win32-mdi-title.h"

namespace {
using namespace styler;
constexpr UINT_PTR Binding = 0x4d44494f;
constexpr UINT_PTR Profile = 385;
// The hook pins this module. Keep the one session alive for the lifetime
// of the isolated process, including nested child and frame callbacks.
struct Observation {
    win32_mdi::Session session;
    AdapterOwnerWatch watch;
    HWND frame{}, owner{};
    HANDLE process{};
    bool changing{};
    unsigned depth{};
};
Observation test;
// Optional one-document trace. Observe only menu lifecycle messages
// between selection of the red command and the end of its dispatch.
struct MenuTrace {
    struct Entry {
        char kind, phase;
        unsigned msg, command, items, head, tail;
        bool active, icon, pointsToDoc;
    };
    std::array<Entry, 256> log{};
    HWND doc{}, client{};
    unsigned size{};
    bool collecting{};
    void Read(HWND h, UINT msg, WPARAM w, char phase) {
        if (!collecting || size == log.size()) return;
        if (msg != WM_MDIDESTROY && msg != WM_MDISETMENU && msg != WM_MDIACTIVATE &&
            msg != WM_MDIREFRESHMENU && msg != WM_COMMAND && msg != WM_SYSCOMMAND &&
            msg != WM_SIZE && msg != WM_DESTROY && msg != WM_NCDESTROY &&
            msg != WM_NCPAINT && msg != WM_CLOSE && msg != WM_NCCALCSIZE && msg != WM_PARENTNOTIFY)
            return;
        auto bar = GetMenu(test.frame);
        int n = GetMenuItemCount(bar);
        auto first = win32_mdi::Item(), last = win32_mdi::Item(), icon = win32_mdi::Item();
        GetMenuItemInfoW(bar, 0, TRUE, &first);
        if (n > 0) GetMenuItemInfoW(bar, n - 1, TRUE, &last);
        GetMenuItemInfoW(bar, first.wID == win32_mdi::Layout::first ? 3 : 0, TRUE, &icon);
        log[size++] = {h == doc ? 'D' : h == client ? 'C' : 'F', phase, msg,
                       msg == WM_COMMAND || msg == WM_SYSCOMMAND ? unsigned(LOWORD(w)) : 0, unsigned(n),
                       first.wID, last.wID, test.session.Active() != nullptr,
                       icon.hbmpItem == HBMMENU_SYSTEM, icon.dwItemData == reinterpret_cast<ULONG_PTR>(doc)};
    }
    void Flush() {
        collecting = false;
        wchar_t temp[MAX_PATH]{};
        if (!GetTempPathW(MAX_PATH, temp) || wcscat_s(temp, L"mdi-close.log")) return;
        FILE *file{};
        if (_wfopen_s(&file, temp, L"wx")) return;
        for (unsigned i = 0; i < size; ++i) {
            const auto &r = log[i];
            fprintf(file, "%c%c %04x %04x n=%u head=%x tail=%x active=%u icon=%u doc=%u\n",
                    r.kind, r.phase, r.msg, r.command, r.items, r.head, r.tail,
                    unsigned(r.active), unsigned(r.icon), unsigned(r.pointsToDoc));
        }
        fclose(file);
    }
} trace;
LRESULT CALLBACK TraceChild(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    trace.Read(h, msg, w, '>');
    auto result = DefSubclassProc(h, msg, w, l);
    trace.Read(h, msg, w, '<');
    return result;
}


bool IsIsolated(const AdapterContextV1* c) {
    if (!ValidContext(c) || c->adapterId != Profile || test.frame ||
        GetWindowThreadProcessId(c->window, nullptr) != GetCurrentThreadId() ||
        GetAncestor(c->window, GA_ROOT) != c->window || GetPropW(c->window, OwnerProperty))
        return false;
    wchar_t desk[256]{}, expected[256]{};
    DWORD bytes{};
    auto chars = GetEnvironmentVariableW(L"WC_MDI_OBSERVE_DESKTOP", expected, ARRAYSIZE(expected));
    if (!chars || chars >= ARRAYSIZE(expected) ||
        !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desk, sizeof(desk), &bytes) ||
        wcsstr(desk, L"WindowChanger-StartupTest-Capture-") != desk || wcscmp(desk, expected))
        return false;
    HWND client = FindWindowExW(c->window, nullptr, L"MDICLIENT", nullptr);
    win32_mdi::Row row;
    return client && !FindWindowExW(c->window, client, L"MDICLIENT", nullptr) &&
           GetWindowThreadProcessId(client, nullptr) == GetCurrentThreadId() && row.Match(c->window, client);
}

LRESULT CALLBACK Observe(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
bool Release(HWND frame) {
    test.changing = true;
    if (!test.session.Stop()) {
        test.changing = false;
        return false;
    }
    if (trace.doc) {
        if (IsWindow(trace.doc)) RemoveWindowSubclass(trace.doc, TraceChild, Binding);
        if (IsWindow(trace.client)) RemoveWindowSubclass(trace.client, TraceChild, Binding);
        trace.doc = trace.client = nullptr;
    }
    test.watch.Stop();
    RemoveWindowSubclass(frame, Observe, Binding);
    if (GetPropW(frame, OwnerProperty) == test.owner) {
        for (auto name : {OwnerProperty, AdapterProperty, InlineProperty, AttachTimingProperty, SynchronousStartupProperty})
            RemovePropW(frame, name);
    }
    if (test.process) CloseHandle(test.process);
    test.process = test.owner = test.frame = nullptr;
    test.changing = false;
    return true;
}
LRESULT CALLBACK Observe(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    const bool busy = test.changing || test.depth;
    if (msg == QueryMessage()) return busy ? TransitionBusy : Acknowledged;
    if (msg == DiagnosticMessage())
        return w == static_cast<WPARAM>(Metric::AdapterMode) ? Profile : 0;
    if (msg == DetachMessage()) {
        if (reinterpret_cast<HWND>(w) != test.owner || !test.watch.Matches(l))
            return 0;
        if (busy) return TransitionBusy;
        return Release(h) ? Acknowledged : 0;
    }
    if (test.watch.Take(msg, w, l)) {
        if (test.watch.ReleaseRequested() || !IsWindow(test.owner) ||
            WaitForSingleObject(test.process, 0) == WAIT_OBJECT_0) {
            if (busy) test.watch.Defer();
            else Release(h);
        }
        return 0;
    }
    const bool red = trace.doc && msg == WM_COMMAND && w == win32_mdi::Layout::first && !l;
    if (red) trace.collecting = true;
    trace.Read(h, msg, w, '>');
    ++test.depth;
    auto result = DefSubclassProc(h, msg, w, l);
    --test.depth;
    trace.Read(h, msg, w, '<');
    if (red) trace.Flush();
    if (msg == WM_NCDESTROY && test.frame == h) Release(h);
    else if (!test.depth && !test.changing && test.frame == h) test.watch.Resume();
    return result;
}
} // namespace

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1* c) {
    return IsIsolated(c) ? ERROR_SUCCESS : ERROR_NOT_SUPPORTED;
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1* c) {
    if (!IsIsolated(c)) return ERROR_NOT_SUPPORTED;
    test.changing = true;
    test.frame = c->window;
    test.owner = c->owner;
    DWORD pid{};
    GetWindowThreadProcessId(c->owner, &pid);
    test.process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!test.process || !test.watch.Start(c->window, test.process, c->owner) ||
        !test.session.Start(c->window) || !test.session.Active() ||
        !SetWindowSubclass(c->window, Observe, Binding, 0) ||
        !SetPropW(c->window, OwnerProperty, c->owner)) {
        Release(c->window);
        return ERROR_NOT_SUPPORTED;
    }
    if (GetEnvironmentVariableW(L"WC_MDI_TRACE", nullptr, 0)) {
        trace.doc = test.session.Active();
        trace.client = GetParent(trace.doc);
        SetWindowSubclass(trace.doc, TraceChild, Binding, 0);
        SetWindowSubclass(trace.client, TraceChild, Binding, 0);
    }
    test.changing = false;
    test.watch.Resume();
    return ERROR_SUCCESS;
}
