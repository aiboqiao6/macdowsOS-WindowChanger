#pragma once
#include <windows.h>
#include <string>

namespace styler::startup_bridge {
inline constexpr DWORD Version = 1;
inline constexpr DWORD DesktopTarget = 0x7fffffffu;
inline constexpr wchar_t HostClass[] = L"Macdows.WindowStyler.VisualHost.v2";
inline constexpr wchar_t ErrorProperty[] = L"Macdows.WindowStyler.StartupBridge.Error.v1";
inline constexpr wchar_t SourceTraceProperty[] = L"Macdows.WindowStyler.StartupBridge.SourceTrace.v1";
inline constexpr wchar_t CaptionRetryOnShowProperty[] = L"Macdows.WindowStyler.StartupBridge.CaptionRetryOnShow.v1";
enum class SourceTrace : WORD { WinEvent = 1, BeforeMessage, AfterMessage, AfterChildCreate };
struct Identity {
    alignas(DWORD) BYTE user[SECURITY_MAX_SID_SIZE]{};
    DWORD integrity{};
};
inline Identity CurrentIdentity() {
    Identity identity;
    HANDLE token{};
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return identity;
    alignas(TOKEN_USER) BYTE user[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]{};
    alignas(TOKEN_MANDATORY_LABEL) BYTE label[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE]{};
    DWORD length{};
    if (GetTokenInformation(token, TokenUser, user, sizeof(user), &length) &&
        GetTokenInformation(token, TokenIntegrityLevel, label, sizeof(label), &length) &&
        CopySid(sizeof(identity.user), identity.user, reinterpret_cast<TOKEN_USER *>(user)->User.Sid)) {
        auto sid = reinterpret_cast<TOKEN_MANDATORY_LABEL *>(label)->Label.Sid;
        identity.integrity = *GetSidSubAuthority(sid, *GetSidSubAuthorityCount(sid) - 1);
    }
    CloseHandle(token);
    return identity;
}
struct Policy {
    DWORD size{sizeof(Policy)}, version{Version};
    HWND owner{};
    DWORD targetPid{};
    Identity identity{};
    wchar_t implementation[32768]{};
};
inline std::wstring PolicyName(HWINEVENTHOOK hook) {
    return L"Local\\Macdows.WindowStyler.StartupBridge.v1." +
           std::to_wstring(reinterpret_cast<UINT_PTR>(hook));
}
inline const wchar_t *HookProperty(DWORD event) {
    return event == EVENT_OBJECT_CREATE ? L"Macdows.WindowStyler.StartupHook.v1"
                                       : L"Macdows.WindowStyler.StartupNameHook.v1";
}
} // namespace styler::startup_bridge
