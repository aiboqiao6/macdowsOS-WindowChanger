#pragma once
#include <windows.h>
#include <array>
#include <algorithm>
#include <atomic>
#include <cwchar>
#include <filesystem>
#include <string>

namespace styler::startup_bridge {
struct LockedFile {
    HANDLE value{INVALID_HANDLE_VALUE};
    LockedFile() = default;
    explicit LockedFile(HANDLE handle) : value(handle) {}
    ~LockedFile() { Reset(); }
    LockedFile(const LockedFile &) = delete;
    LockedFile &operator=(const LockedFile &) = delete;
    void Reset() {
        if (value != INVALID_HANDLE_VALUE) CloseHandle(value);
        value = INVALID_HANDLE_VALUE;
    }
    HANDLE Release() { auto handle = value; value = INVALID_HANDLE_VALUE; return handle; }
};
inline DWORD CompareFiles(HANDLE source, HANDLE cached) {
    LARGE_INTEGER a{}, b{}, zero{};
    if (!GetFileSizeEx(source, &a) || !GetFileSizeEx(cached, &b) ||
        !SetFilePointerEx(source, zero, nullptr, FILE_BEGIN) ||
        !SetFilePointerEx(cached, zero, nullptr, FILE_BEGIN)) return GetLastError();
    if (a.QuadPart != b.QuadPart) return ERROR_REVISION_MISMATCH;
    std::array<BYTE, 16384> left{}, right{};
    for (;;) {
        DWORD n{}, m{};
        if (!ReadFile(source, left.data(), static_cast<DWORD>(left.size()), &n, nullptr) ||
            !ReadFile(cached, right.data(), static_cast<DWORD>(right.size()), &m, nullptr)) return GetLastError();
        if (n != m || !std::equal(left.begin(), left.begin() + n, right.begin())) return ERROR_REVISION_MISMATCH;
        if (!n) return ERROR_SUCCESS;
    }
}
// Explicit origins may reuse a previously registered location, but never its
// previous implementation. Compare all bytes and hold the exact file read-only.
inline DWORD OpenVerifiedOrigin(const std::filesystem::path &sourcePath,const std::filesystem::path &origin,HANDLE &readLock){
    readLock=INVALID_HANDLE_VALUE;
    if(!sourcePath.is_absolute()||!origin.is_absolute())return ERROR_INVALID_NAME;
    LockedFile source(CreateFileW(sourcePath.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));
    if(source.value==INVALID_HANDLE_VALUE)return GetLastError();
    LockedFile candidate(CreateFileW(origin.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));
    if(candidate.value==INVALID_HANDLE_VALUE)return GetLastError();
    if(const auto error=CompareFiles(source.value,candidate.value))return error;
    readLock=candidate.Release();return ERROR_SUCCESS;
}
// Different package paths and processes can publish the same canonical file.
// Serialize only a cold/contended publication, using the physical directory ID
// so path case, junction aliases and architecture do not create separate gates.
// The user cache is shared between logon sessions, so its gate is global.
struct CachePublication {
    LockedFile mutex;
    bool held{};
    ~CachePublication(){if(held)ReleaseMutex(mutex.value);}
    DWORD Acquire(const std::filesystem::path &root){
        LockedFile directory(CreateFileW(root.c_str(),FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr));
        if(directory.value==INVALID_HANDLE_VALUE)return GetLastError();
        BY_HANDLE_FILE_INFORMATION identity{};
        if(!GetFileInformationByHandle(directory.value,&identity))return GetLastError();
        std::wstring name=L"Global\\Macdows.WindowStyler.StartupCache.v1.";
        constexpr wchar_t digits[]=L"0123456789abcdef";
        for(const DWORD part:{identity.dwVolumeSerialNumber,identity.nFileIndexHigh,identity.nFileIndexLow})
            for(int shift=28;shift>=0;shift-=4)name.push_back(digits[(part>>shift)&15]);
        const auto created=CreateMutexW(nullptr,FALSE,name.c_str());
        if(!created)return GetLastError();
        mutex.value=created;
        const auto result=WaitForSingleObject(mutex.value,1000);
        held=result==WAIT_OBJECT_0||result==WAIT_ABANDONED;
        if(held)return ERROR_SUCCESS;
        return result==WAIT_TIMEOUT?ERROR_TIMEOUT:GetLastError();
    }
};
// Atomically publish immutable bytes, then keep a read lock through registration.
// cacheRoot must be a caller-owned canonical directory, never a target application directory.
inline DWORD CacheFile(const std::filesystem::path &sourcePath, const std::filesystem::path &cacheRoot,
                       std::filesystem::path &published, HANDLE &readLock) {
    readLock = INVALID_HANDLE_VALUE;
    published.clear();
    if (!sourcePath.is_absolute() || !cacheRoot.is_absolute()) return ERROR_INVALID_NAME;
    LockedFile source(CreateFileW(sourcePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
    if (source.value == INVALID_HANDLE_VALUE) return GetLastError();
    std::error_code status;
    std::filesystem::create_directories(cacheRoot, status);
    if (status) return static_cast<DWORD>(status.value());
    const auto destination = cacheRoot / sourcePath.filename();
    auto openExisting = [&]() -> DWORD {
        LockedFile cached(CreateFileW(destination.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
        if (cached.value == INVALID_HANDLE_VALUE) return GetLastError();
        const auto result = CompareFiles(source.value, cached.value);
        if (!result) {
            published = destination;
            readLock = cached.Release();
        }
        return result;
    };
    const auto existing = openExisting();
    if (existing != ERROR_FILE_NOT_FOUND && existing != ERROR_PATH_NOT_FOUND && existing != ERROR_SHARING_VIOLATION)
        return existing;
    CachePublication publication;
    if(const auto error=publication.Acquire(cacheRoot))return error;
    // A competing rename can briefly hold delete access, incompatible with the
    // immutable read lease. Re-open only after that publisher has left its gate.
    const auto afterPublication=openExisting();
    if(afterPublication!=ERROR_FILE_NOT_FOUND&&afterPublication!=ERROR_PATH_NOT_FOUND)return afterPublication;
    static std::atomic<unsigned long> sequence{};
    // The immutable bridge name can already end at MAX_PATH - 1 in a
    // redirected profile. Keep the sibling staging name shorter than it.
    wchar_t temporaryName[48]{};
    if (std::swprintf(temporaryName, std::size(temporaryName), L"wc.%08lx.%08lx.%016llx.tmp",
                      ++sequence, GetCurrentProcessId(), GetTickCount64()) < 0)
        return ERROR_INVALID_NAME;
    const auto temporary = cacheRoot / temporaryName;
    DWORD result{};
    {
        LockedFile output(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr));
        if (output.value == INVALID_HANDLE_VALUE) return GetLastError();
        std::array<BYTE, 16384> bytes{};
        for (;;) {
            DWORD read{}, written{};
            if (!ReadFile(source.value, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr)) {
                result = GetLastError(); break;
            }
            if (!read) break;
            if (!WriteFile(output.value, bytes.data(), read, &written, nullptr)) { result = GetLastError(); break; }
            if (written != read) { result = ERROR_WRITE_FAULT; break; }
        }
        if (!result && !FlushFileBuffers(output.value)) result = GetLastError();
    }
    if (!result && !SetFileAttributesW(temporary.c_str(), FILE_ATTRIBUTE_NORMAL)) result = GetLastError();
    DWORD publicationError{};
    if (!result && !MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_WRITE_THROUGH))
        publicationError = GetLastError();
    DeleteFileW(temporary.c_str()); // Only this invocation's completed temporary file.
    if (result) return result;
    const auto final = openExisting();
    if ((final == ERROR_FILE_NOT_FOUND || final == ERROR_PATH_NOT_FOUND) && publicationError)
        return publicationError;
    return final;
}
} // namespace styler::startup_bridge
