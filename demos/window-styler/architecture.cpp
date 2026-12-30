#include "architecture.h"
#include "session.h"
#include <filesystem>
namespace styler {
namespace {
bool Architecture(DWORD pid, USHORT &own, USHORT &target) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return false;
    USHORT on{}, tn{};
    bool ok = IsWow64Process2(GetCurrentProcess(), &own, &on) && IsWow64Process2(process, &target, &tn) && on == tn;
    CloseHandle(process);
    return ok;
}
std::wstring FindPeerExecutable(bool x86, const std::wstring &executable) {
    auto root = std::filesystem::path(ExecutableDirectory());
    auto file = root / (x86 ? L"x86" : L"x64") / executable;
    if (!std::filesystem::exists(file))
        file = root.parent_path() / executable;
    DWORD type{};
    if (!GetBinaryTypeW(file.c_str(), &type) || type != DWORD(x86 ? SCS_32BIT_BINARY : SCS_64BIT_BINARY))
        return {};
    return file.wstring();
}
} // namespace
std::wstring SiblingX86OrX64Executable(const std::wstring &executable) {
    USHORT own{}, native{};
    if (!IsWow64Process2(GetCurrentProcess(), &own, &native) || native != IMAGE_FILE_MACHINE_AMD64)
        return {};
    return FindPeerExecutable(own == IMAGE_FILE_MACHINE_UNKNOWN, executable);
}
bool DifferentArchitecture(HWND window) {
    DWORD pid{};
    WindowThreadProcessId(window, &pid);
    return DifferentArchitecture(pid);
}
bool DifferentArchitecture(DWORD pid) {
    USHORT own{}, target{};
    return Architecture(pid, own, target) && own != target;
}
std::wstring PeerExecutable(HWND window, const std::wstring &executable) {
    DWORD pid{};
    WindowThreadProcessId(window, &pid);
    return PeerExecutable(pid, executable);
}
std::wstring PeerExecutable(DWORD pid, const std::wstring &executable) {
    USHORT own{}, target{};
    if (!Architecture(pid, own, target) || own == target)
        return {};
    return FindPeerExecutable(target == IMAGE_FILE_MACHINE_I386, executable);
}
} // namespace styler
