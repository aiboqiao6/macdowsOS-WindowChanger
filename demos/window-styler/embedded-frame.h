#pragma once
#include "protocol.h"
#include <string>
namespace styler {
// Both sides of the embedded title reserve exactly the same logical row.
inline constexpr int EmbeddedLeading = 8, EmbeddedSlot = 20, EmbeddedTrailing = 16;
inline constexpr int EmbeddedInset = EmbeddedLeading + 3 * EmbeddedSlot + EmbeddedTrailing;
inline bool EmbeddedRowFits(const RECT &row, UINT dpi) {
    if (!dpi || IsRectEmpty(&row))
        return false;
    const auto room = static_cast<LONGLONG>(row.right) - row.left;
    return room >= MulDiv(EmbeddedInset, dpi, 96) + GetSystemMetricsForDpi(SM_CXDRAG, dpi);
}
inline constexpr UINT_PTR UwpInsetAdapter = 262, ApplicationFrameAdapter = 263;
inline constexpr wchar_t EmbeddedFrameProperty[] = L"Macdows.WindowStyler.EmbeddedFrame.v11";
inline constexpr wchar_t EmbeddedInsetProperty[] = L"Macdows.WindowStyler.EmbeddedInset.v11";
inline constexpr wchar_t EmbeddedCaptionTopProperty[] = L"Macdows.WindowStyler.EmbeddedCaptionTop.v11";
inline constexpr wchar_t EmbeddedCaptionHeightProperty[] = L"Macdows.WindowStyler.EmbeddedCaptionHeight.v11";
inline UINT EmbeddedActionMessage() {
    static UINT message = RegisterWindowMessageW(L"Macdows.WindowStyler.EmbeddedAction.v11");
    return message;
}
inline bool WindowClass(HWND w, const wchar_t *expected) {
    wchar_t name[128]{};
    return GetClassNameW(w, name, 128) && wcscmp(name, expected) == 0;
}
inline bool EmbeddedCore(HWND core, HWND frame) {
    DWORD app{}, shell{};
    GetWindowThreadProcessId(core, &app);
    GetWindowThreadProcessId(frame, &shell);
    return IsWindow(core) && IsWindow(frame) && WindowClass(frame, L"ApplicationFrameWindow") &&
           WindowClass(core, L"Windows.UI.Core.CoreWindow") && app && shell && app != shell &&
           GetAncestor(core, GA_ROOT) == frame && IsChild(frame, core) && IsWindowVisible(frame) &&
           IsWindowVisible(core);
}
inline HWND FrameContent(HWND frame) {
    struct Search {
        HWND frame{}, core{};
        unsigned count{};
    } s{frame};
    if (!WindowClass(frame, L"ApplicationFrameWindow"))
        return nullptr;
    EnumChildWindows(
        frame,
        [](HWND w, LPARAM p) -> BOOL {
            auto &s = *reinterpret_cast<Search *>(p);
            if (EmbeddedCore(w, s.frame)) {
                s.core = w;
                ++s.count;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&s));
    return s.count == 1 ? s.core : nullptr;
}

// Only the Windows Settings pair is allowed to negotiate a child title.
inline bool SettingsImage(HWND window, const wchar_t *suffix) {
    DWORD pid{};
    if (!GetWindowThreadProcessId(window, &pid))
        return false;
    wchar_t root[MAX_PATH]{}, path[MAX_PATH]{};
    DWORD count = ARRAYSIZE(path);
    const auto length = GetSystemWindowsDirectoryW(root, ARRAYSIZE(root));
    if (!length || length >= ARRAYSIZE(root))
        return false;
    auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return false;
    const auto ok = QueryFullProcessImageNameW(process, 0, path, &count);
    CloseHandle(process);
    return ok && !_wcsicmp(path, (std::wstring(root) + suffix).c_str());
}
inline bool SettingsPair(HWND core, HWND frame) {
    return core && frame && FrameContent(frame) == core &&
           SettingsImage(frame, L"\\System32\\ApplicationFrameHost.exe") &&
           SettingsImage(core, L"\\ImmersiveControlPanel\\SystemSettings.exe");
}
inline void ReleasePartner(HWND peer, HWND owner, HANDLE lease) {
    if (lease && GetPropW(peer, OwnerProperty) == owner && GetPropW(peer, OwnerLeaseProperty) == lease)
        PostMessageW(peer, QueuedDetachMessage(), reinterpret_cast<WPARAM>(owner), reinterpret_cast<LPARAM>(lease));
}
// Input can be delivered to either member of the pair. Publish the measured
// slots after the frame layout pass, including changes to DPI or zoom.
inline constexpr const wchar_t *SlotProperties[] = {
    L"Macdows.Settings.Close.v1", L"Macdows.Settings.Minimize.v1", L"Macdows.Settings.Zoom.v1"};
inline int EmbeddedHit(HWND core, HWND frame, POINT screen) {
    const int top = int(INT_PTR(GetPropW(core, EmbeddedCaptionTopProperty))) - 1;
    const int height = int(INT_PTR(GetPropW(core, EmbeddedCaptionHeightProperty))) - 1;
    if (top < 0 || height <= 0 || !ScreenToClient(frame, &screen) || screen.y < top || screen.y >= top + height)
        return -1;
    for (int i = 0; i < 3; ++i) {
        const auto slot = UINT_PTR(GetPropW(core, SlotProperties[i]));
        if (screen.x >= LOWORD(slot) && screen.x < HIWORD(slot))
            return i;
    }
    return -1;
}
} // namespace styler
