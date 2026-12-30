#pragma once
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <wrl/client.h>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <string_view>
#include "adapter-window-role.h"

namespace styler::testing {
// Only the manual isolated-desktop probe uses this scope. The Shell process
// handle pins the parent identity even if the entry-point executable exits.
class ShortcutCapture {
    struct ProcessHandle {
        HANDLE value{};
        ~ProcessHandle() {
            if (value && value != INVALID_HANDLE_VALUE)
                CloseHandle(value);
        }
    };

    ProcessHandle launcher_, verified_;
    FILETIME launcherCreated_{};
    bool launcherIsExpectedImage_{};
    std::wstring expectedImage_;
    ULONGLONG nextScan_{};

    static bool SamePath(const wchar_t *left, const wchar_t *right) {
        return CompareStringOrdinal(left, -1, right, -1, TRUE) == CSTR_EQUAL;
    }

    static bool ImageIs(HANDLE process, const wchar_t *expected) {
        wchar_t path[32768]{};
        DWORD length = ARRAYSIZE(path);
        return QueryFullProcessImageNameW(process, 0, path, &length) && SamePath(path, expected);
    }

    static bool VerifyLink(const wchar_t *shortcut, const wchar_t *expected) {
        using Microsoft::WRL::ComPtr;
        ComPtr<IShellLinkW> link;
        ComPtr<IPersistFile> persist;
        ComPtr<IShellLinkDataList> data;
        DWORD flags{};
        wchar_t raw[32768]{}, expanded[32768]{};
        if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) ||
            FAILED(link.As(&persist)) || FAILED(persist->Load(shortcut, STGM_READ)) || FAILED(link.As(&data)) ||
            FAILED(data->GetFlags(&flags)) || (flags & SLDF_RUNAS_USER) ||
            link->GetPath(raw, ARRAYSIZE(raw), nullptr, SLGP_RAWPATH) != S_OK)
            return false;
        const auto length = ExpandEnvironmentStringsW(raw, expanded, ARRAYSIZE(expanded));
        return length && length <= ARRAYSIZE(expanded) && SamePath(expanded, expected);
    }

  public:
    ShortcutCapture() = default;
    ShortcutCapture(const ShortcutCapture &) = delete;
    ShortcutCapture &operator=(const ShortcutCapture &) = delete;

    bool Start(const wchar_t *shortcut, const wchar_t *target, const wchar_t *application) {
        std::filesystem::path link(shortcut), stub(target), image(application);
        link.make_preferred();
        stub.make_preferred();
        image.make_preferred();
        if (!link.is_absolute() || !SamePath(link.extension().c_str(), L".lnk") || !stub.is_absolute() ||
            !image.is_absolute())
            return false;
        if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
            return false;

        SHELLEXECUTEINFOW launch{sizeof(launch)};
        launch.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        launch.lpFile = link.c_str();
        launch.nShow = SW_SHOWNORMAL;
        FILETIME before{};
        GetSystemTimeAsFileTime(&before);
        const bool linkVerified = VerifyLink(link.c_str(), stub.c_str());
        const bool launched = linkVerified && ShellExecuteExW(&launch);
        const auto launchError = linkVerified && !launched ? GetLastError() : ERROR_SUCCESS;
        CoUninitialize();
        launcher_.value = launch.hProcess;
        FILETIME exited{}, kernel{}, user{};
        const auto parent = launcher_.value ? GetProcessId(launcher_.value) : 0;
        const bool fresh = parent && GetProcessTimes(launcher_.value, &launcherCreated_, &exited, &kernel, &user) &&
                           CompareFileTime(&launcherCreated_, &before) >= 0;
        const bool targetMatches = fresh && ImageIs(launcher_.value, stub.c_str());
        const bool imageMatches =
            SamePath(stub.c_str(), image.c_str()) ? targetMatches : fresh && ImageIs(launcher_.value, image.c_str());
        std::wcout << L"  shortcut-dispatch; link-verified=" << linkVerified << L" launched=" << launched << L" error="
                   << launchError << L" pid=" << parent << L" fresh=" << fresh << L" launcher-is-target="
                   << targetMatches << L" launcher-is-application-image=" << imageMatches << std::endl;
        if (!launched || !fresh || (!targetMatches && !imageMatches))
            return false;

        expectedImage_ = image.native();
        std::wcout << L"  shortcut-launcher-pid=" << parent << std::endl;
        launcherIsExpectedImage_ = imageMatches;
        return true;
    }

    void Refresh() {
        if (verified_.value || expectedImage_.empty() || GetTickCount64() < nextScan_)
            return;
        nextScan_ = GetTickCount64() + 20;
        const auto parent = GetProcessId(launcher_.value);
        if (!parent)
            return;
        ProcessHandle snapshot{CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)};
        if (snapshot.value == INVALID_HANDLE_VALUE)
            return;
        // Windows enumerates only top-level windows on this thread's isolated
        // desktop. The parent and image checks exclude unrelated processes.
        struct Windows {
            DWORD expectedLauncher;
            DWORD candidates[128]{};
            size_t count{};
            bool launcherHasRoot{};
        } windows{launcherIsExpectedImage_ ? parent : 0};
        const bool enumerated = EnumWindows(
            [](HWND window, LPARAM context) -> BOOL {
                auto &windows = *reinterpret_cast<Windows *>(context);
                if (!IsWindowVisible(window))
                    return TRUE;
                DWORD pid{};
                if (!GetWindowThreadProcessId(window, &pid))
                    return TRUE;
                if (pid == windows.expectedLauncher && GetAncestor(window, GA_ROOT) == window) {
                    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
                    const auto exStyle = GetWindowLongPtrW(window, GWL_EXSTYLE);
                    wchar_t windowClass[256]{};
                    if (GetClassNameW(window, windowClass, ARRAYSIZE(windowClass)) &&
                        HasAdapterStartupIdentity(window, style, exStyle) &&
                        CanPrepareAdapterWindow(window, style, exStyle) && !IsShellWindow(window, windowClass, exStyle))
                        windows.launcherHasRoot = true;
                }
                for (size_t i = 0; i < windows.count; ++i)
                    if (windows.candidates[i] == pid)
                        return TRUE;
                if (windows.count == ARRAYSIZE(windows.candidates))
                    return FALSE;
                windows.candidates[windows.count++] = pid;
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&windows));
        if (!enumerated || !windows.count)
            return;

        ProcessHandle verified;
        PROCESSENTRY32W entry{sizeof(entry)};
        for (bool more = Process32FirstW(snapshot.value, &entry) != FALSE; more;
             more = Process32NextW(snapshot.value, &entry) != FALSE) {
            if (entry.th32ParentProcessID != parent ||
                std::find(windows.candidates, windows.candidates + windows.count, entry.th32ProcessID) ==
                    windows.candidates + windows.count)
                continue;
            ProcessHandle candidate{
                OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, entry.th32ProcessID)};
            FILETIME created{}, exited{}, kernel{}, user{};
            if (!candidate.value || !GetProcessTimes(candidate.value, &created, &exited, &kernel, &user) ||
                CompareFileTime(&created, &launcherCreated_) < 0 || !ImageIs(candidate.value, expectedImage_.c_str()) ||
                WaitForSingleObject(candidate.value, 0) != WAIT_TIMEOUT)
                continue;
            if (verified.value)
                return;
            std::swap(verified.value, candidate.value);
        }
        if (windows.launcherHasRoot && WaitForSingleObject(launcher_.value, 0) == WAIT_TIMEOUT) {
            // A launcher can have the correct image and still only forward to
            // a child. Require its own eligible root on this desktop first.
            if (verified.value)
                return;
            std::swap(verified_.value, launcher_.value);
            std::wcout << L"  shortcut-launcher-verified; pid=" << parent << std::endl;
            return;
        }
        if (!verified.value)
            return;
        std::swap(verified_.value, verified.value);
        std::wcout << L"  shortcut-child-verified; pid=" << GetProcessId(verified_.value) << L" parent=" << parent
                   << std::endl;
    }

    const HANDLE *VerifiedProcess() const {
        return &verified_.value;
    }
};
} // namespace styler::testing
