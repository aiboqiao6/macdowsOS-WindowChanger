#pragma once
#include <windows.h>
#include <string>
namespace styler {
std::wstring SiblingX86OrX64Executable(const std::wstring &executable);
bool DifferentArchitecture(HWND window);
bool DifferentArchitecture(DWORD pid);
std::wstring PeerExecutable(HWND window, const std::wstring &executable);
std::wstring PeerExecutable(DWORD pid, const std::wstring &executable);
} // namespace styler
