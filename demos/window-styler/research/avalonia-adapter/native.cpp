#include "adapter-owner-watch.h"
#include "adapter-api.h"
#include "native-caption-access.h"
#include "native-caption-frame.h"
#include <commctrl.h>
#include <string>

namespace {
using Invoke = int(__stdcall *)(const wchar_t *, int);
constexpr UINT_PTR SubclassId = 0x4d414356;
constexpr wchar_t CaptionActive[] = L"Macdows.Avalonia.TitleLayoutActive";
UINT CaptionChanged() {
    static const UINT id = RegisterWindowMessageW(L"Macdows.Avalonia.TitleLayoutChanged.v1");
    return id;
}
struct Lease {
    HWND window{}, owner{};
    HANDLE process{};
    UINT_PTR adapter{};
    bool restoring{}, attaching{}, destroyed{};
    styler::AdapterOwnerWatch ownerWatch;
    NativeCaptionFrame frame;
    winrt::com_ptr<IAccessible> hiddenCaption;
};
std::wstring Directory() {
    HMODULE self{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                      reinterpret_cast<LPCWSTR>(&Directory), &self);
    wchar_t path[32768]{};
    GetModuleFileNameW(self, path, 32768);
    std::wstring file(path);
    return file.substr(0, file.find_last_of(L'\\') + 1);
}
Invoke Entry() {
    static Invoke entry{};
    if (entry) return entry;
    if (!GetModuleHandleW(L"coreclr.dll")) return nullptr;
    auto fxr = GetModuleHandleW(L"hostfxr.dll");
    if (!fxr) return nullptr;
    using Init = int(__cdecl *)(const wchar_t *, const void *, void **);
    using Get = int(__cdecl *)(void *, int, void **);
    using Close = int(__cdecl *)(void *);
    using Load = int(__stdcall *)(const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *, void *, void **);
    auto init = reinterpret_cast<Init>(GetProcAddress(fxr, "hostfxr_initialize_for_runtime_config"));
    auto get = reinterpret_cast<Get>(GetProcAddress(fxr, "hostfxr_get_runtime_delegate"));
    auto close = reinterpret_cast<Close>(GetProcAddress(fxr, "hostfxr_close"));
    if (!init || !get || !close) return nullptr;
    auto path = Directory();
    auto diagnostic = [&](const wchar_t *stage, int code) {
        if (GetFileAttributesW((path + L"layout-diagnostics.enabled").c_str()) == INVALID_FILE_ATTRIBUTES) return;
        auto value = std::wstring(stage) + L" " + std::to_wstring(code);
        auto file = CreateFileW((path + L"avalonia-native.txt").c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) { DWORD count{}; WriteFile(file, value.data(), static_cast<DWORD>(value.size() * sizeof(wchar_t)), &count, nullptr); CloseHandle(file); }
    };
    auto config = path + STYLER_AVALONIA_BRIDGE L".runtimeconfig.json";
    void *context{};
    auto initialized = init(config.c_str(), nullptr, &context);
    if (initialized < 0 || !context) { diagnostic(L"initialize", initialized); return nullptr; }
    void *loader{};
    auto result = get(context, 5, &loader);
    close(context);
    if (result < 0 || !loader) { diagnostic(L"delegate", result); return nullptr; }
    auto assembly = path + STYLER_AVALONIA_BRIDGE L".dll";
    auto type = L"Macdows.AvaloniaBridge.Entry, " STYLER_AVALONIA_BRIDGE;
    void *callback{};
    auto loaded = reinterpret_cast<Load>(loader)(assembly.c_str(), type, L"CoreCall", reinterpret_cast<const wchar_t *>(-1), nullptr, &callback);
    if (loaded < 0) { diagnostic(L"load", loaded); return nullptr; }
    entry = reinterpret_cast<Invoke>(callback);
    return entry;
}
int Call(const Lease &lease, const wchar_t *operation, WPARAM metric = 0, LPARAM button = 0) {
    auto invoke = Entry();
    if (!invoke) return ERROR_NOT_SUPPORTED;
    auto value = std::to_wstring(reinterpret_cast<UINT_PTR>(lease.window)) + L"|" +
                 std::to_wstring(reinterpret_cast<UINT_PTR>(lease.owner)) + L"|" + std::to_wstring(lease.adapter) +
                 L"|" + operation + L"|" + std::to_wstring(metric) + L"|" + std::to_wstring(button) + L"|" +
                 Directory() + STYLER_AVALONIA_TREE;
    return invoke(value.c_str(), static_cast<int>(value.size()));
}
LRESULT CALLBACK Hook(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
void Restore(Lease *lease) {
    if (lease->restoring) return;
    lease->restoring = true;
    Call(*lease, L"detach");
    if (!lease->destroyed) lease->frame.Restore(lease->window);
    lease->ownerWatch.Stop();
    RemovePropW(lease->window, styler::OwnerProperty);
    RemovePropW(lease->window, styler::InlineProperty);
    RemovePropW(lease->window, styler::AdapterProperty);
    RemovePropW(lease->window, styler::AttachTimingProperty);
    RemovePropW(lease->window, styler::SynchronousStartupProperty);
    RemoveWindowSubclass(lease->window, Hook, SubclassId);
    CloseHandle(lease->process);
    delete lease;
}
// After maximizing, AppWindow asks for the exact work rectangle again.
// Without WS_CAPTION that request shrinks the already correct outer frame
// by its invisible resize border. Keep the existing placement only for this
// redundant request. Never change a host-specified size, z-order or redraw.
void KeepMaximizedFrame(HWND window, const NativeCaptionFrame& frame, WINDOWPOS& pos) noexcept {
    constexpr UINT check = SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE;
    if ((pos.flags & check) != (SWP_FRAMECHANGED | SWP_SHOWWINDOW) ||
        !frame.DefaultFrame(window) || !IsZoomed(window) || IsIconic(window)) return;
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONULL), &info)) return;
    auto work = info.rcWork;
    if (pos.x != work.left || pos.y != work.top || pos.cx != work.right - work.left ||
        pos.cy != work.bottom - work.top) return;
    RECT current{};
    if (GetWindowRect(window, &current) &&
        AdjustWindowRectExForDpi(&work, DWORD(GetWindowLongW(window, GWL_STYLE)), FALSE,
                                 DWORD(GetWindowLongW(window, GWL_EXSTYLE)), GetDpiForWindow(window)) &&
        EqualRect(&work, &current))
        pos.flags |= SWP_NOMOVE | SWP_NOSIZE;
}
bool OriginalButton(WPARAM hit) { return hit == HTCLOSE || hit == HTMINBUTTON || hit == HTMAXBUTTON; }
LRESULT CALLBACK Hook(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    auto *lease = reinterpret_cast<Lease *>(data);
    // The original caption controls can disappear independently of the HWND,
    // including during a pending template replacement. Only the managed
    // layout publishes the active property, after mount and suppression.
    if (message == CaptionChanged() && message != 0) {
        if (lease->destroyed) return 0;
        if (lease->restoring || !GetPropW(window, CaptionActive)) {
            lease->frame.Restore(window);
            return 1;
        }
        return lease->frame.RetireProxy(window) ? 1 : 0;
    }
    if (message == WM_WINDOWPOSCHANGING && l && !lease->restoring && lease->frame.retiredDialogFrame) {
        const auto result = DefSubclassProc(window, message, w, l);
        DWORD_PTR current{};
        if (GetWindowSubclass(window, Hook, id, &current) && current == data &&
            !lease->restoring && !lease->destroyed)
            KeepMaximizedFrame(window, lease->frame, *reinterpret_cast<WINDOWPOS*>(l));
        return result;
    }
    if (message == WM_GETMINMAXINFO && l && !lease->restoring)
        return lease->frame.AfterLimits(window, w, l, Hook, id, data);
    if (message == WM_STYLECHANGING && w == WPARAM(GWL_STYLE) && l && !lease->restoring)
        return NativeCaptionFrame::AfterStyle(window, w, l, Hook, id, data, [lease](STYLESTRUCT& style) {
            if (!lease->restoring && !lease->destroyed) lease->frame.GuardRefresh(style);
        });
    if (message == WM_GETOBJECT && static_cast<LONG>(l) == OBJID_TITLEBAR &&
        !lease->restoring && GetPropW(window, CaptionActive) &&
        !(GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_CONTEXTHELP)) {
        if (const auto result = styler::HiddenCaption::Reply(w, lease->hiddenCaption))
            return result;
        return DefSubclassProc(window, message, w, l);
    }
    if (lease->attaching || lease->restoring) {
        if (message == styler::QueryMessage() || message == styler::DetachMessage())
            return styler::TransitionBusy;
        if (message == WM_NCDESTROY)
            lease->destroyed = true;
        return DefSubclassProc(window, message, w, l);
    }
    if (message == styler::QueryMessage()) return styler::Acknowledged;
    if (message == styler::DetachMessage()) {
        if ((w && reinterpret_cast<HWND>(w) != lease->owner) || !lease->ownerWatch.Matches(l)) return 0;
        Restore(lease);
        return styler::Acknowledged;
    }
    if (message == styler::DiagnosticMessage())
        return w == static_cast<WPARAM>(styler::Metric::AdapterMode) ? lease->adapter : Call(*lease, L"metric", w, l);
    if (lease->ownerWatch.Take(message, w, l)) {
        if (lease->ownerWatch.ReleaseRequested() || WaitForSingleObject(lease->process, 0) == WAIT_OBJECT_0)
            Restore(lease);
        return 0;
    }
    if ((message == WM_NCHITTEST || OriginalButton(w)) &&
        GetPropW(window, CaptionActive)) {
        if (message == WM_NCHITTEST) {
            const auto hit = DefSubclassProc(window, message, w, l);
            return OriginalButton(hit) ? HTCLIENT : hit;
        }
        if ((message == WM_NCLBUTTONDOWN || message == WM_NCLBUTTONUP || message == WM_NCLBUTTONDBLCLK ||
             message == WM_NCRBUTTONDOWN || message == WM_NCRBUTTONUP) && OriginalButton(w))
            return 0;
    }
    if (message == WM_NCDESTROY) {
        lease->destroyed = true;
        Restore(lease);
        return DefSubclassProc(window, message, w, l);
    }
    return DefSubclassProc(window, message, w, l);
}
} // namespace
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *c) {
    if (!styler::ValidContext(c)) return ERROR_INVALID_PARAMETER;
    return Call(Lease{c->window, c->owner, nullptr, c->adapterId}, L"probe");
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *c) {
    if (!styler::ValidContext(c)) return ERROR_INVALID_PARAMETER;
    DWORD_PTR previous{};
    if (GetWindowSubclass(c->window, Hook, SubclassId, &previous)) return ERROR_ALREADY_EXISTS;
    auto *lease = new Lease{c->window, c->owner, nullptr, c->adapterId};
    DWORD pid{};
    GetWindowThreadProcessId(c->owner, &pid);
    lease->process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!lease->process) { delete lease; return ERROR_ACCESS_DENIED; }
    if (!SetWindowSubclass(c->window, Hook, SubclassId, reinterpret_cast<DWORD_PTR>(lease))) {
        CloseHandle(lease->process); delete lease; return ERROR_ACCESS_DENIED;
    }
    lease->attaching = true;
    const UINT changed = CaptionChanged();
    auto result = changed ? Call(*lease, L"attach", changed) : ERROR_NOT_SUPPORTED;
    lease->attaching = false;
    if (lease->destroyed) {
        CloseHandle(lease->process);
        delete lease;
        return ERROR_INVALID_WINDOW_HANDLE;
    }
    if (result != ERROR_SUCCESS) { Restore(lease); return result; }
    if (!SetPropW(c->window, styler::OwnerProperty, c->owner) ||
        !SetPropW(c->window, styler::InlineProperty, reinterpret_cast<HANDLE>(21)) ||
        !SetPropW(c->window, styler::AdapterProperty, reinterpret_cast<HANDLE>(c->adapterId)) ||
        !lease->ownerWatch.Start(c->window, lease->process, c->owner)) {
        Restore(lease); return ERROR_ACCESS_DENIED;
    }
    HMODULE self{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                      reinterpret_cast<LPCWSTR>(&Hook), &self);
    return ERROR_SUCCESS;
}
