// Build a complete entry in a new private phone book. Never open the default phone book or dial.
#define UNICODE
#include <windows.h>
#include <ras.h>
#include <cstdio>
#pragma comment(lib, "rasapi32.lib")
int wmain() {
    wchar_t file[MAX_PATH]{};
    DWORD n = GetFullPathNameW(L"fixture.pbk", MAX_PATH, file, nullptr);
    if (!n || n >= MAX_PATH)
        return 1;
    HANDLE h = CreateFileW(file, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return 2;
    CloseHandle(h);
    RASENTRYW entry{};
    DWORD size = entry.dwSize = sizeof(entry);
    auto status = RasGetEntryPropertiesW(file, L"", &entry, &size, nullptr, nullptr);
    printf("default=%lu size=%lu\n", status, size);
    if (status)
        return 3;
    entry.dwfOptions = 0;
    entry.dwType = RASET_Vpn;
    entry.dwfNetProtocols = RASNP_Ip;
    entry.dwFramingProtocol = RASFP_Ppp;
    wcscpy_s(entry.szDeviceType, L"vpn");
    entry.szDeviceName[0] = 0;
    wcscpy_s(entry.szLocalPhoneNumber, L"offline.invalid");
    status = RasSetEntryPropertiesW(file, L"Offline", &entry, sizeof(entry), nullptr, 0);
    printf("local fixture=%lu\n", status);
    if (status)
        return 4;
    RASENTRYNAMEW item{sizeof(item)};
    DWORD bytes = sizeof(item), count = 0;
    status = RasEnumEntriesW(nullptr, file, &item, &bytes, &count);
    printf("read=%lu count=%lu\n", status, count);
    return status || count != 1;
}
