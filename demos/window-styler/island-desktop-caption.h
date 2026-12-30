#pragma once
#include "island-title.h"
#include "native-caption-access.h"
#include "native-caption-frame.h"
#include "native-dwm-caption.h"
#include <optional>
#include <wincodec.h>
#pragma comment(lib, "gdi32.lib")
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>
#pragma comment(lib, "windowscodecs.lib")

// DesktopWindowXamlSource hosts with an existing full-width XAML title and
// a standard USER32 caption. The host retains its existing drag target.
// No change to a CoreWindow or to a plain Win32 window without that title.
namespace styler::island {
class DesktopCaption final : public std::enable_shared_from_this<DesktopCaption> {
    using State = NavigationCaption::State;
    HWND window{}, bridge{};
    NativeCaptionFrame frame;
    DwmCaption dwmCaption;
    std::weak_ptr<Title> title;
    winrt::com_ptr<IAccessible> hidden;
    bool glassBand{}, changing{}, acquired{}, zoomed{}, iconic{};
    SystemZoomMenu zoomMenu;
    mutable InitialZoomMenu initialMenu;
    int pendingVisibility{-1};
    // The native host can reserve an icon slot *outside* its XAML row.
    // Dock the title source at the parent layout origin. Keep the original
    // host's vertical alignment, size, stacking order and latest restore slot.
    std::optional<LONG> hostStart;
    c::Image captionIcon{nullptr};
    bool readingIcon{};
    // Copy the borrowed native icon into the existing row. The host owns
    // its HICON and can replace or destroy it immediately after WM_SETICON.
    void RefreshIcon() noexcept {
        if (!captionIcon || readingIcon || !SameWindow())
            return;
        readingIcon = true;
        try {
            auto icon = reinterpret_cast<HICON>(SendMessageW(window, WM_GETICON, ICON_SMALL2, GetDpiForWindow(window)));
            if (!icon)
                icon = reinterpret_cast<HICON>(SendMessageW(window, WM_GETICON, ICON_SMALL, 0));
            if (!icon)
                icon = reinterpret_cast<HICON>(GetClassLongPtrW(window, GCLP_HICONSM));
            if (!icon)
                icon = reinterpret_cast<HICON>(SendMessageW(window, WM_GETICON, ICON_BIG, 0));
            if (!icon)
                icon = reinterpret_cast<HICON>(GetClassLongPtrW(window, GCLP_HICON));
            x::Media::Imaging::WriteableBitmap bitmap{nullptr};
            if (icon && SameWindow()) {
                winrt::com_ptr<IWICImagingFactory> factory;
                winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                                      IID_PPV_ARGS(factory.put())));
                winrt::com_ptr<IWICBitmap> image;
                winrt::check_hresult(factory->CreateBitmapFromHICON(icon, image.put()));
                winrt::com_ptr<IWICBitmapSource> pixels;
                winrt::check_hresult(WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, image.get(), pixels.put()));
                UINT width{}, height{};
                winrt::check_hresult(pixels->GetSize(&width, &height));
                if (width && height && width <= 512 && height <= 512) {
                    bitmap = x::Media::Imaging::WriteableBitmap(width, height);
                    auto buffer = bitmap.PixelBuffer();
                    winrt::check_hresult(pixels->CopyPixels(nullptr, width * 4, buffer.Capacity(), buffer.data()));
                    bitmap.Invalidate();
                }
            }
            captionIcon.Source(bitmap);
            captionIcon.Visibility(bitmap ? x::Visibility::Visible : x::Visibility::Collapsed);
        } catch (...) {
            try {
                captionIcon.Visibility(x::Visibility::Collapsed);
            } catch (...) {
            }
        }
        readingIcon = false;
    }
    // On a system backdrop, USER32 can leave opaque resize-frame paint
    // over the glass after WS_CAPTION is retired. Clear the exposed backing
    // surface to transparent black. USER32 clips out all child content.
    void ClearGlass() const noexcept {
        if (!glassBand || changing || !Suppressed() || IsIconic(window) || !IsWindowVisible(bridge))
            return;
        DWM_SYSTEMBACKDROP_TYPE material{};
        if (FAILED(DwmGetWindowAttribute(window, DWMWA_SYSTEMBACKDROP_TYPE, &material, sizeof(material))) ||
            (material != DWMSBT_MAINWINDOW && material != DWMSBT_TABBEDWINDOW))
            return;
        const auto dc = GetDCEx(window, nullptr, DCX_CACHE | DCX_CLIPSIBLINGS | DCX_CLIPCHILDREN);
        if (!dc)
            return;
        RECT clip{};
        if (GetClipBox(dc, &clip) > NULLREGION)
            FillRect(dc, &clip, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        ReleaseDC(window, dc);
    }
    bool DockTitle() noexcept {
        if (!glassBand)
            return true;
        POINT origin{};
        if (!ClientToScreen(bridge, &origin) || !ScreenToClient(window, &origin))
            return false;
        hostStart = origin.x;
        RefreshIcon();
        return origin.x == 0 || SetWindowPos(bridge, nullptr, 0, origin.y, 0, 0,
                                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    void UndockTitle() noexcept {
        const auto start = std::exchange(hostStart, std::nullopt);
        POINT origin{};
        if (start && *start && bridge && GetParent(bridge) == window && ClientToScreen(bridge, &origin) &&
            ScreenToClient(window, &origin) && !origin.x)
            SetWindowPos(bridge, nullptr, *start, origin.y, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    bool WaitingForShow() const noexcept {
        if (!SameWindow())
            return false;
        // The host can show its tab strip before it restores the native
        // frame. A failed Acquire here would discard every XAML observer.
        constexpr DWORD mask = WS_CAPTION | WS_SYSMENU;
        if (!acquired && !title.expired() && (GetWindowLongW(window, GWL_STYLE) & mask) != mask)
            return true;
        return pendingVisibility < 0 ? !(GetWindowLongW(bridge, GWL_STYLE) & WS_VISIBLE) : !pendingVisibility;
    }

    bool Attached() const noexcept {
        DWORD_PTR data{};
        return window && GetWindowSubclass(window, Procedure, 1, &data) && data == DWORD_PTR(this);
    }
    bool SameWindow() const noexcept {
        return bridge && window && GetParent(bridge) == window && GetAncestor(bridge, GA_ROOT) == window &&
               GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId() &&
               !(GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_CONTEXTHELP);
    }
    bool Suppressed() const noexcept {
        constexpr DWORD mask = WS_CHILD | WS_CAPTION | WS_SYSMENU;
        return acquired && Attached() && SameWindow() && frame.retiredDialogFrame &&
               (GetWindowLongW(window, GWL_STYLE) & mask) == (WS_BORDER | WS_SYSMENU);
    }
    static bool Reframe(HWND hwnd) noexcept {
        return SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                            SWP_FRAMECHANGED | SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE |
                                SWP_NOOWNERZORDER) != FALSE;
    }
    void Release() noexcept {
        zoomMenu = {};
        initialMenu = {};
        acquired = false;
        UndockTitle();
        if (!Attached())
            return;
        auto hwnd = window;
        changing = true;
        RemoveWindowSubclass(hwnd, Procedure, 1);
        const bool restore = frame.retiredDialogFrame;
        dwmCaption.Update(hwnd, false);
        frame.Restore(hwnd);
        if (restore && IsWindow(hwnd))
            Reframe(hwnd);
        changing = false;
    }
    // Follow only the host-designated title source. Its siblings may
    // have independent visibility, input state and lifetimes.
    static LRESULT CALLBACK BridgeProc(HWND child, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        if (msg == WM_WINDOWPOSCHANGING && l) {
            auto self = reinterpret_cast<DesktopCaption *>(data)->weak_from_this().lock();
            auto result = DefSubclassProc(child, msg, w, l);
            auto &pos = *reinterpret_cast<WINDOWPOS *>(l);
            if (self && self->hostStart && self->bridge == child && self->SameWindow() && !(pos.flags & SWP_NOMOVE) &&
                pos.x) {
                self->hostStart = pos.x;
                pos.x = 0;
            }
            return result;
        }
        // With an invisible parent, ShowWindow sends WM_SHOWWINDOW before
        // writing WS_VISIBLE and can omit WM_WINDOWPOSCHANGED altogether.
        const bool early = msg == WM_SHOWWINDOW && !l && !IsWindowVisible(GetParent(child));
        if (!early && msg != WM_NCDESTROY && msg != WM_ENABLE &&
            !(msg == WM_WINDOWPOSCHANGED && l &&
              (reinterpret_cast<WINDOWPOS *>(l)->flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW))))
            return DefSubclassProc(child, msg, w, l);
        auto self = reinterpret_cast<DesktopCaption *>(data)->weak_from_this().lock();
        if (self && msg == WM_NCDESTROY) {
            RemoveWindowSubclass(child, BridgeProc, id);
            self->bridge = nullptr;
            if (auto binding = self->title.lock())
                binding->Close();
        }
        auto result = DefSubclassProc(child, msg, w, l);
        if (self && self->bridge && !self->changing) {
            auto previous = self->pendingVisibility;
            if (early)
                self->pendingVisibility = !!w;
            if (auto binding = self->title.lock())
                binding->RefreshCommands();
            self->pendingVisibility = previous;
        }
        return result;
    }
    // The routing subclass goes away when XAML yields the title. A host
    // may restore the native frame last, without touching XAML again.
    static LRESULT CALLBACK FrameChanged(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        if (msg == WM_NCDESTROY)
            RemoveWindowSubclass(hwnd, FrameChanged, id);
        if (msg != WM_STYLECHANGED || w != WPARAM(GWL_STYLE) || !l)
            return DefSubclassProc(hwnd, msg, w, l);
        constexpr DWORD mask = WS_CAPTION | WS_SYSMENU;
        const auto &style = *reinterpret_cast<const STYLESTRUCT *>(l);
        if ((style.styleOld & mask) != mask && (style.styleNew & mask) == mask) {
            auto self = reinterpret_cast<DesktopCaption *>(data)->weak_from_this().lock();
            if (self && !self->acquired && !self->changing && self->SameWindow())
                if (auto binding = self->title.lock())
                    binding->RefreshCommands();
        }
        return DefSubclassProc(hwnd, msg, w, l);
    }
    bool Acquire() noexcept {
        constexpr DWORD mask = WS_CHILD | WS_CAPTION | WS_SYSMENU;
        DWORD_PTR data{};
        if (changing || acquired || !SameWindow() ||
            (GetWindowLongW(window, GWL_STYLE) & mask) != (WS_CAPTION | WS_SYSMENU) ||
            GetWindowSubclass(window, Procedure, 1, &data) || !GetSystemMenu(window, FALSE) ||
            !SetWindowSubclass(window, Procedure, 1, DWORD_PTR(this)))
            return false;
        initialMenu.Capture(window);
        changing = true;
        // The glass band is already client area. During initial show the
        // host rejects nested WINDOWPOS changes and will size its own islands.
        const bool initialGlass = glassBand && !(GetWindowLongW(window, GWL_STYLE) & WS_VISIBLE);
        acquired = frame.RetireProxy(window) && Attached() && (initialGlass || Reframe(window)) && DockTitle();
        changing = false;
        if (Suppressed()) {
            dwmCaption.Update(window, true);
            if (glassBand && !initialGlass)
                RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
            zoomed = !!IsZoomed(window);
            iconic = !!IsIconic(window);
            return true;
        }
        Release();
        return false;
    }
    UINT Command(size_t role) const noexcept {
        return !role ? SC_CLOSE : role == 1 ? SC_MINIMIZE : IsZoomed(window) ? SC_RESTORE : SC_MAXIMIZE;
    }
    State Query(size_t role) const noexcept {
        if (!SameWindow())
            return State::Absent;
        DWORD style = GetWindowLongW(window, GWL_STYLE);
        if (!(style & WS_SYSMENU) || (role == 1 && !(style & WS_MINIMIZEBOX)) ||
            (role == 2 && !(style & WS_MAXIMIZEBOX)))
            return State::Absent;
        if (!IsWindowEnabled(window) || !IsWindowEnabled(bridge))
            return State::Disabled;
        return !initialMenu.Enabled(window, Command(role)) || (!role && (GetClassLongW(window, GCL_STYLE) & CS_NOCLOSE))
                   ? State::Disabled
                   : State::Enabled;
    }
    void Invoke(size_t role) const noexcept {
        if (!Suppressed() || !IsWindowEnabled(window) || !IsWindowVisible(bridge) || IsIconic(window) ||
            Query(role) != State::Enabled)
            return;
        SendMessageW(window, WM_SYSCOMMAND, Command(role), 0);
    }
    static LRESULT CALLBACK Procedure(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto self = reinterpret_cast<DesktopCaption *>(data)->weak_from_this().lock();
        if (!self)
            return DefSubclassProc(hwnd, msg, w, l);
        const auto result = Dispatch(self, hwnd, msg, w, l, id, data);
        if (DwmCaption::RefreshMessage(msg) && self->acquired && !self->changing && self->Attached())
            self->dwmCaption.Refresh(hwnd, self->Suppressed());
        return result;
    }
    static LRESULT Dispatch(const std::shared_ptr<DesktopCaption> &self, HWND hwnd, UINT msg, WPARAM w, LPARAM l,
                            UINT_PTR id, DWORD_PTR data) {
        if ((msg == WM_ENTERMENULOOP || msg == WM_INITMENU || msg == WM_INITMENUPOPUP || msg == WM_EXITMENULOOP) &&
            self->acquired && !self->changing)
            self->zoomMenu.Observe(hwnd, msg, w);
        if (self->acquired && !self->changing) {
            if (msg == WM_STYLECHANGED && w == WPARAM(GWL_STYLE))
                self->dwmCaption.Update(hwnd, self->Suppressed());
            LRESULT reply{};
            if (self->frame.retiredDialogFrame && caption_input::RetiredMessage(hwnd, msg, w, l, reply))
                return reply;
            if (msg == WM_NCHITTEST) {
                const auto hit = DefSubclassProc(hwnd, msg, w, l);
                return DwmCaption::RetiredHit(hwnd, w, l, hit) && self->Suppressed() ? HTCAPTION : hit;
            }
        }
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(hwnd, Procedure, id);
            self->dwmCaption.Forget(hwnd);
            self->window = nullptr;
            self->frame = {};
            self->acquired = false;
            if (auto binding = self->title.lock())
                binding->Close();
        } else if (msg == WM_STYLECHANGING && w == WPARAM(GWL_STYLE) && l) {
            return NativeCaptionFrame::AfterStyle(hwnd, w, l, Procedure, id, data,
                                                  [&self](STYLESTRUCT &style) { self->frame.GuardRefresh(style); });
        } else if (self->glassBand && msg == WM_NCCALCSIZE && l && self->frame.retiredDialogFrame && !IsZoomed(hwnd) &&
                   !IsIconic(hwnd)) {
            // The composed title originally extended to the top of the normal
            // frame. USER32 otherwise reintroduces a strip above the islands.
            auto &client = w ? reinterpret_cast<NCCALCSIZE_PARAMS *>(l)->rgrc[0] : *reinterpret_cast<RECT *>(l);
            const auto top = client.top;
            const auto result = DefSubclassProc(hwnd, msg, w, l);
            if (self->frame.retiredDialogFrame && self->Attached())
                client.top = top;
            return result;
        } else if (self->glassBand && (msg == WM_PAINT || msg == WM_NCPAINT || msg == WM_ERASEBKGND ||
                                       msg == WM_NCACTIVATE || msg == WM_DWMCOMPOSITIONCHANGED)) {
            const auto result = DefSubclassProc(hwnd, msg, w, l);
            self->ClearGlass();
            return result;
        } else if (msg == WM_GETMINMAXINFO && l) {
            return self->frame.AfterLimits(hwnd, w, l, Procedure, id, data);
        } else if (msg == WM_GETOBJECT && LONG(l) == OBJID_TITLEBAR && self->Suppressed()) {
            if (const auto result = styler::HiddenCaption::Reply(w, self->hidden))
                return result;
        } else if (self->glassBand && (msg == WM_SETICON || msg == WM_DPICHANGED)) {
            auto result = DefSubclassProc(hwnd, msg, w, l);
            if (self->Suppressed())
                self->RefreshIcon();
            self->ClearGlass();
            return result;
        } else if (msg == WM_STYLECHANGED || msg == WM_SIZE || msg == WM_THEMECHANGED || msg == WM_EXITMENULOOP ||
                   msg == WM_ENABLE) {
            auto result = DefSubclassProc(hwnd, msg, w, l);
            if (!self->acquired || self->changing || !self->Attached())
                return result;
            if (msg == WM_SIZE || msg == WM_THEMECHANGED)
                self->ClearGlass();
            if (msg == WM_SIZE) {
                const bool zoom = !!IsZoomed(hwnd), icon = !!IsIconic(hwnd);
                if (zoom == self->zoomed && icon == self->iconic)
                    return result;
                self->zoomed = zoom;
                self->iconic = icon;
            }
            if (auto binding = self->title.lock())
                binding->RefreshCommands();
            return result;
        }
        return DefSubclassProc(hwnd, msg, w, l);
    }

  public:
    ~DesktopCaption() {
        if (window)
            RemoveWindowSubclass(window, FrameChanged, UINT_PTR(this));
        if (bridge)
            RemoveWindowSubclass(bridge, BridgeProc, UINT_PTR(this));
    }
    // Create a fresh set of callbacks for each binding on the island thread.
    static NavigationCaption Commands(x::Hosting::DesktopWindowXamlSource const &source, winrt::hstring close,
                                      winrt::hstring minimize, winrt::hstring maximizeRestore, bool glassBand = false) {
        auto host = std::make_shared<DesktopCaption>();
        if (!source || FAILED(source.as<IDesktopWindowXamlSourceNative>()->get_WindowHandle(&host->bridge)))
            return {};
        host->glassBand = glassBand;
        if (glassBand) {
            host->captionIcon = c::Image();
            host->captionIcon.Width(16);
            host->captionIcon.Height(16);
            host->captionIcon.Margin({4, 0, 6, 0});
            host->captionIcon.VerticalAlignment(x::VerticalAlignment::Center);
            host->captionIcon.IsHitTestVisible(false);
            host->captionIcon.Visibility(x::Visibility::Collapsed);
        }
        host->window = GetParent(host->bridge);
        if (!host->SameWindow() ||
            !SetWindowSubclass(host->window, FrameChanged, UINT_PTR(host.get()), DWORD_PTR(host.get())) ||
            !SetWindowSubclass(host->bridge, BridgeProc, UINT_PTR(host.get()), DWORD_PTR(host.get())))
            return {};
        auto action = [&](size_t role, winrt::hstring name) -> NavigationCaption::Action {
            return {name, [host, role] { host->Invoke(role); }, [host, role] { return host->Query(role); }};
        };
        return {action(0, close),
                action(1, minimize),
                action(2, maximizeRestore),
                [host](bool take) {
                    if (take)
                        return host->Acquire();
                    host->Release();
                    return true;
                },
                [host] { return host->Suppressed(); },
                source,
                [host](std::weak_ptr<Title> binding) { host->title = binding; },
                [host] { return host->WaitingForShow(); },
                host->captionIcon};
    }
};
} // namespace styler::island
