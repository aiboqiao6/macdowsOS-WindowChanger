// The frame caption and merged document menu have separate command owners.
#include "adapter-api.h"
#include "adapter-owner-watch.h"
#include "native-dialog-presentation.h"
#include "win32-mdi-caption.h"
#include "win32-frame-role.h"
#include <new>
#include "win32-mdi-workspace.h"

namespace {
using namespace styler;
constexpr UINT_PTR profile = 295;

enum class Candidate {
    None,
    Waiting,
    Merged,
    Rebar
};
Candidate InspectFrame(const AdapterContextV1 *context) {
    if (!ValidContext(context) || context->adapterId != profile)
        return Candidate::None;
    const auto root = context->window;
    const auto thread = GetCurrentThreadId();
    if (GetWindowThreadProcessId(root, nullptr) != thread || GetAncestor(root, GA_ROOT) != root ||
        GetPropW(root, OwnerProperty) || GetPropW(root, OwnerLeaseProperty))
        return Candidate::None;
    const auto client = FindWindowExW(root, nullptr, L"MDIClient", nullptr);
    if (!client || GetWindowThreadProcessId(client, nullptr) != thread ||
        FindWindowExW(root, client, L"MDIClient", nullptr))
        return Candidate::None;
    auto menu = GetMenu(root);
    if (!menu && native_frame::MdiRebar(root, client))
        return Candidate::Rebar;
    const int count = GetMenuItemCount(menu);
    if (count < 1)
        return Candidate::None;
    for (UINT id = win32_mdi::Layout::first; id < win32_mdi::Layout::first + 3; ++id)
        if (GetMenuState(menu, id, MF_BYCOMMAND) != UINT(-1))
            return Candidate::None;

    win32_mdi::Row row;
    if (row.Match(root, client))
        return Candidate::Merged;
    // Subscribe before the first maximize only on a conventional popup bar.
    // Never treat a malformed, partial or disabled triplet as an empty bar.
    for (int i = 0; i < count; ++i) {
        auto item = win32_mdi::Item();
        if (!GetMenuItemInfoW(menu, i, TRUE, &item) || !win32_mdi::Row::BusinessPopup(item))
            return Candidate::None;
    }
    return Candidate::Waiting;
}

class Binding final : public win32_mdi::Session {
    HWND root, owner;
    win32_mdi::Caption strip;
    AdapterOwnerWatch watch;
    native_frame::DialogPresentation dialogs;
    HANDLE process{};
    HMENU temporary{};

    HWND group{}, document{};
    bool wanted{}, enabled{}, retiring{};
    static UINT RefreshBand() {
        static UINT message = RegisterWindowMessageW(L"Macdows.WindowChanger.MDI.RefreshBand.v1");
        return message;
    }

