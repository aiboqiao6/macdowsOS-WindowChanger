#include "cache.h"
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>

int wmain(int argc,wchar_t **argv) {
    using namespace styler::startup_bridge;
    if(argc==6&&!wcscmp(argv[1],L"--publish")){
        const auto ready=OpenSemaphoreW(SEMAPHORE_MODIFY_STATE,FALSE,argv[4]);
        const auto start=OpenEventW(SYNCHRONIZE,FALSE,argv[5]);
        DWORD error=ready&&start?ERROR_SUCCESS:GetLastError();
        if(!error&&!ReleaseSemaphore(ready,1,nullptr))error=GetLastError();
        if(!error){const auto wait=WaitForSingleObject(start,5000);if(wait!=WAIT_OBJECT_0)error=wait==WAIT_TIMEOUT?ERROR_TIMEOUT:GetLastError();}
        if(ready)CloseHandle(ready);if(start)CloseHandle(start);
        std::filesystem::path published;LockedFile lease;
        if(!error)error=CacheFile(argv[2],argv[3],published,lease.value);
        std::cout<<"publisher-process="<<GetCurrentProcessId()<<"; cache-error="<<error<<std::endl;
        return static_cast<int>(error);
    }
    if(argc!=1)return ERROR_INVALID_PARAMETER;
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *message) {
        ++checks; failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << message << std::endl;
        return ok;
    };
    const auto root = std::filesystem::current_path() /
        (L"bridge-cache-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    if (!check(!std::filesystem::exists(root), "test cache root is new and belongs to this invocation")) return 1;
    const auto a = root / L"source A", b = root / L"source B", cache = root / L"canonical", race = root / L"concurrent";
    std::filesystem::create_directories(a);
    std::filesystem::create_directories(b);
    const auto first = a / L"BridgeFixture.dll", second = b / L"BridgeFixture.dll";
    std::vector<char> bytes(32791);
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<char>(i % 251);
    auto write = [](const std::filesystem::path &path, const std::vector<char> &data) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(data.data(), data.size());
        return out.good();
    };
    check(write(first, bytes) && write(second, bytes), "create identical source bytes in two package directories");
    {
        LockedFile explicitOrigin;
        check(OpenVerifiedOrigin(first,second,explicitOrigin.value)==ERROR_SUCCESS&&explicitOrigin.value!=INVALID_HANDLE_VALUE,
              "an explicit existing origin must match every expected bridge byte");
        auto writer=CreateFileW(second.c_str(),GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);const auto error=GetLastError();
        if(writer!=INVALID_HANDLE_VALUE)CloseHandle(writer);
        check(writer==INVALID_HANDLE_VALUE&&error==ERROR_SHARING_VIOLATION,"an accepted explicit origin remains immutable through its read lease");
        explicitOrigin.Reset();
        check(OpenVerifiedOrigin(first.filename(),second,explicitOrigin.value)==ERROR_INVALID_NAME&&
              OpenVerifiedOrigin(first,second.filename(),explicitOrigin.value)==ERROR_INVALID_NAME&&explicitOrigin.value==INVALID_HANDLE_VALUE,
              "explicit bridge origins reject relative paths without publishing a lease");
        check(OpenVerifiedOrigin(first,root/L"missing.dll",explicitOrigin.value)==ERROR_FILE_NOT_FOUND&&explicitOrigin.value==INVALID_HANDLE_VALUE,
              "a missing explicit bridge origin is reported before loading or registration");
    }
    std::filesystem::path published, other;
    LockedFile lease, lease2;
    check(CacheFile(first, cache, published, lease.value) == ERROR_SUCCESS && published == cache / first.filename(),
          "publish complete bytes at a canonical immutable path");
    std::ifstream input(published, std::ios::binary);
    const std::vector<char> actual{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    input.close();
    check(actual == bytes, "published bytes match across complete and partial I/O blocks");
    check(CacheFile(second, cache, other, lease2.value) == ERROR_SUCCESS && other == published,
          "a second package directory reuses the identical origin");
    auto writer = CreateFileW(published.c_str(), GENERIC_WRITE, 0, nullptr, TRUNCATE_EXISTING, 0, nullptr);
    const auto denied = GetLastError();
    if (writer != INVALID_HANDLE_VALUE) CloseHandle(writer);
    check(writer == INVALID_HANDLE_VALUE && denied == ERROR_SHARING_VIOLATION,
          "registration read leases prevent cache overwrite");
    lease.Reset(); lease2.Reset();
    auto different = bytes;
    different[16385] ^= 0x7f;
    check(write(second, different), "change only the second package fixture");
    check(CacheFile(second, cache, other, lease2.value) == ERROR_REVISION_MISMATCH &&
          other.empty() && lease2.value == INVALID_HANDLE_VALUE,
          "conflicting bytes cannot replace an existing revision");
    {
        LockedFile explicitOrigin;
        check(OpenVerifiedOrigin(first,second,explicitOrigin.value)==ERROR_REVISION_MISMATCH&&explicitOrigin.value==INVALID_HANDLE_VALUE,
              "a different explicit implementation is rejected even when file length and its first block match");
    }
    check(write(published, different), "corrupt only the test-owned cache after releasing its lease");
    check(CacheFile(first, cache, other, lease2.value) == ERROR_REVISION_MISMATCH,
          "cache corruption is rejected rather than loaded");
    check(CacheFile(first.filename(), cache, other, lease2.value) == ERROR_INVALID_NAME &&
          CacheFile(first, L"relative-cache", other, lease2.value) == ERROR_INVALID_NAME,
          "relative source and cache paths are rejected");
    // The destination itself fits a legacy Win32 path, but appending
    // process / sequence / tick fields to its filename would overflow it.
    {
        const auto bridge = a / L"MacdowsStartupBridge64-123456789abc-release.dll";
        const auto overhead = root.native().size() + 2 + bridge.filename().native().size();
        if (check(overhead < MAX_PATH - 1, "long profile fixture has room for a directory name")) {
            const auto deep = root / std::wstring(MAX_PATH - 1 - overhead, L'x');
            const auto file = deep / bridge.filename();
            LockedFile locked;
            std::filesystem::path target;
            check(write(bridge, bytes) && file.native().size() == MAX_PATH - 1 &&
                  CacheFile(bridge, deep, target, locked.value) == ERROR_SUCCESS &&
                  target == file && locked.value != INVALID_HANDLE_VALUE,
                  "long profile publishes a bridge without extending the final path");
            locked.Reset();
            check(DeleteFileW(file.c_str()) && DeleteFileW(bridge.c_str()) && RemoveDirectoryW(deep.c_str()),
                  "long profile contains no abandoned staging file");
        }
    }
    constexpr size_t Publishers = 8;
    std::array<DWORD, Publishers> status{};
    std::array<std::filesystem::path, Publishers> paths{};
    std::array<std::thread, Publishers> threads;
    for (size_t i = 0; i < Publishers; ++i) threads[i] = std::thread([&, i] {
        LockedFile locked;
        status[i] = CacheFile(first, race, paths[i], locked.value);
    });
    for (auto &thread : threads) thread.join();
    for(size_t i=0;i<Publishers;++i)if(status[i]!=ERROR_SUCCESS)
        std::cout<<"publisher="<<i<<"; cache-error="<<status[i]<<"; published-path-empty="<<paths[i].empty()<<std::endl;
    check(std::all_of(status.begin(), status.end(), [](DWORD result) { return result == ERROR_SUCCESS; }) &&
          std::all_of(paths.begin(), paths.end(), [&](const auto &path) { return path == race / first.filename(); }),
          "concurrent publishers converge on the same verified complete file");
    unsigned temporaryFiles{};
    for (const auto &file : std::filesystem::directory_iterator(race))
        temporaryFiles += file.path().extension() == L".tmp";
    check(!temporaryFiles, "concurrent publication leaves no partial temporary files");
    // Remove individual known test files and empty directories only; never recursively delete.
    DeleteFileW(first.c_str()); DeleteFileW(second.c_str());
    DeleteFileW((cache / first.filename()).c_str()); DeleteFileW((race / first.filename()).c_str());
    const bool removed = RemoveDirectoryW(a.c_str()) && RemoveDirectoryW(b.c_str()) &&
        RemoveDirectoryW(cache.c_str()) && RemoveDirectoryW(race.c_str()) && RemoveDirectoryW(root.c_str());
    check(removed, "remove only this test's known files and empty directories");
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
