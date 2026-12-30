#pragma once
#include <commctrl.h>

struct NativeCaptionFrame {
    // A host can drop its entire frame and rebuild it later without
    // replacing the title layout. Only a live layout arms this guard.
    HWND guardedWindow{};
    bool retiredDialogFrame{};
    bool fixedPadding{};

    // The .NET client-side UIA proxy reads GetTitleBarInfo directly and
    // posts system commands even for offscreen controls. Break WS_CAPTION
    // only after the layout has suppressed the original buttons. Keep WS_BORDER, the
    // resize frame, system menu and all command capabilities. Never request
    // an extra frame recalculation during this handoff.
    bool RetireProxy(HWND parent, bool helpInLayout = false, bool keepPadding = false) noexcept {
        auto style = DWORD(GetWindowLongW(parent, GWL_STYLE));
        if (style & WS_CHILD)
            return true;
        guardedWindow = parent;
        if ((style & WS_CAPTION) != WS_CAPTION ||
            (!helpInLayout && (GetWindowLongW(parent, GWL_EXSTYLE) & WS_EX_CONTEXTHELP)))
            return true;
        retiredDialogFrame = true;
        // On verified fixed frames, retain DWM's invisible margins.
        // The owner keeps the sizing command and every resize hit disabled.
        // A toolkit may allow maximize independently of interactive sizing.
        fixedPadding = keepPadding && !(style & WS_THICKFRAME);
        const DWORD next = (style & ~WS_DLGFRAME) | (fixedPadding ? WS_THICKFRAME : 0);
        return SetWindowLongW(parent, GWL_STYLE, LONG(next)) &&
               !(GetWindowLongW(parent, GWL_STYLE) & WS_DLGFRAME);
    }
    // Some frameworks complete WS_CAPTION in their own window procedure.
    // Give them the original request and filter the final style before it
    // reaches USER32. Never dereference the owner after a reentrant detach.
    template <class Apply>
    static LRESULT AfterStyle(HWND window, WPARAM w, LPARAM l, SUBCLASSPROC proc, UINT_PTR id, DWORD_PTR owner,
                              Apply apply) noexcept {
        return AfterStyle(
            window, w, l,
            [=] {
                DWORD_PTR current{};
                return GetWindowSubclass(window, proc, id, &current) && current == owner;
            },
            apply);
    }
    // A framework with its own lifetime registry can use it even when the
    // host's common-controls library has no named GetWindowSubclass export.
    template <class Attached, class Apply>
    static LRESULT AfterStyle(HWND window, WPARAM w, LPARAM l, Attached attached, Apply apply) noexcept {
        auto result = DefSubclassProc(window, WM_STYLECHANGING, w, l);
        if (attached())
            apply(*reinterpret_cast<STYLESTRUCT *>(l));
        return result;
    }
    // With WS_CAPTION retired, USER32 stops applying the work area to the
    // default maximized frame. Keep the original invisible resize margins.
    // Neither this message nor the work area participates in title layout.
    static bool WorkArea(MINMAXINFO &limits, const MONITORINFO &monitor) noexcept {
        const auto &display = monitor.rcMonitor;
        const auto &work = monitor.rcWork;
        auto pos = limits.ptMaxPosition;
        const auto size = limits.ptMaxSize;
        if (pos.x > 0 || pos.y > 0 || EqualRect(&display, &work) || IsRectEmpty(&work) || work.left < display.left ||
            work.right > display.right || work.top < display.top || work.bottom > display.bottom)
            return false;
        // The initial maximum may describe the primary monitor, even on
        // another display. Do not override application-defined limits.
        const auto width = size.x + 2LL * pos.x, height = size.y + 2LL * pos.y;
        if ((width != display.right - display.left || height != display.bottom - display.top) &&
            (width != GetSystemMetrics(SM_CXSCREEN) || height != GetSystemMetrics(SM_CYSCREEN)))
            return false;
        limits.ptMaxSize = {work.right - work.left - 2 * pos.x, work.bottom - work.top - 2 * pos.y};
        limits.ptMaxPosition = {pos.x + work.left - display.left, pos.y + work.top - display.top};
        return true;
    }
    bool DefaultFrame(HWND window) const noexcept {
        // Framed floating documents may also carry WS_POPUP. The original
        // caption's maximize capability decides which windows use rcWork.
        constexpr DWORD mask = WS_CHILD | WS_CAPTION | WS_MAXIMIZEBOX;
        return guardedWindow == window && retiredDialogFrame &&
               (DWORD(GetWindowLongW(window, GWL_STYLE)) & mask) == (WS_BORDER | WS_MAXIMIZEBOX);
    }
    LRESULT AfterLimits(HWND window, WPARAM w, LPARAM l, SUBCLASSPROC proc, UINT_PTR id,
                        DWORD_PTR owner) const noexcept {
        return AfterLimits(window, w, l, [=] {
            DWORD_PTR current{};
            return GetWindowSubclass(window, proc, id, &current) && current == owner;
        });
    }
    template <class Attached> LRESULT AfterLimits(HWND window, WPARAM w, LPARAM l, Attached attached) const noexcept {
        auto &limits = *reinterpret_cast<MINMAXINFO *>(l);
        const auto initial = limits;
        const auto result = DefSubclassProc(window, WM_GETMINMAXINFO, w, l);
        // A window procedure can close the window or relinquish its layout.
        if (attached() && DefaultFrame(window) && initial.ptMaxSize.x == limits.ptMaxSize.x &&
            initial.ptMaxSize.y == limits.ptMaxSize.y && initial.ptMaxPosition.x == limits.ptMaxPosition.x &&
            initial.ptMaxPosition.y == limits.ptMaxPosition.y) {
            MONITORINFO monitor{sizeof(monitor)};
            if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor))
                WorkArea(limits, monitor);
        }
        return result;
    }
    void GuardRefresh(STYLESTRUCT &style, bool helpInLayout = false) noexcept {
        if (!guardedWindow)
            return;
        if (fixedPadding) {
            // A complete fixed-frame refresh still wants the same invisible
            // margins. Never donate the temporary bit to a new child/style.
            if ((style.styleNew & (WS_CHILD | WS_CAPTION | WS_MAXIMIZEBOX | WS_THICKFRAME))
                == WS_CAPTION)
                style.styleNew |= WS_THICKFRAME;
            else if ((style.styleNew & (WS_CHILD | WS_BORDER | WS_THICKFRAME)) != (WS_BORDER | WS_THICKFRAME)) {
                style.styleNew &= ~WS_THICKFRAME;
                fixedPadding = false;
            }
        }
        if ((style.styleNew & WS_CHILD) || !(style.styleNew & WS_BORDER)) {
            // The host now owns the borderless style, even on detach.
            retiredDialogFrame = false;
            return;
        }
        if (!(style.styleNew & WS_DLGFRAME))
            return;
        if (!helpInLayout && (GetWindowLongW(guardedWindow, GWL_EXSTYLE) & WS_EX_CONTEXTHELP)) {
            if (fixedPadding) {
                style.styleNew &= ~WS_THICKFRAME;
                fixedPadding = false;
            }
            retiredDialogFrame = false;
            return;
        }
        // Suppress the returning caption in the original style transaction.
        // No second SetWindowLong or extra visible frame is required.
        retiredDialogFrame = true;
        style.styleNew &= ~WS_DLGFRAME;
    }
    void Restore(HWND parent) noexcept {
        guardedWindow = nullptr;
        if (retiredDialogFrame) {
            retiredDialogFrame = false;
            auto style = DWORD(GetWindowLongW(parent, GWL_STYLE));
            if ((style & (WS_CAPTION | WS_CHILD)) == WS_BORDER)
                SetWindowLongW(parent, GWL_STYLE, LONG((style | WS_DLGFRAME) & ~(fixedPadding ? WS_THICKFRAME : 0)));
            fixedPadding = false;
        }
    }
};
