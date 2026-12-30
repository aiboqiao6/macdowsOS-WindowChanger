// Adapter 298 uses only existing shared-MFC frame and Ribbon objects on
// their owning UI thread. Never construct a temporary wrapper for a HWND.
#include <afxwin.h>
#include "mfc-ribbon-live.h"
#include "mfc-ribbon-role.h"
#include "adapter-api.h"
#include "adapter-owner-watch.h"
#include <new>

namespace {
using namespace styler;
constexpr UINT_PTR profile = 298;

CMFCRibbonBar *Locate(HWND root) {
    const auto thread = GetCurrentThreadId();
    if (GetWindowThreadProcessId(root, nullptr) != thread || GetAncestor(root, GA_ROOT) != root)
        return nullptr;
    const HWND child = mfc::FrameRibbon(root);
    if (!child)
        return nullptr;
    auto *frame = CWnd::FromHandlePermanent(root);
    auto *candidate = CWnd::FromHandlePermanent(child);
    if (!frame || !candidate || candidate->GetRuntimeClass() != RUNTIME_CLASS(CMFCRibbonBar))
        return nullptr;
    auto *bar = static_cast<CMFCRibbonBar *>(candidate);
    // Only the main Ribbon registered with this frame owns the system
    // caption. The separate MDI tab commands belong to its active document.
    CMFCRibbonBar *main{};
    if (auto *single = DYNAMIC_DOWNCAST(CFrameWndEx, frame))
        main = single->GetRibbonBar();
    else if (auto *multi = DYNAMIC_DOWNCAST(CMDIFrameWndEx, frame))
        main = multi->GetRibbonBar();
    if (main != bar)
        return nullptr;
    auto *menu = bar->GetApplicationButton();
    if (!bar->IsReplaceFrameCaption() || !bar->IsTransparentCaption() || bar->IsWindows7Look() ||
        !bar->GetMainCategory() || (bar->GetHideFlags() & AFX_RIBBONBAR_HIDE_ALL) || !menu ||
        menu->GetRuntimeClass() != RUNTIME_CLASS(CMFCRibbonApplicationButton) || menu->GetRect().IsRectEmpty() ||
        menu->GetParentRibbonBar() != bar)
        return nullptr;
    return bar;
}

CMFCRibbonBar *Probe(const AdapterContextV1 *c) {
    if (!ValidContext(c) || c->adapterId != profile || GetPropW(c->window, OwnerProperty) ||
        GetPropW(c->window, OwnerLeaseProperty))
        return nullptr;
    return Locate(c->window);
}

class Binding {
    HWND root_, owner_, ribbon_{};
    AdapterOwnerWatch watch_;
    HANDLE process_{};
    mfc::ExistingRibbonTitle title_;
    unsigned depth_{};
    bool changing_{true}, closing_{}, queued_{};

    static UINT RebindMessage() {
        static const UINT message = RegisterWindowMessageW(L"Macdows.WindowChanger.MfcRibbon.Rebind.v1");
        return message;
    }
    // A new child is not necessarily in MFC's permanent map at WM_CREATE.
    // Coalesce just that construction sequence, with no repeating wakeup.
    void QueueRebind() {
        if (!ribbon_ && !queued_ && !closing_ && !changing_ && RebindMessage()) {
            auto lease = reinterpret_cast<LPARAM>(GetPropW(root_, OwnerLeaseProperty));
            if (lease && watch_.Matches(lease))
                queued_ = PostMessageW(root_, RebindMessage(), reinterpret_cast<WPARAM>(owner_), lease) != FALSE;
        }
    }
    bool Bind(CMFCRibbonBar &bar) {
        HWND hwnd = bar.GetSafeHwnd();
        if (!title_.Attach(bar))
            return false;
        if (closing_ || !SetWindowSubclass(hwnd, Control, profile, reinterpret_cast<DWORD_PTR>(this))) {
            title_.Detach();
            return false;
        }
        ribbon_ = hwnd;
        InvalidateRect(ribbon_, nullptr, FALSE);
        return true;
    }
    LRESULT Diagnostic(WPARAM w, LPARAM l) const {
        const auto key = static_cast<Metric>(w);
        if (key == Metric::AdapterMode)
            return profile;
        const auto slot = title_.CloseSlot();
        if (slot.IsRectEmpty()) {
            if (key == Metric::InlineOriginalButtonsVisible || key == Metric::InlineOriginalButtonsEnabled) {
                TITLEBARINFOEX info{sizeof(info)};
                SendMessageW(root_, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&info));
                const auto mask = STATE_SYSTEM_INVISIBLE |
                                  (key == Metric::InlineOriginalButtonsEnabled ? STATE_SYSTEM_UNAVAILABLE : 0);
                return !(info.rgstate[5] & mask);
            }
            return 0;
        }
        switch (key) {
        case Metric::InlineLeft:
            return slot.left;
        case Metric::InlineTop:
            return slot.top;
        case Metric::InlineWidth:
            return title_.RowWidth();
        case Metric::InlineHeight:
            return slot.Height();
        case Metric::ButtonCenterX:
        case Metric::ButtonCenterY: {
            // Read-only input diagnostics after MFC has laid out the row.
            CPoint point;
            if (l < 0 || l > 2 || !title_.DiagnosticPoint(static_cast<unsigned>(l), point))
                return 0;
            return key == Metric::ButtonCenterX ? point.x : point.y;
        }
        default:
            return 0;
        }
    }

