#pragma once
#include "island-title.h"
#include "native-dwm-caption.h"
#include "native-caption-access.h"
#include <commctrl.h>

// For a desktop island with a dedicated sibling HWND whose original WndProc
// owns the caption-button hit codes. Supply this HWND and the original actions
// from the host, never by searching a window tree for an arbitrary overlay.
namespace styler::island {
class DragCaption final : public std::enable_shared_from_this<DragCaption> {
    HWND frame{}, bridge{}, drag{};
    DwmCaption border;
    winrt::com_ptr<IAccessible> hiddenTitle;
    bool acquired{}, registered{};
    std::weak_ptr<Title> binding;
    std::function<bool()> disconnected;
    DragCaption() = default;
    bool SameIsland() const noexcept {
        return frame && bridge && GetParent(bridge) == frame && GetAncestor(bridge, GA_ROOT) == frame &&
               GetWindowThreadProcessId(frame, nullptr) == GetCurrentThreadId() &&
               GetWindowThreadProcessId(bridge, nullptr) == GetCurrentThreadId();
    }
    bool Siblings() const noexcept {
        return drag && drag != bridge && GetParent(drag) == frame && SameIsland() &&
               (GetWindowLongW(drag, GWL_STYLE) & WS_CHILD) &&
               GetWindowThreadProcessId(drag, nullptr) == GetCurrentThreadId();
    }
    bool Connected() const noexcept {
        DWORD_PTR data{};
        if (!drag)
            return disconnected && SameIsland();
        return Siblings() && GetWindowSubclass(drag, Route, 1, &data) && data == DWORD_PTR(this);
    }
    // The frame owns the compositor attributes. A sibling owns the drag
    // messages and may be replaced without replacing the frame or the row.
    void Acquire(bool take) noexcept {
        acquired = take;
        if (registered)
            border.Update(frame, take);
    }
    static LRESULT CALLBACK FrameProc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto self = reinterpret_cast<DragCaption *>(data)->weak_from_this().lock();
        if (!self)
            return DefSubclassProc(h, msg, w, l);
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(h, FrameProc, id);
            self->registered = self->acquired = false;
            self->border.Forget(h);
            self->frame = nullptr;
        } else if (self->acquired) {
            if (msg == WM_GETOBJECT && LONG(l) == OBJID_TITLEBAR && self->Connected()) {
                if (auto result = HiddenCaption::Reply(w, self->hiddenTitle))
                    return result;
            }
            LRESULT reply{};
            if (caption_input::RetiredMessage(h, msg, w, l, reply))
                return reply;
        }
        const auto result = DefSubclassProc(h, msg, w, l);
        if (self->registered && self->acquired) {
            if (DwmCaption::RefreshMessage(msg))
                self->border.Refresh(h, self->Connected());
            else if (msg == WM_NCHITTEST && DwmCaption::RetiredHit(h, w, l, result) && self->Connected())
                return HTCAPTION;
        }
        return result;
    }
    static LRESULT CALLBACK Route(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto self = reinterpret_cast<DragCaption *>(data)->weak_from_this().lock();
        if (!self)
            return DefSubclassProc(h, msg, w, l);
        if (msg == WM_NCDESTROY || (msg == WM_WINDOWPOSCHANGED && !self->Siblings())) {
            RemoveWindowSubclass(h, Route, id);
            self->drag = nullptr;
            // Only an owner watching for a new child can keep this exact
            // title live during a gap. A reparented input window still
            // exists and must always receive its original controls back.
            bool keep = false;
            if (msg == WM_NCDESTROY && self->disconnected && self->SameIsland()) {
                try {
                    keep = self->disconnected();
                } catch (...) {
                }
            }
            if (!keep) {
                self->Acquire(false);
                self->disconnected = {};
                if (auto title = self->binding.lock())
                    title->Close();
            }
        } else if (self->acquired) {
            if (msg == WM_NCHITTEST) {
                // Let the host own resizing, borders, and the drag area.
                auto hit = DefSubclassProc(h, msg, w, l);
                return caption_input::IsButton(hit) && self->acquired && self->Connected() ? HTCAPTION : hit;
            }
            LRESULT reply{};
            if (caption_input::RetiredMessage(h, msg, w, l, reply))
                return reply;
        }
        return DefSubclassProc(h, msg, w, l);
    }

  public:
    ~DragCaption() {
        if (registered) {
            RemoveWindowSubclass(frame, FrameProc, 1);
            border.Update(frame, false);
        }
        if (drag)
            RemoveWindowSubclass(drag, Route, 1);
    }
    DragCaption(DragCaption const &) = delete;
    DragCaption &operator=(DragCaption const &) = delete;
    static std::shared_ptr<Title> Attach(x::Hosting::DesktopWindowXamlSource const &source, HWND dragWindow,
                                         c::Grid const &row, c::Button const &close, c::Button const &minimize,
                                         c::Button const &maximizeRestore,
                                         std::function<void(c::Button const &)> invoke,
                                         std::function<bool()> disconnected = {},
                                         std::function<bool(size_t)> enabled = {}) noexcept {
        try {
            if (!source || (!dragWindow && !disconnected) || !row || !row.Dispatcher().HasThreadAccess() || !close ||
                !minimize || !maximizeRestore || !invoke)
                return {};
            auto route = std::shared_ptr<DragCaption>(new DragCaption);
            winrt::check_hresult(source.as<IDesktopWindowXamlSourceNative>()->get_WindowHandle(&route->bridge));
            route->frame = GetParent(route->bridge);
            DWORD_PTR previous{};
            if (!route->SameIsland() || GetWindowSubclass(route->frame, FrameProc, 1, &previous))
                return {};
            if (dragWindow) {
                DWORD_PTR existing{};
                if (GetWindowSubclass(dragWindow, Route, 1, &existing))
                    return {};
                route->drag = dragWindow;
                if (!route->Siblings() || !SetWindowSubclass(dragWindow, Route, 1, DWORD_PTR(route.get())))
                    return {};
            } else {
                // The owner is already waiting for a replacement input surface.
                // The new bridge has a complete title that can render first.
                route->disconnected = std::move(disconnected);
            }
            if (!SetWindowSubclass(route->frame, FrameProc, 1, DWORD_PTR(route.get())))
                return {};
            route->registered = true;
            auto title = Title::Attach(source, row, close, minimize, maximizeRestore,
                                       {[route, invoke = std::move(invoke)](c::Button const &button) {
                                            if (route->acquired && route->Connected())
                                                invoke(button);
                                        },
                                        [route](bool take) {
                                            if (take && !route->Connected())
                                                return false;
                                            route->Acquire(take);
                                            return true;
                                        },
                                        std::move(enabled)});
            if (!title || !route->acquired || !route->Connected())
                return {};
            route->binding = title;
            if (dragWindow)
                route->disconnected = std::move(disconnected);
            return title;
        } catch (...) {
            return {};
        }
    }
};
} // namespace styler::island
