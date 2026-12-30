// Read-only callback-registration comparison. No HWNDs, input-desktop switch,
// policy publications, foreign target PIDs, source rewriting or elevation.
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
struct Trial {
    std::string name;
    bool registered{}, removed{};
    DWORD error{};
};
std::wstring ObjectName(HANDLE value) {
    DWORD needed{};
    GetUserObjectInformationW(value, UOI_NAME, nullptr, 0, &needed);
    if (!needed)
        return {};
    std::wstring name(needed / sizeof(wchar_t), L'\0');
    if (!GetUserObjectInformationW(value, UOI_NAME, name.data(), needed, &needed))
        return {};
    while (!name.empty() && !name.back())
        name.pop_back();
    return name;
}
std::string Json(const std::wstring &value) {
    const auto n = WideCharToMultiByte(CP_UTF8, 0, value.data(), int(value.size()), nullptr, 0, nullptr, nullptr);
    std::string raw(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), int(value.size()), raw.data(), n, nullptr, nullptr);
    std::string out = "\"";
    for (unsigned char c : raw) {
        if (c == '\\' || c == '\"')
            out += '\\';
        if (c < 32)
            out += '?';
        else
            out += char(c);
    }
    return out + '\"';
}
void WriteTrials(std::ostream &out, const std::vector<Trial> &trials) {
    out << "[";
    bool first = true;
    for (const auto &t : trials) {
        if (!first)
            out << ",";
        first = false;
        out << "{\"name\":\"" << t.name << "\",\"registered\":" << t.registered << ",\"error\":" << t.error
            << ",\"removed\":" << t.removed << "}";
    }
    out << "]";
}
std::vector<Trial> Probe(HMODULE module, WINEVENTPROC event, HOOKPROC before, HOOKPROC after, bool global) {
    std::vector<Trial> trials;
    auto winEvent = [&](const char *name, HMODULE source, DWORD thread, DWORD flags) {
        SetLastError(0);
        auto hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, source, event, GetCurrentProcessId(),
                                    thread, flags);
        const auto error = hook ? 0 : GetLastError();
        trials.push_back({name, hook != nullptr, !hook || UnhookWinEvent(hook) != FALSE, error});
    };
    auto message = [&](const char *name, HMODULE source, int kind, HOOKPROC callback, DWORD thread) {
        SetLastError(0);
        auto hook = SetWindowsHookExW(kind, callback, source, thread);
        const auto error = hook ? 0 : GetLastError();
        trials.push_back({name, hook != nullptr, !hook || UnhookWindowsHookEx(hook) != FALSE, error});
    };
    winEvent("event-incontext-own-thread-module", module, GetCurrentThreadId(), WINEVENT_INCONTEXT);
    winEvent("event-incontext-own-thread-null", nullptr, GetCurrentThreadId(), WINEVENT_INCONTEXT);
    winEvent("event-incontext-own-process-module", module, 0, WINEVENT_INCONTEXT);
    winEvent("event-outofcontext-own-thread-module", module, GetCurrentThreadId(), WINEVENT_OUTOFCONTEXT);
    message("before-own-thread-module", module, WH_CALLWNDPROC, before, GetCurrentThreadId());
    message("before-own-thread-null", nullptr, WH_CALLWNDPROC, before, GetCurrentThreadId());
    message("after-own-thread-module", module, WH_CALLWNDPROCRET, after, GetCurrentThreadId());
    message("after-own-thread-null", nullptr, WH_CALLWNDPROCRET, after, GetCurrentThreadId());
    if (global) {
        message("before-isolated-desktop-module", module, WH_CALLWNDPROC, before, 0);
        message("after-isolated-desktop-module", module, WH_CALLWNDPROCRET, after, 0);
    }
    return trials;
}
bool OwnedByCurrentUser(HANDLE object, DWORD &error) {
    DWORD needed{};
    SECURITY_INFORMATION info = OWNER_SECURITY_INFORMATION;
    GetUserObjectSecurity(object, &info, nullptr, 0, &needed);
    if (!needed || needed > 65536) {
        error = GetLastError();
        return false;
    }
    std::vector<BYTE> security(needed);
    if (!GetUserObjectSecurity(object, &info, security.data(), needed, &needed)) {
        error = GetLastError();
        return false;
    }
    PSID owner{};
    BOOL defaulted{};
    if (!GetSecurityDescriptorOwner(security.data(), &owner, &defaulted) || !IsValidSid(owner)) {
        error = GetLastError();
        return false;
    }
    HANDLE token{};
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        error = GetLastError();
        return false;
    }
    needed = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
    std::vector<BYTE> user(needed);
    const bool loaded = needed && GetTokenInformation(token, TokenUser, user.data(), needed, &needed) != FALSE;
    const auto readError = loaded ? 0 : GetLastError();
    CloseHandle(token);
    if (!loaded) {
        error = readError;
        return false;
    }
    error = 0;
    return EqualSid(owner, reinterpret_cast<TOKEN_USER *>(user.data())->User.Sid) != FALSE;
}
struct AtomSnapshot {
    unsigned occupied{}, project{}, projectDll{}, styleDll{}, bridgeDll{};
    std::vector<std::wstring> samples;
};
AtomSnapshot ReadUserAtoms() {
    AtomSnapshot result;
    wchar_t name[512]{};
    for (unsigned atom = 0xc000; atom <= 0xffff; ++atom) {
        const int length = GetClipboardFormatNameW(atom, name, int(std::size(name)));
        if (length <= 0)
            continue;
        ++result.occupied;
        std::wstring text(name, size_t(length)), lower = text;
        for (auto &c : lower)
            if (c >= L'A' && c <= L'Z')
                c += L'a' - L'A';
        const bool ours = lower.find(L"macdows") != std::wstring::npos ||
                          lower.find(L"windowchanger") != std::wstring::npos ||
                          lower.find(L"window-styler") != std::wstring::npos;
        if (!ours)
            continue;
        ++result.project;
        result.projectDll += lower.find(L".dll") != std::wstring::npos;
        result.styleDll += lower.find(L"macdowsstylehook") != std::wstring::npos;
        result.bridgeDll += lower.find(L"macdowsstartupbridge") != std::wstring::npos;
        if (result.samples.size() < 24)
            result.samples.push_back(text);
    }
    return result;
}
void WriteAtomSnapshot(std::ostream &out, const AtomSnapshot &s) {
    out << "{\"occupiedNames\":" << s.occupied << ",\"projectNames\":" << s.project
        << ",\"projectDllNames\":" << s.projectDll << ",\"styleHookDllNames\":" << s.styleDll
        << ",\"startupBridgeDllNames\":" << s.bridgeDll << ",\"projectOnlySamples\":[";
    bool first = true;
    for (const auto &name : s.samples) {
        if (!first)
            out << ",";
        first = false;
        out << Json(name);
    }
    out << "]}";
}
int InspectAtomCapacity(const wchar_t *output) {
    const auto baseline = ReadUserAtoms();
    const auto unique = L"WindowChanger.AtomCapacityProbe." + std::to_wstring(GetCurrentProcessId()) + L"." +
                        std::to_wstring(GetTickCount64());
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = unique.c_str();
    SetLastError(0);
    const auto atom = RegisterClassW(&cls);
    const auto classError = atom ? 0 : GetLastError();
    const auto during = ReadUserAtoms();
    const bool classRemoved = !atom || UnregisterClassW(unique.c_str(), cls.hInstance) != FALSE;
    SetLastError(0);
    const auto global = GlobalAddAtomW(unique.c_str());
    const auto globalError = global ? 0 : GetLastError();
    const bool globalRemoved = !global || GlobalDeleteAtom(global) == 0;
    const auto after = ReadUserAtoms();
    std::ofstream report{std::filesystem::absolute(output)};
    report << std::boolalpha
           << "{\"firstStringAtom\":49152,\"lastStringAtom\":65535,\"enumeratedRangeSize\":16384,"
              "\"foreignNamesExported\":false,\"baseline\":";
    WriteAtomSnapshot(report, baseline);
    report << ",\"duringOwnedClass\":";
    WriteAtomSnapshot(report, during);
    report << ",\"afterCleanup\":";
    WriteAtomSnapshot(report, after);
    report << ",\"ownedClassRegistered\":" << (atom != 0) << ",\"ownedClassError\":" << classError
           << ",\"ownedClassRemoved\":" << classRemoved << ",\"separateGlobalAtomAdded\":" << (global != 0)
           << ",\"globalAtomError\":" << globalError << ",\"globalAtomRemoved\":" << globalRemoved
           << ",\"registeredWindowMessagesAdded\":0,\"sourceFilesModified\":false,\"naturalStartupAccepted\":false}"
           << std::endl;
    std::cout << "user-atoms=" << baseline.occupied << "/16384; project=" << baseline.project
              << "; project-dll=" << baseline.projectDll << "; owned-class=" << (atom != 0)
              << "; class-error=" << classError << "; global-atom=" << (global != 0)
              << "; cleanup=" << (classRemoved && globalRemoved) << std::endl;
    return report && classRemoved && globalRemoved ? 0 : 1;
}
int wmain(int argc, wchar_t **argv) {
    if (argc == 3 && !wcscmp(argv[1], L"--user-atoms"))
        return InspectAtomCapacity(argv[2]);
    const bool named = argc == 4 && !wcscmp(argv[3], L"--named");
    const bool isolatedFirst = argc == 4 && !wcscmp(argv[3], L"--isolated-station-first");
    const bool logon = isolatedFirst || (argc == 4 && !wcscmp(argv[3], L"--logon-station"));
    if (argc != 3 && !named && !logon)
        return 2;
    const auto image = std::filesystem::absolute(argv[1]);
    const auto output = std::filesystem::absolute(argv[2]);
    const auto originalStation = GetProcessWindowStation();
    const auto originalDesktop = GetThreadDesktop(GetCurrentThreadId());
    const auto originalStationName = ObjectName(originalStation), originalDesktopName = ObjectName(originalDesktop);
    HMODULE module{};
    DWORD loadError{};
    WINEVENTPROC event{};
    HOOKPROC before{}, after{};
    auto load = [&] {
        module =
            LoadLibraryExW(image.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        loadError = module ? 0 : GetLastError();
        auto entry = [&](const char *name, const char *decorated) {
            auto value = module ? GetProcAddress(module, name) : nullptr;
            return value ? value : (module ? GetProcAddress(module, decorated) : nullptr);
        };
        event = reinterpret_cast<WINEVENTPROC>(entry("MacdowsStartupBridge", "_MacdowsStartupBridge@28"));
        before = reinterpret_cast<HOOKPROC>(entry("MacdowsStartupBefore", "_MacdowsStartupBefore@12"));
        after = reinterpret_cast<HOOKPROC>(entry("MacdowsStartupAfter", "_MacdowsStartupAfter@12"));
        return module && event && before && after;
    };
    if (!isolatedFirst)
        load();
    std::vector<Trial> baseline, fresh, restored;
    HWINSTA station{};
    HDESK desktop{};
    DWORD stationError{}, stationAssignError{}, desktopError{}, threadAssignError{};
    bool stationAssigned{}, threadAssigned{}, stationRestored{}, threadRestored{}, desktopClosed = true,
                                                                                   stationClosed = true;
    std::wstring stationName;
    bool stationExisted{}, stationOwnerMatches{}, stationFlagsRead{}, stationVisible{}, stationEligible{};
    DWORD stationOwnerError{}, stationFlagsError{};
    if (isolatedFirst || (module && event && before && after)) {
        if (!isolatedFirst)
            baseline = Probe(module, event, before, after, false);
        // Standard CREATE_ONLY modes refuse an existing station. The explicit
        // station-first diagnostic uses existing granted access to create only
        // a new private desktop in a distinct noninteractive logon station; it
        // never reads existing desktops/windows or changes object security.
        const auto unique = L"WindowChanger.CallbackProbe." + std::to_wstring(GetCurrentProcessId()) + L"." +
                            std::to_wstring(GetTickCount64());
        SetLastError(0);
        station = CreateWindowStationW(named ? unique.c_str() : nullptr, logon ? 0 : CWF_CREATE_ONLY, WINSTA_ALL_ACCESS,
                                       nullptr);
        const auto createStatus = GetLastError();
        stationError = station ? 0 : createStatus;
        stationExisted = station && createStatus == ERROR_ALREADY_EXISTS;
        if (station) {
            stationName = ObjectName(station);
            USEROBJECTFLAGS flags{};
            DWORD bytes{};
            stationFlagsRead = GetUserObjectInformationW(station, UOI_FLAGS, &flags, sizeof(flags), &bytes) != FALSE;
            stationFlagsError = stationFlagsRead ? 0 : GetLastError();
            stationVisible = (flags.dwFlags & WSF_VISIBLE) != 0;
            stationOwnerMatches = OwnedByCurrentUser(station, stationOwnerError);
            stationEligible = !logon || (stationFlagsRead && !stationVisible && stationName != originalStationName &&
                                         (stationOwnerMatches || isolatedFirst));
            stationAssigned = stationEligible && SetProcessWindowStation(station) != FALSE;
            stationAssignError = stationAssigned ? 0 : stationEligible ? GetLastError() : ERROR_ACCESS_DENIED;
            if (stationAssigned) {
                const auto desktopName = L"CallbackProbe." + std::to_wstring(GetCurrentProcessId()) + L"." +
                                         std::to_wstring(GetTickCount64());
                desktop = CreateDesktopW(desktopName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
                desktopError = desktop ? 0 : GetLastError();
                if (desktop) {
                    threadAssigned = SetThreadDesktop(desktop) != FALSE;
                    threadAssignError = threadAssigned ? 0 : GetLastError();
                    if (threadAssigned && ((module && event && before && after) || (isolatedFirst && load())))
                        fresh = Probe(module, event, before, after, true);
                }
            }
        }
    }
    stationRestored = originalStation && SetProcessWindowStation(originalStation) != FALSE;
    threadRestored = originalDesktop && SetThreadDesktop(originalDesktop) != FALSE;
    if (stationRestored && threadRestored && module && event && before && after)
        restored = Probe(module, event, before, after, false);
    if (desktop)
        desktopClosed = CloseDesktop(desktop) != FALSE;
    if (station)
        stationClosed = CloseWindowStation(station) != FALSE;
    bool removed = true;
    for (const auto *list : {&baseline, &fresh, &restored})
        for (const auto &trial : *list)
            removed = removed && trial.removed;
    if (module)
        FreeLibrary(module);
    std::ofstream record{output};
    record << std::boolalpha << "{\"module\":" << Json(image.wstring())
           << ",\"initialRegistrationOnIsolatedStation\":" << isolatedFirst
           << ",\"existingDesktopsAccessed\":false,\"stationOwnerChanged\":false,\"currentLogonStationRequested\":"
           << logon << ",\"stationExisted\":" << stationExisted
           << ",\"stationOwnerMatchesCurrentUser\":" << stationOwnerMatches
           << ",\"stationOwnerError\":" << stationOwnerError << ",\"stationFlagsRead\":" << stationFlagsRead
           << ",\"stationFlagsError\":" << stationFlagsError << ",\"stationVisible\":" << stationVisible
           << ",\"stationEligible\":" << stationEligible << ",\"namedStationRequested\":" << named
           << ",\"loadError\":" << loadError << ",\"originalStation\":" << Json(originalStationName)
           << ",\"originalDesktop\":" << Json(originalDesktopName) << ",\"createdStation\":" << Json(stationName)
           << ",\"stationCreateError\":" << stationError << ",\"stationAssigned\":" << stationAssigned
           << ",\"stationAssignError\":" << stationAssignError << ",\"desktopCreateError\":" << desktopError
           << ",\"threadAssigned\":" << threadAssigned << ",\"threadAssignError\":" << threadAssignError
           << ",\"stationRestored\":" << stationRestored << ",\"threadRestored\":" << threadRestored
           << ",\"desktopClosed\":" << desktopClosed << ",\"stationClosed\":" << stationClosed
           << ",\"allHooksRemoved\":" << removed
           << ",\"inputDesktopSwitched\":false,\"sourceFileModified\":false,\"naturalStartupAccepted\":false,"
              "\"baseline\":";
    WriteTrials(record, baseline);
    record << ",\"isolatedStation\":";
    WriteTrials(record, fresh);
    record << ",\"afterRestore\":";
    WriteTrials(record, restored);
    record << "}" << std::endl;
    std::cout << "station-probe; created=" << (station != nullptr) << "; create-error=" << stationError
              << "; entered=" << threadAssigned << "; baseline=" << baseline.size() << "; isolated=" << fresh.size()
              << "; restored=" << (stationRestored && threadRestored) << "; closed=" << (desktopClosed && stationClosed)
              << "; hooks-removed=" << removed << std::endl;
    return module && event && before && after && threadAssigned && stationRestored && threadRestored && desktopClosed &&
                   stationClosed && removed
               ? 0
               : 1;
}