    bool Release() {
        changing_ = closing_ = true;
        if (ribbon_)
            RemoveWindowSubclass(ribbon_, Control, profile);
        RemoveWindowSubclass(root_, Control, profile);
        title_.Detach();
        watch_.Stop();
        if (GetPropW(root_, OwnerProperty) == owner_)
            for (auto key : {OwnerProperty, AdapterProperty, AttachTimingProperty, SynchronousStartupProperty})
                RemovePropW(root_, key);
        if (process_)
            CloseHandle(process_);
        delete this;
        return true;
    }

    static LRESULT CALLBACK Control(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto &self = *reinterpret_cast<Binding *>(data);
        const bool root = h == self.root_;
        const bool busy = self.changing_ || self.depth_;
        if (root) {
            if (msg == QueryMessage())
                return busy ? TransitionBusy : Acknowledged;
            if (msg == DiagnosticMessage())
                return self.Diagnostic(w, l);
            if (msg == DetachMessage()) {
                if (reinterpret_cast<HWND>(w) != self.owner_ || !self.watch_.Matches(l))
                    return 0;
                if (busy)
                    return TransitionBusy;
                return self.Release() ? Acknowledged : 0;
            }
            if (self.watch_.Take(msg, w, l)) {
                if (self.watch_.ReleaseRequested() || !IsWindow(self.owner_) ||
                    WaitForSingleObject(self.process_, 0) == WAIT_OBJECT_0) {
                    if (busy)
                        self.watch_.Defer();
                    else
                        self.Release();
                }
                return 0;
            }
        }
        // Keep the binding alive through nested paint/layout, including
        // owner exit or frame destruction in an application callback.
        ++self.depth_;
        LRESULT result{};
        if (root && msg == RebindMessage() && l && self.watch_.Matches(l) && reinterpret_cast<HWND>(w) == self.owner_) {
            self.queued_ = false;
            if (!self.ribbon_ && !self.closing_ && !self.changing_) {
                self.changing_ = true;
                if (auto *bar = Locate(h); bar && self.Bind(*bar)) {
                    // Keep both control callbacks outside the new title's
                    // callbacks so a nested release waits for the whole layout.
                    RemoveWindowSubclass(h, Control, profile);
                    if (!SetWindowSubclass(h, Control, profile, data))
                        self.closing_ = true;
                }
                self.changing_ = false;
            }
        } else {
            if (root && (msg == WM_DESTROY || msg == WM_NCDESTROY))
                self.closing_ = true;
            if (msg == WM_NCDESTROY)
                RemoveWindowSubclass(h, Control, profile);
            result = DefSubclassProc(h, msg, w, l);
            if (!root && msg == WM_NCDESTROY) {
                self.ribbon_ = nullptr;
                self.QueueRebind();
            } else if (root && !self.ribbon_ &&
                       ((msg == WM_PARENTNOTIFY && LOWORD(w) == WM_CREATE &&
                         mfc::RibbonWindow(reinterpret_cast<HWND>(l))) ||
                        msg == WM_SHOWWINDOW || msg == WM_SIZE))
                self.QueueRebind();
        }
        if (!--self.depth_ && !self.changing_) {
            if (self.closing_)
                self.Release();
            else
                self.watch_.Resume();
        }
        return result;
    }

  public:
    explicit Binding(const AdapterContextV1 &c) : root_(c.window), owner_(c.owner) {}
    DWORD Attach(CMFCRibbonBar &bar) {
        DWORD pid{};
        GetWindowThreadProcessId(owner_, &pid);
        process_ = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (!process_ || !watch_.Start(root_, process_, owner_) || !Bind(bar) ||
            !SetWindowSubclass(root_, Control, profile, reinterpret_cast<DWORD_PTR>(this)) || closing_ ||
            watch_.ReleaseRequested() || GetPropW(root_, RequestProperty) != owner_ || GetPropW(root_, OwnerProperty) ||
            !SetPropW(root_, OwnerProperty, owner_)) {
            Release();
            return ERROR_NOT_SUPPORTED;
        }
        changing_ = false;
        watch_.Resume();
        return ERROR_SUCCESS;
    }
};
} // namespace

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *c) {
    return Probe(c) ? ERROR_SUCCESS : ERROR_NOT_SUPPORTED;
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *c) {
    auto *bar = Probe(c);
    if (!bar || GetPropW(c->window, styler::RequestProperty) != c->owner)
        return ERROR_NOT_SUPPORTED;
    auto *binding = new (std::nothrow) Binding(*c);
    return binding ? binding->Attach(*bar) : ERROR_NOT_ENOUGH_MEMORY;
}
