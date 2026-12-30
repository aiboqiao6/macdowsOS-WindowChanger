#pragma once
#include "native-caption-input.h"
#include <dwmapi.h>
#ifdef _MSC_VER
#pragma comment(lib, "dwmapi.lib")
#endif
#include <cstring>

namespace styler {
#if defined(__MINGW32__) && !defined(DWMWA_COLOR_NONE)
// Older MinGW headers stop before Windows 11. DWM still decides at runtime.
inline constexpr DWORD DWMWA_BORDER_COLOR = 34;
inline constexpr COLORREF DWMWA_COLOR_NONE = 0xfffffffe, DWMWA_COLOR_DEFAULT = 0xffffffff;
#endif
// One instance per replacement title, used only on the owning UI thread.
// Never change the window's client margins, shadow or resize style.
struct DwmCaption {
    bool holding{}, retired{}, rounded{};
    static constexpr COLORREF hidden = DWMWA_COLOR_NONE;
    static bool LayoutMessage(UINT msg) noexcept {
        return msg == WM_DWMCOMPOSITIONCHANGED || msg == WM_DWMNCRENDERINGCHANGED || msg == WM_THEMECHANGED ||
               msg == WM_SETTINGCHANGE;
    }
    static bool RefreshMessage(UINT msg) noexcept {
        return LayoutMessage(msg) || msg == WM_DWMCOLORIZATIONCOLORCHANGED || msg == WM_ACTIVATE;
    }
    // Only a small COLORREF value crosses module boundaries. Do not store
    // function pointers, object addresses or handles to the adapter here.
    static constexpr wchar_t borderKey[] = L"Macdows.WindowStyler.Caption.Border.v1";
    // The toolkit may request the same rounding we temporarily selected.
    // Only restore automatic corners while we still own this choice.
    static constexpr wchar_t cornerKey[] = L"WindowChanger.Caption.AutomaticCorners.v1";
    static constexpr DWORD cornerPreference = 33;
    // Input retirement is independent of border color support.
    static constexpr wchar_t retiredKey[] = L"WindowChanger.Caption.Retired.v1";
    static bool Retired(HWND window) noexcept {
        const auto error = GetLastError();
        const bool active = Local(window) && GetPropW(window, retiredKey);
        SetLastError(error);
        return active;
    }
    // The host can set its theme before a caption exists. Keep that intent
    // separate from the active border lease, including between remounts.
    static constexpr wchar_t hostBorderKey[] = L"WindowChanger.Host.BorderColor.v1";
    // The Windows 11 caption and text colors can be write-only. Keep only
    // successful writes through this host's route, even before attachment.
    static constexpr wchar_t hostCaptionKey[] = L"WindowChanger.Host.CaptionColor.v1";
    static constexpr wchar_t hostTextKey[] = L"WindowChanger.Host.TextColor.v1";
    static constexpr wchar_t hostDarkKey[] = L"WindowChanger.Host.ImmersiveDark.v1";
    static constexpr wchar_t palettePendingKey[] = L"WindowChanger.Caption.PalettePending.v1";
    static UINT PaletteMessage() noexcept {
        static const UINT message = RegisterWindowMessageW(L"WindowChanger.Caption.Palette.v1");
        return message;
    }
    static LPCWSTR PaletteKey(DWORD attribute) noexcept {
        // Older MinGW SDKs omit DWMWA_CAPTION_COLOR, DWMWA_TEXT_COLOR
        // and DWMWA_USE_IMMERSIVE_DARK_MODE.
        return attribute == 35 ? hostCaptionKey : attribute == 36 ? hostTextKey : attribute == 20 ? hostDarkKey : nullptr;
    }
    static HANDLE Encode(COLORREF color) noexcept {
        // Both sentinel colors and black must fit a non-null x86 HANDLE.
        return reinterpret_cast<HANDLE>(ULONG_PTR(color == hidden                ? 0x1000001
                                                  : color == DWMWA_COLOR_DEFAULT ? 0x1000002
                                                                                 : color + 1));
    }
    static bool Requested(HWND window, COLORREF &color, LPCWSTR key = borderKey) noexcept {
        const auto encoded = reinterpret_cast<ULONG_PTR>(GetPropW(window, key));
        if (!encoded || encoded > 0x1000002)
            return false;
        color = encoded == 0x1000001 ? hidden : encoded == 0x1000002 ? DWMWA_COLOR_DEFAULT : COLORREF(encoded - 1);
        return true;
    }
    static bool Local(HWND window) noexcept {
        return window && GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId();
    }
    static HRESULT WINAPI SetAttribute(HWND window, DWORD attribute, LPCVOID value, DWORD size) noexcept {
        if (attribute == cornerPreference) {
            const auto hr = DwmSetWindowAttribute(window, attribute, value, size);
            const auto error = GetLastError();
            if (SUCCEEDED(hr) && value && size >= sizeof(DWORD) && Local(window))
                RemovePropW(window, cornerKey);
            SetLastError(error);
            return hr;
        }
        const auto key = attribute == DWMWA_BORDER_COLOR ? hostBorderKey : PaletteKey(attribute);
        // Some hosts use a union for both reads and writes. Only remember
        // its first DWORD after the original call accepts the supplied size.
        if (!key || !value || size < sizeof(COLORREF))
            return DwmSetWindowAttribute(window, attribute, value, size);
        const auto result = DwmSetWindowAttribute(window, attribute, value, size);
        const auto last = GetLastError();
        if (SUCCEEDED(result) && Local(window)) {
            COLORREF requested{};
            std::memcpy(&requested, value, sizeof(requested));
            if (attribute == 20)
                requested = requested != 0;
            if (requested <= 0xffffff || requested == DWMWA_COLOR_DEFAULT || requested == hidden) {
                const auto encoded = Encode(requested);
                const bool changed = GetPropW(window, key) != encoded;
                if (changed && !SetPropW(window, key, encoded))
                    RemovePropW(window, key);
                if (attribute == DWMWA_BORDER_COLOR) {
                    if (GetPropW(window, borderKey) && !SetPropW(window, borderKey, encoded))
                        RemovePropW(window, borderKey);
                } else if (changed && Retired(window) && GetMenu(window) && PaletteMessage()) {
                    // A toolkit often writes background, foreground and dark mode together.
                    // The menu reads the final values when its UI thread dispatches the notice.
                    if (!GetPropW(window, palettePendingKey)) {
                        SetPropW(window, palettePendingKey, reinterpret_cast<HANDLE>(1));
                        if (!PostMessageW(window, PaletteMessage(), 0, 0))
                            RemovePropW(window, palettePendingKey);
                    }
                }
            }
        }
        SetLastError(last);
        return result;
    }
    static bool ResolveDark(HWND window, HRESULT hr, BOOL dark) noexcept {
        if (SUCCEEDED(hr))
            return dark != FALSE;
        COLORREF cached{};
        return hr == E_INVALIDARG && Local(window) && Requested(window, cached, hostDarkKey) && cached == 1;
    }
    static bool HostDark(HWND window) noexcept {
        BOOL dark{};
        const auto hr = DwmGetWindowAttribute(window, 20, &dark, sizeof(dark));
        return ResolveDark(window, hr, dark);
    }
    static bool HostColor(HWND window, DWORD attribute, COLORREF &color) noexcept {
        const auto hr = DwmGetWindowAttribute(window, attribute, &color, sizeof(color));
        const auto key = PaletteKey(attribute);
        return (SUCCEEDED(hr) || (hr == E_INVALIDARG && key && Local(window) && Requested(window, color, key))) &&
               color <= 0xffffff;
    }
    static HRESULT WINAPI GetAttribute(HWND window, DWORD attribute, PVOID value, DWORD size) noexcept {
        if (attribute == DWMWA_CAPTION_BUTTON_BOUNDS && value && size >= sizeof(RECT) && Retired(window)) {
            // The replacement is a client control, not a native caption hit
            // region. Never report a stale rectangle during a style change.
            const RECT empty{};
            std::memcpy(value, &empty, sizeof(empty));
            return S_OK;
        }
        if (attribute == DWMWA_BORDER_COLOR && value && size >= sizeof(COLORREF)) {
            const auto result = DwmGetWindowAttribute(window, attribute, value, size);
            if (result != E_INVALIDARG)
                return result;
            const auto error = GetLastError();
            COLORREF requested{};
            const bool active = Local(window) && Requested(window, requested);
            SetLastError(error);
            if (active) {
                std::memcpy(value, &requested, sizeof(requested));
                return S_OK;
            }
            return result;
        }
        return DwmGetWindowAttribute(window, attribute, value, size);
    }
    static BOOL WINAPI Dispatch(HWND window, UINT msg, WPARAM w, LPARAM l, LRESULT *result) noexcept {
        if (msg == WM_NCDESTROY) {
            const auto error = GetLastError();
            if (Local(window)) {
                RemovePropW(window, hostBorderKey);
                RemovePropW(window, hostCaptionKey);
                RemovePropW(window, hostTextKey);
                RemovePropW(window, hostDarkKey);
                RemovePropW(window, palettePendingKey);
            }
            SetLastError(error);
        }
        LRESULT reply{};
        // Do not examine WM_GETTITLEBARINFOEX here. It is a USER32 message
        // and its output buffer belongs to the caller's window procedure.
        if (result && msg != WM_GETTITLEBARINFOEX && caption_input::RetiredMessage(window, msg, w, l, reply)) {
            if (Retired(window)) {
                *result = reply;
                return TRUE;
            }
        }
        const BOOL handled = DwmDefWindowProc(window, msg, w, l, result);
        if (handled && msg == WM_NCHITTEST && result && caption_input::IsButton(*result) && Retired(window))
            *result = HTCAPTION;
        return handled;
    }
    void ReleaseBorder(HWND window) noexcept {
        if (holding)
            RemovePropW(window, borderKey);
        holding = false;
    }
    void Retire(HWND window, bool mounted) noexcept {
        if (mounted == retired)
            return;
        if (mounted) {
            if (Local(window) && !GetPropW(window, retiredKey))
                retired = SetPropW(window, retiredKey, reinterpret_cast<HANDLE>(1)) != FALSE;
        } else {
            RemovePropW(window, palettePendingKey);
            RemovePropW(window, retiredKey);
            retired = false;
        }
    }
    void Forget(HWND window) noexcept {
        Retire(window, false);
        if (rounded)
            RemovePropW(window, cornerKey);
        rounded = false;
        ReleaseBorder(window);
    }
    // Removing WS_DLGFRAME can change DWM's automatic classification.
    // Preserve explicit application preferences. DWM decides when to
    // suppress rounding (maximized, snapped, or remote windows).
    void Corners(HWND window, bool mounted) noexcept {
        if (mounted == rounded)
            return;
        constexpr DWORD automatic = 0, round = 2;
        if (!mounted) {
            rounded = false;
            if (RemovePropW(window, cornerKey) != window)
                return;
        }
        constexpr LONG mask = WS_CHILD | WS_CAPTION | WS_THICKFRAME;
        if (mounted && (GetWindowLongW(window, GWL_STYLE) & mask) != (WS_BORDER | WS_THICKFRAME))
            return;
        DWORD current{};
        if (FAILED(DwmGetWindowAttribute(window, cornerPreference, &current, sizeof(current))) ||
            current != (mounted ? automatic : round))
            return;
        if (mounted && !SetPropW(window, cornerKey, window))
            return;
        const DWORD next = mounted ? round : automatic;
        const auto hr = DwmSetWindowAttribute(window, cornerPreference, &next, sizeof(next));
        if (mounted && FAILED(hr))
            RemovePropW(window, cornerKey);
        rounded = mounted && SUCCEEDED(hr);
    }
    void Refresh(HWND window, bool mounted) noexcept {
        Update(window, mounted);
    }
    void Update(HWND window, bool mounted) noexcept {
        if (retired != mounted) {
            Retire(window, mounted);
            Corners(window, retired);
        }
        if (!mounted) {
            ReleaseBorder(window);
            return;
        }
        if (holding || !retired || GetPropW(window, borderKey))
            return;
        COLORREF current{DWMWA_COLOR_DEFAULT};
        const auto hr = DwmGetWindowAttribute(window, DWMWA_BORDER_COLOR, &current, sizeof(current));
        if (hr == E_INVALIDARG) {
            current = DWMWA_COLOR_DEFAULT;
            Requested(window, current, hostBorderKey);
        } else if (FAILED(hr))
            return;
        holding = SetPropW(window, borderKey, Encode(current)) != FALSE;
    }
    // DWM may still claim its old buttons during a frame transition. Only
    // consume those roles. Leave the host in charge of tabs, menus and sizing.
    static bool RetiredHit(HWND window, WPARAM w, LPARAM l, LRESULT hostHit) noexcept {
        // Do not repeat the host's DWM call for actual controls or drag areas.
        if (hostHit != HTNOWHERE)
            return caption_input::IsButton(hostHit);
        LRESULT hit{};
        return DwmDefWindowProc(window, WM_NCHITTEST, w, l, &hit) && caption_input::IsButton(hit);
    }
};
} // namespace styler

// Source integration for a host that owns its Win32 call sites. Include
// after the SDK headers. Other translation units retain the normal SDK ABI.
#ifdef WINDOWCHANGER_ROUTE_DWM
#define DwmGetWindowAttribute styler::DwmCaption::GetAttribute
#define DwmSetWindowAttribute styler::DwmCaption::SetAttribute
#define DwmDefWindowProc styler::DwmCaption::Dispatch
#endif
