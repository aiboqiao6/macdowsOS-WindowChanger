#pragma once
#include <windows.h>
#include <string>

namespace styler {
inline constexpr wchar_t StartupTargetProperty[] = L"Macdows.WindowStyler.StartupTarget.v1";
inline constexpr wchar_t StartupTestDesktopPrefix[] = L"WindowChanger-StartupTest-";
inline constexpr DWORD StartupDesktopTarget = 0x7fffffffu;
inline constexpr wchar_t StartupExcludedPidProperty[] = L"Macdows.WindowStyler.StartupExclude.v1";
inline constexpr DWORD StartupEvents[]{EVENT_OBJECT_CREATE, EVENT_OBJECT_NAMECHANGE};
inline const wchar_t *StartupHookProperty(DWORD event) {
    return event == EVENT_OBJECT_CREATE ? L"Macdows.WindowStyler.StartupHook.v1"
                                        : L"Macdows.WindowStyler.StartupNameHook.v1";
}
inline constexpr DWORD StartupRuleCapacity = 256 * 544 + 1;
struct StartupIdentity {
    alignas(DWORD) BYTE user[SECURITY_MAX_SID_SIZE]{};
    DWORD integrity{};
};

inline StartupIdentity CurrentStartupIdentity() {
    StartupIdentity identity{};
    HANDLE token{};
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return identity;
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
struct StartupPolicy {
    HWND owner;
    DWORD targetPid;
    StartupIdentity identity;
    DWORD ruleLength;
    wchar_t rules[StartupRuleCapacity];
};
inline std::wstring StartupPolicyName(HWINEVENTHOOK hook) {
    return L"Local\\Macdows.WindowStyler.Startup.v1." + std::to_wstring(reinterpret_cast<UINT_PTR>(hook));
}
inline UINT StartupAdoptMessage() {
    static const auto message = RegisterWindowMessageW(L"Macdows.WindowStyler.Startup.Adopt.v1");
    return message;
}
} // namespace styler
