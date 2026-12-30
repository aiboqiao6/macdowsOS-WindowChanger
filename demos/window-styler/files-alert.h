#pragma once

#include <windows.h>
#include <filesystem>
#include <string>
#include <string_view>

namespace styler {
inline std::filesystem::path FilesAlertExecutable(const std::filesystem::path &applicationDirectory) {
    if (!applicationDirectory.is_absolute())
        return {};
    return applicationDirectory / L"Files" / L"macdowsOS Files.exe";
}

inline std::wstring QuoteAlertArgument(std::wstring_view argument) {
    std::wstring quoted = L"\"";
    size_t backslashes = 0;
    for (const wchar_t character : argument) {
        if (character == L'\\') {
            ++backslashes;
            continue;
        }
        quoted.append(character == L'"' ? 2 * backslashes + 1 : backslashes, L'\\');
        backslashes = 0;
        quoted += character;
    }
    quoted.append(2 * backslashes, L'\\');
    quoted += L'"';
    return quoted;
}

inline std::wstring FilesAlertCommand(const std::filesystem::path &exe, HWND owner, std::wstring_view title,
                                      std::wstring_view message) {
    auto command = QuoteAlertArgument(exe.native()) + L" --show-alert";
    if (owner)
        command += L" --owner-hwnd " + std::to_wstring(reinterpret_cast<UINT_PTR>(owner));
    return command + L" --alert-title " + QuoteAlertArgument(title) + L" -- " + QuoteAlertArgument(message);
}

inline bool FilesAlertDismissed(DWORD exitCode) {
    return exitCode == 0 || exitCode == 1;
}

// Used by launchers with no visible owner and no running UI event loop.
inline bool RunUnownedFilesAlert(const std::filesystem::path &exe, std::wstring_view title, std::wstring_view message) {
    if (exe.empty())
        return false;
    auto command = FilesAlertCommand(exe, nullptr, title, message);
    const auto directory = exe.parent_path();
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, directory.c_str(), &startup,
                        &child))
        return false;
    CloseHandle(child.hThread);
    AllowSetForegroundWindow(child.dwProcessId);
    DWORD exitCode{};
    const bool dismissed = WaitForSingleObject(child.hProcess, INFINITE) == WAIT_OBJECT_0 &&
                           GetExitCodeProcess(child.hProcess, &exitCode) && FilesAlertDismissed(exitCode);
    CloseHandle(child.hProcess);
    return dismissed;
}
} // namespace styler