    // Only the dedicated minimize/restore/close band can be retired. Compare
    // localized accessible names with the frame's own system command labels.
    bool SystemGroup(HWND child, bool &close) const {
        if (!child || GetWindowThreadProcessId(child, nullptr) != GetCurrentThreadId() || GetWindow(child, GW_CHILD) ||
            !IsWindowEnabled(child))
            return false;
        winrt::com_ptr<IAccessible> acc;
        if (FAILED(AccessibleObjectFromWindow(child, DWORD(OBJID_CLIENT), IID_IAccessible, acc.put_void())) || !acc)
            return false;
        long count{};
        if (FAILED(acc->get_accChildCount(&count)) || count != 3)
            return false;
        auto sys = GetSystemMenu(root, FALSE);
        for (long i = 1; i <= 3; ++i) {
            VARIANT id{}, role{};
            id.vt = VT_I4;
            id.lVal = i;
            bool button =
                SUCCEEDED(acc->get_accRole(id, &role)) && role.vt == VT_I4 && role.lVal == ROLE_SYSTEM_PUSHBUTTON;
            VariantClear(&role);
            if (!button)
                return false;
            wchar_t label[128]{};
            if (!GetMenuStringW(sys, win32_mdi::Row::commands[i - 1], label, ARRAYSIZE(label), MF_BYCOMMAND))
                return false;
            auto end = label;
            for (auto c = label; *c && *c != L'\t' && *c != L'('; ++c)
                if (*c != L'&')
                    *end++ = *c;
            while (end != label && end[-1] == L' ')
                --end;
            *end = 0;
            BSTR name{};
            bool match = SUCCEEDED(acc->get_accName(id, &name)) && name && *label && !lstrcmpiW(name, label);
            SysFreeString(name);
            if (!match)
                return false;
            if (win32_mdi::Row::commands[i - 1] == SC_CLOSE) {
                VARIANT state{};
                close = SUCCEEDED(acc->get_accState(id, &state)) && state.vt == VT_I4 &&
                        !(state.lVal & (STATE_SYSTEM_UNAVAILABLE | STATE_SYSTEM_INVISIBLE));
                VariantClear(&state);
            }
        }
        return true;
    }
    HWND FindControls(HWND mdi, bool &close, bool *hidden = nullptr) const {
        auto host = GetWindow(root, GW_CHILD);
        if (host == mdi)
            host = GetWindow(host, GW_HWNDNEXT);
        if (!host)
            return nullptr;
        auto bar = FindWindowExW(host, nullptr, REBARCLASSNAMEW, nullptr);
        if (!bar || GetWindowThreadProcessId(bar, nullptr) != GetCurrentThreadId() ||
            SendMessageW(bar, RB_GETBANDCOUNT, 0, 0) != 3)
            return nullptr;
        HWND candidate{};
        for (int i = 0; i < 3; ++i) {
            REBARBANDINFOW band{sizeof(band), RBBIM_CHILD | RBBIM_STYLE};
            if (!SendMessageW(bar, RB_GETBANDINFOW, i, LPARAM(&band)) || !band.hwndChild ||
                GetParent(band.hwndChild) != bar)
                return nullptr;
            wchar_t cls[64]{};
            if (!GetClassNameW(band.hwndChild, cls, ARRAYSIZE(cls)))
                return nullptr;
            if (!lstrcmpiW(cls, TOOLBARCLASSNAMEW))
                continue;
            if (candidate)
                return nullptr;
            candidate = band.hwndChild;
            if (hidden)
                *hidden = (band.fStyle & RBBS_HIDDEN) != 0;
        }
        return SystemGroup(candidate, close) ? candidate : nullptr;
    }
    static LRESULT CALLBACK Original(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto &self = *reinterpret_cast<Binding *>(data);
        if (msg == WM_NCDESTROY) {
            self.group = nullptr;
            self.RebarClose(false);
            if (RefreshBand())
                PostMessageW(self.root, RefreshBand(), 0, 0);
            RemoveWindowSubclass(h, Original, profile);
        } else if (msg == WM_ENABLE && w && IsWindowEnabled(h)) {
            EnableWindow(h, FALSE);
            return 0;
        } else if (msg == WM_WINDOWPOSCHANGING && l) {
            auto &flags = reinterpret_cast<WINDOWPOS *>(l)->flags;
            if (!self.retiring && (flags & (SWP_SHOWWINDOW | SWP_HIDEWINDOW)))
                self.wanted = !!(flags & SWP_SHOWWINDOW);
            flags &= ~SWP_SHOWWINDOW;
        } else if (msg == WM_STYLECHANGING && w == WPARAM(GWL_STYLE) && l) {
            auto &style = *reinterpret_cast<STYLESTRUCT *>(l);
            if (!self.retiring && ((style.styleOld ^ style.styleNew) & WS_DISABLED))
                self.enabled = !(style.styleNew & WS_DISABLED);
            style.styleNew = (style.styleNew & ~WS_VISIBLE) | WS_DISABLED;
        }
        return DefSubclassProc(h, msg, w, l);
    }
    void RestoreGroup(bool show = true) {
        auto old = group;
        group = nullptr;
        if (!old || !RemoveWindowSubclass(old, Original, profile))
            return;
        EnableWindow(old, enabled);
        if (show && wanted)
            ShowWindow(old, SW_SHOWNA);
    }
    void UpdateGroup() {
        if (!temporary || document == Active())
            return;
        auto previous = document;
        document = Active();
        if (!document) {
            RebarClose(false);
            RestoreGroup(previous && IsZoomed(previous));
            if (Running() && !GetMenu(root))
                RefreshTitle();
            return;
        }
        if (group)
            return;
        bool close{};
        auto child = FindControls(GetParent(document), close);
        if (!child || !Running() || Active() != document ||
            !SetWindowSubclass(child, Original, profile, reinterpret_cast<DWORD_PTR>(this)))
            return;
        group = child;
        wanted = !!(GetWindowLongW(group, GWL_STYLE) & WS_VISIBLE);
        enabled = true;
        retiring = true;
        ShowWindow(group, SW_HIDE);
        if (group)
            EnableWindow(group, FALSE);
        retiring = false;
        if (group && document == Active())
            RebarClose(close);
    }

