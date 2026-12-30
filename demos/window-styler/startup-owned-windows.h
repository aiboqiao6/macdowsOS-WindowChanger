#pragma once
#include "adapter-window-role.h"
#include <algorithm>
#include <vector>
namespace styler::testing {
struct StartupWindowScope {
    HANDLE job{};
    const HANDLE *verifiedProcess{};
    HWND popupOwner{}; // Shortcut recipient or exact owner in the default popup mode.
    const wchar_t *peerOwnerClass{};
    DWORD popupPid{};
    const wchar_t *ownerlessDialogClass{};

    bool MatchesPopupOwner(HWND window, DWORD pid) const {
        if (!popupOwner)
            return true;
        const auto owner = GetWindow(window, GW_OWNER);
        if (ownerlessDialogClass) {
            if (window == popupOwner || owner || pid != popupPid)
                return false;
            wchar_t type[256]{};
            return GetClassNameW(window, type, ARRAYSIZE(type)) && !wcscmp(type, ownerlessDialogClass);
        }
        if (!peerOwnerClass)
            return owner == popupOwner;
        if (pid != popupPid || !owner)
            return false;
        wchar_t type[256]{};
        DWORD ownerPid{};
        return GetWindowThreadProcessId(owner, &ownerPid) && ownerPid == pid &&
               GetClassNameW(owner, type, ARRAYSIZE(type)) && !wcscmp(type, peerOwnerClass);
    }

    DWORD VerifiedProcessPid() const {
        const auto process = verifiedProcess ? *verifiedProcess : nullptr;
        return process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT ? GetProcessId(process) : 0;
    }

    bool Owns(DWORD pid) const {
        if (!pid)
            return false;
        if (pid == VerifiedProcessPid())
            return true;
        const auto process = job ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
        if (!process)
            return false;
        BOOL belongs{};
        const bool owned = IsProcessInJob(process, job, &belongs) && belongs;
        CloseHandle(process);
        return owned;
    }
};

inline std::vector<HWND> OwnedVisibleWindows(StartupWindowScope scope, bool *enumerated = nullptr) {
    const auto job = scope.job;
    if (enumerated)
        *enumerated = false;
    std::vector<HWND> windows;
    std::vector<BYTE> storage(sizeof(JOBOBJECT_BASIC_PROCESS_ID_LIST) + 8 * sizeof(ULONG_PTR));
    JOBOBJECT_BASIC_PROCESS_ID_LIST *members{};
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
        members = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST *>(storage.data());
        if (QueryInformationJobObject(job, JobObjectBasicProcessIdList, members, static_cast<DWORD>(storage.size()),
                                      nullptr))
            break;
        if (GetLastError() != ERROR_MORE_DATA)
            return windows;
        const auto count = members->NumberOfAssignedProcesses;
        if (count > 4096)
            return windows;
        storage.resize(sizeof(*members) + size_t(count + 8) * sizeof(ULONG_PTR));
        members = nullptr;
    }
    if (!members)
        return windows;
    struct Search {
        JOBOBJECT_BASIC_PROCESS_ID_LIST *members;
        std::vector<HWND> *windows;
        DWORD verifiedProcess;
        const StartupWindowScope &scope;
    } search{members, &windows, scope.VerifiedProcessPid(), scope};
    const bool completed = EnumWindows(
        [](HWND window, LPARAM parameter) -> BOOL {
            auto &search = *reinterpret_cast<Search *>(parameter);
            DWORD pid{};
            GetWindowThreadProcessId(window, &pid);
            const bool member = std::find(search.members->ProcessIdList,
                                          search.members->ProcessIdList + search.members->NumberOfProcessIdsInList,
                                          static_cast<ULONG_PTR>(pid)) !=
                                search.members->ProcessIdList + search.members->NumberOfProcessIdsInList;
            if ((!member && (!pid || pid != search.verifiedProcess)) || !IsWindowVisible(window) ||
                GetAncestor(window, GA_ROOT) != window)
                return TRUE;
            if (!search.scope.MatchesPopupOwner(window, pid))
                return TRUE;
            wchar_t cls[256]{};
            GetClassNameW(window, cls, ARRAYSIZE(cls));
            const auto style = GetWindowLongPtrW(window, GWL_STYLE), ex = GetWindowLongPtrW(window, GWL_EXSTYLE);
            if (styler::HasAdapterStartupIdentity(window, style, ex) &&
                styler::CanPrepareAdapterWindow(window, style, ex) && !styler::IsShellWindow(window, cls, ex))
                search.windows->push_back(window);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    if (enumerated)
        *enumerated = completed;
    return windows;
}

inline std::vector<HWND> OwnedVisibleWindows(HANDLE job, bool *enumerated = nullptr) {
    return OwnedVisibleWindows(StartupWindowScope{job}, enumerated);
}
} // namespace styler::testing