    bool SingleView(HWND mdi, HWND current) const {
        // A locked view is implemented as a maximized MDI child. Asking
        // USER32 to merge its menu would invent a second caption. A hidden
        // band alone is normal while an editable workspace is starting.
        const UINT state = GetMenuState(GetSystemMenu(current, FALSE), SC_CLOSE, MF_BYCOMMAND);
        if (state == UINT(-1) || !(state & MFS_DISABLED))
            return false;
        for (auto child = GetWindow(mdi, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
            if (child != current && (GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_MDICHILD))
                return false;
        bool close{}, hidden{};
        const auto controls = FindControls(mdi, close, &hidden);
        if (!controls || !hidden || (GetWindowLongW(controls, GWL_STYLE) & WS_VISIBLE))
            return false;

        // Restricted multi-document frames also start with Close disabled.
        // Their menu toolbar still exposes a second popup at the end. In
        // the single-view layout the final popup follows a hidden slot.
        const auto bar = GetParent(controls);
        for (HWND tool = nullptr; (tool = FindWindowExW(bar, tool, TOOLBARCLASSNAMEW, nullptr));) {
            if (!(GetWindowLongW(tool, GWL_STYLE) & TBSTYLE_LIST) ||
                GetWindowThreadProcessId(tool, nullptr) != GetCurrentThreadId())
                continue;
            const auto count = SendMessageW(tool, TB_BUTTONCOUNT, 0, 0);
            if (count < 3)
                return false;
            auto popup = [tool](WPARAM index, bool suppressed) {
                TBBUTTON item{};
                return SendMessageW(tool, TB_GETBUTTON, index, LPARAM(&item)) && (item.fsStyle & BTNS_DROPDOWN) &&
                       !(item.fsStyle & BTNS_SEP) && !!(item.fsState & TBSTATE_HIDDEN) == suppressed;
            };
            return popup(0, true) && popup(count - 2, true) && popup(count - 1, false);
        }
        return false;
    }

    bool PrepareBar(Candidate kind) {
        if (kind != Candidate::Rebar)
            return true;
        if (GetMenu(root))
            return false;
        temporary = CreateMenu();
        if (!temporary)
            return false;
        const auto mdi = FindWindowExW(root, nullptr, L"MDIClient", nullptr);
        // SetMenu alone misses a document maximized before attachment.
        // Ask USER32 to supply its real popup and command permissions.
        RebarMenu(temporary);
        auto current = reinterpret_cast<HWND>(SendMessageW(mdi, WM_MDIGETACTIVE, 0, 0));
        if (current && IsZoomed(current) && !(GetWindowLongW(current, GWL_STYLE) & WS_SYSMENU) &&
            !SingleView(mdi, current)) {
            SendMessageW(mdi, WM_MDISETMENU, reinterpret_cast<WPARAM>(temporary), 0);
        }
        return GetMenu(root) == temporary || (!GetMenu(root) && SetMenu(root, temporary));
    }
    void ReleaseBar() {
        if (!temporary || !IsMenu(temporary))
            return;
        // Never destroy a document's system popup along with our row.
        win32_mdi::Row row;
        if (GetMenuItemCount(temporary) != 0 &&
            !(GetMenu(root) == temporary && GetMenuItemCount(temporary) == 4 &&
              row.Match(root, FindWindowExW(root, nullptr, L"MDIClient", nullptr), false, temporary)))
            return;
        if (GetMenu(root) == temporary && !SetMenu(root, nullptr))
            return;
        if (GetMenuItemCount(temporary) == 4 && !RemoveMenu(temporary, 0, MF_BYPOSITION))
            return;
        DestroyMenu(temporary);
    }
    unsigned depth{};
    bool changing{true};

    // Session subclasses the frame, client and documents. A client callback
    // can destroy the frame, or run a nested loop while the controller exits.
    static void ActivityChanged(Session &session, bool entering) {
        auto &self = static_cast<Binding &>(session);
        if (entering) {
            ++self.depth;
        } else if (!--self.depth && !self.changing) {
            self.changing = true;
            self.UpdateGroup();
            self.changing = false;
            if (!self.Running())
                self.Release();
            else
                self.watch.Resume();
        }
    }

    static LRESULT CALLBACK Control(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR value) {
        auto &self = *reinterpret_cast<Binding *>(value);
        const bool busy = self.depth || self.changing;
        if ((msg == WM_ACTIVATE || msg >= 0xc000) &&
            self.dialogs.Handle(hwnd, self.owner, msg, w, l,
                                !self.changing && !self.retiring && !self.watch.ReleaseRequested()))
            return 0;
        // Reads are valid inside a host callback, even with a nonzero
        // dispatch depth. Never expose the partial bar during handoff.
        if (msg >= 0xc000 && msg == win32_mdi::NativePopupMessage()) {
            if (self.changing || w > INT_MAX)
                return 0;
            return reinterpret_cast<LRESULT>(self.NativePopupAt(reinterpret_cast<HMENU>(l), static_cast<int>(w)));
        }
        if (self.temporary && !self.group && self.Active() && msg == WM_THEMECHANGED && RefreshBand())
            PostMessageW(hwnd, RefreshBand(), 0, 0);
        if (self.temporary && msg >= 0xc000 && msg == RefreshBand()) {
            if (!busy && !self.group && self.Active()) {
                self.document = nullptr;
                ActivityChanged(self, true);
                ActivityChanged(self, false);
            }
            return 0;
        }
        if (msg == QueryMessage())
            return busy ? TransitionBusy : Acknowledged;
        if (msg == DiagnosticMessage()) {
            switch (static_cast<Metric>(w)) {
            case Metric::AdapterMode:
                return profile;
            case Metric::InlineKind:
                return !busy && self.strip.Active() && self.strip.Current() ? profile : 0;
            case Metric::ButtonCenterX:
            case Metric::ButtonCenterY:
                return busy ? 0 : self.strip.LampCenter(l, w == WPARAM(Metric::ButtonCenterX));
            case Metric::InlineWidth:
            case Metric::InlineHeight:
                return busy ? 0 : self.strip.LampExtent(w == WPARAM(Metric::InlineWidth));
            case Metric::InlineOriginalButtonsVisible:
            case Metric::InlineOriginalButtonsEnabled:
                return busy || !self.strip.Active() || (GetWindowLongW(hwnd, GWL_STYLE) & WS_DLGFRAME) != 0;
            default:
                return 0;
            }
        }
        if (msg == DetachMessage()) {
            if (reinterpret_cast<HWND>(w) != self.owner || !self.watch.Matches(l))
                return 0;
            if (busy)
                return TransitionBusy;
            return self.Release() ? Acknowledged : 0;
        }
        if (self.watch.Take(msg, w, l)) {
            if (self.watch.ReleaseRequested() || !IsWindow(self.owner) ||
                WaitForSingleObject(self.process, 0) == WAIT_OBJECT_0) {
                if (busy)
                    self.watch.Defer();
                else
                    self.Release();
            }
            return 0;
        }
        if (msg == WM_MOUSEMOVE || (msg == WM_NCMOUSEMOVE && !caption_input::IsButton(w)) || msg == WM_SETCURSOR ||
            msg == WM_PAINT || msg == WM_ERASEBKGND || msg == WM_TIMER)
            return DefSubclassProc(hwnd, msg, w, l);
        // Keep the binding alive through nested application callbacks, even
        // if a frame lamp closes the window from inside WM_COMMAND.
        ActivityChanged(self, true);
        const auto result = self.strip.Dispatch(msg, w, l);
        ActivityChanged(self, false);
        return result;
    }

    bool Release() {
        changing = true;
        if (!Stop()) {
            changing = false;
            return false;
        }
        RestoreGroup();
        ReleaseBar();
        RemoveWindowSubclass(root, Control, profile);
        if (GetPropW(root, OwnerProperty) == owner) {
            for (auto key : {OwnerProperty, AdapterProperty, AttachTimingProperty, SynchronousStartupProperty})
                RemovePropW(root, key);
        }
        watch.Stop();
        if (process)
            CloseHandle(process);
        delete this;
        return true;
    }

  public:
    Binding(const AdapterContextV1 &context, Candidate kind)
        : root(context.window), owner(context.owner), strip(root, kind == Candidate::Rebar) {
        activity = ActivityChanged;
        externalHost = true;
    }
#ifdef STYLER_MFC_DOCUMENT
    template <bool Rebar> static void WINAPI DocumentLayout(HWND doc, BOOL add) {
        // Delay the MFC dependency until the document has a supported body.
        if (add && !GetModuleHandleW(L"mfc140u.dll") && !(Rebar && GetModuleHandleW(L"mfc42u.dll")) &&
            !mdi_workspace::Pages{}.Match(doc))
            return;
        if (!add && !GetModuleHandleW(STYLER_MFC_DOCUMENT))
            return;
        static auto bridge = []() -> DocumentHook {
            HMODULE module{};
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                    reinterpret_cast<LPCWSTR>(InspectFrame), &module))
                return nullptr;
            std::wstring file(32768, L'\0');
            const auto length = GetModuleFileNameW(module, file.data(), DWORD(file.size()));
            if (!length || length >= file.size())
                return nullptr;
            file.resize(length);
            file.resize(file.find_last_of(L'\\') + 1);
            file += STYLER_MFC_DOCUMENT;
            auto dll = LoadLibraryExW(file.c_str(), nullptr,
                                      LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
            return dll ? reinterpret_cast<DocumentHook>(GetProcAddress(dll, "MacdowsMfcMdiDocumentV1")) : nullptr;
        }();
        if (bridge)
            bridge(doc, add);
    }
#endif
    DWORD Attach(Candidate kind) {
#ifdef STYLER_MFC_DOCUMENT
        documentHook = kind == Candidate::Rebar ? DocumentLayout<true> : DocumentLayout<false>;
#endif
        DWORD pid{};
        GetWindowThreadProcessId(owner, &pid);
        process = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (!process || !watch.Start(root, process, owner) || !PrepareBar(kind) || !Start(root) || !Running() ||
            (kind == Candidate::Merged && !Active()) || watch.ReleaseRequested() ||
            GetPropW(root, RequestProperty) != owner || GetPropW(root, OwnerProperty) ||
            !SetWindowSubclass(root, Control, profile, reinterpret_cast<DWORD_PTR>(this)) ||
            !SetPropW(root, OwnerProperty, owner)) {
            Release();
            return ERROR_NOT_SUPPORTED;
        }
        caption = &strip;
        RefreshTitle();
        UpdateGroup();
        if (strip.Active())
            DrawMenuBar(root);
        // The host can finish creating bands after its first show handler.
        if (temporary && Active() && !group && RefreshBand())
            PostMessageW(root, RefreshBand(), 0, 0);
        if (!Running() || (kind == Candidate::Rebar && !strip.Active()) || watch.ReleaseRequested() ||
            GetPropW(root, OwnerProperty) != owner) {
            Release();
            return ERROR_NOT_SUPPORTED;
        }
        changing = false;
        watch.Resume();
        return ERROR_SUCCESS;
    }
};
} // namespace

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *context) {
    return InspectFrame(context) == Candidate::None ? ERROR_NOT_SUPPORTED : ERROR_SUCCESS;
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *context) {
    const auto kind = InspectFrame(context);
    if (kind == Candidate::None || GetPropW(context->window, styler::RequestProperty) != context->owner)
        return ERROR_NOT_SUPPORTED;
    auto *binding = new (std::nothrow) Binding(*context, kind);
    return binding ? binding->Attach(kind) : ERROR_NOT_ENOUGH_MEMORY;
}
