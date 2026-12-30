// Generic installed-application probe. Only caller-supplied commands are launched.
#include "startup-bridge/api.h"
// SHOW callbacks are delayed notifications, not compositor-frame evidence.
#include "window-rules.h"
#include "protocol.h"
#include "startup-hook.h"
#include "adapter-window-role.h"
#include "caption-colors.h"
#include "installed-window-proof.h"
#include "installed-shortcut-capture.h"
#include "original-title-layout.h"
#include "startup-application-presentation.h"
#include <sddl.h>
#include <tlhelp32.h>
#include <dwmapi.h>
#include <commctrl.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <wct.h>
#include <UIAutomation.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <filesystem>
#include <iostream>
#include <climits>
#include <clocale>
#include <cstring>
#include <locale>
#include <map>
#include <optional>
#include <set>
#include <atomic>
#include <thread>
#include <vector>

namespace {
// Redirect only the sample's file locations. The controller needs its normal
// startup bridge cache, and diagnostic subprocesses keep the original environment.
// This does not isolate the registry or known folders resolved outside the environment.
struct SampleProfile {
    std::filesystem::path root;
    std::vector<wchar_t> block;
    bool Prepare(bool lowIntegrity) {
        if (root.empty())
            return true;
        std::error_code error;
        auto local = root / L"AppData" / L"Local", roaming = root / L"AppData" / L"Roaming";
        if (lowIntegrity) {
            // The restricted child must be able to write its own temporary
            // files. Label only a newly created profile, never an existing path.
            std::filesystem::create_directories(root.parent_path(), error);
            PSECURITY_DESCRIPTOR descriptor{};
            if (error || !ConvertStringSecurityDescriptorToSecurityDescriptorW(L"S:(ML;OICI;NW;;;LW)", SDDL_REVISION_1,
                                                                               &descriptor, nullptr))
                return false;
            SECURITY_ATTRIBUTES security{sizeof(security), descriptor, FALSE};
            const bool created = CreateDirectoryW(root.c_str(), &security) != FALSE;
            LocalFree(descriptor);
            if (!created)
                return false;
        } else if (!std::filesystem::create_directories(root, error))
            return false;
        if (!std::filesystem::create_directories(local, error) || !std::filesystem::create_directories(roaming, error))
            return false;
        auto less = [](const std::wstring &a, const std::wstring &b) {
            return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
        };
        std::map<std::wstring, std::wstring, decltype(less)> values(less);
        auto env = GetEnvironmentStringsW();
        if (!env)
            return false;
        for (auto p = env; *p; p += wcslen(p) + 1) {
            const auto split = wcschr(p + 1, L'=');
            if (split)
                values[std::wstring(p, size_t(split - p))] = split + 1;
        }
        FreeEnvironmentStringsW(env);
        for (auto key : {L"USERPROFILE", L"HOME", L"TEMP", L"TMP"})
            values[key] = root.native();
        values[L"LOCALAPPDATA"] = local.native();
        values[L"APPDATA"] = roaming.native();
        for (auto &[key, value] : values) {
            auto entry = key + L"=" + value;
            block.insert(block.end(), entry.c_str(), entry.c_str() + entry.size() + 1);
        }
        block.push_back(0);
        return true;
    }
};

struct Process {
    PROCESS_INFORMATION info{};
    bool Start(const wchar_t *file, const std::wstring &args, wchar_t *desktop, HANDLE job, bool lowIntegrity = false,
               bool resume = true, DWORD creationFlags = 0, SampleProfile *profile = nullptr) {
        STARTUPINFOW startup{sizeof(startup)};
        startup.lpDesktop = desktop;
        std::wstring command = L"\"" + std::wstring(file) + L"\" " + args;
        const bool redirect = profile && !profile->block.empty();
        if (redirect)
            creationFlags |= CREATE_UNICODE_ENVIRONMENT;
        if (!CreateProcessW(file, command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED | creationFlags,
                            redirect ? profile->block.data() : nullptr, redirect ? profile->root.c_str() : nullptr,
                            &startup, &info))
            return false;
        bool lowered = true;
        if (lowIntegrity) {
            HANDLE token{};
            alignas(DWORD) BYTE sid[SECURITY_MAX_SID_SIZE]{};
            DWORD sidLength = sizeof(sid);
            TOKEN_MANDATORY_LABEL label{};
            lowered = CreateWellKnownSid(WinLowLabelSid, nullptr, sid, &sidLength) &&
                      OpenProcessToken(info.hProcess, TOKEN_ADJUST_DEFAULT, &token);
            if (lowered) {
                label.Label = {sid, SE_GROUP_INTEGRITY};
                lowered = SetTokenInformation(token, TokenIntegrityLevel, &label, sizeof(label) + sidLength) != FALSE;
            }
            if (token)
                CloseHandle(token);
        }
        if (!lowered || (job && !AssignProcessToJobObject(job, info.hProcess)) ||
            (resume && ResumeThread(info.hThread) == DWORD(-1))) {
            const auto error = GetLastError();
            TerminateProcess(info.hProcess, 99);
            WaitForSingleObject(info.hProcess, 2000);
            SetLastError(error);
            return false;
        }
        return true;
    }
    ~Process() {
        if (info.hThread)
            CloseHandle(info.hThread);
        if (info.hProcess)
            CloseHandle(info.hProcess);
    }
};
struct DialogProcess {
    HANDLE handle{};
    ~DialogProcess() {
        if (handle)
            CloseHandle(handle);
    }
    bool MatchImage(DWORD pid, const std::filesystem::path &expected) {
        const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
        if (!process)
            return false;
        wchar_t image[32768]{};
        DWORD size = ARRAYSIZE(image);
        if (!QueryFullProcessImageNameW(process, 0, image, &size) ||
            CompareStringOrdinal(image, -1, expected.c_str(), -1, TRUE) != CSTR_EQUAL) {
            CloseHandle(process);
            return false;
        }
        if (handle)
            CloseHandle(handle);
        handle = process;
        return true;
    }
};
struct Result {
    HWND window{};
    DWORD pid{};
    std::wstring cls;
    bool ownedAtNotification{}, synchronousAtNotification{}, eligible{}, owned{};
    ULONG_PTR timing{}, adapter{};
    ULONGLONG ms{};
    struct {
        LONG_PTR style{}, extended{};
        int titleLength{};
        bool canPrepare{}, shell{}, perPixel{};
        // A transient top-level may disappear before the restoration
        // snapshot. Preserve just its initial extents, never its pixels.
        LONG frameWidth{-1}, frameHeight{-1}, clientWidth{-1}, clientHeight{-1};
        LONG buttonsWidth{-1}, buttonsHeight{-1};
        int onMonitor{-1}, commands{-1};
    } show;
    bool showNotification{}, layoutAtShow{};
};
bool captureWpfTransfer{}, captureStartupDialogs{};
bool LayoutAtShow(HWND window, DWORD pid, bool dialog);
std::vector<Result> results;
std::map<HWND, size_t> live;
HANDLE activeJob{};
const HANDLE *shortcutProcess{};
styler::testing::StartupWindowScope CurrentScope() {
    return {activeJob, shortcutProcess};
}
HWND activeController{};
bool OwnedByActiveController(HWND window) {
    const auto host = static_cast<HWND>(GetPropW(window, styler::OwnerProperty));
    return activeController && host &&
           (host == activeController || GetPropW(host, styler::HostParentProperty) == activeController);
}
ULONGLONG launched{};

void RecordWindow(HWND window, DWORD pid, bool showNotification) {
    wchar_t cls[256]{};
    GetClassNameW(window, cls, ARRAYSIZE(cls));
    const auto owner = OwnedByActiveController(window) ? GetPropW(window, styler::OwnerProperty) : nullptr;
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    const auto extended = GetWindowLongPtrW(window, GWL_EXSTYLE);
    DWORD flags{};
    const bool perPixel = (extended & WS_EX_LAYERED) && !GetLayeredWindowAttributes(window, nullptr, nullptr, &flags);
    const int titleLength = GetWindowTextLengthW(window);
    const bool canPrepare = styler::CanPrepareAdapterWindow(window, style, extended);
    const bool shell = styler::IsShellWindow(window, cls, extended);
    // Synchronous 301 attachment retires WS_DLGFRAME before SHOW. An
    // untitled dialog then loses the usual native caption identity.
    const bool retiredDialog = !titleLength && owner &&
                               (!wcscmp(cls, L"#32770") || ((extended & WS_EX_CONTROLPARENT) &&
                                                            GetClassLongW(window, GCL_CBWNDEXTRA) == DLGWINDOWEXTRA)) &&
                               reinterpret_cast<ULONG_PTR>(GetPropW(window, styler::AdapterProperty)) == 301 &&
                               (style & (WS_CAPTION | WS_SYSMENU)) == (WS_BORDER | WS_SYSMENU) &&
                               GetPropW(window, styler::SynchronousStartupProperty) == owner;
    // An untitled WPF tool also retires WS_DLGFRAME before SHOW. Require
    // an actual synchronous WPF binding before checking the original role.
    const bool retiredWpfTool =
        !titleLength && owner && reinterpret_cast<ULONG_PTR>(GetPropW(window, styler::AdapterProperty)) == 258 &&
        GetPropW(window, styler::SynchronousStartupProperty) == owner && (style & WS_CAPTION) == WS_BORDER &&
        styler::IsWpfOwnedTitleTool(window, style | WS_DLGFRAME, extended);
    const bool eligible =
        !(style & WS_CHILD) && canPrepare && !shell &&
        (!perPixel || styler::IsLayeredWpfLayout(window, style, extended)) &&
        (titleLength || retiredDialog || retiredWpfTool || styler::HasUntitledAdapterIdentity(window, style, extended));
    if (!showNotification && (!eligible || !owner))
        return;
    live.emplace(window, results.size());
    results.push_back(
        {window,
         pid,
         cls,
         showNotification && owner,
         showNotification && owner && GetPropW(window, styler::SynchronousStartupProperty) == owner,
         eligible,
         owner != nullptr,
         showNotification ? reinterpret_cast<ULONG_PTR>(GetPropW(window, styler::AttachTimingProperty)) : 0,
         reinterpret_cast<ULONG_PTR>(GetPropW(window, styler::AdapterProperty)),
         GetTickCount64() - launched,
         {style, extended, titleLength, canPrepare, shell, perPixel},
         showNotification});
    // Read only unclaimed candidates. Do not deliver a synchronous
    // message to a window in the middle of showing itself, or change
    // eligibility based on a single observation.
    if (showNotification && eligible && !owner) {
        RECT frame{}, client{}, buttons{};
        DWORD currentPid{};
        const bool outer = GetWindowRect(window, &frame) != FALSE;
        const bool inside = GetClientRect(window, &client) != FALSE;
        const bool native = SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CAPTION_BUTTON_BOUNDS,
                                                            &buttons, sizeof(buttons)));
        const bool onScreen = outer && MonitorFromRect(&frame, MONITOR_DEFAULTTONULL);
        if (GetWindowThreadProcessId(window, &currentPid) && currentPid == pid) {
            auto &show = results.back().show;
            if (outer) {
                show.frameWidth = frame.right - frame.left;
                show.frameHeight = frame.bottom - frame.top;
                show.onMonitor = onScreen;
            }
            if (inside) {
                show.clientWidth = client.right - client.left;
                show.clientHeight = client.bottom - client.top;
            }
            if (native) {
                show.buttonsWidth = buttons.right - buttons.left;
                show.buttonsHeight = buttons.bottom - buttons.top;
            }
            show.commands = int(style & (WS_SYSMENU | WS_MAXIMIZEBOX | WS_MINIMIZEBOX));
        }
    }
    // A short-lived notice can precede its owner or disable an already
    // styled sheet. Capture the same full layout proof while both are live.
    const auto parent = GetWindow(window, GW_OWNER);
    const bool notice = captureStartupDialogs && results.back().adapter == 301 && results.back().cls == L"#32770" &&
                        parent &&
                        GetWindowThreadProcessId(parent, nullptr) == GetWindowThreadProcessId(window, nullptr) &&
                        (!IsWindowVisible(parent) || (!IsWindowEnabled(parent) && OwnedByActiveController(parent)));
    // A hidden controller request can win before the startup callback.
    // Measure that layout at SHOW separately. It is not evidence of delivery
    // by the synchronous startup hook and cannot satisfy --require-pre-show.
    const bool hiddenDialog = captureStartupDialogs && results.back().adapter == 301 &&
                              results.back().cls == L"#32770" && !results.back().synchronousAtNotification;
    // A Qt application-modal dialog can have no HWND owner. Its first
    // instance may already be gone by the time the second is inspected.
    const bool qtDialog =
        captureStartupDialogs && results.back().adapter == 301 && !styler::QtClassPrefix(cls, L"QWindowIcon").empty();
    // Both Widgets and Quick can destroy an owned HWND before the end
    // of observation. Check the delegated native frame while it is live.
    const bool qtOwnedFrame = captureStartupDialogs && parent &&
                              (results.back().adapter == 256 || results.back().adapter == 257) &&
                              GetPropW(window, styler::InlineProperty) == reinterpret_cast<HANDLE>(301) &&
                              GetWindowThreadProcessId(parent, nullptr) == GetWindowThreadProcessId(window, nullptr) &&
                              OwnedByActiveController(parent);
    // Modal WinForms editors can close before the final snapshot.
    const bool formsOwnedFrame =
        captureStartupDialogs && parent && results.back().adapter == 283 &&
        results.back().cls.starts_with(L"WindowsForms10.Window.") &&
        GetWindowThreadProcessId(parent, nullptr) == GetWindowThreadProcessId(window, nullptr) &&
        !IsWindowEnabled(parent) && OwnedByActiveController(parent);
    const bool dialogAtShow = notice || qtDialog || qtOwnedFrame || formsOwnedFrame;
    if (hiddenDialog && showNotification && eligible && owner && results.back().timing == 1) {
        LayoutAtShow(window, pid, true);
    } else if ((dialogAtShow || (captureWpfTransfer && results.back().adapter == 258)) && showNotification &&
               eligible && owner && results.back().synchronousAtNotification && results.back().timing == 1) {
        const size_t index = results.size() - 1;
        const bool ready = LayoutAtShow(window, pid, dialogAtShow);
        results[index].layoutAtShow = ready;
    }
}

void CALLBACK Observe(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (!activeJob || !window || object != OBJID_WINDOW || child != CHILDID_SELF)
        return;
    if (event == EVENT_OBJECT_DESTROY) {
        if (auto it = live.find(window); it != live.end()) {
            results[it->second].window = nullptr;
            live.erase(it);
        }
        return;
    }
    if (event != EVENT_OBJECT_SHOW || GetAncestor(window, GA_ROOT) != window || live.contains(window))
        return;
    DWORD pid{};
    GetWindowThreadProcessId(window, &pid);
    if (CurrentScope().Owns(pid))
        RecordWindow(window, pid, true);
}

const wchar_t *topologyChildClass{};
struct TopologyEvent {
    HWND window{}, root{}, owner{};
    DWORD event{}, tick{}, pid{};
    std::array<wchar_t, 128> className{};
};
std::array<TopologyEvent, 256> topology{};
size_t topologyCount{}, topologyWritten{};
bool topologyOverflow{};

void CALLBACK ObserveTopology(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD tick) {
    if (!activeJob || !window || object != OBJID_WINDOW || child != CHILDID_SELF)
        return;

    TopologyEvent sample{};
    if (event == EVENT_OBJECT_DESTROY) {
        // The callback can arrive after the HWND has lost its class and owner.
        for (size_t i = topologyCount; i > 0; --i) {
            const auto &prior = topology[i - 1];
            if (prior.window == window) {
                if (prior.event == EVENT_OBJECT_DESTROY)
                    return;
                sample = prior;
                break;
            }
        }
        if (!sample.window)
            return;
        sample.event = event;
        sample.tick = tick;
    } else {
        if (event != EVENT_OBJECT_CREATE && event != EVENT_OBJECT_SHOW && event != EVENT_OBJECT_CLOAKED &&
            event != EVENT_OBJECT_UNCLOAKED)
            return;
        const auto root = GetAncestor(window, GA_ROOT);
        sample = {window, root, GetWindow(root, GW_OWNER), event, tick};
        if (!root || !GetClassNameW(window, sample.className.data(), static_cast<int>(sample.className.size())) ||
            (root != window && wcscmp(sample.className.data(), topologyChildClass) != 0) ||
            !GetWindowThreadProcessId(window, &sample.pid) || !CurrentScope().Owns(sample.pid))
            return;
    }
    if (topologyCount == topology.size()) {
        topologyOverflow = true;
        return;
    }
    topology[topologyCount++] = sample;
}

void WriteTopologyClockAnchor(const wchar_t *stage) {
    LARGE_INTEGER frequency{}, before{}, after{};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&before);
    const auto tick = GetTickCount64();
    QueryPerformanceCounter(&after);
    std::wcout << L"  topology-clock; stage=" << stage << L" tick64=" << tick << L" qpc-before=" << before.QuadPart
               << L" qpc-after=" << after.QuadPart << L" frequency=" << frequency.QuadPart << std::endl;
}

void WriteTopology(const wchar_t *stage) {
    WriteTopologyClockAnchor(stage);
    for (size_t i = topologyWritten; i < topologyCount; ++i) {
        const auto &event = topology[i];
        const auto kind = event.event == EVENT_OBJECT_CREATE    ? L"create"
                          : event.event == EVENT_OBJECT_DESTROY ? L"destroy"
                          : event.event == EVENT_OBJECT_SHOW    ? L"show"
                          : event.event == EVENT_OBJECT_CLOAKED ? L"cloak"
                                                                : L"uncloak";
        std::wcout << L"  topology; event=" << kind << L" tick=" << event.tick << L" pid=" << event.pid << L" hwnd="
                   << event.window << L" root=" << event.root << L" owner=" << event.owner << L" class="
                   << event.className.data() << std::endl;
    }
    topologyWritten = topologyCount;
    std::wcout << L"  topology-overflow=" << topologyOverflow << std::endl;
}

void RecordVisibleRootsForRestoration() {
    // The shell child can become verifiable after its SHOW event was delivered.
    // Current desktop and process scope allow a before/after inspection only.
    const auto scope = CurrentScope();
    bool enumerated{};
    const auto windows = styler::testing::OwnedVisibleWindows(scope, &enumerated);
    if (!enumerated)
        return;
    for (const auto window : windows) {
        if (live.contains(window))
            continue;
        DWORD pid{}, cloaked{};
        if (GetWindowThreadProcessId(window, &pid) && scope.Owns(pid) && IsWindowVisible(window) &&
            SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && !cloaked)
            RecordWindow(window, pid, false);
    }
}

void Pump(DWORD duration) {
    const auto end = GetTickCount64() + duration;
    do {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    } while (GetTickCount64() < end);
}
void WriteRect(const RECT &rect) {
    std::wcout << L'[' << rect.left << L',' << rect.top << L',' << rect.right << L',' << rect.bottom << L']';
}

void WriteWindowRegion(HWND window) {
    const auto region = CreateRectRgn(0, 0, 0, 0);
    SetLastError(ERROR_SUCCESS);
    const int kind = region ? GetWindowRgn(window, region) : ERROR;
    const DWORD error = !region ? ERROR_NOT_ENOUGH_MEMORY : kind == ERROR ? GetLastError() : ERROR_SUCCESS;
    const DWORD size = kind != ERROR ? GetRegionData(region, 0, nullptr) : 0;
    // This is diagnostic data. A larger shape remains unverified.
    constexpr DWORD maxSize = 1024 * 1024;
    std::vector<DWORD> storage;
    if (size >= sizeof(RGNDATAHEADER) && size <= maxSize)
        storage.resize((size + sizeof(DWORD) - 1) / sizeof(DWORD));
    auto *data = reinterpret_cast<RGNDATA *>(storage.data());
    const bool exact = !storage.empty() && GetRegionData(region, size, data) == size &&
                       data->rdh.dwSize == sizeof(RGNDATAHEADER) && data->rdh.iType == RDH_RECTANGLES &&
                       data->rdh.nCount <= (size - sizeof(RGNDATAHEADER)) / sizeof(RECT);
    if (region)
        DeleteObject(region);
    std::wcout << L",\"region\":{\"kind\":" << kind << L",\"lastError\":" << error << L",\"exact\":" << exact
               << L",\"rects\":[";
    if (exact) {
        for (DWORD index = 0; index < data->rdh.nCount; ++index) {
            if (index)
                std::wcout << L',';
            RECT rect{};
            std::memcpy(&rect, data->Buffer + index * sizeof(RECT), sizeof(rect));
            WriteRect(rect);
        }
    }
    std::wcout << L"]}";
}

void WriteRestorationSnapshots(std::wstring_view phase) {
    // Only windows witnessed on the isolated application's own job are sampled.
    for (size_t index = 0; index < results.size(); ++index) {
        const auto &result = results[index];
        if (!result.eligible)
            continue;
        const HWND window = result.window;
        DWORD pid{};
        const DWORD tid = window ? GetWindowThreadProcessId(window, &pid) : 0;
        const auto process =
            tid && pid == result.pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
        BOOL belongs{};
        const bool jobWindow = process && IsProcessInJob(process, activeJob, &belongs) && belongs;
        if (process)
            CloseHandle(process);
        std::wcout << L"restoration-snapshot {\"phase\":\"" << phase << L"\",\"ordinal\":" << index << L",\"hwnd\":"
                   << reinterpret_cast<UINT_PTR>(window) << L",\"pid\":" << pid << L",\"tid\":" << tid << L",\"owned\":"
                   << (jobWindow && OwnedByActiveController(window));
        if (!jobWindow) {
            std::wcout << L",\"valid\":0}" << std::endl;
            continue;
        }
        std::wcout << L",\"classUnits\":[";
        for (size_t character = 0; character < result.cls.size(); ++character) {
            if (character)
                std::wcout << L',';
            std::wcout << static_cast<unsigned>(result.cls[character]);
        }
        std::wcout << L']';
        styler::WindowGeometryScope scope(window);
        RECT outer{}, client{};
        POINT corners[2]{};
        const BOOL rects = GetWindowRect(window, &outer) && GetClientRect(window, &client);
        corners[0] = {client.left, client.top};
        corners[1] = {client.right, client.bottom};
        SetLastError(ERROR_SUCCESS);
        const int clientOffset = MapWindowPoints(window, nullptr, corners, 2);
        const bool clientMapped = clientOffset || GetLastError() == ERROR_SUCCESS;
        const auto style = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_STYLE));
        SetLastError(ERROR_SUCCESS);
        const auto extended = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_EXSTYLE));
        const bool extendedKnown = extended || GetLastError() == ERROR_SUCCESS;
        const auto dpi = GetDpiForWindow(window);
        const bool propertiesRemain =
            GetPropW(window, styler::OwnerProperty) || GetPropW(window, styler::AttachTimingProperty) ||
            GetPropW(window, styler::SynchronousStartupProperty) || GetPropW(window, styler::AdapterProperty);
        std::wcout << L",\"stylerProperties\":" << propertiesRemain << L",\"style\":" << style << L",\"exStyle\":"
                   << extended << L",\"dpi\":" << dpi << L",\"outer\":";
        WriteRect(outer);
        std::wcout << L",\"client\":";
        WriteRect(
            {corners[0].x - outer.left, corners[0].y - outer.top, corners[1].x - outer.left, corners[1].y - outer.top});
        WriteWindowRegion(window);
        std::wcout << L",\"dwm\":{";
        for (const auto [name, attribute] :
             {std::pair{L"ncRendering", DWMWA_NCRENDERING_ENABLED}, std::pair{L"dark", DWMWA_USE_IMMERSIVE_DARK_MODE},
              std::pair{L"corner", DWMWA_WINDOW_CORNER_PREFERENCE}, std::pair{L"backdrop", DWMWA_SYSTEMBACKDROP_TYPE},
              std::pair{L"captionColor", DWMWA_CAPTION_COLOR}, std::pair{L"textColor", DWMWA_TEXT_COLOR},
              std::pair{L"cloaked", DWMWA_CLOAKED}}) {
            DWORD value{};
            const auto hr = DwmGetWindowAttribute(window, attribute, &value, sizeof(value));
            if (attribute != DWMWA_NCRENDERING_ENABLED)
                std::wcout << L',';
            std::wcout << L'\"' << name << L"\":[ " << hr << L',' << value << L']';
        }
        // Match the same window thread after reading the state. The paired
        // audit also requires the same observed lifecycle in all four samples.
        DWORD finalPid{};
        const auto finalTid = GetWindowThreadProcessId(window, &finalPid);
        const bool valid = rects && clientMapped && style && extendedKnown && dpi && !result.cls.empty() &&
                           finalTid == tid && finalPid == pid && !IsRectEmpty(&outer);
        std::wcout << L"},\"valid\":" << valid << L'}' << std::endl;
    }
}

HANDLE IsolatedJob() {
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        return job;
    if (job)
        CloseHandle(job);
    return nullptr;
}
// Short-lived windows may be gone before an out-of-process SHOW callback
// runs. Count the PID-scoped notifications even if the HWND is now invalid.
// This mode never starts the controller or queries any target window.
struct EntryCounts {
    unsigned creates{}, shows{}, destroys{};
} entryCounts;
void CALLBACK ObserveEntry(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (!window || object != OBJID_WINDOW || child != CHILDID_SELF)
        return;
    if (event == EVENT_OBJECT_CREATE)
        ++entryCounts.creates;
    if (event == EVENT_OBJECT_SHOW)
        ++entryCounts.shows;
    if (event == EVENT_OBJECT_DESTROY)
        ++entryCounts.destroys;
}

constexpr wchar_t EntryDesktop[] = L"WindowChanger-Entry-";
int EntryFixture() {
    wchar_t name[128]{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, name, sizeof(name), nullptr) ||
        !std::wstring_view(name).starts_with(EntryDesktop))
        return 3;
    const auto window =
        CreateWindowExW(0, L"STATIC", L"Entry test", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                        CW_USEDEFAULT, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!window)
        return 3;
    ShowWindow(window, SW_SHOWNOACTIVATE);
    return DestroyWindow(window) ? 0 : 3;
}

int ObserveEntryLaunch(const wchar_t *self, const wchar_t *target) {
    const bool control = std::wstring_view(target) == L"--calibrate";
    if (!control && !std::filesystem::path(target).is_absolute())
        return 2;
    const auto original = GetThreadDesktop(GetCurrentThreadId());
    std::wstring name =
        EntryDesktop + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop)
        return 3;
    if (!SetThreadDesktop(desktop)) {
        CloseDesktop(desktop);
        return 3;
    }

    const auto job = IsolatedJob();
    Process app;
    int result = 3;
    if (job && app.Start(control ? self : target, control ? L"--entry-fixture" : L"", name.data(), job, false, false)) {
        const auto hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_SHOW, nullptr, ObserveEntry,
                                          app.info.dwProcessId, 0, WINEVENT_OUTOFCONTEXT);
        if (hook && ResumeThread(app.info.hThread) != DWORD(-1)) {
            const auto deadline = GetTickCount64() + 4000;
            DWORD wait = WAIT_TIMEOUT;
            for (;;) {
                const auto now = GetTickCount64();
                if (now >= deadline) {
                    wait = WAIT_TIMEOUT;
                    break;
                }
                wait = MsgWaitForMultipleObjectsEx(1, &app.info.hProcess, DWORD(deadline - now), QS_ALLINPUT,
                                                   MWMO_INPUTAVAILABLE);
                if (wait != WAIT_OBJECT_0 + 1)
                    break;
                MSG msg{};
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
            }
            // Drain notifications queued just before process exit. The job
            // reports descendants even when they have also exited already.
            Pump(150);
            JOBOBJECT_BASIC_ACCOUNTING_INFORMATION counts{};
            DWORD code{};
            if (GetExitCodeProcess(app.info.hProcess, &code) &&
                QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &counts, sizeof(counts), nullptr)) {
                std::wcout << L"entry-events calibration=" << control << L" exited=" << (wait == WAIT_OBJECT_0)
                           << L" code=" << code << L" processes=" << counts.TotalProcesses << L" active="
                           << counts.ActiveProcesses << L" creates=" << entryCounts.creates << L" shows="
                           << entryCounts.shows << L" destroys=" << entryCounts.destroys << std::endl;
                if (wait == WAIT_OBJECT_0 && !code && !counts.ActiveProcesses && counts.TotalProcesses == 1 &&
                    (!control || (entryCounts.creates && entryCounts.shows && entryCounts.destroys)))
                    result = 0;
            }
        }
        if (hook && !UnhookWinEvent(hook))
            result = 3;
    }
    if (job)
        CloseHandle(job);
    if (!SetThreadDesktop(original) || !CloseDesktop(desktop))
        result = 3;
    return result;
}

struct MessageValue {
    bool received{};
    DWORD error{};
    DWORD_PTR value{};
    ULONGLONG elapsedMs{};
};
bool WriteCaptionCapabilities(const std::filesystem::path &probe, const std::filesystem::path &directory,
                              wchar_t *desktop, bool windowTree, styler::testing::StartupWindowScope scope,
                              bool frameworkTree = false, bool layoutButtons = false) {
    auto windows = styler::testing::OwnedVisibleWindows(scope);
    styler::testing::RemoveCloakedStartupWindows(windows);
    size_t reports{};
    bool succeeded = true;
    for (const auto window : windows) {
        DWORD pid{};
        if (!GetWindowThreadProcessId(window, &pid) || IsIconic(window))
            continue;
        const auto handle = std::to_wstring(reinterpret_cast<UINT_PTR>(window));
        const auto report = directory / (std::to_wstring(pid) + L"-" + handle + L".json");
        const auto arguments = handle + L" " + std::to_wstring(pid) + L" \"" + report.wstring() +
                               (layoutButtons   ? L"\" --layout-buttons"
                                : frameworkTree ? L"\" --framework-tree"
                                : windowTree    ? L"\" --window-tree"
                                                : L"\" --caption-commands");
        Process reader;
        if (!reader.Start(probe.c_str(), arguments, desktop, nullptr, false, true, CREATE_NO_WINDOW)) {
            std::wcerr << L"  title-capability-start-error=" << GetLastError() << std::endl;
            succeeded = false;
            continue;
        }
        if (WaitForSingleObject(reader.info.hProcess, (windowTree || frameworkTree || layoutButtons) ? 15000 : 5000) !=
            WAIT_OBJECT_0) {
            TerminateProcess(reader.info.hProcess, ERROR_TIMEOUT);
            WaitForSingleObject(reader.info.hProcess, 1000);
            std::wcerr << L"  title-capability-timeout; pid=" << pid << L" hwnd=" << window << std::endl;
            return false;
        }
        DWORD exitCode{};
        const bool written = GetExitCodeProcess(reader.info.hProcess, &exitCode) && !exitCode &&
                             std::filesystem::is_regular_file(report);
        std::wcout << L"  title-capability; pid=" << pid << L" hwnd=" << window << L" exit=" << exitCode << L" written="
                   << written << L" report=" << report.wstring() << std::endl;
        succeeded &= written;
        reports += written;
    }
    return succeeded && reports > 0;
}

// Observer-only, one newly launched window on the private desktop. Compare
// the framework tree in both states and restore the initial presentation.
bool CompareFrameworkStates(const std::filesystem::path &probe, const std::filesystem::path &directory,
                            wchar_t *desktop, styler::testing::StartupWindowScope scope, bool views = false) {
    auto windows = styler::testing::OwnedVisibleWindows(scope);
    styler::testing::RemoveCloakedStartupWindows(windows);
    if (!desktop || windows.size() != 1)
        return false;
    const auto h = windows.front();
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(h, &pid);
    auto same = [&] {
        DWORD current{};
        return thread && GetWindowThreadProcessId(h, &current) == thread && pid == current && scope.Owns(pid) &&
               IsWindowVisible(h) && IsWindowEnabled(h) && !IsIconic(h) && !GetWindow(h, GW_OWNER) &&
               !GetPropW(h, styler::OwnerProperty);
    };
    if (!same() || !(GetWindowLongW(h, GWL_STYLE) & WS_MAXIMIZEBOX))
        return false;
    if (views) {
        wchar_t cls[128]{};
        if (!GetClassNameW(h, cls, _countof(cls)) || wcscmp(cls, L"Chrome_WidgetWin_1"))
            return false;
    }
    auto snapshot = [&](bool zoomed, bool returned = false) {
        if (!same() || !!IsZoomed(h) != zoomed)
            return false;
        TITLEBARINFO title{sizeof(title)};
        RECT buttons{};
        const bool known = GetTitleBarInfo(h, &title) != FALSE;
        const bool bounds =
            SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CAPTION_BUTTON_BOUNDS, &buttons, sizeof(buttons))) &&
            !IsRectEmpty(&buttons);
        std::wcout << L"framework-state pid=" << pid << L" hwnd=" << h << L" zoomed=" << zoomed << L" style="
                   << DWORD(GetWindowLongW(h, GWL_STYLE)) << L" nativeInfo=" << known << L" nativeState="
                   << title.rgstate[0] << L" dwmButtons=" << bounds << std::endl;
        auto dest = directory / (returned ? L"returned" : zoomed ? L"maximized" : L"normal");
        std::error_code error;
        return std::filesystem::create_directory(dest, error) &&
               WriteCaptionCapabilities(probe, dest, desktop, false, scope, true) && same() && !!IsZoomed(h) == zoomed;
    };
    auto change = [&](bool zoomed) {
        if (!same())
            return false;
        if (!!IsZoomed(h) == zoomed)
            return true;
        DWORD_PTR ignored{};
        const auto sent = SendMessageTimeoutW(h, WM_SYSCOMMAND, zoomed ? SC_MAXIMIZE : SC_RESTORE, 0,
                                              SMTO_ABORTIFHUNG | SMTO_BLOCK, 2500, &ignored);
        Pump(450);
        return sent && same() && !!IsZoomed(h) == zoomed;
    };
    const bool initial = !!IsZoomed(h);
    if (!snapshot(initial))
        return false;
    const bool compared = change(!initial) && snapshot(!initial);
    const bool restored = change(initial) && (!views || !compared || snapshot(initial, true));
    std::wcout << L"framework-pair compared=" << compared << L" restored=" << restored << std::endl;
    return compared && restored;
}

// Test-only sample of the stock title hit surface on a job-owned fixture.
// A launcher can exit after transferring the UI to a different architecture.
// Report the actual window process once, without publishing user directory names.
void WriteWindowProcess(DWORD pid, DWORD launcher) {
    const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return;
    USHORT machine{}, native{};
    const bool known = IsWow64Process2(process, &machine, &native) != FALSE;
    if (machine == IMAGE_FILE_MACHINE_UNKNOWN)
        machine = native;
    wchar_t path[32768];
    DWORD length = ARRAYSIZE(path);
    const bool named = QueryFullProcessImageNameW(process, 0, path, &length) != FALSE;
    CloseHandle(process);
    const auto slash = named ? wcsrchr(path, L'\\') : nullptr;
    const auto arch = !known                                ? L"unknown"
                      : machine == IMAGE_FILE_MACHINE_I386  ? L"x86"
                      : machine == IMAGE_FILE_MACHINE_AMD64 ? L"x64"
                      : machine == IMAGE_FILE_MACHINE_ARM64 ? L"arm64"
                                                            : L"other";
    std::wcout << L"  window-process; pid=" << pid << L" launcherPid=" << launcher << L" architecture=" << arch
               << L" image=" << (slash ? slash + 1 : L"unknown") << std::endl;
}
void WriteWindowType(HWND window, DWORD expectedPid, bool details) {
    DWORD pid{};
    if (!GetWindowThreadProcessId(window, &pid) || pid != expectedPid)
        return;
    struct Topology {
        HWND root;
        std::set<std::wstring> paths;
        bool details;
    } type{window, {}, details};
    if (details)
        std::wcout << L"    host-menu-count=" << GetMenuItemCount(GetMenu(window)) << std::endl;
    EnumChildWindows(
        window,
        [](HWND child, LPARAM parameter) -> BOOL {
            auto &type = *reinterpret_cast<Topology *>(parameter);
            if (type.details) {
                wchar_t name[128]{};
                GetClassNameW(child, name, ARRAYSIZE(name));
                std::wcout << L"    native-child=" << name << L" hwnd=" << child << L" parent=" << GetParent(child)
                           << L" sameThread="
                           << (GetWindowThreadProcessId(child, nullptr) == GetWindowThreadProcessId(type.root, nullptr))
                           << L" sameModule="
                           << (GetClassLongPtrW(child, GCLP_HMODULE) == GetClassLongPtrW(type.root, GCLP_HMODULE))
                           << L" style=0x" << std::hex << DWORD(GetWindowLongW(child, GWL_STYLE)) << std::dec
                           << L" visible=" << IsWindowVisible(child) << std::endl;
            }
            if (!IsWindowVisible(child))
                return TRUE;
            std::wstring path;
            auto current = child;
            while (current && current != type.root) {
                wchar_t cls[256]{};
                if (!GetClassNameW(current, cls, ARRAYSIZE(cls)))
                    return TRUE;
                path = path.empty() ? cls : cls + (L"/" + path);
                current = GetAncestor(current, GA_PARENT);
            }
            if (current == type.root)
                type.paths.insert(std::move(path));
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&type));
    wchar_t rootClass[256]{}, ownerClass[256]{};
    GetClassNameW(window, rootClass, ARRAYSIZE(rootClass));
    const auto owner = GetWindow(window, GW_OWNER);
    if (owner)
        GetClassNameW(owner, ownerClass, ARRAYSIZE(ownerClass));
    std::wcout << L"  window-type; class=" << rootClass << L" ownerClass=" << ownerClass << L" childPaths="
               << type.paths.size() << L" hwnd=" << reinterpret_cast<UINT_PTR>(window) << L" ownerHwnd="
               << reinterpret_cast<UINT_PTR>(owner) << std::endl;
    for (const auto &path : type.paths)
        std::wcout << L"    child-path=" << path << std::endl;
}

void WriteTitleHitSample(HWND window, DWORD expectedPid) {
    RECT outer{};
    DWORD pid{};
    if (!GetWindowThreadProcessId(window, &pid) || pid != expectedPid || !GetWindowRect(window, &outer))
        return;
    const auto dpi = GetDpiForWindow(window);
    if (!dpi || IsRectEmpty(&outer))
        return;
    constexpr LONG low = -32768, high = 32767;
    if (outer.left < low || outer.top < low || outer.right - 1 > high || outer.bottom - 1 > high)
        return;
    POINT client{};
    if (!ClientToScreen(window, &client))
        return;
    RECT buttons{};
    BOOL rendering{};
    const auto ncr = DwmGetWindowAttribute(window, DWMWA_NCRENDERING_ENABLED, &rendering, sizeof(rendering));
    const auto bounds = DwmGetWindowAttribute(window, DWMWA_CAPTION_BUTTON_BOUNDS, &buttons, sizeof(buttons));
    std::wcout << L"  title-hit-sample; pid=" << pid << L" dpi=" << dpi << L" size=" << outer.right - outer.left << L","
               << outer.bottom - outer.top << L" client-offset=" << client.x - outer.left << L","
               << client.y - outer.top << L" dwm-rendering=" << ncr << L"," << rendering << L" dwm-buttons=" << bounds
               << L"," << buttons.left << L"," << buttons.top << L"," << buttons.right << L"," << buttons.bottom
               << std::endl;
    const auto scale = [dpi](int dip) { return std::max(1, MulDiv(dip, dpi, 96)); };
    struct ChildInputSample {
        POINT point;
        DWORD thread;
        unsigned visited{};
    };
    ChildInputSample input{{outer.right - scale(48), outer.top + scale(12)}, GetWindowThreadProcessId(window, nullptr)};
    EnumChildWindows(
        window,
        [](HWND child, LPARAM parameter) -> BOOL {
            auto &input = *reinterpret_cast<ChildInputSample *>(parameter);
            if (++input.visited > 128)
                return FALSE;
            RECT rect{};
            if (!(GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) || !GetWindowRect(child, &rect) ||
                !PtInRect(&rect, input.point))
                return TRUE;
            DWORD_PTR code{};
            const bool sent = SendMessageTimeoutW(child, WM_NCHITTEST, 0, MAKELPARAM(input.point.x, input.point.y),
                                                  SMTO_ABORTIFHUNG | SMTO_BLOCK, 30, &code) != 0;
            wchar_t cls[96]{};
            GetClassNameW(child, cls, ARRAYSIZE(cls));
            std::wcout << L"  title-child-input; class=" << cls << L" sameThread="
                       << (input.thread == GetWindowThreadProcessId(child, nullptr)) << L" hitKnown=" << sent
                       << L" hit=" << static_cast<LRESULT>(code) << std::endl;
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&input));
    const LONG bottom = std::min(outer.bottom, outer.top + scale(64));
    const auto deadline = GetTickCount64() + 1500;
    const auto sampleRows = [&](const wchar_t *edge, LONG first, LONG last) {
        for (LONG y = outer.top; y < bottom; y += scale(4)) {
            std::wstring row;
            LRESULT previous = HTERROR;
            for (LONG x = first; x < last; x += scale(6)) {
                DWORD_PTR value{};
                const bool budgetExpired = GetTickCount64() >= deadline;
                SetLastError(ERROR_SUCCESS);
                if (budgetExpired || !SendMessageTimeoutW(window, WM_NCHITTEST, 0, MAKELPARAM(x, y),
                                                          SMTO_BLOCK | SMTO_ABORTIFHUNG, 30, &value)) {
                    const auto error = GetLastError();
                    std::wcout << L"  title-hit-sample incomplete; edge=" << edge << L" offset=" << x - outer.left
                               << L',' << y - outer.top << L" budgetExpired=" << budgetExpired << L" sendError="
                               << error << std::endl;
                    return false;
                }
                const auto hit = static_cast<LRESULT>(value);
                if (x == first || hit != previous) {
                    row += L" " + std::to_wstring(x - outer.left) + L"=" + std::to_wstring(hit);
                    previous = hit;
                }
            }
            std::wcout << L"  title-hit-row edge=" << edge << L" y=" << y - outer.top << row << std::endl;
        }
        return true;
    };
    if (!sampleRows(L"left", outer.left, std::min(outer.right, outer.left + scale(92))) ||
        !sampleRows(L"right", std::max(outer.left, outer.right - scale(240)), outer.right))
        return;
    // Run the same qualification as the injector against the unchanged
    // original hits. Discard the result if the observed target moves.
    unsigned probes{};
    POINT last{};
    LRESULT lastHit{};
    RECT observedRoles{};
    bool incomplete{};
    const LONG inset = std::max(0L, client.x - outer.left);
    const LONG top = client.y - outer.top;
    const RECT band{inset, top, outer.right - outer.left - inset, std::min(outer.bottom - outer.top, top + scale(36))};
    const auto exactDeadline = GetTickCount64() + 2000;
    const auto group = styler::chrome::FindApplicationCaptionGroup(window, band, {}, [&](POINT point) -> LRESULT {
        DWORD_PTR value{};
        if (GetTickCount64() >= exactDeadline ||
            !SendMessageTimeoutW(window, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y), SMTO_BLOCK | SMTO_ABORTIFHUNG,
                                 30, &value)) {
            incomplete = true;
            return HTERROR;
        }
        ++probes;
        last = point;
        lastHit = static_cast<LRESULT>(value);
        if (styler::chrome::CaptionCommandIndex(lastHit) >= 0) {
            const RECT pixel{point.x, point.y, point.x + 1, point.y + 1};
            UnionRect(&observedRoles, &observedRoles, &pixel);
        }
        return lastHit;
    });
    RECT after{};
    const bool stable = GetWindowThreadProcessId(window, &pid) && pid == expectedPid && GetWindowRect(window, &after) &&
                        EqualRect(&outer, &after);
    std::wcout << L"  title-group-sample; reported=" << group.reported << L" bounds=" << group.bounds.left << L","
               << group.bounds.top << L"," << group.bounds.right << L"," << group.bounds.bottom << L" probes=" << probes
               << L" stable=" << stable << L" last=" << last.x - outer.left << L"," << last.y - outer.top << L","
               << lastHit << L" incomplete=" << incomplete;
    if (!IsRectEmpty(&observedRoles)) {
        std::wcout << L" observed=" << observedRoles.left - outer.left << L"," << observedRoles.top - outer.top << L","
                   << observedRoles.right - outer.left << L"," << observedRoles.bottom - outer.top;
    }
    std::wcout << std::endl;
    if (!stable || incomplete || IsRectEmpty(&observedRoles) || !IsRectEmpty(&group.bounds))
        return;

    struct ChildSample {
        RECT roles, outer;
        DWORD thread;
        unsigned visited{};
    };
    ChildSample sample{observedRoles, outer, GetWindowThreadProcessId(window, nullptr)};
    EnumChildWindows(
        window,
        [](HWND child, LPARAM data) -> BOOL {
            auto &sample = *reinterpret_cast<ChildSample *>(data);
            if (++sample.visited > 512)
                return FALSE;
            const auto style = GetWindowLongPtrW(child, GWL_STYLE);
            if (!(style & WS_VISIBLE))
                return TRUE;
            RECT bounds{}, overlap{};
            if (!GetWindowRect(child, &bounds) || !IntersectRect(&overlap, &bounds, &sample.roles))
                return TRUE;
            wchar_t cls[96]{};
            GetClassNameW(child, cls, ARRAYSIZE(cls));
            DWORD_PTR hit{};
            const auto point = MAKELPARAM((overlap.left + overlap.right) / 2, (overlap.top + overlap.bottom) / 2);
            const bool answered =
                SendMessageTimeoutW(child, WM_NCHITTEST, 0, point, SMTO_BLOCK | SMTO_ABORTIFHUNG, 30, &hit) != 0;
            std::wcout << L"  title-child-overlap; class=" << cls << L" style=" << DWORD(style) << L" sameThread="
                       << (sample.thread == GetWindowThreadProcessId(child, nullptr)) << L" hitKnown=" << answered
                       << L" hit=" << static_cast<LRESULT>(hit) << L" extended="
                       << DWORD(GetWindowLongPtrW(child, GWL_EXSTYLE)) << L" bounds=" << bounds.left - sample.outer.left
                       << L"," << bounds.top - sample.outer.top << L"," << bounds.right - sample.outer.left << L","
                       << bounds.bottom - sample.outer.top << std::endl;
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&sample));
}

MessageValue ReadMessage(HWND window, UINT message, WPARAM parameter = 0, LPARAM data = 0) {
    MessageValue result;
    const auto began = GetTickCount64();
    SetLastError(ERROR_SUCCESS);
    result.received = SendMessageTimeoutW(window, message, parameter, data, SMTO_ABORTIFHUNG | SMTO_BLOCK, 1500,
                                          &result.value) != FALSE;
    result.error = GetLastError();
    result.elapsedMs = GetTickCount64() - began;
    return result;
}

bool SendAbsoluteMouseMove(POINT point) {
    const LONG virtualLeft = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const LONG virtualTop = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const LONG virtualWidth = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const LONG virtualHeight = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (virtualWidth < 2 || virtualHeight < 2)
        return false;
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dx = MulDiv(point.x - virtualLeft, 65536, virtualWidth) + 1;
    input.mi.dy = MulDiv(point.y - virtualTop, 65536, virtualHeight) + 1;
    input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | MOUSEEVENTF_MOVE_NOCOALESCE;
    return SendInput(1, &input, sizeof(input)) == 1;
}

void WriteHostedHoverSample(HWND window, const auto &isolatedInputDesktop) {
    RECT outer{};
    POINT client{}, saved{};
    const auto lease = GetPropW(window, styler::OwnerLeaseProperty);
    const auto message = styler::startup_native_caption::HostedHoverSampleMessage();
    if (!lease || !message || !isolatedInputDesktop() || !GetWindowRect(window, &outer) ||
        !ClientToScreen(window, &client) || !GetCursorPos(&saved))
        return;
    const auto geometry = styler::startup_native_caption::Read(window, outer, GetDpiForWindow(window));
    const auto difference = client.x - outer.left;
    if (!geometry.hostedWinUI || difference <= 1 || difference > geometry.diameter)
        return;

    const LONG halfSpace = (geometry.centers[2] - geometry.centers[0]) / 2;
    const std::array offsets{-halfSpace - difference / 2, -difference, 0L, halfSpace - difference / 2, halfSpace + 1};

    if (GetForegroundWindow() != window)
        SetForegroundWindow(window);
    auto dc = GetDC(nullptr);
    for (unsigned role = 0; role < 3; ++role) {
        for (const auto offset : offsets) {
            const POINT point{geometry.centers[2 * role] + offset, geometry.centers[2 * role + 1]};
            if (!isolatedInputDesktop() || !PtInRect(&outer, point) || !SendAbsoluteMouseMove(point))
                break;
            Sleep(45); // Let the target receive the pointer transition.
            const auto hit = WindowFromPoint(point);
            POINT actual{};
            const auto inTarget = hit && GetAncestor(hit, GA_ROOT) == window && GetCursorPos(&actual) &&
                                  actual.x == point.x && actual.y == point.y;
            wchar_t hitClass[100]{};
            if (hit)
                GetClassNameW(hit, hitClass, ARRAYSIZE(hitClass));
            const auto nativeHit =
                inTarget ? ReadMessage(hit, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y)) : MessageValue{};
            const auto hovered =
                inTarget ? ReadMessage(window, message, reinterpret_cast<WPARAM>(lease), MAKELPARAM(point.x, point.y))
                         : MessageValue{};
            const auto pixel = dc ? GetPixel(dc, point.x, point.y) : CLR_INVALID;
            std::wcout << L"  hosted-hover; hwnd=" << window << L" role=" << role << L" x=" << point.x << L" y="
                       << point.y << L" offset=" << offset << L" target=" << inTarget << L" foreground="
                       << (GetForegroundWindow() == window) << L" class=" << hitClass << L" hitKnown="
                       << nativeHit.received << L" nativeHit=" << static_cast<LRESULT>(nativeHit.value) << L" known="
                       << (hovered.received && hovered.value > 0) << L" mask="
                       << (hovered.value ? hovered.value - 1 : 0) << L" rgb=" << unsigned(GetRValue(pixel)) << L','
                       << unsigned(GetGValue(pixel)) << L',' << unsigned(GetBValue(pixel)) << std::endl;
        }
    }
    if (dc)
        ReleaseDC(nullptr, dc);
    if (isolatedInputDesktop())
        SetCursorPos(saved.x, saved.y);
}
bool ExerciseDialogTree(HWND popup, DWORD pid) {
    struct Children {
        DWORD pid;
        HWND tree{};
        unsigned trees{};
        std::set<HWND> pageChildren;
    };
    const auto inspect = [&] {
        Children snapshot{pid};
        EnumChildWindows(
            popup,
            [](HWND child, LPARAM param) -> BOOL {
                auto &state = *reinterpret_cast<Children *>(param);
                DWORD childPid{};
                wchar_t type[64]{};
                if (!IsWindowVisible(child) || !GetWindowThreadProcessId(child, &childPid) || childPid != state.pid ||
                    !GetClassNameW(child, type, ARRAYSIZE(type)))
                    return TRUE;
                if (!wcscmp(type, WC_TREEVIEWW) && IsWindowEnabled(child)) {
                    state.tree = child;
                    ++state.trees;
                }
                state.pageChildren.insert(child);
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&snapshot));
        return snapshot;
    };
    const auto before = inspect();
    const auto lease = GetPropW(popup, styler::OwnerLeaseProperty);
    DWORD popupPid{};
    if (!lease || before.trees != 1 || !IsWindowEnabled(popup) || !GetWindowThreadProcessId(popup, &popupPid) ||
        popupPid != pid)
        return false;
    const auto current = ReadMessage(before.tree, TVM_GETNEXTITEM, TVGN_CARET).value;
    if (!current)
        return false;
    auto adjacent = ReadMessage(before.tree, TVM_GETNEXTITEM, TVGN_NEXTVISIBLE, current).value;
    if (!adjacent)
        adjacent = ReadMessage(before.tree, TVM_GETNEXTITEM, TVGN_PREVIOUSVISIBLE, current).value;
    if (!adjacent || adjacent == current)
        return false;

    // These tree messages carry item handles only. The target control owns
    // the handles and all rendered data throughout the navigation.
    const bool selected = ReadMessage(before.tree, TVM_SELECTITEM, TVGN_CARET, adjacent).value &&
                          ReadMessage(before.tree, TVM_GETNEXTITEM, TVGN_CARET).value == adjacent;
    const auto after = inspect();
    const bool changedChildSet = before.pageChildren != after.pageChildren;
    const bool sameTree = after.trees == 1 && after.tree == before.tree;
    const bool restored = sameTree && ReadMessage(before.tree, TVM_SELECTITEM, TVGN_CARET, current).value &&
                          ReadMessage(before.tree, TVM_GETNEXTITEM, TVGN_CARET).value == current;
    const bool ready = GetPropW(popup, styler::OwnerLeaseProperty) == lease &&
                       ReadMessage(popup, styler::QueryMessage()).value == styler::Acknowledged;
    std::wcout << L"  dialog-tree-navigation; popup=" << popup << L" tree=" << before.tree << L" beforeVisibleChildren="
               << before.pageChildren.size() << L" afterVisibleChildren=" << after.pageChildren.size()
               << L" childSetChanged=" << changedChildSet << L" selected=" << selected << L" restored=" << restored
               << L" sameLeaseReady=" << ready << std::endl;
    return selected && changedChildSet && restored && ready;
}

// Exercise a native size change only on the verified direct popup in the test job.
// Use the running DXGI session so a separate snapshot cannot hide a redraw gap.
template <class Check, class Pump>
void ExercisePopupResize(OriginApplicationPresentation &presentation, styler::testing::StartupWindowScope scope,
                         HWND popup, const std::filesystem::path &output, const std::filesystem::path &probe, bool tree,
                         Check check, Pump pump) {
    RECT original{};
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(popup, &pid);
    const auto lease = GetPropW(popup, styler::OwnerLeaseProperty);
    const auto samePopup = [&] {
        DWORD currentPid{};
        return thread && GetWindowThreadProcessId(popup, &currentPid) == thread && currentPid == pid &&
               scope.Owns(pid) && GetWindow(popup, GW_OWNER) == scope.popupOwner && lease &&
               GetPropW(popup, styler::OwnerLeaseProperty) == lease;
    };
    if (!check(samePopup() && (GetWindowLongPtrW(popup, GWL_STYLE) & WS_THICKFRAME) &&
                   GetWindowRect(popup, &original) && original.right - original.left >= 760 &&
                   original.bottom - original.top >= 560,
               "identify the same sizeable popup and caption lease"))
        return;

    const auto captureSize = [&](const wchar_t *phase, RECT target) {
        const auto directory = output / phase;
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        if (!check(!error, "create the popup resize capture directory"))
            return;
        std::wcout << L"  dialog-resize-start; phase=" << phase << L" hwnd=" << popup << L" pid=" << pid << L" owner="
                   << scope.popupOwner << L" target=";
        WriteRect(target);
        std::wcout << std::endl;
        presentation.Observe(
            scope,
            [&] {
                LARGE_INTEGER sent{}, returned{};
                QueryPerformanceCounter(&sent);
                // Keep acquiring desktop updates while the popup thread lays out its children.
                const bool submitted =
                    samePopup() &&
                    SetWindowPos(popup, nullptr, 0, 0, target.right - target.left, target.bottom - target.top,
                                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS);
                QueryPerformanceCounter(&returned);
                std::wcout << L"  dialog-resize-command; phase=" << phase << L" qpc=" << sent.QuadPart
                           << L" returnedQpc=" << returned.QuadPart << L" submitted=" << submitted << std::endl;
                return submitted;
            },
            directory, check, pump, 2000);
        RECT final{};
        check(samePopup() && GetWindowRect(popup, &final) && EqualRect(&target, &final),
              "keep the same popup, direct owner, and caption lease at the requested bounds");
        if (tree)
            check(WriteCaptionCapabilities(probe, directory, nullptr, true, scope),
                  "retain the child control tree after popup resizing");
    };

    auto smaller = original;
    smaller.right -= 120;
    smaller.bottom -= 80;
    captureSize(L"popup-smaller", smaller);
    captureSize(L"popup-original-size", original);
}

bool ReadControlShortcut(std::wstring_view text, WORD &key, bool &shift) {
    shift = text.starts_with(L"Shift+");
    if (shift)
        text.remove_prefix(6);
    if (text.size() != 1)
        return false;
    const auto code = text.front();
    if (!((code >= L'A' && code <= L'Z') || (code >= L'0' && code <= L'9')))
        return false;
    key = static_cast<WORD>(code);
    return true;
}

bool SendTestShortcut(HWND window, DWORD process, WORD key, bool control, bool shift, bool alt = false) {
    DWORD foregroundPid{};
    if (!window || GetForegroundWindow() != window || !IsWindowEnabled(window) ||
        !GetWindowThreadProcessId(window, &foregroundPid) || foregroundPid != process ||
        (GetAsyncKeyState(VK_CONTROL) & 0x8000) || (GetAsyncKeyState(VK_SHIFT) & 0x8000) ||
        (GetAsyncKeyState(VK_MENU) & 0x8000) || (GetAsyncKeyState(key) & 0x8000) || GetForegroundWindow() != window)
        return false;
    INPUT keys[8]{};
    UINT count{};
    const auto add = [&](WORD virtualKey, DWORD flags = 0) {
        auto &entry = keys[count++];
        entry.type = INPUT_KEYBOARD;
        entry.ki.wVk = virtualKey;
        entry.ki.dwFlags = flags;
    };
    if (control)
        add(VK_CONTROL);
    if (shift)
        add(VK_SHIFT);
    if (alt)
        add(VK_MENU);
    add(key);
    add(key, KEYEVENTF_KEYUP);
    if (alt)
        add(VK_MENU, KEYEVENTF_KEYUP);
    if (shift)
        add(VK_SHIFT, KEYEVENTF_KEYUP);
    if (control)
        add(VK_CONTROL, KEYEVENTF_KEYUP);
    const auto sent = SendInput(count, keys, sizeof(INPUT));
    if (sent && sent < count) {
        const auto release = std::max(sent, count - sent);
        SendInput(count - release, keys + release, sizeof(INPUT));
    }
    return sent == count;
}

bool SelectFirstDialogListItem(HWND owner, DWORD pid) {
    struct Search {
        DWORD pid;
        HWND list{};
        unsigned matches{};
    } search{pid};
    EnumChildWindows(
        owner,
        [](HWND child, LPARAM data) -> BOOL {
            auto &search = *reinterpret_cast<Search *>(data);
            DWORD childPid{};
            wchar_t name[64]{};
            if (IsWindowVisible(child) && IsWindowEnabled(child) && GetWindowThreadProcessId(child, &childPid) &&
                childPid == search.pid && GetClassNameW(child, name, ARRAYSIZE(name)) && !wcscmp(name, WC_LISTVIEWW)) {
                search.list = child;
                ++search.matches;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    if (search.matches != 1 || GetForegroundWindow() != owner)
        return false;

    const auto list = search.list;
    const auto parent = GetParent(list);
    DWORD actualPid{};
    const auto thread = GetWindowThreadProcessId(owner, &actualPid);
    const auto count = ReadMessage(list, LVM_GETITEMCOUNT);
    if (!count.received || !count.value || !thread || actualPid != pid || !parent ||
        GetAncestor(list, GA_ROOT) != owner || GetParent(list) != parent ||
        GetWindowThreadProcessId(list, nullptr) != thread || GetWindowThreadProcessId(parent, nullptr) != thread)
        return false;

    // Let the dialog manager focus its control on the application's own UI thread.
    if (!ReadMessage(parent, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(list), TRUE).received)
        return false;
    GUITHREADINFO focus{sizeof(focus)};
    if (!GetGUIThreadInfo(thread, &focus) || focus.hwndFocus != list ||
        !SendTestShortcut(owner, pid, VK_HOME, false, false))
        return false;

    // Message delivery can precede input dispatch. Give the normal key handling
    // a bounded interval, then verify selection by reading the target control.
    const auto timeout = GetTickCount64() + 600;
    while (GetTickCount64() < timeout && GetForegroundWindow() == owner && IsChild(owner, list) &&
           GetWindowThreadProcessId(list, nullptr) == thread) {
        const auto selected = ReadMessage(list, LVM_GETNEXTITEM, WPARAM(-1), LVNI_SELECTED);
        if (!selected.received)
            return false;
        if (selected.value == 0) {
            std::wcout << L"  dialog-list-preparation; hwnd=" << list << L" items=" << count.value
                       << L" firstSelected=1" << std::endl;
            return true;
        }
        Pump(20);
    }
    return false;
}

bool DialogOwnsPoint(HWND owner, DWORD pid, POINT point) {
    DWORD ownerPid{};
    const auto hit = WindowFromPoint(point);
    return hit && GetAncestor(hit, GA_ROOT) == owner && GetForegroundWindow() == owner && IsWindowEnabled(owner) &&
           GetWindowThreadProcessId(owner, &ownerPid) && ownerPid == pid;
}

// Exercise the wizard's own system menu on the private desktop. Never
// send Enter to a setup form: the default action belongs to the installer.
bool OpenWizardAbout(HWND form, DWORD pid) {
    DWORD actual{};
    const auto tid = GetWindowThreadProcessId(form, &actual);
    GUITHREADINFO gui{sizeof(gui)};
    if (!tid || actual != pid || !GetGUIThreadInfo(tid, &gui) || gui.hwndCapture || gui.hwndMenuOwner ||
        !FindWindowExW(form, nullptr, L"TNewNotebook", nullptr) || !GetMenu(form))
        return false;
    const auto sys = GetSystemMenu(form, FALSE);
    constexpr UINT about = 9999;
    auto available = [&] {
        MENUITEMINFOW entry{sizeof(entry), MIIM_FTYPE | MIIM_STATE | MIIM_SUBMENU | MIIM_ID};
        return sys && GetMenuItemInfoW(sys, about, FALSE, &entry) && entry.wID == about && !entry.hSubMenu &&
               !(entry.fType & MFT_SEPARATOR) && !(entry.fState & MFS_DISABLED);
    };
    if (!available() || !PostMessageW(form, WM_SYSCOMMAND, SC_KEYMENU, VK_SPACE))
        return false;
    Pump(250);
    const bool opened =
        GetGUIThreadInfo(tid, &gui) && gui.hwndMenuOwner == form && (gui.flags & GUI_SYSTEMMENUMODE) && available();
    std::wcout << L"  wizard-system-menu; opened=" << opened << L" flags=" << gui.flags << L" about=" << available()
               << std::endl;
    if (!opened || !PostMessageW(form, WM_CANCELMODE, 0, 0))
        return false;
    Pump(180);
    return GetGUIThreadInfo(tid, &gui) && !gui.hwndMenuOwner && !gui.hwndCapture &&
           GetWindowThreadProcessId(form, &actual) == tid && actual == pid && OwnedByActiveController(form) &&
           IsWindowEnabled(form) && GetSystemMenu(form, FALSE) == sys && available() &&
           PostMessageW(form, WM_SYSCOMMAND, about, 0);
}

// Test-only accelerator dispatch for a newly created non-input desktop.
// The keyboard state belongs to the temporarily shared thread queue. Do
// not use SendInput or foreground changes for a background sample.
bool PostPrivateShortcut(HWND owner, DWORD pid, WORD key, bool shift) {
    DWORD targetPid{};
    const auto target = GetWindowThreadProcessId(owner, &targetPid);
    const auto self = GetCurrentThreadId();
    GUITHREADINFO info{sizeof(info)};
    if (!target || targetPid != pid || !IsWindowEnabled(owner) || !GetGUIThreadInfo(target, &info) ||
        info.hwndMenuOwner || info.hwndCapture || !OwnedByActiveController(owner))
        return false;
    const HWND recipient = info.hwndFocus ? info.hwndFocus : owner;
    if (GetAncestor(recipient, GA_ROOT) != owner || GetWindowThreadProcessId(recipient, nullptr) != target ||
        !AttachThreadInput(self, target, TRUE))
        return false;
    BYTE saved[256]{}, state[256]{};
    bool sent = false;
    if (GetKeyboardState(saved)) {
        memcpy(state, saved, sizeof(state));
        state[VK_LCONTROL] = state[VK_CONTROL] = 0x80;
        if (shift)
            state[VK_LSHIFT] = state[VK_SHIFT] = 0x80;
        const LPARAM bits = 1 | (MapVirtualKeyW(key, MAPVK_VK_TO_VSC) << 16);
        if (SetKeyboardState(state)) {
            sent = PostMessageW(recipient, WM_KEYDOWN, key, bits) &&
                   PostMessageW(recipient, WM_KEYUP, key, bits | 0xc0000000);
            Pump(250);
            if (!SetKeyboardState(saved))
                sent = false;
        }
    }
    return AttachThreadInput(self, target, FALSE) && sent;
}

// Private, empty profile only. Open the sole library root and close the
// newly created tab only after confirming both tab buttons and the title.
bool ExerciseFolderTab(HWND owner, DWORD pid, std::wstring_view treeClass, std::wstring_view tabButton,
                       bool varyControls, bool returnFrame) {
    DWORD actual{};
    const auto thread = GetWindowThreadProcessId(owner, &actual);
    auto title = GetMenu(owner);
    if (!thread || actual != pid || !IsWindowEnabled(owner) || !OwnedByActiveController(owner) || !title)
        return false;
    struct Parts {
        DWORD thread;
        std::wstring_view treeClass, buttonClass;
        std::vector<HWND> trees, buttons;
    } parts{thread, treeClass, tabButton};
    const auto capture = [&] {
        parts.trees.clear();
        parts.buttons.clear();
        EnumChildWindows(
            owner,
            [](HWND child, LPARAM context) -> BOOL {
                auto &p = *reinterpret_cast<Parts *>(context);
                wchar_t name[128]{};
                if (GetWindowThreadProcessId(child, nullptr) == p.thread && IsWindowVisible(child) &&
                    GetClassNameW(child, name, ARRAYSIZE(name))) {
                    if (name == p.treeClass)
                        p.trees.push_back(child);
                    if (name == p.buttonClass)
                        p.buttons.push_back(child);
                }
                return TRUE;
            },
            LPARAM(&parts));
        return parts.trees.size() == 1 && GetMenu(owner) == title && OwnedByActiveController(owner) &&
               (GetWindowLongW(owner, GWL_STYLE) & WS_CAPTION) == WS_BORDER;
    };
    if (!capture() || parts.buttons.size() != 1)
        return false;
    const auto tree = parts.trees.front(), initial = parts.buttons.front();
    const auto root = ReadMessage(tree, TVM_GETNEXTITEM, TVGN_ROOT).value;
    if (!root || ReadMessage(tree, TVM_GETCOUNT).value != 1 ||
        !ReadMessage(tree, TVM_SELECTITEM, TVGN_CARET, root).value ||
        ReadMessage(tree, TVM_GETNEXTITEM, TVGN_CARET).value != root)
        return false;
    if (!PostMessageW(tree, WM_KEYDOWN, VK_RETURN, 0x1c0001) || !PostMessageW(tree, WM_KEYUP, VK_RETURN, 0xc01c0001))
        return false;
    Pump(900);
    if (!capture() || parts.buttons.size() != 2 || parts.trees.front() != tree ||
        std::find(parts.buttons.begin(), parts.buttons.end(), initial) == parts.buttons.end() ||
        GetParent(parts.buttons.front()) != GetParent(parts.buttons.back()))
        return false;
    std::wcout << L"  folder-tab-opened=1 title-retained=1" << std::endl;
    bool valid = true;
    constexpr DWORD mask = WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME;
    const auto original = GetWindowLongW(owner, GWL_STYLE);
    const auto change = [&](DWORD flags, int count) {
        if (!capture() || GetWindowThreadProcessId(owner, &actual) != thread || actual != pid)
            return false;
        const auto style = (GetWindowLongW(owner, GWL_STYLE) & ~mask) | flags;
        if (!SetWindowLongW(owner, GWL_STYLE, style))
            return false;
        const bool same = capture() && IsWindowEnabled(initial) && parts.trees.front() == tree;
        const auto items = GetMenuItemCount(title);
        std::wcout << L"  folder-frame flags=" << flags << L" items=" << items << L" same=" << same << L" tabs="
                   << parts.buttons.size() << std::endl;
        return same && items == count && (GetWindowLongW(owner, GWL_STYLE) & mask) == flags &&
               GetMenuItemID(title, 0) == 0xefa0 && GetMenuItemID(title, count - 1) == 0xefa3 &&
               (count < 3 || GetMenuItemID(title, 1) == 0xefa1) && (count < 4 || GetMenuItemID(title, 2) == 0xefa2);
    };
    if (varyControls) {
        if ((original & mask) != mask || GetMenuItemCount(title) != 4 || GetMenuItemID(title, 0) != 0xefa0)
            return false;
        if (returnFrame) {
            // Replay the transition on the empty private workspace. Do not
            // launch a session or change the actual window placement.
            const auto lease = GetPropW(owner, styler::OwnerLeaseProperty);
            if (!lease || IsZoomed(owner) || IsIconic(owner) || (original & WS_POPUP))
                return false;
            if (!SetWindowLongW(owner, GWL_STYLE, (original & ~WS_OVERLAPPEDWINDOW) | WS_POPUP))
                return false;
            const bool yielded = !GetMenu(owner) && !(GetWindowLongW(owner, GWL_STYLE) & WS_CAPTION);
            if (GetWindowThreadProcessId(owner, &actual) != thread || actual != pid)
                return false;
            const bool applied = SetWindowLongW(owner, GWL_STYLE, original & ~mask) != 0;
            title = GetMenu(owner);
            valid = yielded && applied && title && capture() && parts.buttons.size() == 2 &&
                    GetPropW(owner, styler::OwnerLeaseProperty) == lease && GetMenuItemCount(title) == 2 &&
                    GetMenuItemID(title, 0) == 0xefa0 && GetMenuItemID(title, 1) == 0xefa3 &&
                    !(GetWindowLongW(owner, GWL_STYLE) & mask);
            std::wcout << L"  folder-frame-return yielded=" << yielded << L" resumed=" << valid << L" items="
                       << GetMenuItemCount(title) << std::endl;
            if (!valid) {
                SetWindowLongW(owner, GWL_STYLE, original | WS_CAPTION);
                return false;
            }
        } else
            valid = change(WS_MINIMIZEBOX, 3) && change(0, 2);
    }
    const bool posted = valid && PostPrivateShortcut(owner, pid, 'W', false);
    Pump(550);
    const bool returned = posted && capture() && parts.buttons.size() == 1 && parts.buttons.front() == initial &&
                          parts.trees.front() == tree && (!varyControls || GetMenuItemCount(title) == 2);
    if (varyControls)
        valid = change(original & mask, 4) && valid;
    return valid && returned;
}

std::optional<POINT> AccessibleButtonPoint(HWND owner, DWORD pid, std::wstring_view text) {
    struct Apartment {
        HRESULT status = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ~Apartment() {
            if (SUCCEEDED(status))
                CoUninitialize();
        }
    } apartment;
    const auto unavailable = [](const wchar_t *stage) -> std::optional<POINT> {
        std::wcout << L"  dialog-accessible-button-unavailable; stage=" << stage << std::endl;
        return {};
    };
    if (FAILED(apartment.status))
        return unavailable(L"initialize");

    using Microsoft::WRL::ComPtr;
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomation2> timed;
    ComPtr<IUIAutomationElement> root;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation))) ||
        FAILED(automation.As(&timed)) || FAILED(timed->put_ConnectionTimeout(500)) ||
        FAILED(timed->put_TransactionTimeout(500)))
        return unavailable(L"client");
    if (FAILED(automation->ElementFromHandle(owner, &root)) || !root)
        return unavailable(L"root");

    VARIANT name{}, button{};
    name.vt = VT_BSTR;
    name.bstrVal = SysAllocStringLen(text.data(), static_cast<UINT>(text.size()));
    if (!name.bstrVal)
        return {};
    button.vt = VT_I4;
    button.lVal = UIA_ButtonControlTypeId;
    ComPtr<IUIAutomationCondition> named, buttonType, condition;
    const auto matchName = automation->CreatePropertyCondition(UIA_NamePropertyId, name, &named);
    VariantClear(&name);
    ComPtr<IUIAutomationElementArray> matches;
    if (FAILED(matchName) ||
        FAILED(automation->CreatePropertyCondition(UIA_ControlTypePropertyId, button, &buttonType)) ||
        FAILED(automation->CreateAndCondition(named.Get(), buttonType.Get(), &condition)) ||
        FAILED(root->FindAll(TreeScope_Descendants, condition.Get(), &matches)))
        return unavailable(L"search");

    int count{};
    if (!matches || FAILED(matches->get_Length(&count)) || count < 1 || count > 32)
        return unavailable(L"matches");
    ComPtr<IUIAutomationElement> element;
    for (int i = 0; i < count; ++i) {
        ComPtr<IUIAutomationElement> candidate;
        int targetPid{};
        BOOL enabled{}, offscreen{};
        if (FAILED(matches->GetElement(i, &candidate)) || !candidate ||
            FAILED(candidate->get_CurrentProcessId(&targetPid)) || FAILED(candidate->get_CurrentIsEnabled(&enabled)) ||
            FAILED(candidate->get_CurrentIsOffscreen(&offscreen)))
            return unavailable(L"properties");
        if (static_cast<DWORD>(targetPid) != pid || !enabled || offscreen)
            continue;
        if (element)
            return unavailable(L"ambiguous");
        element = std::move(candidate);
    }
    RECT bounds{};
    if (!element || FAILED(element->get_CurrentBoundingRectangle(&bounds)) || IsRectEmpty(&bounds))
        return unavailable(L"bounds");

    POINT point{bounds.left + (bounds.right - bounds.left) / 2, bounds.top + (bounds.bottom - bounds.top) / 2};
    POINT clickable{};
    BOOL hasPoint{};
    if (SUCCEEDED(element->GetClickablePoint(&clickable, &hasPoint)) && hasPoint && PtInRect(&bounds, clickable))
        point = clickable;
    if (!DialogOwnsPoint(owner, pid, point))
        return unavailable(L"hit-test");
    return point;
}

bool SendDialogClick(HWND owner, DWORD pid, POINT point) {
    const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
    POINT cursor{};
    if (!GetCursorPos(&cursor) || cursor.x != point.x || cursor.y != point.y ||
        (GetAsyncKeyState(swapped ? VK_RBUTTON : VK_LBUTTON) & 0x8000) || !DialogOwnsPoint(owner, pid, point))
        return false;
    INPUT events[2]{};
    events[0].type = events[1].type = INPUT_MOUSE;
    events[0].mi.dwFlags = swapped ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN;
    events[1].mi.dwFlags = swapped ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP;
    const auto sent = SendInput(2, events, sizeof(INPUT));
    if (sent == 1)
        SendInput(1, events + 1, sizeof(INPUT));
    return sent == 2;
}

struct CaptionClickDelivery {
    bool held{}, released{}, guiStateKnown{};
    HWND capture{}, moveSize{};
};

CaptionClickDelivery SendHeldCaptionClick(HWND window, DWORD pid, POINT point, const auto &isolatedInputDesktop,
                                          const auto &whileHeld) {
    if (GetForegroundWindow() != window)
        SetForegroundWindow(window);
    if (GetForegroundWindow() != window || !isolatedInputDesktop() || !SendAbsoluteMouseMove(point))
        return {};
    Sleep(45);
    if (!isolatedInputDesktop() || !DialogOwnsPoint(window, pid, point))
        return {};
    const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
    const auto button = swapped ? VK_RBUTTON : VK_LBUTTON;
    if (GetAsyncKeyState(button) & 0x8000)
        return {};
    INPUT event{};
    event.type = INPUT_MOUSE;
    event.mi.dwFlags = swapped ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN;
    if (SendInput(1, &event, sizeof(event)) != 1)
        return {};

    Sleep(65);
    const bool held = (GetAsyncKeyState(button) & 0x8000) != 0;
    GUITHREADINFO gui{sizeof(gui)};
    const bool guiStateKnown = GetGUIThreadInfo(GetWindowThreadProcessId(window, nullptr), &gui) != FALSE;
    whileHeld();
    event.mi.dwFlags = swapped ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP;
    const bool released = SendInput(1, &event, sizeof(event)) == 1;
    return {held, released, guiStateKnown, gui.hwndCapture, gui.hwndMoveSize};
}

bool ExerciseRestoredCaptionMaximize(HWND window, DWORD pid, const auto &isolatedInputDesktop) {
    if (!isolatedInputDesktop() || GetPropW(window, styler::OwnerProperty) || IsIconic(window) || IsZoomed(window))
        return false;
    RECT bounds{};
    POINT saved{};
    const auto dpi = GetDpiForWindow(window);
    if (!dpi || !GetWindowRect(window, &bounds) || !GetCursorPos(&saved))
        return false;
    const auto y = bounds.top + MulDiv(18, dpi, 96);
    const auto step = std::max(1, MulDiv(4, dpi, 96));
    std::vector<LONG> hits;
    for (LONG x = std::max(bounds.left, bounds.right - MulDiv(180, dpi, 96)); x < bounds.right; x += step) {
        const POINT p{x, y};
        if (!isolatedInputDesktop())
            return false;
        const auto hit = WindowFromPoint(p);
        if (!hit || GetAncestor(hit, GA_ROOT) != window)
            continue;
        const auto code = ReadMessage(hit, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y));
        if (code.received && code.value == HTMAXBUTTON)
            hits.push_back(x);
    }
    const bool found = hits.size() >= 3;
    const auto delivery =
        found ? SendHeldCaptionClick(window, pid, {hits[hits.size() / 2], y}, isolatedInputDesktop, [] {})
              : CaptionClickDelivery{};
    const auto deadline = GetTickCount64() + 1300;
    while (delivery.held && delivery.released && isolatedInputDesktop() && !IsZoomed(window) &&
           GetTickCount64() < deadline)
        Sleep(25);
    const bool zoomed = IsZoomed(window) != FALSE;
    if (zoomed)
        PostMessageW(window, WM_SYSCOMMAND, SC_RESTORE, 0);
    if (isolatedInputDesktop())
        SetCursorPos(saved.x, saved.y);
    std::wcout << L"  restored-caption-maximize-control; hwnd=" << window << L" nativeHitPoints=" << hits.size()
               << L" held=" << delivery.held << L" released=" << delivery.released << L" capture=" << delivery.capture
               << L" zoomed=" << zoomed << std::endl;
    return zoomed;
}

void CompareHostedTitleEditInput(HWND window, DWORD pid, LONG titleY, const auto &isolatedInputDesktop) {
    // The comparison only focuses an existing title edit. It enters no text.
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized))
        return;
    struct Apartment {
        ~Apartment() {
            CoUninitialize();
        }
    } apartment;
    using Microsoft::WRL::ComPtr;
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomation2> timed;
    ComPtr<IUIAutomationElement> root;
    ComPtr<IUIAutomationCondition> edits;
    ComPtr<IUIAutomationElementArray> matches;
    VARIANT editType{};
    editType.vt = VT_I4;
    editType.lVal = UIA_EditControlTypeId;
    int count{};
    RECT outer{};
    if (!isolatedInputDesktop() || !GetWindowRect(window, &outer) ||
        FAILED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation))) ||
        FAILED(automation.As(&timed)) || FAILED(timed->put_ConnectionTimeout(500)) ||
        FAILED(timed->put_TransactionTimeout(500)) || FAILED(automation->ElementFromHandle(window, &root)) || !root ||
        FAILED(automation->CreatePropertyCondition(UIA_ControlTypePropertyId, editType, &edits)) ||
        FAILED(root->FindAll(TreeScope_Descendants, edits.Get(), &matches)) || !matches ||
        FAILED(matches->get_Length(&count)) || count > 32) {
        std::wcout << L"  hosted-original-title-edit; available=0 stage=search" << std::endl;
        return;
    }

    RECT target{};
    for (int i = 0; i < count; ++i) {
        ComPtr<IUIAutomationElement> element;
        RECT bounds{};
        int elementPid{};
        BOOL enabled{}, offscreen{}, focusable{};
        if (FAILED(matches->GetElement(i, &element)) || !element ||
            FAILED(element->get_CurrentBoundingRectangle(&bounds)) || IsRectEmpty(&bounds) ||
            bounds.left < outer.left || bounds.right > outer.right || bounds.top < outer.top || titleY < bounds.top ||
            titleY >= bounds.bottom || FAILED(element->get_CurrentProcessId(&elementPid)) ||
            static_cast<DWORD>(elementPid) != pid || FAILED(element->get_CurrentIsEnabled(&enabled)) || !enabled ||
            FAILED(element->get_CurrentIsOffscreen(&offscreen)) || offscreen ||
            FAILED(element->get_CurrentIsKeyboardFocusable(&focusable)) || !focusable)
            continue;
        if (!IsRectEmpty(&target) && !EqualRect(&target, &bounds)) {
            std::wcout << L"  hosted-original-title-edit; available=0 stage=ambiguous" << std::endl;
            return;
        }
        target = bounds;
    }
    if (IsRectEmpty(&target)) {
        std::wcout << L"  hosted-original-title-edit; available=0 stage=bounds" << std::endl;
        return;
    }

    const auto focused = [&] {
        ComPtr<IUIAutomationElement> element;
        RECT bounds{};
        CONTROLTYPEID type{};
        int elementPid{};
        return SUCCEEDED(automation->GetFocusedElement(&element)) && element &&
               SUCCEEDED(element->get_CurrentControlType(&type)) && type == UIA_EditControlTypeId &&
               SUCCEEDED(element->get_CurrentProcessId(&elementPid)) && static_cast<DWORD>(elementPid) == pid &&
               SUCCEEDED(element->get_CurrentBoundingRectangle(&bounds)) && EqualRect(&bounds, &target);
    };
    const POINT point{target.left + (target.right - target.left) / 2, titleY};
    const bool alreadyFocused = focused();
    CaptionClickDelivery delivery;
    if (!alreadyFocused)
        delivery = SendHeldCaptionClick(window, pid, point, isolatedInputDesktop, [] {});
    const auto deadline = GetTickCount64() + 500;
    bool after = focused();
    while (!after && delivery.held && delivery.released && isolatedInputDesktop() && GetTickCount64() < deadline) {
        Sleep(30);
        after = focused();
    }
    std::wcout << L"  hosted-original-title-edit; available=1 x=" << point.x << L" y=" << point.y << L" focusedBefore="
               << alreadyFocused << L" held=" << delivery.held << L" released=" << delivery.released
               << L" focusedAfter=" << after << std::endl;
}

#include "research/wpf-embedded/installed-view.inc"
#include "research/wpf-ribbon/installed-check.inc"

// Inspect a single horizontal section of a Qt Quick anchored title. These
// are observations only. No pointer input and no placement data for the adapter.
struct QuickHitTrace {
    using Buttons = std::vector<RECT>;
    Buttons retained;
    RECT client{};
    UINT dpi{};
    LONG y{};
    std::array<LONG, 3> lights{};
    std::map<LONG, LRESULT> before;

    bool Active(bool full) const {
        if (retained.size() != 2 || before.empty())
            return false;
        for (auto x : lights)
            if (!before.contains(x) || before.at(x) != HTCLIENT)
                return false;
        const LONG middle = client.left + (client.right - client.left) / 2;
        // A full-screen host can disable moving the window.
        return before.contains(middle) && (before.at(middle) == HTCAPTION || (full && before.at(middle) == HTCLIENT));
    }
    bool Compare(HWND window, const Buttons &lamps, const Buttons &icons, bool restored) {
        if (restored) {
            if (!lamps.empty() || icons.size() != lights.size() + retained.size())
                return false;
        } else {
            if (lamps.size() != lights.size() || !(icons.empty() || icons.size() == 2))
                return false;
            retained = icons;
        }
        const auto &buttons = restored ? icons : lamps;
        styler::WindowGeometryScope geometry(window);
        RECT area{};
        if (!styler::GetScreenClientRect(window, area) || IsRectEmpty(&area) || area.left < SHRT_MIN ||
            area.right - 1 > SHRT_MAX)
            return false;
        const UINT currentDpi = GetDpiForWindow(window);
        if (!currentDpi)
            return false;
        if (restored) {
            if (before.empty() || dpi != currentDpi || !EqualRect(&client, &area))
                return false;
        } else {
            client = area;
            dpi = currentDpi;
            y = buttons.front().top + (buttons.front().bottom - buttons.front().top) / 2;
        }
        if (y < SHRT_MIN || y > SHRT_MAX)
            return false;
        std::wcout << L"  quick-hit; restored=" << restored << L" dpi=" << dpi << L" client=";
        WriteRect(client);
        for (const auto &b : buttons) {
            std::wcout << L" button=";
            WriteRect(b);
        }
        std::wcout << L" y=" << y << std::endl;
        const LONG middle = client.left + (client.right - client.left) / 2;
        LONG smallest = client.right - client.left;
        for (size_t i = 0; i < buttons.size(); ++i) {
            const auto &b = buttons[i];
            RECT clipped{};
            // An icon can expand its accessible bounds when focused. Only
            // compare disjoint interior samples, never its animated edges.
            const LONG center = b.left + (b.right - b.left) / 2;
            if (!IntersectRect(&clipped, &b, &client) || !PtInRect(&clipped, {center, y}) ||
                (i && buttons[i - 1].right > center) ||
                (!restored && (!EqualRect(&clipped, &b) || (i && buttons[i - 1].right > b.left))))
                return false;
            smallest = std::min(smallest, b.right - b.left);
            if (!restored)
                lights[i] = b.left + (b.right - b.left) / 2;
        }
        const auto start = GetTickCount64();
        auto read = [&](LONG x, LRESULT &hit) {
            if (GetTickCount64() - start > 1000)
                return false;
            const auto sample = ReadMessage(window, WM_NCHITTEST, 0, MAKELPARAM(x, y));
            if (!sample.received)
                return false;
            hit = static_cast<LRESULT>(sample.value);
            return true;
        };
        if (!restored) {
            if (buttons.front().left != client.left || buttons.back().right >= middle)
                return false;
            for (auto x : lights)
                if (!read(x, before[x]))
                    return false;
            if (!read(middle, before[middle]))
                return false;
            for (const auto &b : retained) {
                const LONG x = b.left + (b.right - b.left) / 2;
                if (x <= middle || !PtInRect(&client, {x, y}) || !PtInRect(&b, {x, y}) || !read(x, before[x]))
                    return false;
                std::wcout << L"  quick-hit; retained=";
                WriteRect(b);
                std::wcout << L" native=" << before.at(x) << std::endl;
                if (before.at(x) != HTCLIENT)
                    return false;
            }
            // The original buttons are absent from UIA until restoration.
            // Retain a bounded sample, then match only points inside their
            // observed bounds. Never assume a right-hand button width.
            const LONG step = std::max(1L, smallest / 2);
            LONG x = client.right - 1 - step / 2;
            for (int i = 0; i < 24 && x > middle; ++i, x -= step)
                if (!read(x, before[x]))
                    return false;
            std::wcout << L"  quick-hit; samples=" << before.size() << L" middle=" << before.at(middle) << L" lights="
                       << before.at(lights[0]) << L"," << before.at(lights[1]) << L"," << before.at(lights[2])
                       << std::endl;
            return true;
        }
        if (buttons.front().left <= middle)
            return false;
        auto verify = [&](LONG x, LRESULT expectedBefore, LRESULT expectedAfter) {
            LRESULT after{};
            if (!before.contains(x) || !read(x, after))
                return false;
            std::wcout << L"  quick-hit; x=" << x << L" attached=" << before.at(x) << L" restored=" << after
                       << std::endl;
            return before.at(x) == expectedBefore && after == expectedAfter;
        };
        bool passed = verify(middle, HTCAPTION, HTCAPTION);
        for (auto x : lights)
            passed &= verify(x, HTCLIENT, HTCAPTION);
        size_t released{};
        for (const auto &b : buttons) {
            const LONG width = b.right - b.left;
            const LONG center = b.left + width / 2;
            auto best = before.end();
            for (auto it = before.lower_bound(b.left); it != before.end() && it->first < b.right; ++it)
                if (best == before.end() || std::abs(it->first - center) < std::abs(best->first - center))
                    best = it;
            if (best == before.end() || std::abs(best->first - center) > width / 4)
                return false;
            // On a mixed title the surviving actions reflow over part of
            // the old command area. These positions must still be interactive.
            const POINT sample{best->first, y};
            if (std::count_if(buttons.begin(), buttons.end(), [&](const RECT &r) { return PtInRect(&r, sample); }) != 1)
                return false;
            const auto kept =
                std::count_if(retained.begin(), retained.end(), [&](const RECT &r) { return PtInRect(&r, sample); });
            if (kept > 1)
                return false;
            passed &= verify(sample.x, kept ? HTCLIENT : HTCAPTION, HTCLIENT);
            if (!kept)
                ++released;
        }
        passed &= released == lights.size();
        std::wcout << L"  quick-hit; released=" << released << L" retained=" << retained.size() << L" passed=" << passed
                   << std::endl;
        return passed;
    }
};

// Isolated comparison only. Use the adapter's direct Qt button children in
// logical order. No global input, geometry-based picking or other windows.
enum class QuickCheck {
    Zoom,
    FullScreen,
    FocusGreen,
    RestoredFocus,
    Hit,
    RestoredHit,
    Arrows,
    RestoredArrows
};
using QuickRoute = std::array<std::wstring_view, 5>;
bool ExerciseQuick(HWND window, DWORD pid, QuickCheck check, QuickHitTrace *trace = nullptr,
                   std::wstring_view fullScreenName = {}, const QuickRoute &route = {}) {
    const bool arrows = check == QuickCheck::Arrows || check == QuickCheck::RestoredArrows;
    const bool full = check == QuickCheck::FullScreen;
    if (full && fullScreenName.empty())
        return false;
    const bool restored =
        check == QuickCheck::RestoredFocus || check == QuickCheck::RestoredHit || check == QuickCheck::RestoredArrows;
    const bool hit = check == QuickCheck::Hit || check == QuickCheck::RestoredHit;
    using Microsoft::WRL::ComPtr;
    if (IsIconic(window) || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
        return false;
    struct Apartment {
        ~Apartment() {
            CoUninitialize();
        }
    } apartment;
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomation2> timed;
    ComPtr<IUIAutomationTreeWalker> walker;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation))) ||
        FAILED(automation.As(&timed)) || FAILED(timed->put_ConnectionTimeout(700)) ||
        FAILED(timed->put_TransactionTimeout(700)) || FAILED(automation->get_RawViewWalker(&walker)) || !walker)
        return false;
    const auto owned = [&] {
        DWORD current{};
        if (!GetWindowThreadProcessId(window, &current) || current != pid || !CurrentScope().Owns(pid) ||
            !IsWindowVisible(window) || IsIconic(window))
            return false;
        const auto owner = GetPropW(window, styler::OwnerProperty);
        const auto adapter = reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty));
        return restored ? !owner && !adapter : owner && adapter == 257;
    };
    const auto invoke = [&](bool inspectOnly = false) {
        ComPtr<IUIAutomationElement> root, item, green, fullButton;
        int auxiliary{};
        QuickHitTrace::Buttons lamps, icons;
        std::array<ComPtr<IUIAutomationElement>, 5> actions;
        if (!owned() || FAILED(automation->ElementFromHandle(window, &root)) || !root ||
            FAILED(walker->GetFirstChildElement(root.Get(), &item)))
            return false;
        int count{};
        for (int i = 0; item && i < 64; ++i) {
            int process{}, type{};
            BOOL offscreen{}, enabled{};
            if (FAILED(item->get_CurrentProcessId(&process)) || static_cast<DWORD>(process) != pid)
                return false;
            if (SUCCEEDED(item->get_CurrentControlType(&type)) && type == UIA_ButtonControlTypeId) {
                BSTR name{}, framework{};
                item->get_CurrentClassName(&name);
                item->get_CurrentFrameworkId(&framework);
                const bool qt = name && framework && !wcscmp(framework, L"Qt");
                const bool icon = qt && std::wstring_view(name).starts_with(L"IconButton_");
                const bool lamp = qt && !wcscmp(name, L"Light");
                const bool match = (hit || full || arrows) ? icon || lamp : restored ? icon : lamp;
                SysFreeString(name);
                SysFreeString(framework);
                if (match) {
                    if (FAILED(item->get_CurrentIsOffscreen(&offscreen)) || offscreen ||
                        FAILED(item->get_CurrentIsEnabled(&enabled)) || !enabled)
                        return false;
                    if (arrows) {
                        // Resolve the application's declared order by accessible
                        // role, never by the position of a button or its index in UIA.
                        BSTR label{};
                        const auto hr = item->get_CurrentName(&label);
                        const auto slot =
                            SUCCEEDED(hr) && label
                                ? std::find(route.begin(), route.end(), std::wstring_view(label, SysStringLen(label)))
                                : route.end();
                        if (slot == route.end()) {
                            // Report only the match against caller-supplied names.
                            // Do not log unknown labels from the application.
                            const std::wstring_view actual =
                                label ? std::wstring_view(label, SysStringLen(label)) : L"";
                            auto prefix = std::find_if(route.begin(), route.end(), [&](auto expected) {
                                return !actual.empty() && expected.starts_with(actual);
                            });
                            std::wcout << L"  quick-arrows; restored=" << restored << L" lamp=" << lamp
                                       << L" unmatchedLength=" << actual.size() << L" read=" << hr << L" prefixOf="
                                       << (prefix == route.end() ? -1 : int(prefix - route.begin())) << std::endl;
                        }
                        SysFreeString(label);
                        if (slot == route.end())
                            return false;
                        const auto index = slot - route.begin();
                        if (actions[index] || icon != (restored || index == 0 || index == 2))
                            return false;
                        actions[index] = item;
                    }
                    if (full && icon) {
                        // The caller supplies the verified UIA action name.
                        // No shortcut, position-based selection or help invocation.
                        ++auxiliary;
                        BSTR accessible{};
                        const HRESULT hr = item->get_CurrentName(&accessible);
                        const bool selected = SUCCEEDED(hr) && accessible &&
                                              std::wstring_view(accessible, SysStringLen(accessible)) == fullScreenName;
                        SysFreeString(accessible);
                        if (selected) {
                            if (fullButton)
                                return false;
                            fullButton = item;
                        }
                    }
                    if (hit) {
                        auto &bounds = icon ? icons : lamps;
                        if (bounds.size() >= (icon ? 5u : 3u))
                            return false;
                        RECT rect{};
                        const HRESULT hr = item->get_CurrentBoundingRectangle(&rect);
                        bounds.push_back(rect);
                        if (FAILED(hr)) {
                            std::wcout << L"  quick-hit; bounds error=" << hr << std::endl;
                            return false;
                        }
                    }
                    // The three-button Loader row restores minimize, maximize, close.
                    if (++count == (restored ? 2 : 3))
                        green = item;
                }
            }
            ComPtr<IUIAutomationElement> next;
            if (FAILED(walker->GetNextSiblingElement(item.Get(), &next)))
                return false;
            item = std::move(next);
        }
        if (hit)
            std::wcout << L"  quick-hit; buttonCount=" << count << L" restored=" << restored << std::endl;
        if (item || !owned())
            return false;
        if (arrows) {
            std::wcout << L"  quick-arrows; restored=" << restored << L" matched=" << count << std::endl;
            if (count != 5)
                return false;
            // Use only the isolated process window's queue. Never send global
            // input, press Enter, invoke Help, or activate a window command.
            auto focused = [&](int expected) {
                int index = -1;
                for (int i = 0; i < count; ++i) {
                    BOOL state{};
                    if (FAILED(actions[i]->get_CurrentHasKeyboardFocus(&state)))
                        return false;
                    if (state) {
                        if (index != -1)
                            return false;
                        index = i;
                    }
                }
                std::wcout << L"  quick-arrows; restored=" << restored << L" expected=" << expected << L" focused="
                           << index << std::endl;
                return index == expected && owned();
            };
            auto move = [&](UINT key, int index) {
                LPARAM code = 1 | (MapVirtualKeyW(key, MAPVK_VK_TO_VSC) << 16) | (1 << 24);
                if (!owned() || !PostMessageW(window, WM_KEYDOWN, key, code) ||
                    !PostMessageW(window, WM_KEYUP, key, code | 0xc0000000u))
                    return false;
                Pump(65);
                return focused(index);
            };
            // Pause on maximize during detach. The original must receive
            // focus without the observer setting it again.
            if (restored) {
                if (!focused(3))
                    return false;
                for (int i = 2; i >= 0; --i)
                    if (!move(VK_LEFT, i))
                        return false;
            } else if (FAILED(actions[0]->SetFocus()) || !focused(0))
                return false;
            for (int i = 1; i < count; ++i)
                if (!move(VK_RIGHT, i))
                    return false;
            for (int i = 3; i >= 0; --i)
                if (!move(VK_LEFT, i))
                    return false;
            if (!restored)
                for (int i = 1; i <= 3; ++i)
                    if (!move(VK_RIGHT, i))
                        return false;
            return true;
        }
        if (hit)
            return trace && trace->Compare(window, lamps, icons, restored) && owned();
        if (full) {
            std::wcout << L"  quick-fullscreen; buttons=" << count << L" retained=" << auxiliary << L" exactAction="
                       << bool(fullButton) << L" inspectOnly=" << inspectOnly << std::endl;
            if (count != 5 || auxiliary != 2 || !fullButton)
                return false;
            if (inspectOnly)
                return true;
            ComPtr<IUIAutomationInvokePattern> action;
            return SUCCEEDED(fullButton->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&action))) && action &&
                   owned() && SUCCEEDED(action->Invoke());
        }
        if (count != 3 || !green)
            return false;
        if (check != QuickCheck::Zoom) {
            const auto result = check == QuickCheck::FocusGreen ? green->SetFocus() : S_OK;
            BOOL focused{};
            const auto read = green->get_CurrentHasKeyboardFocus(&focused);
            std::wcout << L"  quick-focus; restored=" << (check == QuickCheck::RestoredFocus) << L" result=" << result
                       << L" read=" << read << L" focused=" << focused << std::endl;
            return SUCCEEDED(result) && SUCCEEDED(read) && focused && owned();
        }
        ComPtr<IUIAutomationInvokePattern> action;
        if (FAILED(green->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&action))) || !action)
            return false;
        return SUCCEEDED(action->Invoke());
    };
    if (check != QuickCheck::Zoom && !full)
        return invoke();
    styler::WindowGeometryScope geometry(window);
    // Some frameless Qt windows implement their own maximized state. Compare
    // the full work area and require an exact round trip on the same window.
    // These observations never determine where a control is placed or invoked.
    const auto monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONULL);
    MONITORINFO info{sizeof(info)};
    if (!monitor || !GetMonitorInfoW(monitor, &info))
        return false;
    struct Snapshot {
        RECT outer{};
        bool valid{}, nativeMax{}, coversWork{};
        bool Expanded() const {
            return nativeMax || coversWork;
        }
    };
    auto sample = [&](const wchar_t *phase) {
        Snapshot s;
        RECT intersection{};
        s.valid =
            owned() && MonitorFromWindow(window, MONITOR_DEFAULTTONULL) == monitor && GetWindowRect(window, &s.outer);
        s.nativeMax = s.valid && IsZoomed(window);
        s.coversWork =
            s.valid && IntersectRect(&intersection, &s.outer, &info.rcWork) && EqualRect(&intersection, &info.rcWork);
        std::wcout << L"  quick-size; phase=" << phase << L" valid=" << s.valid << L" nativeMax=" << s.nativeMax
                   << L" coversWork=" << s.coversWork << L" work=";
        WriteRect(info.rcWork);
        std::wcout << L" outer=";
        WriteRect(s.outer);
        std::wcout << std::endl;
        return s;
    };
    const auto initial = sample(L"initial");
    if (full && (initial.Expanded() || EqualRect(&info.rcWork, &info.rcMonitor)))
        return false;
    const auto hitAt = [&](const wchar_t *phase, QuickHitTrace &data, bool expanded) {
        std::wcout << L"  quick-input; phase=" << phase << std::endl;
        return ExerciseQuick(window, pid, QuickCheck::Hit, &data) && data.Active(expanded);
    };
    QuickHitTrace startHits, fullHits;
    const bool checkInput = full && trace;
    if (checkInput && (!initial.valid || !hitAt(L"initial", startHits, false)))
        return false;
    const bool sent = initial.valid && invoke();
    if (sent)
        Pump(550);
    const auto changed = sample(L"first");
    const bool toggled =
        sent && changed.valid && changed.Expanded() != initial.Expanded() && !EqualRect(&initial.outer, &changed.outer);
    // Even on a bad hit sample, let the application's own command return
    // the same isolated window to its initial state before reporting failure.
    const bool during = !checkInput || (toggled && hitAt(L"fullscreen", fullHits, true));
    const bool again = sent && changed.valid && !EqualRect(&initial.outer, &changed.outer) && invoke();
    if (again)
        Pump(550);
    const auto final = sample(L"second");
    const bool back =
        again && final.valid && initial.nativeMax == final.nativeMax && EqualRect(&initial.outer, &final.outer);
    if (full) {
        const bool screen = changed.valid && EqualRect(&info.rcMonitor, &changed.outer);
        const bool controls = back && invoke(true);
        std::wcout << L"  quick-fullscreen; invoked=" << sent << L" fullMonitor=" << screen << L" secondInvoke="
                   << again << L" originalBounds=" << back << L" originalCommands=" << controls << std::endl;
        const bool after = !checkInput || (controls && hitAt(L"returned", *trace, false));
        if (checkInput)
            std::wcout << L"  quick-input; fullscreen=" << during << L" returned=" << after << std::endl;
        return toggled && screen && controls && during && after;
    }
    std::wcout << L"  quick-zoom; invoked=" << sent << L" toggled=" << toggled << L" secondInvoke=" << again
               << L" originalBounds=" << back << std::endl;
    return toggled && back;
}

bool InvokeHostedGreen(HWND window, DWORD pid, POINT point) {
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized))
        return false;
    struct Apartment {
        ~Apartment() {
            CoUninitialize();
        }
    } apartment;
    using Microsoft::WRL::ComPtr;
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomation2> timed;
    ComPtr<IUIAutomationElement> element;
    ComPtr<IUIAutomationTreeWalker> walker;
    if (!DialogOwnsPoint(window, pid, point) ||
        FAILED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation))) ||
        FAILED(automation.As(&timed)) || FAILED(timed->put_ConnectionTimeout(500)) ||
        FAILED(timed->put_TransactionTimeout(500)) || FAILED(automation->get_RawViewWalker(&walker)) || !walker ||
        FAILED(automation->ElementFromPoint(point, &element))) {
        std::wcout << L"  hosted-green-invoke; stage=element" << std::endl;
        return false;
    }

    for (unsigned depth = 0; depth != 8 && element; ++depth) {
        int elementPid{};
        if (FAILED(element->get_CurrentProcessId(&elementPid)) || static_cast<DWORD>(elementPid) != pid)
            break;
        BSTR name{};
        const auto named = element->get_CurrentName(&name);
        const bool green = SUCCEEDED(named) && name && wcscmp(name, L"Maximize or restore window") == 0;
        SysFreeString(name);
        if (green) {
            RECT bounds{};
            BOOL enabled{};
            ComPtr<IUIAutomationInvokePattern> invoke;
            const bool ready = SUCCEEDED(element->get_CurrentBoundingRectangle(&bounds)) && PtInRect(&bounds, point) &&
                               SUCCEEDED(element->get_CurrentIsEnabled(&enabled)) && enabled &&
                               SUCCEEDED(element->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke))) &&
                               invoke && DialogOwnsPoint(window, pid, point);
            const auto hr = ready ? invoke->Invoke() : E_NOINTERFACE;
            std::wcout << L"  hosted-green-invoke; stage=pattern ready=" << ready << L" hr=0x" << std::hex
                       << static_cast<DWORD>(hr) << std::dec << L" hwnd=" << window << std::endl;
            return SUCCEEDED(hr);
        }
        ComPtr<IUIAutomationElement> parent;
        if (FAILED(walker->GetParentElement(element.Get(), &parent)))
            break;
        element = std::move(parent);
    }
    std::wcout << L"  hosted-green-invoke; stage=identity" << std::endl;
    return false;
}

bool CaptureHostedAction(OriginApplicationPresentation &presentation, HWND window, DWORD pid,
                         const std::filesystem::path &output, const auto &run) {
    std::error_code error;
    std::atomic<bool> done{};
    std::jthread worker;
    const bool captured =
        std::filesystem::create_directories(output, error) && presentation.ObserveHostedCommandFrames(
                                                                  window, pid, output,
                                                                  [&] {
                                                                      worker = std::jthread([&] {
                                                                          run();
                                                                          done.store(true, std::memory_order_release);
                                                                      });
                                                                  },
                                                                  [&] { return done.load(std::memory_order_acquire); });
    if (worker.joinable())
        worker.join();
    else
        run();
    return captured;
}

bool ExerciseViewsCaptionCommands(HWND window, DWORD pid, const auto &isolatedInputDesktop) {
    const auto thread = GetWindowThreadProcessId(window, nullptr);
    const auto lease = GetPropW(window, styler::OwnerLeaseProperty);
    const auto owned = [&] {
        DWORD actual{};
        return isolatedInputDesktop() && thread && GetWindowThreadProcessId(window, &actual) == thread &&
               actual == pid && lease && GetPropW(window, styler::OwnerLeaseProperty) == lease &&
               reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty)) == 265;
    };
    RECT outer{}, nativeButtons{};
    if (!owned() || !IsWindowVisible(window) || IsIconic(window) || IsZoomed(window) ||
        !GetWindowRect(window, &outer) ||
        FAILED(DwmGetWindowAttribute(window, DWMWA_CAPTION_BUTTON_BOUNDS, &nativeButtons, sizeof(nativeButtons))) ||
        IsRectEmpty(&nativeButtons) || nativeButtons.left <= (outer.right - outer.left) / 2)
        return false;
    const auto hit = [&](POINT point) { return ReadMessage(window, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y)); };
    const auto click = [&](const wchar_t *phase, POINT point) {
        if (!owned())
            return false;
        LARGE_INTEGER at{};
        QueryPerformanceCounter(&at);
        std::wcout << L"  views-caption-input; phase=" << phase << L" qpc=" << at.QuadPart << L" point=" << point.x
                   << L',' << point.y << std::endl;
        const auto sent = SendHeldCaptionClick(window, pid, point, isolatedInputDesktop, [] {});
        return sent.held && sent.released;
    };
    const auto waitFor = [&](const auto &ready) {
        const auto deadline = GetTickCount64() + 1600;
        do {
            if (!isolatedInputDesktop())
                return false;
            if (ready())
                return true;
            Sleep(25);
        } while (GetTickCount64() < deadline);
        return false;
    };
    constexpr LRESULT commands[]{HTCLOSE, HTMINBUTTON, HTMAXBUTTON};
    const auto button = [&](unsigned role) -> std::optional<POINT> {
        if (!owned() || IsIconic(window) || ReadMessage(window, styler::QueryMessage()).value != styler::Acknowledged)
            return {};
        const auto x = ReadMessage(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::ButtonCenterX), role);
        const auto y = ReadMessage(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::ButtonCenterY), role);
        if (!x.received || !y.received)
            return {};
        const POINT point{static_cast<LONG>(x.value), static_cast<LONG>(y.value)};
        const auto h = hit(point);
        if (!h.received || static_cast<LRESULT>(h.value) != commands[role])
            return {};
        auto dc = GetDC(nullptr);
        if (!dc)
            return {};
        const auto color = GetPixel(dc, point.x, point.y);
        ReleaseDC(nullptr, dc);
        return color == styler::ResolveCaptionButtonColors(role, true, false, false, 0).fill
                   ? std::optional<POINT>{point}
                   : std::nullopt;
    };
    const auto press = [&](unsigned role, const wchar_t *phase) {
        const auto point = button(role);
        return point && click(phase, *point);
    };

    constexpr const wchar_t *oldPhases[]{L"old-minimize", L"old-maximize", L"old-close"};
    const LONG nativeWidth = nativeButtons.right - nativeButtons.left;
    for (unsigned index = 0; index < 3; ++index) {
        const POINT point{outer.left + nativeButtons.left + MulDiv(nativeWidth, int(2 * index + 1), 6),
                          outer.top + (nativeButtons.top + nativeButtons.bottom) / 2};
        if (!PtInRect(&outer, point))
            return false;
        const auto h = hit(point);
        if (!h.received || (h.value != HTCLIENT && h.value != HTCAPTION) || !click(oldPhases[index], point))
            return false;
        Sleep(160);
        RECT current{};
        const bool inert = owned() && !IsZoomed(window) && !IsIconic(window) && GetWindowRect(window, &current) &&
                           EqualRect(&current, &outer);
        std::wcout << L"  views-caption-old-click; phase=" << oldPhases[index] << L" inert=" << inert << std::endl;
        if (!inert)
            return false;
    }
    const bool zoomed = press(2, L"maximize") && waitFor([&] { return IsZoomed(window) && button(2).has_value(); });
    const bool normal =
        zoomed && press(2, L"restore-size") && waitFor([&] { return !IsZoomed(window) && button(1).has_value(); });
    const bool minimized = normal && press(1, L"minimize") && waitFor([&] { return owned() && IsIconic(window); });
    bool returned{};
    if (minimized) {
        LARGE_INTEGER restore{};
        QueryPerformanceCounter(&restore);
        std::wcout << L"  views-caption-restore; qpc=" << restore.QuadPart << std::endl;
        returned = PostMessageW(window, WM_SYSCOMMAND, SC_RESTORE, 0) &&
                   waitFor([&] { return !IsIconic(window) && !IsZoomed(window) && button(0).has_value(); });
    }
    const auto deferredPaints =
        owned() ? ReadMessage(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::ViewsLayoutPaintsDeferred))
                : MessageValue{};
    std::wcout << L"  views-layout-paints-deferred; known=" << deferredPaints.received << L" count="
               << deferredPaints.value << std::endl;
    const bool closed = returned && press(0, L"close") && waitFor([&] { return !IsWindow(window); });
    std::wcout << L"  views-caption-cycle; zoomed=" << zoomed << L" normal=" << normal << L" minimized=" << minimized
               << L" returned=" << returned << L" closed=" << closed << std::endl;
    return closed;
}

bool ExerciseViewsFullscreen(HWND window, DWORD pid, bool styled, const auto &isolatedInputDesktop) {
    const auto thread = GetWindowThreadProcessId(window, nullptr);
    const auto lease = GetPropW(window, styler::OwnerLeaseProperty);
    const auto owned = [&] {
        DWORD actual{};
        return isolatedInputDesktop() && thread && GetWindowThreadProcessId(window, &actual) == thread &&
               actual == pid && GetPropW(window, styler::OwnerLeaseProperty) == lease &&
               reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty)) == (styled ? 265u : 0u) &&
               (styled ? lease != nullptr : !lease && !GetPropW(window, styler::OwnerProperty));
    };
    RECT original{};
    MONITORINFO monitor{sizeof(monitor)};
    if (!owned() || !IsWindowVisible(window) || IsIconic(window) || IsZoomed(window) ||
        !GetWindowRect(window, &original) ||
        !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONULL), &monitor))
        return false;

    const auto style = [&] { return GetWindowLongPtrW(window, GWL_STYLE); };
    const auto caption = [&] { return (style() & WS_CAPTION) == WS_CAPTION; };
    const auto atBounds = [&](const RECT &expected) {
        RECT current{};
        return GetWindowRect(window, &current) && EqualRect(&current, &expected);
    };
    const auto controlsReady = [&] {
        if (!styled) {
            RECT native{};
            if (FAILED(DwmGetWindowAttribute(window, DWMWA_CAPTION_BUTTON_BOUNDS, &native, sizeof(native))) ||
                IsRectEmpty(&native))
                return false;
            constexpr LRESULT nativeCommands[]{HTMINBUTTON, HTMAXBUTTON, HTCLOSE};
            for (int role = 0; role < 3; ++role) {
                const auto x = original.left + native.left + MulDiv(native.right - native.left, 2 * role + 1, 6);
                const auto y = original.top + (native.top + native.bottom) / 2;
                const auto hit = ReadMessage(window, WM_NCHITTEST, 0, MAKELPARAM(x, y));
                if (!hit.received || LRESULT(hit.value) != nativeCommands[role])
                    return false;
            }
            return true;
        }
        constexpr LRESULT commands[]{HTCLOSE, HTMINBUTTON, HTMAXBUTTON};
        auto dc = GetDC(nullptr);
        if (!dc)
            return false;
        bool valid = true;
        for (unsigned role = 0; role < std::size(commands) && valid; ++role) {
            const auto x =
                ReadMessage(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::ButtonCenterX), role);
            const auto y =
                ReadMessage(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::ButtonCenterY), role);
            const auto hit = ReadMessage(window, WM_NCHITTEST, 0, MAKELPARAM(x.value, y.value));
            valid = x.received && y.received && hit.received && LRESULT(hit.value) == commands[role] &&
                    GetPixel(dc, static_cast<int>(x.value), static_cast<int>(y.value)) ==
                        styler::ResolveCaptionButtonColors(role, true, false, false, 0).fill;
        }
        ReleaseDC(nullptr, dc);
        return valid;
    };
    const auto waitFor = [&](const auto &predicate) {
        const auto deadline = GetTickCount64() + 1600;
        do {
            if (!owned())
                return false;
            if (predicate())
                return true;
            Sleep(25);
        } while (GetTickCount64() < deadline);
        return false;
    };
    const auto toggle = [&](const wchar_t *phase) {
        if (!owned())
            return false;
        LARGE_INTEGER at{};
        QueryPerformanceCounter(&at);
        std::wcout << L"  views-fullscreen-input; phase=" << phase << L" qpc=" << at.QuadPart << L" style=" << style()
                   << std::endl;
        return SendTestShortcut(window, pid, VK_F11, false, false);
    };
    if (GetForegroundWindow() != window)
        SetForegroundWindow(window);
    const bool before = waitFor([&] { return caption() && atBounds(original) && controlsReady(); });
    const bool entered =
        before && toggle(L"enter") && waitFor([&] { return !caption() && atBounds(monitor.rcMonitor); });
    if (entered)
        Sleep(220);
    const bool returned =
        entered && toggle(L"return") && waitFor([&] { return caption() && atBounds(original) && controlsReady(); });
    std::wcout << L"  views-fullscreen-result; before=" << before << L" entered=" << entered << L" returned="
               << returned << L" sameLease=" << owned() << L" finalStyle=" << style() << L" styled=" << styled
               << std::endl;
    return returned;
}

bool ExerciseNativeRestoreControl(HWND window, DWORD pid, const auto &isolatedInputDesktop,
                                  const wchar_t *label = L"hosted-native-restore-control") {
    const DWORD thread = GetWindowThreadProcessId(window, nullptr);
    const auto nativeWindow = [&] {
        DWORD actual{};
        return thread && GetWindowThreadProcessId(window, &actual) == thread && actual == pid &&
               isolatedInputDesktop() && !GetPropW(window, styler::OwnerProperty) &&
               !GetPropW(window, styler::AdapterProperty);
    };
    const auto waitFor = [&](bool iconic) {
        const auto deadline = GetTickCount64() + 1600;
        do {
            if (!nativeWindow())
                return false;
            if ((IsIconic(window) != FALSE) == iconic)
                return true;
            Sleep(25);
        } while (GetTickCount64() < deadline);
        return false;
    };
    if (!nativeWindow() || !IsWindowVisible(window) || IsIconic(window) || IsZoomed(window))
        return false;
    const bool minimized = PostMessageW(window, WM_SYSCOMMAND, SC_MINIMIZE, 0) && waitFor(true);
    LARGE_INTEGER restore{};
    QueryPerformanceCounter(&restore);
    const bool returned = minimized && PostMessageW(window, WM_SYSCOMMAND, SC_RESTORE, 0) && waitFor(false);
    std::wcout << L"  " << label << L"; hwnd=" << window << L" pid=" << pid << L" minimized=" << minimized
               << L" restorePostQpc=" << restore.QuadPart << L" returned=" << returned << std::endl;
    return returned;
}

bool ExerciseHostedSystemMenu(HWND window, DWORD pid, bool styled, const auto &isolatedInputDesktop) {
    DWORD actualPid{};
    const auto thread = GetWindowThreadProcessId(window, &actualPid);
    const auto adapter = reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty));
    if (!thread || pid != actualPid || (styled ? adapter != styler::HostedWinUIAdapter : adapter != 0) ||
        !isolatedInputDesktop() || IsIconic(window) || IsZoomed(window))
        return false;
    const auto signaled = [&](bool open) {
        const auto until = GetTickCount64() + 1000;
        do {
            GUITHREADINFO state{sizeof(state)};
            if (!isolatedInputDesktop() || GetWindowThreadProcessId(window, &actualPid) != thread || actualPid != pid ||
                !GetGUIThreadInfo(thread, &state))
                return false;
            const bool ownsMenu =
                state.hwndMenuOwner == window &&
                (state.flags & (GUI_INMENUMODE | GUI_SYSTEMMENUMODE)) == (GUI_INMENUMODE | GUI_SYSTEMMENUMODE);
            if (open == ownsMenu)
                return true;
            Sleep(20);
        } while (GetTickCount64() < until);
        return false;
    };
    SetForegroundWindow(window);
    const bool opened = signaled(false) && isolatedInputDesktop() &&
                        SendTestShortcut(window, pid, VK_SPACE, false, false, true) && signaled(true);
    const bool escaped =
        opened && isolatedInputDesktop() && SendTestShortcut(window, pid, VK_ESCAPE, false, false) && signaled(false);
    bool clickedOutside{};
    if (opened && !escaped) {
        RECT bounds{};
        if (GetWindowRect(window, &bounds)) {
            POINT point{bounds.left + (bounds.right - bounds.left) * 3 / 4,
                        bounds.top + MulDiv(24, GetDpiForWindow(window), 96)};
            const auto child = WindowFromPoint(point);
            const auto hit = child && GetAncestor(child, GA_ROOT) == window
                                 ? ReadMessage(child, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y))
                                 : MessageValue{};
            if (hit.received && hit.value == HTCAPTION && isolatedInputDesktop() && SetCursorPos(point.x, point.y))
                clickedOutside = SendDialogClick(window, pid, point) && signaled(false);
        }
    }
    const bool retained = reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty)) == adapter;
    std::wcout << L"  hosted-system-menu; styled=" << styled << L" hwnd=" << window << L" opened=" << opened
               << L" escaped=" << escaped << L" outsideDismissed=" << clickedOutside << L" retained=" << retained
               << std::endl;
    return opened && (escaped || clickedOutside) && retained;
}

enum class HostedCommandCheck {
    Cycle,
    Close,
    Original,
    Theme,
    MinimizedTheme,
    Menu
};

bool ExerciseHostedCaptionCommands(HWND window, DWORD pid, HostedCommandCheck check, const auto &isolatedInputDesktop) {
    const auto adapter = reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty));
    if (adapter != styler::HostedWinUIAdapter || !isolatedInputDesktop() || IsIconic(window))
        return false;
    POINT saved{};
    if (!GetCursorPos(&saved))
        return false;

    constexpr COLORREF expected[]{RGB(255, 95, 87), RGB(255, 189, 46), RGB(40, 200, 64)};
    const auto button = [&](unsigned role) -> std::optional<POINT> {
        if (!isolatedInputDesktop() || !IsWindowVisible(window) || IsIconic(window) ||
            ReadMessage(window, styler::QueryMessage()).value != styler::Acknowledged)
            return {};
        const auto x = ReadMessage(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::ButtonCenterX), role);
        const auto y = ReadMessage(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::ButtonCenterY), role);
        if (!x.received || !y.received)
            return {};
        const POINT point{static_cast<LONG>(x.value), static_cast<LONG>(y.value)};
        RECT root{};
        if (!GetWindowRect(window, &root) || !PtInRect(&root, point))
            return {};
        auto dc = GetDC(nullptr);
        if (!dc)
            return {};
        const auto color = GetPixel(dc, point.x, point.y);
        ReleaseDC(nullptr, dc);
        return color == expected[role] ? std::optional<POINT>{point} : std::nullopt;
    };
    const auto waitFor = [&](const auto &ready) {
        const auto deadline = GetTickCount64() + 1600;
        do {
            if (!IsWindow(window) || !isolatedInputDesktop())
                return false;
            if (ready())
                return true;
            Sleep(25);
        } while (GetTickCount64() < deadline);
        return false;
    };
    const auto click = [&](unsigned role) {
        const auto target = button(role);
        if (!target)
            return false;
        const auto observedAdapter = [window] {
            return reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty));
        };
        std::wcout << L"  hosted-caption-before-input; tick=" << GetTickCount64() << L" adapter=" << observedAdapter()
                   << std::endl;
        const auto delivery = SendHeldCaptionClick(window, pid, *target, isolatedInputDesktop, [&] {
            std::wcout << L"  hosted-caption-input-held; tick=" << GetTickCount64() << L" adapter=" << observedAdapter()
                       << std::endl;
            const auto sample = styler::startup_native_caption::HostedHoverSampleMessage();
            const auto ownerLease = GetPropW(window, styler::OwnerLeaseProperty);
            if (sample && ownerLease) {
                DWORD_PTR reply{};
                SendMessageTimeoutW(window, sample, reinterpret_cast<WPARAM>(ownerLease),
                                    MAKELPARAM(target->x, target->y), SMTO_ABORTIFHUNG | SMTO_BLOCK, 60, &reply);
            }
        });
        std::wcout << L"  hosted-caption-button-input; role=" << role << L" held=" << delivery.held << L" released="
                   << delivery.released << L" guiStateKnown=" << delivery.guiStateKnown << L" capture="
                   << delivery.capture << L" moveSize=" << delivery.moveSize << L" tick=" << GetTickCount64()
                   << L" adapter=" << observedAdapter() << std::endl;
        return delivery.held && delivery.released;
    };
    if (check == HostedCommandCheck::Menu) {
        const bool passed = ExerciseHostedSystemMenu(window, pid, true, isolatedInputDesktop);
        if (isolatedInputDesktop())
            SetCursorPos(saved.x, saved.y);
        return passed && button(0) && button(1) && button(2);
    }
    if (check == HostedCommandCheck::Theme || check == HostedCommandCheck::MinimizedTheme) {
        DWORD actualPid{};
        const DWORD thread = GetWindowThreadProcessId(window, &actualPid);
        const auto ownerLease = GetPropW(window, styler::OwnerLeaseProperty);
        RECT before{}, after{};
        if (!thread || actualPid != pid || !ownerLease || !GetWindowRect(window, &before) || !button(0) || !button(1) ||
            !button(2))
            return false;
        const auto renderer = FindWindowExW(window, nullptr, L"ReunionWindowingCaptionControls", nullptr);
        const auto hidden = [&] {
            return renderer &&
                   FindWindowExW(window, nullptr, L"ReunionWindowingCaptionControls", nullptr) == renderer &&
                   GetWindowThreadProcessId(renderer, nullptr) == thread &&
                   !(GetWindowLongPtrW(renderer, GWL_STYLE) & WS_VISIBLE);
        };
        if (!hidden() || !isolatedInputDesktop())
            return false;
        if (check == HostedCommandCheck::MinimizedTheme) {
            const auto sameLease = [&] {
                return isolatedInputDesktop() && GetWindowThreadProcessId(window, &actualPid) == thread &&
                       actualPid == pid && GetPropW(window, styler::OwnerLeaseProperty) == ownerLease && hidden();
            };
            const auto checks = [&](styler::Metric metric) {
                return ReadMessage(window, styler::DiagnosticMessage(), static_cast<WPARAM>(metric));
            };
            const bool minimized = PostMessageW(window, WM_SYSCOMMAND, SC_MINIMIZE, 0) &&
                                   waitFor([&] { return sameLease() && IsIconic(window); });
            const auto beforeTheme = minimized ? checks(styler::Metric::HostedThemeLayoutChecks) : MessageValue{};
            const auto beforeLayout = minimized ? checks(styler::Metric::Refreshes) : MessageValue{};
            const auto sent =
                beforeTheme.received && beforeLayout.received && ReadMessage(window, WM_THEMECHANGED).received;
            // Let the host dispatch work while it is still minimized.
            if (sent)
                Sleep(220);
            const auto iconicTheme = sent ? checks(styler::Metric::HostedThemeLayoutChecks) : MessageValue{};
            const auto iconicLayout = sent ? checks(styler::Metric::Refreshes) : MessageValue{};
            const bool deferred = sameLease() && IsIconic(window) && iconicTheme.received && iconicLayout.received &&
                                  iconicTheme.value == beforeTheme.value && iconicLayout.value == beforeLayout.value;
            LARGE_INTEGER restore{};
            QueryPerformanceCounter(&restore);
            const bool restored =
                sameLease() && IsIconic(window) && PostMessageW(window, WM_SYSCOMMAND, SC_RESTORE, 0) && waitFor([&] {
                    if (!sameLease() || IsIconic(window) || !GetWindowRect(window, &after) ||
                        !EqualRect(&before, &after))
                        return false;
                    const auto current = checks(styler::Metric::HostedThemeLayoutChecks);
                    return current.received && current.value > beforeTheme.value && button(0) && button(1) && button(2);
                });
            const auto finalTheme = restored ? checks(styler::Metric::HostedThemeLayoutChecks) : MessageValue{};
            std::wcout << L"  hosted-minimized-theme; minimized=" << minimized << L" sent=" << sent << L" deferred="
                       << deferred << L" restored=" << restored << L" restoreQpc=" << restore.QuadPart
                       << L" themeChecksBefore=" << beforeTheme.value << L" themeChecksWhileIconic="
                       << iconicTheme.value << L" themeChecksAfter=" << finalTheme.value << std::endl;
            return sent && deferred && restored;
        }
        LARGE_INTEGER qpc{};
        QueryPerformanceCounter(&qpc);
        const auto sent = ReadMessage(window, WM_THEMECHANGED);
        // Cross-thread synchronous sends can run ahead of the posted layout check.
        Sleep(160);
        const bool retained =
            sent.received && isolatedInputDesktop() && GetWindowThreadProcessId(window, &actualPid) == thread &&
            actualPid == pid && GetPropW(window, styler::OwnerLeaseProperty) == ownerLease && hidden() &&
            GetWindowRect(window, &after) && EqualRect(&before, &after) && button(0) && button(1) && button(2);
        std::wcout << L"  hosted-theme-refresh; hwnd=" << window << L" qpc=" << qpc.QuadPart << L" sent="
                   << sent.received << L" retained=" << retained << std::endl;
        return retained;
    }
    if (check == HostedCommandCheck::Original) {
        const HWND renderer = FindWindowExW(window, nullptr, L"ReunionWindowingCaptionControls", nullptr);
        const bool rendererHidden =
            renderer && GetWindowThreadProcessId(renderer, nullptr) == GetWindowThreadProcessId(window, nullptr) &&
            !FindWindowExW(window, renderer, L"ReunionWindowingCaptionControls", nullptr) &&
            !(GetWindowLongPtrW(renderer, GWL_STYLE) & WS_VISIBLE);
        RECT rendererBounds{};
        bool suppressed = rendererHidden && GetWindowRect(renderer, &rendererBounds) && !IsZoomed(window);
        for (unsigned role = 0; suppressed && role < 3; ++role) {
            const auto x =
                ReadMessage(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::OriginalButtonCenterX), role);
            const auto y =
                ReadMessage(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::OriginalButtonCenterY), role);
            const POINT point{static_cast<LONG>(x.value), static_cast<LONG>(y.value)};
            if (!x.received || !y.received || !PtInRect(&rendererBounds, point) || !isolatedInputDesktop()) {
                suppressed = false;
                break;
            }
            const auto input = WindowFromPoint(point);
            const auto hit = input && GetAncestor(input, GA_ROOT) == window
                                 ? ReadMessage(input, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y))
                                 : MessageValue{};
            const auto delivery =
                hit.received && hit.value != HTCLOSE && hit.value != HTMINBUTTON && hit.value != HTMAXBUTTON
                    ? SendHeldCaptionClick(window, pid, point, isolatedInputDesktop, [] {})
                    : CaptionClickDelivery{};
            Sleep(160);
            suppressed = delivery.held && delivery.released && isolatedInputDesktop() && IsWindow(window) &&
                         !IsIconic(window) && !IsZoomed(window) && button(2).has_value() && IsWindow(renderer) &&
                         !(GetWindowLongPtrW(renderer, GWL_STYLE) & WS_VISIBLE);
            std::wcout << L"  hosted-original-button; role=" << role << L" point=" << point.x << L',' << point.y
                       << L" hitKnown=" << hit.received << L" hit=" << static_cast<LRESULT>(hit.value) << L" held="
                       << delivery.held << L" released=" << delivery.released << L" suppressed=" << suppressed
                       << std::endl;
        }
        if (isolatedInputDesktop())
            SetCursorPos(saved.x, saved.y);
        std::wcout << L"  hosted-original-buttons; rendererHidden=" << rendererHidden << L" suppressed=" << suppressed
                   << std::endl;
        return suppressed;
    }
    if (check == HostedCommandCheck::Close) {
        const bool sent = click(0);
        const auto deadline = GetTickCount64() + 2200;
        while (sent && isolatedInputDesktop() && IsWindow(window) && GetTickCount64() < deadline)
            Sleep(25);
        const bool closed = !IsWindow(window);
        if (isolatedInputDesktop())
            SetCursorPos(saved.x, saved.y);
        std::wcout << L"  hosted-red-close; sent=" << sent << L" windowDestroyed=" << closed << L" hwnd=" << window
                   << std::endl;
        return sent && closed;
    }
    const auto returnToNormal = [&] {
        if (!IsZoomed(window) || !isolatedInputDesktop() || !PostMessageW(window, WM_SYSCOMMAND, SC_RESTORE, 0))
            return;
        const bool normal = waitFor([&] { return !IsZoomed(window); });
        const bool restyled = normal && waitFor([&] { return button(2).has_value(); });
        std::wcout << L"  hosted-native-restore; normal=" << normal << L" restyled=" << restyled << std::endl;
    };
    if (IsZoomed(window)) {
        const bool sent = click(2);
        const bool normal = sent && waitFor([&] { return !IsZoomed(window); });
        const bool restyled = normal && waitFor([&] { return button(2).has_value(); });
        std::wcout << L"  hosted-initial-zoomed; restoreSent=" << sent << L" normal=" << normal << L" restyled="
                   << restyled << std::endl;
        if (!restyled) {
            returnToNormal();
            if (isolatedInputDesktop())
                SetCursorPos(saved.x, saved.y);
            return false;
        }
    }
    const auto originalTitleY = button(2);
    const bool maximizeSent = click(2);
    const bool zoomed = maximizeSent && waitFor([&] { return IsZoomed(window) != FALSE; });
    const bool maximized = zoomed && waitFor([&] { return button(2).has_value(); });
    const bool restoreSent = maximized && click(2);
    const bool restored = restoreSent && waitFor([&] { return !IsZoomed(window) && button(1).has_value(); });
    const bool minimizeSent = restored && click(1);
    const bool minimized = minimizeSent && waitFor([&] { return IsIconic(window) != FALSE; });
    const bool returned = minimized && PostMessageW(window, WM_SYSCOMMAND, SC_RESTORE, 0) &&
                          waitFor([&] { return !IsIconic(window) && !IsZoomed(window) && button(0).has_value(); });
    if (!zoomed && isolatedInputDesktop() && !IsIconic(window) && !IsZoomed(window)) {
        const auto normalButton = button(2);
        std::wcout << L"  hosted-green-before-invoke; verifiedInitially=" << originalTitleY.has_value()
                   << L" verifiedAfterClick=" << normalButton.has_value() << L" adapter="
                   << reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty)) << std::endl;
        // The accessible name, process, HWND and bounds are revalidated before invoking.
        const bool invoked = originalTitleY && InvokeHostedGreen(window, pid, *originalTitleY);
        const bool invokeZoomed = invoked && waitFor([&] { return IsZoomed(window) != FALSE; });
        const auto zoomedButton =
            invokeZoomed && waitFor([&] { return button(2).has_value(); }) ? button(2) : std::nullopt;
        const bool restoreInvoked =
            zoomedButton && isolatedInputDesktop() && InvokeHostedGreen(window, pid, *zoomedButton);
        const bool invokeRestored = restoreInvoked && waitFor([&] { return !IsZoomed(window); });
        const bool restyled = invokeRestored && waitFor([&] { return button(2).has_value(); });
        std::wcout << L"  hosted-green-invoke-result; invoked=" << invoked << L" zoomed=" << invokeZoomed
                   << L" maximizedAndRestyled=" << zoomedButton.has_value() << L" restoreInvoked=" << restoreInvoked
                   << L" restored=" << invokeRestored << L" restoredAndRestyled=" << restyled << std::endl;
    }
    returnToNormal();
    if (originalTitleY && !IsIconic(window) && !IsZoomed(window))
        CompareHostedTitleEditInput(window, pid, originalTitleY->y, isolatedInputDesktop);
    if (isolatedInputDesktop())
        SetCursorPos(saved.x, saved.y);
    std::wcout << L"  hosted-caption-commands; hwnd=" << window << L" maximizeSent=" << maximizeSent << L" zoomed="
               << zoomed << L" maximizedAndRestyled=" << maximized << L" restoreSent=" << restoreSent
               << L" restoredAndRestyled=" << restored << L" minimizeSent=" << minimizeSent << L" minimized="
               << minimized << L" returnedAndRestyled=" << returned << std::endl;
    return returned;
}

// Use the compositor's process counter when the caller cannot open it.
// The PID identifies the measured instance when multiple sessions exist.
class CompositorCpuSample {
    PDH_HQUERY query_{};
    PDH_HCOUNTER cpu_{}, pid_{};

  public:
    CompositorCpuSample() {
        if (PdhOpenQueryW(nullptr, 0, &query_) != ERROR_SUCCESS)
            return;
        if (PdhAddEnglishCounterW(query_, L"\\Process(dwm)\\% Processor Time", 0, &cpu_) != ERROR_SUCCESS ||
            PdhAddEnglishCounterW(query_, L"\\Process(dwm)\\ID Process", 0, &pid_) != ERROR_SUCCESS) {
            PdhCloseQuery(query_);
            query_ = nullptr;
        }
    }
    ~CompositorCpuSample() {
        if (query_)
            PdhCloseQuery(query_);
    }
    CompositorCpuSample(const CompositorCpuSample &) = delete;
    CompositorCpuSample &operator=(const CompositorCpuSample &) = delete;

    std::optional<std::pair<DWORD, LONGLONG>> Read() const {
        if (!query_ || PdhCollectQueryData(query_) != ERROR_SUCCESS)
            return {};
        const auto read = [](PDH_HCOUNTER counter, PDH_RAW_COUNTER &value) {
            return PdhGetRawCounterValue(counter, nullptr, &value) == ERROR_SUCCESS &&
                   (value.CStatus == PDH_CSTATUS_VALID_DATA || value.CStatus == PDH_CSTATUS_NEW_DATA);
        };
        PDH_RAW_COUNTER cpu{}, pid{};
        LONGLONG timeBase{};
        if (!read(cpu_, cpu) || !read(pid_, pid) || PdhGetCounterTimeBase(cpu_, &timeBase) != ERROR_SUCCESS ||
            timeBase != 10000000)
            return {};
        const auto process = static_cast<DWORD>(pid.FirstValue);
        if (!process)
            return {};
        return std::pair{process, cpu.FirstValue};
    }
};

// No renderer queries occur inside the accounting interval.
void WriteIdleSample(DWORD duration, HANDLE controller) {
    struct PaintSample {
        HWND window;
        DWORD pid;
        UINT_PTR lease;
        DWORD_PTR paints;
        MessageValue hostedLayoutChecks;
    };
    std::vector<PaintSample> windows;
    for (const auto &result : results) {
        if (!result.eligible || !result.window || !OwnedByActiveController(result.window))
            continue;
        const auto lease = reinterpret_cast<UINT_PTR>(GetPropW(result.window, styler::OwnerLeaseProperty));
        const auto paints =
            ReadMessage(result.window, styler::DiagnosticMessage(), static_cast<WPARAM>(styler::Metric::CaptionPaints));
        if (lease && paints.received) {
            const bool hosted = reinterpret_cast<UINT_PTR>(GetPropW(result.window, styler::AdapterProperty)) ==
                                styler::HostedWinUIAdapter;
            const auto layoutChecks = hosted ? ReadMessage(result.window, styler::DiagnosticMessage(),
                                                           static_cast<WPARAM>(styler::Metric::Refreshes))
                                             : MessageValue{};
            if (!hosted || layoutChecks.received)
                windows.push_back({result.window, result.pid, lease, paints.value, layoutChecks});
        }
    }
    const auto controllerCpu = [controller](ULONGLONG &cpu) {
        FILETIME created{}, exited{}, kernel{}, user{};
        if (!GetProcessTimes(controller, &created, &exited, &kernel, &user))
            return false;
        const auto ticks = [](FILETIME time) { return (ULONGLONG(time.dwHighDateTime) << 32) | time.dwLowDateTime; };
        cpu = ticks(kernel) + ticks(user);
        return true;
    };
    CompositorCpuSample compositor;
    const auto dwmBefore = compositor.Read();
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION before{}, after{};
    ULONGLONG presentStart{}, presentEnd{};
    const bool beforeKnown =
        QueryInformationJobObject(activeJob, JobObjectBasicAccountingInformation, &before, sizeof(before), nullptr) &&
        controllerCpu(presentStart);
    const auto start = GetTickCount64();
    Pump(duration);
    const auto elapsed = GetTickCount64() - start;
    const bool measured =
        beforeKnown &&
        QueryInformationJobObject(activeJob, JobObjectBasicAccountingInformation, &after, sizeof(after), nullptr) &&
        controllerCpu(presentEnd);
    const auto dwmAfter = compositor.Read();

    size_t matched{}, hostedMatched{};
    ULONGLONG paints{}, hostedLayoutChecks{};
    for (const auto &window : windows) {
        DWORD pid{};
        if (!GetWindowThreadProcessId(window.window, &pid) || pid != window.pid ||
            reinterpret_cast<UINT_PTR>(GetPropW(window.window, styler::OwnerLeaseProperty)) != window.lease)
            continue;
        const auto current =
            ReadMessage(window.window, styler::DiagnosticMessage(), static_cast<WPARAM>(styler::Metric::CaptionPaints));
        if (!current.received || current.value < window.paints)
            continue;
        ++matched;
        if (window.hostedLayoutChecks.received) {
            const auto checks =
                ReadMessage(window.window, styler::DiagnosticMessage(), static_cast<WPARAM>(styler::Metric::Refreshes));
            if (checks.received && checks.value >= window.hostedLayoutChecks.value &&
                reinterpret_cast<UINT_PTR>(GetPropW(window.window, styler::OwnerLeaseProperty)) == window.lease) {
                ++hostedMatched;
                hostedLayoutChecks += checks.value - window.hostedLayoutChecks.value;
            }
        } else {
            paints += current.value - window.paints;
        }
    }
    std::wcout << L"  idle-sample durationMs=" << elapsed << L" cpuKnown=" << measured;
    if (measured) {
        const auto appCpu = after.TotalUserTime.QuadPart - before.TotalUserTime.QuadPart +
                            after.TotalKernelTime.QuadPart - before.TotalKernelTime.QuadPart;
        std::wcout << L" appJobCpu100ns=" << appCpu << L" controllerCpu100ns=" << presentEnd - presentStart;
    }
    if (dwmBefore && dwmAfter && dwmBefore->first == dwmAfter->first && dwmBefore->second <= dwmAfter->second)
        std::wcout << L" dwmPid=" << dwmAfter->first << L" dwmCpu100ns=" << dwmAfter->second - dwmBefore->second;
    std::wcout << L" captionWindows=" << matched << L"/" << windows.size() << L" captionRepaints=" << paints
               << L" hostedLayoutWindows=" << hostedMatched << L" hostedLayoutChecks=" << hostedLayoutChecks
               << std::endl;
}

void WriteStartupWaitChain(HWND window, DWORD expectedPid) {
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(window, &pid);
    if (!thread || pid != expectedPid)
        return;
    const auto session = OpenThreadWaitChainSession(0, nullptr);
    if (!session) {
        std::wcout << L"  startup-wait-chain unavailable error=" << GetLastError() << std::endl;
        return;
    }
    WAITCHAIN_NODE_INFO nodes[WCT_MAX_NODE_COUNT]{};
    DWORD count = WCT_MAX_NODE_COUNT;
    BOOL cycle{};
    const bool read = GetThreadWaitChain(session, 0, WCT_OUT_OF_PROC_FLAG, thread, &count, nodes, &cycle) != FALSE;
    const auto error = read ? ERROR_SUCCESS : GetLastError();
    CloseThreadWaitChainSession(session);
    std::wcout << L"  startup-wait-chain pid=" << pid << L" tid=" << thread << L" error=" << error << L" cycle="
               << !!cycle;
    if (read)
        for (DWORD i = 0; i < count; ++i) {
            const auto &node = nodes[i];
            std::wcout << L"; type=" << node.ObjectType << L",status=" << node.ObjectStatus;
            if (node.ObjectType == WctThreadType)
                std::wcout << L",pid=" << node.ThreadObject.ProcessId << L",tid=" << node.ThreadObject.ThreadId;
            if (node.ObjectType == WctMutexType && node.LockObject.ObjectName[0])
                std::wcout << L",name=" << node.LockObject.ObjectName;
        }
    std::wcout << std::endl;
}
struct ModuleOrigin {
    bool verified{};
    DWORD error{};
    std::wstring actual, expected;
};
bool SameFile(const std::wstring &first, const std::wstring &second, DWORD &error) {
    const auto a =
        CreateFileW(first.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (a == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        return false;
    }
    const auto b =
        CreateFileW(second.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (b == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        CloseHandle(a);
        return false;
    }
    BY_HANDLE_FILE_INFORMATION ai{}, bi{};
    const bool read = GetFileInformationByHandle(a, &ai) && GetFileInformationByHandle(b, &bi);
    error = read ? ERROR_SUCCESS : GetLastError();
    CloseHandle(b);
    CloseHandle(a);
    const bool same = read && ai.dwVolumeSerialNumber == bi.dwVolumeSerialNumber &&
                      ai.nFileIndexHigh == bi.nFileIndexHigh && ai.nFileIndexLow == bi.nFileIndexLow;
    if (read && !same)
        error = ERROR_INVALID_DATA;
    return same;
}
ModuleOrigin LoadedStyleOrigin(DWORD pid, HWND owner) {
    ModuleOrigin result;
    DWORD ownerPid{};
    GetWindowThreadProcessId(owner, &ownerPid);
    const auto host = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ownerPid);
    if (!host) {
        result.error = GetLastError();
        return result;
    }
    std::wstring hostPath(32768, L'\0');
    DWORD hostLength = static_cast<DWORD>(hostPath.size());
    const bool hostKnown = QueryFullProcessImageNameW(host, 0, hostPath.data(), &hostLength) != FALSE;
    result.error = hostKnown ? ERROR_SUCCESS : GetLastError();
    CloseHandle(host);
    if (!hostKnown)
        return result;
    hostPath.resize(hostLength);
    const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) {
        result.error = GetLastError();
        return result;
    }
    USHORT machine{}, native{};
    const bool bitnessKnown = IsWow64Process2(process, &machine, &native) != FALSE;
    result.error = bitnessKnown ? ERROR_SUCCESS : GetLastError();
    CloseHandle(process);
    if (!bitnessKnown)
        return result;
    if (machine == IMAGE_FILE_MACHINE_UNKNOWN)
        machine = native;
    if (machine != IMAGE_FILE_MACHINE_I386 && machine != IMAGE_FILE_MACHINE_AMD64) {
        result.error = ERROR_NOT_SUPPORTED;
        return result;
    }
    const auto directory = std::filesystem::path(hostPath).parent_path();
    const bool is32 = machine == IMAGE_FILE_MACHINE_I386;
    const std::wstring prefix = is32 ? L"MacdowsStyleHook32" : L"MacdowsStyleHook64";
    auto filename = prefix + STYLER_EXPECTED_HOOK_SUFFIX;
    if (is32 != (sizeof(void *) == 4)) {
        // The two builds can enable different adapters and have different revisions.
        // Only the revision may differ. The module must still match the host's file.
        wchar_t registered[128]{};
        GetPrivateProfileStringW(L"Adapters", L"StyleHook", L"", registered, std::size(registered),
                                 (directory / L"adapters.ini").c_str());
        const std::wstring peer(registered);
        const auto start = prefix.size() + 1;
        const auto end = filename.find(L'-', start);
        if (peer.size() != filename.size() || peer.compare(0, start, filename, 0, start) ||
            peer.find_first_not_of(L"0123456789abcdef", start) != end ||
            peer.compare(end, std::wstring::npos, filename, end) != 0) {
            result.error = ERROR_INVALID_DATA;
            return result;
        }
        filename = peer;
    }
    result.expected = (directory / filename).wstring();
    HANDLE snapshot = INVALID_HANDLE_VALUE;
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (snapshot != INVALID_HANDLE_VALUE || GetLastError() != ERROR_BAD_LENGTH)
            break;
    }
    if (snapshot == INVALID_HANDLE_VALUE) {
        result.error = GetLastError();
        return result;
    }
    MODULEENTRY32W entry{sizeof(entry)};
    result.error = ERROR_MOD_NOT_FOUND;
    for (BOOL found = Module32FirstW(snapshot, &entry); found; found = Module32NextW(snapshot, &entry)) {
        if (_wcsicmp(entry.szModule, filename.c_str()))
            continue;
        result.actual = entry.szExePath;
        result.verified = SameFile(result.actual, result.expected, result.error);
        break;
    }
    CloseHandle(snapshot);
    return result;
}
// A toolkit can retain its adapter ID while the system menu owns its caption.
// Confirm the complete row from the target, including the real first lamp.
bool DelegatedMenu(HWND window, HMENU menu) {
    int n = GetMenuItemCount(menu);
    // A borrowed application menu begins on a separate USER32 row.
    // Verify only the caption slots, and require a real row break.
    for (int index = 2; index <= 4 && index < n; ++index) {
        MENUITEMINFOW item{sizeof(item), MIIM_FTYPE};
        if (!GetMenuItemInfoW(menu, index, TRUE, &item))
            return false;
        if (!(item.fType & MFT_MENUBREAK))
            continue;
        RECT caption{}, business{};
        if (!GetMenuItemRect(window, menu, 0, &caption) || !GetMenuItemRect(window, menu, index, &business) ||
            IsRectEmpty(&business) || business.top < caption.bottom)
            return false;
        n = index;
        break;
    }
    const bool rtl = (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
    if (n < 2 || n > 4 || (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION) != WS_BORDER)
        return false;
    bool title{};
    UINT previous{};
    RECT last{};
    for (int i = 0; i < n; ++i) {
        const int pos = rtl ? n - 1 - i : i;
        MENUITEMINFOW item{sizeof(item), MIIM_ID | MIIM_FTYPE | MIIM_BITMAP | MIIM_SUBMENU};
        RECT box{};
        if (!GetMenuItemInfoW(menu, pos, TRUE, &item) || item.hSubMenu || !GetMenuItemRect(window, menu, pos, &box) ||
            IsRectEmpty(&box) || (i && (box.left < last.right || box.top != last.top)) || (!i && item.wID != 0xefa0) ||
            item.wID <= previous || item.wID > 0xefa4)
            return false;
        if (item.wID < 0xefa3 && (!item.hbmpItem || !(item.fType & MFT_OWNERDRAW)))
            return false;
        if (item.wID == 0xefa3)
            title = true;
        last = box;
        previous = item.wID;
    }
    return title;
}

void ReadLayoutMetrics(HWND window, styler::InstalledWindowProof &proof) {
    if (styler::InstalledWindowProof::UsesLayoutMetrics(proof.adapter)) {
        const auto read = [&](styler::Metric metric) {
            return ReadMessage(window, styler::DiagnosticMessage(), static_cast<WPARAM>(metric));
        };
        const auto width = read(styler::Metric::InlineWidth);
        const auto height = read(styler::Metric::InlineHeight);
        const auto visible = read(styler::Metric::InlineOriginalButtonsVisible);
        const auto enabled = read(styler::Metric::InlineOriginalButtonsEnabled);
        proof.layoutMetricsKnown = width.received && height.received && visible.received && enabled.received;
        proof.layoutWidth = static_cast<LONG>(width.value);
        proof.layoutHeight = static_cast<LONG>(height.value);
        proof.originalsVisible = visible.value;
        proof.originalsEnabled = enabled.value;
        if (static_cast<UINT_PTR>(proof.adapter) == 296) {
            std::wcout << L"  island-layout; known=" << proof.layoutMetricsKnown << L" kind=" << proof.inlineKind
                       << L" width=" << proof.layoutWidth << L" height=" << proof.layoutHeight << L" originalsVisible="
                       << proof.originalsVisible << L" originalsEnabled=" << proof.originalsEnabled << std::endl;
        }
        if (static_cast<UINT_PTR>(proof.adapter) == 299) {
            const auto left = read(styler::Metric::InlineLeft);
            std::wcout << L"  duilib-layout; known=" << proof.layoutMetricsKnown << L" kind=" << proof.inlineKind
                       << L" left=" << static_cast<LONG>(left.value) << L" width=" << proof.layoutWidth << L" height="
                       << proof.layoutHeight << L" originalsVisible=" << proof.originalsVisible << L" originalsEnabled="
                       << proof.originalsEnabled << std::endl;
        }
        if (proof.inlineKind == 23) {
            const auto menu = GetMenu(window);
            const auto id = static_cast<UINT_PTR>(proof.adapter);
            // GetMenuItemRect virtualizes each edge separately. Read
            // adjacent slots in the owner window's coordinate space so
            // fractional scaling cannot manufacture an overlap.
            const auto previousDpi = styler::InstalledWindowProof::MayDelegateMenu(id)
                                         ? SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(window))
                                         : nullptr;
            if (previousDpi)
                proof.delegatedMenuVerified = DelegatedMenu(window, menu);
            std::wcout << L"  system-menu-layout; known=" << proof.layoutMetricsKnown << L" kind=" << proof.inlineKind
                       << L" width=" << proof.layoutWidth << L" height=" << proof.layoutHeight << L" originalsVisible="
                       << proof.originalsVisible << L" originalsEnabled=" << proof.originalsEnabled << L" count="
                       << GetMenuItemCount(menu) << L" delegatedMenuVerified=" << proof.delegatedMenuVerified;
            for (int i = 0; i < 4 && i < GetMenuItemCount(menu); ++i) {
                MENUITEMINFOW item{sizeof(item), MIIM_ID | MIIM_FTYPE | MIIM_BITMAP | MIIM_DATA};
                if (GetMenuItemInfoW(menu, i, TRUE, &item))
                    std::wcout << L" item=" << item.wID << L"/" << item.fType << L"/" << !!item.hbmpItem << L"/"
                               << !!item.dwItemData;
                RECT cell{};
                if (previousDpi) {
                    if (GetMenuItemRect(window, menu, i, &cell))
                        std::wcout << L" cell=" << cell.left << L"," << cell.top << L"," << cell.right << L"," << cell.bottom;
                    else
                        std::wcout << L" cellError=" << GetLastError();
                }
            }
            if (previousDpi)
                SetThreadDpiAwarenessContext(previousDpi);
            std::wcout << std::endl;
        }
    }
}

// A launcher can be destroyed before its document has finished loading.
// Record the actual layout while that HWND is still alive. A surviving
// window must always pass the normal checks again after startup.
bool LayoutAtShow(HWND window, DWORD pid, bool dialog) {
    DWORD renderer{}, cloak{};
    if (!styler::WindowThreadProcessId(window, &renderer) || renderer != pid)
        return false;
    const auto host = static_cast<HWND>(GetPropW(window, styler::OwnerProperty));
    styler::InstalledWindowProof proof{};
    proof.adapter = static_cast<styler::Adapter>(reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty)));
    const auto query = ReadMessage(window, styler::QueryMessage());
    proof.acknowledged = query.received && query.value == styler::Acknowledged;
    if (!proof.acknowledged)
        return false;
    proof.inlineKind = ReadMessage(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::InlineKind)).value;
    ReadLayoutMetrics(window, proof);
    auto preparation = ReadMessage(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::PreparationState));
    auto restored = ReadMessage(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::NativeFrameRestoreError));
    if (!preparation.received || !restored.received)
        return false;
    proof.preparationState = preparation.value;
    proof.nativeFrameRestoreError = static_cast<DWORD>(restored.value);
    proof.moduleOriginVerified = LoadedStyleOrigin(renderer, host).verified;
    proof.presentable = IsWindowVisible(window) && !IsIconic(window) &&
                        SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak, sizeof(cloak))) && !cloak;
    proof.owned = OwnedByActiveController(window) && GetPropW(window, styler::OwnerProperty) == host;
    DWORD current{};
    proof.alive = GetWindowThreadProcessId(window, &current) && current == pid;
    std::wcout << (dialog ? L"  dialog-show; hwnd=" : L"  wpf-show; hwnd=") << window << L" layout="
               << proof.layoutWidth << L"x" << proof.layoutHeight << L" visible=" << proof.originalsVisible
               << L" enabled=" << proof.originalsEnabled << L" origin=" << proof.moduleOriginVerified << L" ready="
               << proof.OriginalLayoutReady() << std::endl;
    return proof.OriginalLayoutReady();
}

DWORD_PTR Send(HWND window, UINT msg, WPARAM param) {
    DWORD_PTR result{};
    SendMessageTimeoutW(window, msg, param, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 1500, &result);
    return result;
}
} // namespace
int wmain(int argc, wchar_t **argv) {
    std::setlocale(LC_CTYPE, ".UTF-8");
    const std::locale outputLocale(std::locale(".UTF-8"), std::locale::classic(), std::locale::numeric);
    std::wcout.imbue(outputLocale);
    std::wcerr.imbue(outputLocale);
    if (argc == 2 && !wcscmp(argv[1], L"--entry-fixture"))
        return EntryFixture();
    if (argc == 3 && !wcscmp(argv[1], L"--entry-events"))
        return ObserveEntryLaunch(argv[0], argv[2]);
    int first = 2;
    SampleProfile sample;
    DWORD observationMs = 5500, idleSampleMs = 0;
    std::filesystem::path captionOutput, capabilityOutput, layoutOutput, shortcutImage, dialogOwnerImage;
    bool restartController{}, varyFolderControls{}, returnFolderFrame{};
    bool viewsCaptionCommands{}, viewsNativeRestore{}, viewsFullscreen{}, viewsUnanimated{};
    bool requirePreShow{}, requireLayoutPaint{}, lowIntegrity{}, observeOnly{}, dialogText{}, diagnoseFallback{},
        activeRoot{}, restorationSnapshots{}, clientPixels{}, restoredPixels{}, newConsole{}, profileWaits{},
        titleHitSample{}, hostedCommands{}, hostedClose{}, hostedOriginal{}, hostedCommandFrames{}, hostedUnanimated{},
        hostedNativeRestore{}, hostedTheme{}, hostedMinimizedTheme{}, hostedMenu{};
    std::optional<POINT> clientCropOrigin;
    std::wstring_view quickFullScreen;
    QuickRoute quickRoute{};
    bool wpfCaption{}, wpfCycle{}, wpfNative{}, wpfGroup{}, wpfMenu{}, wpfView{}, viewsCaption{};
    bool traceTitle{}, traceChildInput{}, windowTree{}, frameworkTree{}, frameworkButtons{}, frameworkPair{},
        quickZoom{}, quickFocus{}, quickHit{}, popupWindowTree{}, exercisePopupResize{};
    bool waitForDialogOwnerPresentation{}, disableDialogOwnerStyle{}, exerciseDialogTree{}, matchPeerOwner{};
    bool dialogClassPrefix{}, applicationCloakEvidence{}, accessibleDialogButton{}, selectDialogListItem{};
    std::wstring_view commandWindowClass, dialogButton, ownerlessDialogClass, folderTree;
    bool dialogAccelerator{}, systemDialogRequest{}, wizardAbout{}, privateShortcut{};
    WORD dialogCommand{}, dialogShortcut{}, clientOverlayShortcut{}, clientReturnShortcut{};
    bool dialogShift{}, clientOverlayShift{}, clientReturnShift{};
    DWORD dialogReadyMs{};
    while (argc > first) {
        const std::wstring_view option(argv[first]);
        if (option == L"--caption-pixels") {
            if (first + 1 >= argc || !*argv[first + 1] || !captionOutput.empty())
                return 2;
            captionOutput = argv[++first];
        } else if (option == L"--caption-capabilities" && first + 1 < argc && *argv[first + 1] &&
                   capabilityOutput.empty())
            capabilityOutput = std::filesystem::absolute(argv[++first]);
        else if (option == L"--shortcut-child" && first + 1 < argc && *argv[first + 1] && shortcutImage.empty())
            shortcutImage = argv[++first];
        else if (option == L"--layout-buttons" && first + 1 < argc && *argv[first + 1] && layoutOutput.empty())
            layoutOutput = std::filesystem::absolute(argv[++first]);
        else if (option == L"--window-tree")
            windowTree = true;
        else if (option == L"--framework-tree" || option == L"--framework-buttons" ||
                 option == L"--framework-state-pair" || option == L"--views-caption" ||
                 option == L"--views-caption-pair") {
            if (frameworkTree)
                return 2;
            frameworkButtons = option == L"--framework-buttons";
            frameworkTree = true;
            viewsCaption = option == L"--views-caption" || option == L"--views-caption-pair";
            frameworkPair = option == L"--framework-state-pair" || option == L"--views-caption-pair";
        } else if (option == L"--exercise-quick-zoom")
            quickZoom = true;
        else if (option == L"--exercise-quick-focus")
            quickFocus = true;
        else if (option == L"--exercise-wpf-view" && !wpfCaption)
            wpfView = wpfMenu = wpfGroup = wpfCaption = true;
        else if (option == L"--exercise-wpf-group-menu" && !wpfCaption)
            wpfMenu = wpfGroup = wpfCaption = true;
        else if (option == L"--exercise-wpf-group" && !wpfCaption)
            wpfGroup = wpfCaption = true;
        else if (option == L"--exercise-wpf-cycle" && !wpfCaption)
            wpfCycle = wpfCaption = true;
        else if (option == L"--exercise-wpf-caption" && !wpfCaption)
            wpfCaption = true;
        else if (option == L"--exercise-wpf-native-max" && !wpfCaption)
            wpfNative = wpfCaption = true;
        else if (option == L"--exercise-quick-arrows" && first + 5 < argc && quickRoute.front().empty()) {
            std::set<std::wstring_view> names;
            for (auto &entry : quickRoute) {
                entry = argv[++first];
                if (entry.empty() || entry.starts_with(L"--") || !names.insert(entry).second)
                    return 2;
            }
        } else if (option == L"--exercise-quick-hit")
            quickHit = true;
        else if (option == L"--exercise-quick-fullscreen" && first + 1 < argc && quickFullScreen.empty()) {
            quickFullScreen = argv[++first];
            if (quickFullScreen.empty())
                return 2;
        } else if (option == L"--popup-window-tree")
            popupWindowTree = true;
        else if (option == L"--title-transitions")
            traceTitle = true;
        else if (option == L"--title-transition-input")
            traceTitle = traceChildInput = true;
        else if (option == L"--client-pixels")
            clientPixels = true;
        else if (option == L"--client-crop" && first + 2 < argc && !clientCropOrigin) {
            const auto xText = argv[++first], yText = argv[++first];
            wchar_t *xEnd{}, *yEnd{};
            const auto x = wcstol(xText, &xEnd, 10), y = wcstol(yText, &yEnd, 10);
            if (xEnd == xText || yEnd == yText || *xEnd || *yEnd || x < 0 || y < 0 || x > 32767 || y > 32767)
                return 2;
            clientCropOrigin = POINT{x, y};
            clientPixels = true;
        } else if (option == L"--client-overlay-ctrl-key" && first + 1 < argc && !clientOverlayShortcut) {
            if (!ReadControlShortcut(argv[++first], clientOverlayShortcut, clientOverlayShift))
                return 2;
        } else if (option == L"--client-return-ctrl-key" && first + 1 < argc && !clientReturnShortcut) {
            if (!ReadControlShortcut(argv[++first], clientReturnShortcut, clientReturnShift))
                return 2;
        } else if (option == L"--restored-pixels")
            restoredPixels = true;
        else if (option == L"--application-cloak-evidence")
            applicationCloakEvidence = true;
        else if (option == L"--sample-profile" && first + 1 < argc && *argv[first + 1] && sample.root.empty())
            sample.root = std::filesystem::absolute(argv[++first]);
        else if (option == L"--new-console")
            newConsole = true;
        else if (option == L"--profile-waits")
            profileWaits = true;
        else if (option == L"--title-hit-sample")
            titleHitSample = true;
        else if (option == L"--exercise-hosted-caption-commands")
            hostedCommands = true;
        else if (option == L"--exercise-views-caption-commands")
            viewsCaptionCommands = true;
        else if (option == L"--exercise-views-native-restore")
            viewsNativeRestore = true;
        else if (option == L"--exercise-views-fullscreen")
            viewsFullscreen = true;
        else if (option == L"--views-command-unanimated")
            viewsUnanimated = true;
        else if (option == L"--exercise-hosted-caption-close")
            hostedClose = true;
        else if (option == L"--exercise-hosted-original-commands")
            hostedOriginal = true;
        else if (option == L"--exercise-hosted-theme-refresh")
            hostedTheme = true;
        else if (option == L"--hosted-theme-while-minimized")
            hostedMinimizedTheme = true;
        else if (option == L"--exercise-hosted-system-menu")
            hostedMenu = true;
        else if (option == L"--hosted-command-frames")
            hostedCommandFrames = true;
        else if (option == L"--hosted-command-unanimated")
            hostedUnanimated = true;
        else if (option == L"--hosted-native-restore-control")
            hostedNativeRestore = true;
        else if (option == L"--topology-events" && first + 1 < argc && !topologyChildClass && *argv[first + 1])
            topologyChildClass = argv[++first];
        else if (option == L"--active-root")
            activeRoot = true;
        else if (option == L"--restart-controller")
            restartController = true;
        else if (option == L"--require-pre-show")
            requirePreShow = true;
        else if (option == L"--require-layout-paint")
            requireLayoutPaint = requirePreShow = true;
        else if (option == L"--low-integrity")
            lowIntegrity = true;
        else if (option == L"--observe-only")
            observeOnly = true;
        else if (option == L"--restoration-snapshots")
            restorationSnapshots = true;
        else if (option == L"--dialog-text")
            dialogText = true;
        else if (option == L"--wait-dialog-owner-presentation")
            waitForDialogOwnerPresentation = true;
        else if (option == L"--match-popup-owner-class")
            matchPeerOwner = true;
        else if (option == L"--dialog-window-class-prefix")
            dialogClassPrefix = true;
        else if (option == L"--ownerless-dialog-class" && first + 1 < argc && ownerlessDialogClass.empty()) {
            ownerlessDialogClass = argv[++first];
            if (ownerlessDialogClass.empty() || ownerlessDialogClass.size() >= 256)
                return 2;
        } else if (option == L"--dialog-owner-image" && first + 1 < argc && dialogOwnerImage.empty()) {
            dialogOwnerImage = std::filesystem::path(argv[++first]).make_preferred();
            if (!dialogOwnerImage.is_absolute())
                return 2;
        } else if (option == L"--dialog-ready-ms" && first + 1 < argc && !dialogReadyMs) {
            const auto argument = argv[++first];
            wchar_t *end{};
            const auto value = wcstoul(argument, &end, 10);
            if (end == argument || *end || value < 100 || value > 10000)
                return 2;
            dialogReadyMs = value;
        } else if (option == L"--disable-dialog-owner-style")
            disableDialogOwnerStyle = true;
        else if (option == L"--prepare-dialog-first-list-item")
            selectDialogListItem = true;
        else if (option == L"--exercise-dialog-tree")
            exerciseDialogTree = true;
        else if (option == L"--exercise-popup-resize")
            exercisePopupResize = true;
        else if (option == L"--diagnose-fallback")
            diagnoseFallback = true;
        else if (option == L"--open-wizard-about" && !systemDialogRequest) {
            wizardAbout = systemDialogRequest = true;
            commandWindowClass = L"TWizardForm";
        } else if (option == L"--open-close-prompt" && first + 1 < argc && !systemDialogRequest && *argv[first + 1]) {
            systemDialogRequest = true;
            commandWindowClass = argv[++first];
        } else if ((option == L"--open-dialog-command" || option == L"--open-dialog-accelerator") && first + 2 < argc &&
                   !dialogCommand && dialogButton.empty() && !dialogShortcut) {
            commandWindowClass = argv[++first];
            wchar_t *end{};
            const auto value = wcstoul(argv[++first], &end, 10);
            if (commandWindowClass.empty() || *end || !value || value > MAXWORD)
                return 2;
            dialogCommand = static_cast<WORD>(value);
            dialogAccelerator = option == L"--open-dialog-accelerator";
        } else if ((option == L"--exercise-folder-tab" || option == L"--exercise-folder-frame" ||
                    option == L"--exercise-folder-return") &&
                   first + 3 < argc && !dialogCommand && dialogButton.empty() && !dialogShortcut) {
            commandWindowClass = argv[++first];
            returnFolderFrame = option == L"--exercise-folder-return";
            varyFolderControls = returnFolderFrame || option == L"--exercise-folder-frame";
            folderTree = argv[++first];
            dialogButton = argv[++first];
            if (commandWindowClass.empty() || folderTree.empty() || dialogButton.empty())
                return 2;
        } else if ((option == L"--open-dialog-button" || option == L"--open-dialog-accessible-button") &&
                   first + 2 < argc && !dialogCommand && dialogButton.empty() && !dialogShortcut) {
            accessibleDialogButton = option == L"--open-dialog-accessible-button";
            commandWindowClass = argv[++first];
            dialogButton = argv[++first];
            if (commandWindowClass.empty() || dialogButton.empty() || dialogButton.size() >= 255)
                return 2;
        } else if ((option == L"--open-dialog-ctrl-key" || option == L"--post-dialog-ctrl-key") && first + 2 < argc &&
                   !dialogCommand && dialogButton.empty() && !dialogShortcut) {
            commandWindowClass = argv[++first];
            privateShortcut = option == L"--post-dialog-ctrl-key";
            if (commandWindowClass.empty() || !ReadControlShortcut(argv[++first], dialogShortcut, dialogShift))
                return 2;
        } else if (option == L"--idle-sample-ms" && first + 1 < argc) {
            wchar_t *end{};
            const auto value = wcstoul(argv[++first], &end, 10);
            if (*end || value < 1000 || value > 30000)
                return 2;
            idleSampleMs = value;
        } else if (option == L"--observe-ms" && first + 1 < argc) {
            wchar_t *end{};
            const auto value = wcstoul(argv[++first], &end, 10);
            if (*end || value < 100 || value > 30000)
                return 2;
            observationMs = value;
        } else
            break;
        ++first;
    }
    const bool captionPixels = !captionOutput.empty();
    const bool shellShortcut = !shortcutImage.empty();
    const bool otherTrigger = dialogCommand || !dialogButton.empty() || dialogShortcut;
    if (restartController && (!activeRoot || observeOnly || argc - first != 3))
        return 2;
    if (systemDialogRequest &&
        (otherTrigger || dialogClassPrefix || captionPixels || observeOnly || activeRoot || !restorationSnapshots ||
         !lowIntegrity || sample.root.empty() || disableDialogOwnerStyle))
        return 2;
    const bool openDialog = systemDialogRequest || otherTrigger;
    if ((waitForDialogOwnerPresentation || dialogReadyMs) && !openDialog)
        return 2;
    if (accessibleDialogButton && (!captionPixels || !waitForDialogOwnerPresentation || observeOnly))
        return 2;
    const bool ownerlessDialog = !ownerlessDialogClass.empty();
    if (ownerlessDialog && (!accessibleDialogButton || !topologyChildClass || matchPeerOwner ||
                            disableDialogOwnerStyle || exerciseDialogTree || exercisePopupResize))
        return 2;
    if (!dialogOwnerImage.empty() && (!openDialog || !waitForDialogOwnerPresentation || !captionPixels))
        return 2;
    if (selectDialogListItem && (dialogButton.empty() || accessibleDialogButton || !waitForDialogOwnerPresentation ||
                                 !captionPixels || observeOnly))
        return 2;
    if (popupWindowTree && (!openDialog || !captionPixels))
        return 2;
    if (applicationCloakEvidence && (!captionPixels || !topologyChildClass || openDialog || observeOnly))
        return 2;
    const int hostedChecks = static_cast<int>(hostedCommands) + static_cast<int>(hostedClose) +
                             static_cast<int>(hostedOriginal) + static_cast<int>(hostedNativeRestore) +
                             static_cast<int>(hostedTheme) + static_cast<int>(hostedMenu);
    if (hostedChecks > 1 || (hostedMinimizedTheme && !hostedTheme) ||
        (hostedChecks && (!titleHitSample || !applicationCloakEvidence)) ||
        (hostedCommandFrames &&
         ((!hostedCommands && !hostedNativeRestore && !hostedTheme && !hostedMenu) || restoredPixels)) ||
        ((hostedUnanimated || hostedNativeRestore) && !hostedCommandFrames))
        return 2;
    const int viewsChecks = static_cast<int>(viewsCaptionCommands) + static_cast<int>(viewsNativeRestore) +
                            static_cast<int>(viewsFullscreen);
    if (viewsChecks > 1 || (viewsUnanimated && !viewsChecks) ||
        (viewsChecks && (!captionPixels || restoredPixels || hostedChecks)) || (viewsCaptionCommands && observeOnly) ||
        (viewsNativeRestore && !observeOnly))
        return 2;
    if (dialogClassPrefix && (!dialogShortcut || (!captionPixels && !privateShortcut) ||
                              !waitForDialogOwnerPresentation || matchPeerOwner || disableDialogOwnerStyle))
        return 2;
    if (clientReturnShortcut && !clientOverlayShortcut)
        return 2;
    if (clientOverlayShortcut &&
        (!captionPixels || !clientCropOrigin || openDialog || shellShortcut || !topologyChildClass))
        return 2;
    if (matchPeerOwner && (!captionPixels || !dialogShortcut || !waitForDialogOwnerPresentation ||
                           disableDialogOwnerStyle || exerciseDialogTree))
        return 2;
    if (exerciseDialogTree && (!captionPixels || !openDialog || observeOnly))
        return 2;
    if (exercisePopupResize && (!captionPixels || !openDialog || observeOnly || matchPeerOwner))
        return 2;
    if (disableDialogOwnerStyle &&
        (!captionPixels || !dialogShortcut || !waitForDialogOwnerPresentation || observeOnly))
        return 2;
    if (privateShortcut || !folderTree.empty()) {
        if (captionPixels || windowTree || observeOnly || sample.root.empty() || !restorationSnapshots ||
            !waitForDialogOwnerPresentation || !dialogReadyMs)
            return 2;
    } else if (!dialogButton.empty() && (!captionPixels || observeOnly))
        return 2;
    if (dialogShortcut && !privateShortcut && (!captionPixels || (observeOnly && !waitForDialogOwnerPresentation)))
        return 2;
    if (openDialog && (shellShortcut || activeRoot || argc - first != 3)) {
        std::wcerr << L"Dialog commands require one application launched on a private desktop." << std::endl;
        return 2;
    }
    if (!sample.root.empty() && (shellShortcut || argc - first != 3))
        return 2;
    if (shellShortcut && (!captionPixels || newConsole || idleSampleMs || !shortcutImage.is_absolute())) {
        std::wcerr << L"Shortcut capture requires --caption-pixels, an absolute expected window process executable "
                      L"path, and label shortcut target."
                   << std::endl;
        return 2;
    }
    if (argc <= first || (newConsole && activeRoot) ||
        ((clientPixels || restoredPixels || traceTitle) && !captionPixels) || (argc - first) % 3 ||
        (restorationSnapshots && (argc - first != 3 || captionPixels || activeRoot)) ||
        (captionPixels && (argc - first != 3 || activeRoot || lowIntegrity || diagnoseFallback)) ||
        (observeOnly && requirePreShow) || (activeRoot && (argc - first != 3 || lowIntegrity || observeOnly)) ||
        (!capabilityOutput.empty() &&
         (!observeOnly || argc - first != 3 || captionPixels || restorationSnapshots || lowIntegrity))) {
        std::wcerr
            << L"Usage: InstalledWindowProbe controller [--sample-profile new-directory] [--active-root "
               L"[--restart-controller] | --caption-pixels output-directory [--client-pixels | --client-crop x y] "
               L"[--client-overlay-ctrl-key [Shift+]A-Z|0-9 [--client-return-ctrl-key [Shift+]A-Z|0-9]] "
               L"[--restored-pixels] [--application-cloak-evidence [--window-tree]] [--shortcut-child absolute-exe] "
               L"[--title-transitions | --title-transition-input]] [--observe-ms 100..30000] [--new-console] "
               L"[--require-pre-show [--exercise-wpf-group | --exercise-wpf-group-menu | --exercise-wpf-view] | "
               L"--require-layout-paint] [--low-integrity] [--observe-only [--caption-capabilities output-directory "
               L"[--window-tree | --framework-tree | --framework-buttons | --framework-state-pair | --views-caption | "
               L"--views-caption-pair]]] [--restoration-snapshots [--layout-buttons output-directory "
               L"[--exercise-wpf-caption | --exercise-wpf-cycle | --exercise-wpf-native-max | --exercise-quick-zoom | "
               L"--exercise-quick-focus | --exercise-quick-arrows help min fullscreen max close | --exercise-quick-hit "
               L"| --exercise-quick-fullscreen exact-accessible-name [--exercise-quick-hit]]]] [--dialog-text] "
               L"[--open-wizard-about | --open-close-prompt window-class | --exercise-folder-tab window-class "
               L"tree-class tab-button-class | --exercise-folder-frame window-class tree-class tab-button-class | "
               L"--exercise-folder-return window-class tree-class tab-button-class | --post-dialog-ctrl-key "
               L"window-class [Shift+]A-Z|0-9 | --open-dialog-command window-class command-id | "
               L"--open-dialog-accelerator window-class command-id | --open-dialog-button window-class "
               L"exact-button-text | --open-dialog-accessible-button window-class exact-accessible-name | "
               L"--open-dialog-ctrl-key window-class [Shift+]A-Z|0-9] [--wait-dialog-owner-presentation] "
               L"[--dialog-ready-ms 100..10000] [--match-popup-owner-class] [--dialog-window-class-prefix] "
               L"[--dialog-owner-image absolute-exe] [--ownerless-dialog-class exact-dialog-class] "
               L"[--prepare-dialog-first-list-item] [--popup-window-tree] [--disable-dialog-owner-style] "
               L"[--exercise-dialog-tree] [--exercise-popup-resize] [--diagnose-fallback] [--profile-waits] "
               L"[--title-hit-sample [--exercise-hosted-caption-commands | --exercise-hosted-caption-close | "
               L"--exercise-hosted-original-commands | --exercise-hosted-theme-refresh "
               L"[--hosted-theme-while-minimized] | --exercise-hosted-system-menu | --hosted-native-restore-control]] "
               L"[--hosted-command-frames [--hosted-command-unanimated]] [--topology-events child-class] "
               L"[--idle-sample-ms 1000..30000] [--exercise-views-caption-commands | --exercise-views-native-restore | "
               L"--exercise-views-fullscreen] [--views-command-unanimated] label exe arguments [...]\n";
        return 2;
    }
    if (frameworkPair && !shortcutImage.empty())
        return 2;
    if (frameworkTree && (capabilityOutput.empty() || windowTree || !observeOnly || activeRoot || captionPixels))
        return 2;
    if (windowTree && capabilityOutput.empty() && !applicationCloakEvidence)
        return 2;
    const auto capabilityProbe = std::filesystem::absolute(argv[0]).parent_path() /
                                 (viewsCaption ? L"ViewsCaptionProbe.exe" : L"TitleCapabilityProbe.exe");
    const bool quickFull = !quickFullScreen.empty();
    const bool quickArrows = !quickRoute.front().empty();
    const bool quickChecks = quickZoom || quickFocus || quickHit || quickFull || quickArrows;
    if (quickZoom + quickFocus + (quickHit || quickFull) + quickArrows + wpfCaption > 1 ||
        ((quickChecks || (wpfCaption && !wpfGroup)) && layoutOutput.empty()) ||
        (wpfGroup && (!requirePreShow || !layoutOutput.empty() || argc - first != 3 || restorationSnapshots ||
                      captionPixels || lowIntegrity)))
        return 2;
    // UIA bounds and WM_NCHITTEST must use the same physical screen space.
    if (quickHit || wpfCaption)
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!layoutOutput.empty()) {
        if (!restorationSnapshots || !capabilityOutput.empty() || activeRoot || lowIntegrity || observeOnly ||
            captionPixels || windowTree || frameworkTree || argc - first != 3)
            return 2;
        std::error_code ec;
        if (!std::filesystem::is_regular_file(capabilityProbe, ec) ||
            !std::filesystem::create_directories(layoutOutput, ec) ||
            !std::filesystem::create_directory(layoutOutput / "attached", ec) ||
            !std::filesystem::create_directory(layoutOutput / "restored", ec))
            return 3;
    }
    if (!capabilityOutput.empty()) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(capabilityProbe, ec) ||
            !std::filesystem::create_directories(capabilityOutput, ec)) {
            std::wcerr << L"Caption capabilities require TitleCapabilityProbe.exe and a new output directory."
                       << std::endl;
            return 3;
        }
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }
    const std::wstring id =
        L"installed-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    std::wstring name = styler::StartupTestDesktopPrefix + id;
    HDESK original = GetThreadDesktop(GetCurrentThreadId());
    const bool currentDesktop = activeRoot || captionPixels || windowTree;
    const auto isolatedInputDesktop = [original] {
        wchar_t threadName[128]{}, inputName[128]{};
        const auto input = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
        const bool isolated = input &&
                              GetUserObjectInformationW(original, UOI_NAME, threadName, sizeof(threadName), nullptr) &&
                              GetUserObjectInformationW(input, UOI_NAME, inputName, sizeof(inputName), nullptr) &&
                              !wcscmp(threadName, inputName) &&
                              std::wstring_view(threadName).starts_with(L"WindowChanger-StartupTest-Capture-");
        if (input)
            CloseDesktop(input);
        return isolated;
    };
    if (captionPixels || windowTree) {
        if (!isolatedInputDesktop()) {
            std::wcerr << L"Caption pixels and window trees require the active IsolatedDesktopRunner "
                          L"--startup-desktop; no target launched."
                       << std::endl;
            return 3;
        }
    }
    if (captionPixels) {
        if (std::filesystem::exists(captionOutput)) {
            std::wcerr << L"Preserve existing caption evidence." << std::endl;
            return 3;
        }
        if (!std::filesystem::create_directories(captionOutput))
            return 3;
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }
    if (!sample.Prepare(lowIntegrity))
        return 3;
    PSECURITY_DESCRIPTOR descriptor{};
    SECURITY_ATTRIBUTES security{sizeof(security)};
    if (lowIntegrity) {
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"S:(ML;;NW;;;LW)", SDDL_REVISION_1, &descriptor,
                                                                  nullptr))
            return 3;
        security.lpSecurityDescriptor = descriptor;
    }
    HDESK desktop = currentDesktop ? original
                                   : CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL,
                                                    lowIntegrity ? &security : nullptr);
    if (descriptor)
        LocalFree(descriptor);
    if (!desktop || (!currentDesktop && !SetThreadDesktop(desktop))) {
        std::wcerr << L"Cannot enter the private test desktop: " << GetLastError() << std::endl;
        if (desktop && !currentDesktop)
            CloseDesktop(desktop);
        return 3;
    }
    unsigned failures{};
    Process controller;
    HWND owner{};
    const auto metrics = RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
    Process suspendedRoot;
    if (activeRoot) {
        activeJob = IsolatedJob();
        if (!activeJob ||
            !suspendedRoot.Start(argv[first + 1], argv[first + 2], nullptr, activeJob, false, false, 0, &sample)) {
            std::wcerr << L"Cannot create the job-owned suspended root: " << GetLastError() << std::endl;
            if (activeJob)
                CloseHandle(activeJob);
            activeJob = nullptr;
            return 3;
        }
    }
    const auto controllerArgs = activeRoot ? L"--background --verify-startup --scope-pid " +
                                                 std::to_wstring(suspendedRoot.info.dwProcessId) + L" --test-mode " + id
                                           : L"--background --desktop-startup --test-mode " + id;
    const styler::settings::Scope scope{id};
    if (disableDialogOwnerStyle) {
        const auto saved = styler::settings::SaveRules(
            scope, {styler::settings::WindowRule{}, {2, std::wstring(commandWindowClass), false, {}}});
        if (saved != ERROR_SUCCESS) {
            std::wcerr << L"Cannot configure the owner's test window rule: " << saved << std::endl;
            RegDeleteTreeW(HKEY_CURRENT_USER, scope.RegistryPath().c_str());
            return 3;
        }
    }
    const auto startWatcher = [&](Process &process, const std::wstring &args, HWND &primary) {
        bool started = process.Start(argv[1], args, currentDesktop ? nullptr : name.data(), nullptr);
        if (!started) {
            const auto error = GetLastError();
            std::wcerr << L"Cannot start the controller: " << error << std::endl;
        }
        struct OwnerSearch {
            DWORD pid;
            HWND *primary;
        } search{process.info.dwProcessId, &primary};
        for (int i = 0; started && i < 100 && !primary; ++i) {
            Pump(35);
            EnumWindows(
                [](HWND w, LPARAM data) -> BOOL {
                    const auto &search = *reinterpret_cast<OwnerSearch *>(data);
                    DWORD pid{};
                    GetWindowThreadProcessId(w, &pid);
                    if (pid == search.pid && GetPropW(w, L"Macdows.WindowChanger.Primary.v3")) {
                        *search.primary = w;
                        return FALSE;
                    }
                    return TRUE;
                },
                reinterpret_cast<LPARAM>(&search));
        }
        return primary && Send(primary, metrics, 22) == TRUE;
    };
    const bool ready = startWatcher(controller, controllerArgs, owner);
    std::wcout << L"desktop watcher ready=" << ready << std::endl;
    std::wcout << L"observation-ms=" << observationMs << L" active-root=" << activeRoot << L" desktop-caption-pixels="
               << captionPixels << L" root-scope-pid=" << (activeRoot ? suspendedRoot.info.dwProcessId : 0)
               << std::endl;
    failures += !ready;
    if (owner && !ready) {
        EnumWindows(
            [](HWND host, LPARAM controller) -> BOOL {
                if (GetPropW(host, styler::HostParentProperty) == reinterpret_cast<HANDLE>(controller)) {
                    wchar_t text[512]{};
                    GetWindowTextW(host, text, ARRAYSIZE(text));
                    std::wcout << L"host-startup-diagnostic=" << text << std::endl;
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(owner));
    }
    activeController = owner;
    captureWpfTransfer = wpfMenu;
    captureStartupDialogs = requirePreShow && restorationSnapshots;
    if (owner && observeOnly)
        Send(owner, WM_COMMAND, 108);
    if (owner && (ready || diagnoseFallback)) {
        if (!ready)
            std::wcout << L"Fallback diagnostic only; failed startup registration remains a test failure." << std::endl;
        auto observer = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_SHOW, nullptr, Observe, 0, 0,
                                        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        if (!observer) {
            std::wcerr << L"Cannot observe startup: " << GetLastError() << std::endl;
            ++failures;
        }
        const auto topologyHook =
            topologyChildClass ? SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_SHOW, nullptr, ObserveTopology, 0, 0,
                                                 WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS)
                               : nullptr;
        const auto cloakHook =
            topologyChildClass ? SetWinEventHook(EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED, nullptr, ObserveTopology,
                                                 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS)
                               : nullptr;
        const bool topologyReady = !topologyChildClass || (topologyHook && cloakHook);
        if (!topologyReady) {
            std::wcerr << L"Cannot observe window topology." << std::endl;
            ++failures;
        }
        for (int i = first; observer && topologyReady && i < argc; i += 3) {
            topologyCount = 0;
            topologyOverflow = false;
            if (topologyChildClass)
                WriteTopologyClockAnchor(L"before-launch");
            const auto attempts = Send(owner, metrics, 11);
            const auto hidden = Send(owner, metrics, 23);
            const auto hiddenAccepted = Send(owner, metrics, 24);
            if (!activeRoot)
                activeJob = IsolatedJob();
            if (!activeJob) {
                std::wcerr << L"Cannot isolate the launched process tree: " << GetLastError() << std::endl;
                ++failures;
                break;
            }
            results.clear();
            live.clear();
            OriginApplicationPresentation presentation;
            auto pixelCheck = [&](bool ok, const char *message) {
                failures += !ok;
                std::wcout << (ok ? L"PASS " : L"FAIL ") << message << std::endl;
                return ok;
            };
            styler::testing::ShortcutCapture shortcut;
            shortcutProcess = shellShortcut ? shortcut.VerifiedProcess() : nullptr;
            auto pumpPixels = [&]() {
                if (shellShortcut)
                    shortcut.Refresh();
                MSG message{};
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }
            };
            const bool captureReady = !captionPixels || presentation.Begin(pixelCheck, pumpPixels);
            if (!captureReady) {
                ++failures;
                break;
            }
            launched = GetTickCount64();
            Process app;
            bool appStarted{};
            if (activeRoot) {
                std::swap(app.info, suspendedRoot.info);
                appStarted = ResumeThread(app.info.hThread) != DWORD(-1);
            } else if (shellShortcut)
                appStarted = true;
            else
                appStarted =
                    app.Start(argv[i + 1], argv[i + 2], currentDesktop ? nullptr : name.data(), activeJob, lowIntegrity,
                              !captionPixels || openDialog, newConsole ? CREATE_NEW_CONSOLE : 0, &sample);
            if (!appStarted) {
                std::wcerr << argv[i] << L": launch error " << GetLastError() << std::endl;
                ++failures;
            } else {
                auto captureScope = CurrentScope();
                DialogProcess dialogProcess;
                DWORD dialogOwnerPid = app.info.dwProcessId;
                if (openDialog) {
                    const auto deadline = GetTickCount64() + observationMs;
                    do {
                        Pump(25);
                        const auto root = std::find_if(results.begin(), results.end(), [&](const auto &result) {
                            DWORD pid{};
                            // Some toolkits append a per-process value to the root's class name.
                            // On an inactive desktop there may be no foreground window.
                            // A private shortcut requires a managed root in the launched process.
                            const bool matchesClass =
                                dialogClassPrefix
                                    ? result.cls.starts_with(commandWindowClass) &&
                                          (privateShortcut ? !currentDesktop && result.pid == app.info.dwProcessId &&
                                                                 OwnedByActiveController(result.window)
                                                           : result.window == GetForegroundWindow()) &&
                                          GetAncestor(result.window, GA_ROOT) == result.window &&
                                          !GetWindow(result.window, GW_OWNER)
                                    : result.cls == commandWindowClass;
                            if (!matchesClass || !GetWindowThreadProcessId(result.window, &pid) || pid != result.pid ||
                                !captureScope.Owns(pid) || !IsWindowVisible(result.window))
                                return false;
                            // A bootstrapper may create the actual form in a separate job process.
                            // This trigger is restricted to disposable low-integrity probes.
                            if (systemDialogRequest)
                                return !GetWindow(result.window, GW_OWNER) && result.eligible &&
                                       OwnedByActiveController(result.window);
                            if (dialogOwnerImage.empty())
                                return pid == app.info.dwProcessId;
                            return !GetWindow(result.window, GW_OWNER) && result.window == GetForegroundWindow() &&
                                   dialogProcess.MatchImage(pid, dialogOwnerImage);
                        });
                        if (root != results.end()) {
                            DWORD cloak{};
                            if (!waitForDialogOwnerPresentation ||
                                (SUCCEEDED(DwmGetWindowAttribute(root->window, DWMWA_CLOAKED, &cloak, sizeof(cloak))) &&
                                 !cloak)) {
                                captureScope.popupOwner = root->window;
                                dialogOwnerPid = root->pid;
                            }
                        }
                    } while (!captureScope.popupOwner && GetTickCount64() < deadline &&
                             (!dialogOwnerImage.empty() || WaitForSingleObject(app.info.hProcess, 0) == WAIT_TIMEOUT));
                    std::wcout << L"  dialog-owner-selection; launcherPid=" << app.info.dwProcessId << L" hwnd="
                               << captureScope.popupOwner << L" pid=" << dialogOwnerPid << L" expectedImageMatched="
                               << bool(captureScope.popupOwner && dialogProcess.handle) << std::endl;
                }
                if (dialogReadyMs && captureScope.popupOwner)
                    Pump(dialogReadyMs);
                if (matchPeerOwner)
                    captureScope.peerOwnerClass = commandWindowClass.data();
                if (ownerlessDialog)
                    captureScope.ownerlessDialogClass = ownerlessDialogClass.data();
                captureScope.popupPid = dialogOwnerPid;
                const bool dialogPrepared =
                    !selectDialogListItem || (captureScope.popupOwner && isolatedInputDesktop() &&
                                              SelectFirstDialogListItem(captureScope.popupOwner, dialogOwnerPid));
                if (selectDialogListItem)
                    pixelCheck(dialogPrepared, "select the first item in the owner's unique native list");
                POINT originalPointer{};
                std::optional<POINT> buttonPoint;
                if (accessibleDialogButton && captureScope.popupOwner && isolatedInputDesktop() &&
                    GetCursorPos(&originalPointer)) {
                    const auto target = AccessibleButtonPoint(captureScope.popupOwner, dialogOwnerPid, dialogButton);
                    if (target && isolatedInputDesktop() && SetCursorPos(target->x, target->y))
                        buttonPoint = target;
                    std::wcout << L"  dialog-accessible-button-ready=" << bool(buttonPoint) << std::endl;
                }
                bool popupRequested{};
                const auto requestPopup = [&] {
                    bool enumerated{};
                    if (captureScope.popupOwner &&
                        styler::testing::OwnedVisibleWindows(captureScope, &enumerated).empty() && enumerated) {
                        if (systemDialogRequest) {
                            DWORD pid{};
                            const auto form = captureScope.popupOwner;
                            popupRequested = GetWindowThreadProcessId(form, &pid) && pid == dialogOwnerPid &&
                                             captureScope.Owns(pid) && IsWindowVisible(form) && IsWindowEnabled(form) &&
                                             !GetWindow(form, GW_OWNER) && OwnedByActiveController(form) &&
                                             (wizardAbout ? !currentDesktop && OpenWizardAbout(form, pid)
                                                          : PostMessageW(form, WM_SYSCOMMAND, SC_CLOSE, 0));
                            std::wcout << (wizardAbout ? L"  wizard-about-requested=" : L"  close-prompt-requested=")
                                       << popupRequested << std::endl;
                        } else if (!folderTree.empty()) {
                            popupRequested = !currentDesktop &&
                                             ExerciseFolderTab(captureScope.popupOwner, dialogOwnerPid, folderTree,
                                                               dialogButton, varyFolderControls, returnFolderFrame);
                            std::wcout << L"  folder-tab-returned=" << popupRequested << std::endl;
                        } else if (privateShortcut) {
                            popupRequested =
                                !currentDesktop && PostPrivateShortcut(captureScope.popupOwner, dialogOwnerPid,
                                                                       dialogShortcut, dialogShift);
                            std::wcout << L"  private-dialog-ctrl-key-posted=" << popupRequested << std::endl;
                        } else if (dialogCommand) {
                            popupRequested =
                                PostMessageW(captureScope.popupOwner, WM_COMMAND,
                                             MAKEWPARAM(dialogCommand, dialogAccelerator ? 1 : 0), 0) != FALSE;
                            std::wcout << L"  dialog-command; id=" << dialogCommand << L" accelerator="
                                       << dialogAccelerator << L" posted=" << popupRequested << std::endl;
                        } else if (dialogShortcut) {
                            const auto foreground = GetForegroundWindow();
                            popupRequested =
                                isolatedInputDesktop() && SendTestShortcut(captureScope.popupOwner, dialogOwnerPid,
                                                                           dialogShortcut, true, dialogShift);
                            std::wcout << L"  dialog-ctrl-key-trigger; foreground=" << foreground << L" sent="
                                       << popupRequested << std::endl;
                        } else if (accessibleDialogButton) {
                            LARGE_INTEGER dispatched{};
                            QueryPerformanceCounter(&dispatched);
                            popupRequested = buttonPoint && isolatedInputDesktop() &&
                                             SendDialogClick(captureScope.popupOwner, dialogOwnerPid, *buttonPoint);
                            std::wcout << L"  dialog-accessible-button-trigger; owner=" << captureScope.popupOwner
                                       << L" sent=" << popupRequested << std::endl;
                            if (ownerlessDialog && popupRequested)
                                std::wcout << L"  ownerless-dialog-trigger; trigger=" << captureScope.popupOwner
                                           << L" pid=" << dialogOwnerPid << L" qpc=" << dispatched.QuadPart
                                           << std::endl;
                        } else {
                            struct ButtonMatch {
                                std::wstring_view text;
                                DWORD pid;
                                HWND button{};
                                unsigned count{};
                            } match{dialogButton, dialogOwnerPid};
                            EnumChildWindows(
                                captureScope.popupOwner,
                                [](HWND child, LPARAM data) -> BOOL {
                                    auto &match = *reinterpret_cast<ButtonMatch *>(data);
                                    DWORD pid{};
                                    wchar_t cls[16]{}, label[256]{};
                                    if (!GetWindowThreadProcessId(child, &pid) || pid != match.pid ||
                                        !IsWindowVisible(child) || !IsWindowEnabled(child) ||
                                        !GetClassNameW(child, cls, ARRAYSIZE(cls)) || wcscmp(cls, L"Button"))
                                        return TRUE;
                                    DWORD_PTR length{};
                                    if (SendMessageTimeoutW(child, WM_GETTEXT, ARRAYSIZE(label),
                                                            reinterpret_cast<LPARAM>(label),
                                                            SMTO_ABORTIFHUNG | SMTO_BLOCK, 200, &length) &&
                                        length == match.text.size() && match.text == label) {
                                        match.button = child;
                                        ++match.count;
                                    }
                                    return TRUE;
                                },
                                reinterpret_cast<LPARAM>(&match));
                            DWORD buttonPid{};
                            if (match.count == 1 && IsChild(captureScope.popupOwner, match.button) &&
                                GetWindowThreadProcessId(match.button, &buttonPid) && buttonPid == match.pid)
                                popupRequested = PostMessageW(match.button, BM_CLICK, 0, 0) != FALSE;
                            std::wcout << L"  dialog-button-trigger; matches=" << match.count << L" hwnd="
                                       << match.button << L" posted=" << popupRequested << std::endl;
                        }
                    }
                    if (!popupRequested)
                        std::wcerr << L"  Dialog command requires a live owner and no already-visible owned dialogue."
                                   << std::endl;
                    return popupRequested;
                };

                if (captionPixels) {
                    const bool ownerReferenceReady = waitForDialogOwnerPresentation && captureScope.popupOwner &&
                                                     presentation.PrepareVisiblePopupOwner(pixelCheck, pumpPixels);
                    const auto start = [&] {
                        if (openDialog)
                            return dialogPrepared && (!waitForDialogOwnerPresentation || ownerReferenceReady) &&
                                   requestPopup();
                        if (!shellShortcut)
                            return ResumeThread(app.info.hThread) != DWORD(-1);
                        if (!shortcut.Start(argv[i + 1], argv[i + 2], shortcutImage.c_str()))
                            return false;
                        shortcut.Refresh();
                        return true;
                    };
                    presentation.Observe(captureScope, start, captionOutput, pixelCheck, pumpPixels, observationMs,
                                         clientPixels, traceTitle, traceChildInput, clientCropOrigin,
                                         applicationCloakEvidence);
                    POINT pointerAfter{};
                    if (buttonPoint && isolatedInputDesktop() && GetCursorPos(&pointerAfter) &&
                        pointerAfter.x == buttonPoint->x && pointerAfter.y == buttonPoint->y)
                        SetCursorPos(originalPointer.x, originalPointer.y);
                    HWND directOwner = ownerlessDialog ? nullptr : captureScope.popupOwner;
                    if (matchPeerOwner) {
                        bool enumerated{};
                        const auto popups = styler::testing::OwnedVisibleWindows(captureScope, &enumerated);
                        directOwner = enumerated && popups.size() == 1 ? GetWindow(popups.front(), GW_OWNER) : nullptr;
                    }
                    std::ofstream route{captionOutput / L"startup-route.json"};
                    route << std::boolalpha
                          << "{\"desktopStartupPolicy\":true,\"pidScopedStartupPolicy\":false,\"negativeControl\":"
                          << observeOnly << ",\"captureTarget\":\""
                          << (ownerlessDialog ? "ownerless-dialog"
                              : openDialog    ? "owned-popup"
                                              : "application-startup")
                          << "\""
                          << ",\"popupOwnerHwnd\":" << reinterpret_cast<UINT_PTR>(directOwner)
                          << ",\"popupTriggerHwnd\":" << reinterpret_cast<UINT_PTR>(captureScope.popupOwner)
                          << ",\"sameProcessPopupOwnerClassMatch\":" << matchPeerOwner
                          << ",\"popupOwnerStyleExcluded\":" << disableDialogOwnerStyle
                          << ",\"waitedForPopupOwnerUncloak\":" << waitForDialogOwnerPresentation
                          << ",\"stablePopupOwnerReference\":" << ownerReferenceReady
                          << ",\"applicationCloakEvidence\":" << applicationCloakEvidence
                          << ",\"shellShortcut\":" << shellShortcut
                          << ",\"shortcutWindowProcessVerified\":" << (shellShortcut && *shortcut.VerifiedProcess())
                          << ",\"captionPixelsVerified\":" << presentation.verified
                          << ",\"firstOwnedCaptionVerified\":" << presentation.firstOwnedCaptionVerified
                          << ",\"clientContentVerified\":false,\"applicationStartupAccepted\":false,"
                             "\"startupPixelAccepted\":false}"
                          << std::endl;
                } else if (!openDialog || requestPopup()) {
                    Pump(observationMs);
                }
                if (!folderTree.empty()) {
                    failures += !popupRequested;
                } else if (openDialog) {
                    const bool observed = popupRequested && !styler::testing::OwnedVisibleWindows(captureScope).empty();
                    std::wcout << (ownerlessDialog ? L"  requested-ownerless-dialog-observed="
                                                   : L"  requested-owned-dialog-observed=")
                               << observed << std::endl;
                    failures += !observed;
                    if (exerciseDialogTree) {
                        bool enumerated{};
                        const auto popups = styler::testing::OwnedVisibleWindows(captureScope, &enumerated);
                        const auto exercised = observed && enumerated && popups.size() == 1 &&
                                               GetWindow(popups.front(), GW_OWNER) == captureScope.popupOwner &&
                                               OwnedByActiveController(popups.front()) && isolatedInputDesktop() &&
                                               ExerciseDialogTree(popups.front(), dialogOwnerPid);
                        pixelCheck(exercised,
                                   "switch owned dialog pages, keep the caption lease, and restore the selected page");
                    }
                    if (observed && popupWindowTree)
                        failures +=
                            !WriteCaptionCapabilities(capabilityProbe, captionOutput, nullptr, true, captureScope);
                    if (exercisePopupResize) {
                        bool enumerated{};
                        const auto popups = styler::testing::OwnedVisibleWindows(captureScope, &enumerated);
                        if (pixelCheck(observed && enumerated && popups.size() == 1 &&
                                           GetWindow(popups.front(), GW_OWNER) == captureScope.popupOwner &&
                                           OwnedByActiveController(popups.front()) && isolatedInputDesktop(),
                                       "identify one direct popup owned by this isolated test job"))
                            ExercisePopupResize(presentation, captureScope, popups.front(), captionOutput,
                                                capabilityProbe, popupWindowTree, pixelCheck, pumpPixels);
                    }
                }

                if (clientOverlayShortcut) {
                    bool enumerated{};
                    const auto roots = styler::testing::OwnedVisibleWindows(captureScope, &enumerated);
                    DWORD pid{};
                    const auto window = roots.size() == 1 ? roots.front() : nullptr;
                    if (pixelCheck(enumerated && window && isolatedInputDesktop() &&
                                       GetWindowThreadProcessId(window, &pid) && captureScope.Owns(pid) &&
                                       OwnedByActiveController(window),
                                   "identify one owned root for the client shortcut test")) {
                        pixelCheck(
                            WriteCaptionCapabilities(capabilityProbe, captionOutput, nullptr, true, captureScope),
                            "retain the client tree before opening the overlay");
                        const auto reportTitle = [&](const wchar_t *phase) {
                            if (!traceTitle)
                                return;
                            std::wcout << L"  client-shortcut-title; phase=" << phase << L" hwnd=" << window;
                            const wchar_t *labels[]{L"stage",          L"left",           L"flags",
                                                    L"attempts",       L"result",         L"reserveStage",
                                                    L"blockedClientX", L"blockedClientY", L"blockedHit"};
                            for (LPARAM slot = 0; slot < static_cast<LPARAM>(std::size(labels)); ++slot) {
                                const auto value = ReadMessage(
                                    window, styler::DiagnosticMessage(),
                                    static_cast<WPARAM>(styler::Metric::ApplicationCaptionProbeStage), slot);
                                std::wcout << L' ' << labels[slot] << L'=';
                                if (value.received)
                                    std::wcout << value.value;
                                else
                                    std::wcout << L"unknown";
                            }
                            std::wcout << std::endl;
                        };
                        reportTitle(L"before-shortcuts");
                        const auto observeOverlay = [&](const wchar_t *phase, WORD key, bool control, bool shift) {
                            const auto directory = captionOutput / phase;
                            std::error_code error;
                            std::filesystem::create_directories(directory, error);
                            if (!pixelCheck(!error, "create the client overlay capture directory"))
                                return false;
                            bool submitted{};
                            presentation.Observe(
                                captureScope,
                                [&] {
                                    LARGE_INTEGER sent{};
                                    QueryPerformanceCounter(&sent);
                                    submitted = isolatedInputDesktop() && OwnedByActiveController(window) &&
                                                SendTestShortcut(window, pid, key, control, shift);
                                    std::wcout << L"  client-overlay-shortcut; phase=" << phase << L" hwnd=" << window
                                               << L" pid=" << pid << L" qpc=" << sent.QuadPart << L" sent=" << submitted
                                               << std::endl;
                                    return submitted;
                                },
                                directory, pixelCheck, pumpPixels, 1700, true, traceTitle, traceChildInput,
                                clientCropOrigin);
                            const auto after = styler::testing::OwnedVisibleWindows(captureScope, &enumerated);
                            pixelCheck(enumerated && after == roots,
                                       "retain the same native root after the client shortcut");
                            pixelCheck(
                                WriteCaptionCapabilities(capabilityProbe, directory, nullptr, true, captureScope),
                                "retain the client tree after the shortcut");
                            if (submitted && enumerated && after == roots)
                                reportTitle(phase);
                            return submitted && enumerated && after == roots;
                        };
                        if (observeOverlay(L"client-overlay-open", clientOverlayShortcut, true, clientOverlayShift))
                            observeOverlay(L"client-overlay-closed",
                                           clientReturnShortcut ? clientReturnShortcut : VK_ESCAPE,
                                           clientReturnShortcut != 0, clientReturnShift);
                    }
                }
                if (applicationCloakEvidence && windowTree)
                    failures += !WriteCaptionCapabilities(capabilityProbe, captionOutput, nullptr, true, captureScope);
                if (topologyChildClass)
                    WriteTopology(L"after-capture");
                if (captionPixels && !observeOnly)
                    RecordVisibleRootsForRestoration();
                if (frameworkPair)
                    failures += !CompareFrameworkStates(capabilityProbe, capabilityOutput, name.data(), CurrentScope(),
                                                        viewsCaption);
                else if (!capabilityOutput.empty())
                    failures += !WriteCaptionCapabilities(capabilityProbe, capabilityOutput,
                                                          currentDesktop ? nullptr : name.data(), windowTree,
                                                          CurrentScope(), frameworkTree, frameworkButtons);
                struct HiddenScan {
                    unsigned visited{}, reported{};
                    ULONGLONG end = GetTickCount64() + 2000;
                } hiddenScan;
                EnumWindows(
                    [](HWND window, LPARAM parameter) -> BOOL {
                        auto &scan = *reinterpret_cast<HiddenScan *>(parameter);
                        if (++scan.visited > 512 || scan.reported == 16 || GetTickCount64() >= scan.end)
                            return FALSE;
                        if (live.contains(window))
                            return TRUE;
                        DWORD pid{};
                        GetWindowThreadProcessId(window, &pid);
                        if (!CurrentScope().Owns(pid) ||
                            (!GetPropW(window, styler::OwnerProperty) && !GetWindowTextLengthW(window)))
                            return TRUE;
                        ++scan.reported;
                        wchar_t cls[128]{};
                        GetClassNameW(window, cls, ARRAYSIZE(cls));
                        DWORD cloak{};
                        const auto hr = DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak, sizeof(cloak));
                        DWORD_PTR preparation{};
                        if (GetPropW(window, styler::OwnerProperty))
                            SendMessageTimeoutW(window, styler::DiagnosticMessage(),
                                                static_cast<WPARAM>(styler::Metric::PreparationState), 0,
                                                SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &preparation);
                        std::wcout << L"  unobserved-job-window; class=" << cls << L" pid=" << pid << L" visible="
                                   << !!IsWindowVisible(window) << L" owned="
                                   << !!GetPropW(window, styler::OwnerProperty) << L" cloakHr=" << hr << L" cloak="
                                   << cloak << L" preparation=" << preparation;
                        const auto child = GetWindow(window, GW_CHILD);
                        wchar_t childClass[128]{};
                        if (child)
                            GetClassNameW(child, childClass, ARRAYSIZE(childClass));
                        std::wcout << L" style=" << DWORD(GetWindowLongW(window, GWL_STYLE)) << L" exStyle="
                                   << DWORD(GetWindowLongW(window, GWL_EXSTYLE)) << L" firstChild=" << childClass
                                   << L" multipleChildren=" << !!(child && GetWindow(child, GW_HWNDNEXT)) << std::endl;
                        return TRUE;
                    },
                    reinterpret_cast<LPARAM>(&hiddenScan));
                const auto observedProcess =
                    shellShortcut
                        ? *shortcut.VerifiedProcess()
                        : (captureScope.popupOwner && dialogProcess.handle ? dialogProcess.handle : app.info.hProcess);
                if (shellShortcut && !observedProcess) {
                    ++failures;
                    std::wcerr << L"  shortcut process provenance unverified" << std::endl;
                }
                DWORD exitCode{};
                if (observedProcess)
                    GetExitCodeProcess(observedProcess, &exitCode);
                std::wcout << argv[i] << L": exitCode=" << exitCode << L" windows=" << results.size()
                           << L" fallbackAttempts=" << (Send(owner, metrics, 11) - attempts) << L" hiddenFallback="
                           << (Send(owner, metrics, 23) - hidden) << L" hiddenAccepted="
                           << (Send(owner, metrics, 24) - hiddenAccepted) << std::endl;
                // Keep external presentation evidence separate from the in-place lease.
                auto reportOuter = [&](const wchar_t *phase) {
                    HWND frame{};
                    unsigned total{}, visible{}, matched{};
                    while ((frame = FindWindowExW(nullptr, frame, L"Macdows.WindowStyler.OuterTitle.v1", nullptr))) {
                        DWORD process{};
                        GetWindowThreadProcessId(frame, &process);
                        if (process != controller.info.dwProcessId) continue;
                        ++total;
                        if (!IsWindowVisible(frame)) continue;
                        ++visible;
                        wchar_t text[512]{};
                        if (!GetWindowTextW(frame, text, ARRAYSIZE(text))) continue;
                        HWND target{};
                        while ((target = FindWindowExW(nullptr, target, nullptr, text))) {
                            DWORD id{};
                            GetWindowThreadProcessId(target, &id);
                            if (id != process && IsWindowVisible(target)) {
                                std::wcout << L"  outer-target pid=" << id << L" hwnd=" << target << std::endl;
                                ++matched;
                            }
                        }
                    }
                    std::wcout << L"  outer-frame phase=" << phase << L" total=" << total
                               << L" visible=" << visible << L" titleMatches=" << matched << std::endl;
                };
                if (diagnoseFallback) reportOuter(L"managed");
                size_t eligible{}, aliveOwned{};
                std::set<DWORD> reportedProcesses;
                HWND quickTarget{};
                DWORD quickPid{};
                QuickHitTrace quickTrace;
                WpfCaptionCheck wpf;
                HWND hostedCommandWindow{}, viewsCommandWindow{};
                bool viewsCommandPassed{};
                DWORD hostedCommandPid{};
                std::map<std::pair<DWORD, HWND>, ModuleOrigin> moduleOrigins;
                for (auto &r : results) {
                    if (r.window) {
                        r.owned = OwnedByActiveController(r.window);
                        r.adapter = reinterpret_cast<ULONG_PTR>(GetPropW(r.window, styler::AdapterProperty));
                    }
                    styler::InstalledWindowProof proof{};
                    DWORD currentPid{};
                    proof.alive = r.window && GetWindowThreadProcessId(r.window, &currentPid) && currentPid == r.pid;
                    proof.owned = proof.alive && r.owned;
                    proof.adapter = static_cast<styler::Adapter>(r.adapter);
                    if (proof.owned) {
                        const auto query = ReadMessage(r.window, styler::QueryMessage());
                        if (profileWaits && !query.received)
                            WriteStartupWaitChain(r.window, r.pid);
                        proof.acknowledged = query.received && query.value == styler::Acknowledged;
                        MessageValue paints, top, bottom, restored, preparation;
                        if (proof.acknowledged) {
                            paints = ReadMessage(r.window, styler::DiagnosticMessage(),
                                                 static_cast<WPARAM>(styler::Metric::CaptionPaints));
                            if (styler::FrameworkAdapter(proof.adapter))
                                proof.inlineKind = ReadMessage(r.window, styler::DiagnosticMessage(),
                                                               static_cast<WPARAM>(styler::Metric::InlineKind))
                                                       .value;
                            ReadLayoutMetrics(r.window, proof);
                            top = ReadMessage(r.window, styler::DiagnosticMessage(),
                                              static_cast<WPARAM>(styler::Metric::CaptionTop));
                            bottom = ReadMessage(r.window, styler::DiagnosticMessage(),
                                                 static_cast<WPARAM>(styler::Metric::CaptionBottom));
                            restored = ReadMessage(r.window, styler::DiagnosticMessage(),
                                                   static_cast<WPARAM>(styler::Metric::NativeFrameRestoreError));
                            preparation = ReadMessage(r.window, styler::DiagnosticMessage(),
                                                      static_cast<WPARAM>(styler::Metric::PreparationState));
                        }
                        proof.metricsKnown = paints.received && top.received && bottom.received && restored.received &&
                                             preparation.received;
                        proof.captionPaints = paints.value;
                        proof.captionTop = static_cast<LONG>(top.value);
                        proof.captionBottom = static_cast<LONG>(bottom.value);
                        proof.nativeFrameRestoreError = static_cast<DWORD>(restored.value);
                        proof.preparationState = preparation.value;
                        proof.originalTitlePlacement =
                            reinterpret_cast<UINT_PTR>(GetPropW(r.window, styler::chrome::OriginalTitleProperty));
                        DWORD cloak{};
                        const auto cloakHr = DwmGetWindowAttribute(r.window, DWMWA_CLOAKED, &cloak, sizeof(cloak));
                        proof.presentable =
                            IsWindowVisible(r.window) && !IsIconic(r.window) && SUCCEEDED(cloakHr) && !cloak;
                        const auto host = static_cast<HWND>(GetPropW(r.window, styler::OwnerProperty));
                        // Job membership uses the window's reported PID. The
                        // injected module lives in the thread's renderer process.
                        DWORD rendererPid{};
                        styler::WindowThreadProcessId(r.window, &rendererPid);
                        const auto key = std::make_pair(rendererPid, host);
                        auto [origin, inserted] = moduleOrigins.try_emplace(key);
                        if (inserted) {
                            if (rendererPid)
                                origin->second = LoadedStyleOrigin(rendererPid, host);
                            else
                                origin->second.error = ERROR_INVALID_WINDOW_HANDLE;
                            std::wcout << L"  implementation-origin; pid=" << rendererPid << L" verified="
                                       << origin->second.verified << L" error=" << origin->second.error << L" actual=\""
                                       << origin->second.actual << L"\" expected=\"" << origin->second.expected << L"\""
                                       << std::endl;
                        }
                        proof.moduleOriginVerified = origin->second.verified;
                        proof.hostedStartupPixelsVerified = applicationCloakEvidence &&
                                                            r.adapter == styler::HostedWinUIAdapter &&
                                                            presentation.MatchesHostedStartup(r.window, r.pid);
                        std::wcout << L"  presentation-diagnostic; pid=" << r.pid << L" visible="
                                   << !!IsWindowVisible(r.window) << L" iconic=" << !!IsIconic(r.window) << L" cloakHr="
                                   << cloakHr << L" cloak=" << cloak << L" queryResponded=" << query.received
                                   << L" queryError=" << query.error << L" queryReply=" << query.value << L" queryMs="
                                   << query.elapsedMs << L" metricsKnown=" << proof.metricsKnown
                                   << L" preparationKnown=" << preparation.received << L" preparation="
                                   << preparation.value << L" frameRestoreKnown=" << restored.received
                                   << L" frameRestoreError=" << proof.nativeFrameRestoreError << L" captionRangeKnown="
                                   << (top.received && bottom.received) << L" captionTop=" << proof.captionTop
                                   << L" captionBottom=" << proof.captionBottom << std::endl;
                    }
                    if (r.eligible && proof.alive) {
                        const auto source = reinterpret_cast<UINT_PTR>(
                            RemovePropW(r.window, styler::startup_bridge::SourceTraceProperty));
                        if (source)
                            std::wcout << L"  startup-owner-source; pid=" << r.pid << L" hwnd=" << r.window
                                       << L" source=" << HIWORD(source) << L" code=" << LOWORD(source) << std::endl;
                    }
                    if (topologyChildClass && r.eligible && proof.acknowledged) {
                        auto readTiming = [&](LPARAM slot) {
                            const auto low = ReadMessage(r.window, styler::DiagnosticMessage(),
                                                         static_cast<WPARAM>(styler::Metric::StartupCloak), slot);
                            const auto high = ReadMessage(r.window, styler::DiagnosticMessage(),
                                                          static_cast<WPARAM>(styler::Metric::StartupCloak), slot + 1);
                            return low.received && high.received
                                       ? (static_cast<ULONGLONG>(static_cast<DWORD>(high.value)) << 32) |
                                             static_cast<DWORD>(low.value)
                                       : 0ull;
                        };
                        const auto began = readTiming(4);
                        if (began) {
                            const auto paints = ReadMessage(r.window, styler::DiagnosticMessage(),
                                                            static_cast<WPARAM>(styler::Metric::StartupCloak), 3);
                            std::wcout << L"  startup-release-clock; pid=" << r.pid << L" hwnd=" << r.window
                                       << L" acquiredQpc=" << readTiming(10) << L" beginQpc=" << began
                                       << L" rootEndQpc=" << readTiming(6) << L" surfaceEndQpc=" << readTiming(8)
                                       << L" paintsBeforeRelease=" << paints.value << std::endl;
                            const auto inheritedOwner =
                                ReadMessage(r.window, styler::DiagnosticMessage(),
                                            static_cast<WPARAM>(styler::Metric::StartupCloak), 12);
                            if (inheritedOwner.received && inheritedOwner.value)
                                std::wcout << L"  startup-inherited-cloak; pid=" << r.pid << L" hwnd=" << r.window
                                           << L" owner=" << reinterpret_cast<HWND>(inheritedOwner.value) << std::endl;
                        }
                    }
                    if (titleHitSample && r.eligible && proof.alive) {
                        const auto route = reinterpret_cast<ULONG_PTR>(
                            GetPropW(r.window, L"Macdows.WindowStyler.StartupAdapterTrace.v1"));
                        if (route)
                            std::wcout << L"  adapter-startup-trace; pid=" << r.pid << L" hwnd=" << r.window
                                       << L" phase=" << HIWORD(route) << L" result=" << LOWORD(route) << std::endl;
                        if (proof.acknowledged) {
                            const auto stage =
                                ReadMessage(r.window, styler::DiagnosticMessage(),
                                            static_cast<WPARAM>(styler::Metric::ApplicationCaptionProbeStage));
                            const auto startupStage =
                                ReadMessage(r.window, styler::DiagnosticMessage(),
                                            static_cast<WPARAM>(styler::Metric::StartupApplicationCaptionProbeStage));
                            std::wcout << L"  injected-title-stage=" << stage.value << L" first-presentation-stage="
                                       << startupStage.value << std::endl;
                            const auto cloak = [&](LPARAM index) {
                                return ReadMessage(r.window, styler::DiagnosticMessage(),
                                                   static_cast<WPARAM>(styler::Metric::StartupCloak), index);
                            };
                            const auto cloakQuery = cloak(0), flags = cloak(1), cloakRequest = cloak(2),
                                       guardedPaints = cloak(3);
                            if (cloakQuery.received && flags.received && cloakRequest.received &&
                                guardedPaints.received)
                                std::wcout << L"  startup-cloak; query=" << static_cast<HRESULT>(cloakQuery.value)
                                           << L" flags=" << flags.value << L" request="
                                           << static_cast<HRESULT>(cloakRequest.value) << L" paints-before-reveal="
                                           << guardedPaints.value << std::endl;
                            if (startupStage.value == 21 || startupStage.value == 27 || startupStage.value == 48) {
                                std::wcout << L"  first-presentation-geometry";
                                LPARAM index = 1;
                                const auto labels =
                                    startupStage.value == 48
                                        ? std::array{L"outer", L"client", L"band", L"slot", L"rejected-hit"}
                                        : std::array{L"outer", L"composed", L"minimize", L"maximize", L"close"};
                                for (const auto label : labels) {
                                    std::wcout << L' ' << label << L'=';
                                    for (unsigned edge = 0; edge < 4; ++edge) {
                                        const auto coordinate = ReadMessage(
                                            r.window, styler::DiagnosticMessage(),
                                            static_cast<WPARAM>(styler::Metric::StartupApplicationCaptionProbeStage),
                                            index++);
                                        if (edge)
                                            std::wcout << L',';
                                        if (coordinate.received)
                                            std::wcout << static_cast<LONG>(coordinate.value);
                                        else
                                            std::wcout << L'?';
                                    }
                                }
                                std::wcout << std::endl;
                            }
                        }
                        WriteTitleHitSample(r.window, r.pid);
                        if (static_cast<UINT_PTR>(proof.adapter) == styler::HostedWinUIAdapter) {
                            WriteHostedHoverSample(r.window, isolatedInputDesktop);
                            if (hostedChecks) {
                                hostedCommandWindow = r.window;
                                const auto check = hostedOriginal         ? HostedCommandCheck::Original
                                                   : hostedClose          ? HostedCommandCheck::Close
                                                   : hostedMinimizedTheme ? HostedCommandCheck::MinimizedTheme
                                                   : hostedTheme          ? HostedCommandCheck::Theme
                                                   : hostedMenu           ? HostedCommandCheck::Menu
                                                                          : HostedCommandCheck::Cycle;
                                hostedCommandPid = r.pid;
                                bool exercised = hostedNativeRestore;
                                const auto exercise = [&] {
                                    exercised =
                                        ExerciseHostedCaptionCommands(r.window, r.pid, check, isolatedInputDesktop);
                                };
                                if (hostedCommandFrames) {
                                    if (hostedUnanimated) {
                                        const BOOL disable = TRUE;
                                        const auto hr =
                                            isolatedInputDesktop() && captureScope.Owns(r.pid)
                                                ? DwmSetWindowAttribute(r.window, DWMWA_TRANSITIONS_FORCEDISABLED,
                                                                        &disable, sizeof(disable))
                                                : E_ACCESSDENIED;
                                        std::wcout << L"  hosted-command-dwm-transitions-disabled; hr=0x" << std::hex
                                                   << static_cast<DWORD>(hr) << std::dec << std::endl;
                                        failures += FAILED(hr);
                                    }
                                    if (!hostedNativeRestore)
                                        failures +=
                                            !CaptureHostedAction(presentation, r.window, r.pid,
                                                                 captionOutput / L"hosted-command-frames", exercise);
                                } else {
                                    exercise();
                                }
                                failures += !exercised;
                            }
                        }
                    }
                    const bool readyViews = (viewsCaptionCommands || viewsFullscreen) && proof.RendererReady() &&
                                            static_cast<UINT_PTR>(proof.adapter) == 265;
                    const bool readyNativeViews = observeOnly && (viewsNativeRestore || viewsFullscreen) &&
                                                  proof.alive && !r.owned && !r.ownedAtNotification && !r.adapter &&
                                                  IsWindowVisible(r.window) &&
                                                  !GetPropW(r.window, styler::OwnerProperty);
                    if ((readyViews || readyNativeViews) && !viewsCommandWindow && captureScope.Owns(r.pid) &&
                        r.cls == L"Chrome_WidgetWin_1") {
                        viewsCommandWindow = r.window;
                        bool configured = true;
                        if (viewsUnanimated) {
                            const BOOL disable = TRUE;
                            const auto hr = isolatedInputDesktop()
                                                ? DwmSetWindowAttribute(r.window, DWMWA_TRANSITIONS_FORCEDISABLED,
                                                                        &disable, sizeof(disable))
                                                : E_ACCESSDENIED;
                            std::wcout << L"  views-command-dwm-transitions-disabled; hr=0x" << std::hex
                                       << static_cast<DWORD>(hr) << std::dec << std::endl;
                            configured = SUCCEEDED(hr);
                        }
                        const bool captured =
                            configured &&
                            CaptureHostedAction(
                                presentation, r.window, r.pid, captionOutput / L"views-command-frames", [&] {
                                    if (viewsNativeRestore)
                                        viewsCommandPassed = ExerciseNativeRestoreControl(
                                            r.window, r.pid, isolatedInputDesktop, L"views-native-restore-control");
                                    else if (viewsFullscreen)
                                        viewsCommandPassed = ExerciseViewsFullscreen(r.window, r.pid, !observeOnly,
                                                                                     isolatedInputDesktop);
                                    else
                                        viewsCommandPassed =
                                            ExerciseViewsCaptionCommands(r.window, r.pid, isolatedInputDesktop);
                                });
                        failures += !captured;
                    }
                    if (wpfCaption && proof.OriginalLayoutReady() && static_cast<UINT_PTR>(proof.adapter) == 258 &&
                        !GetWindow(r.window, GW_OWNER) && captureScope.Owns(r.pid))
                        wpf = {r.window, r.pid, wpfGroup, wpfMenu};
                    if (quickChecks && proof.OriginalLayoutReady() && static_cast<UINT_PTR>(proof.adapter) == 257 &&
                        !GetWindow(r.window, GW_OWNER) && captureScope.Owns(r.pid)) {
                        quickTarget = r.window;
                        quickPid = r.pid;
                    }
                    const bool excludedOwner = disableDialogOwnerStyle && r.window == captureScope.popupOwner;
                    if (excludedOwner) {
                        const bool ownerUnstyled = proof.alive && !r.owned && !r.ownedAtNotification && !r.adapter;
                        std::wcout << L"  dialog-owner-style-exclusion; hwnd=" << r.window << L" verified="
                                   << ownerUnstyled << std::endl;
                        failures += !ownerUnstyled;
                    }
                    const bool closedAfterLayout = !r.window && r.layoutAtShow;
                    if (!observeOnly && !excludedOwner && r.eligible && !closedAfterLayout && !proof.RendererReady() &&
                        !proof.OriginalLayoutReady())
                        ++failures;
                    eligible += r.eligible;
                    aliveOwned += r.window && r.owned && r.eligible &&
                                  (!viewsCaptionCommands || r.window != viewsCommandWindow || !viewsCommandPassed);
                    const auto firstLayout =
                        reinterpret_cast<UINT_PTR>(GetPropW(r.window, styler::SamplePaintStateProperty));
                    if (requirePreShow && !excludedOwner && r.eligible &&
                        (!r.synchronousAtNotification || r.timing != 1 || (requireLayoutPaint && firstLayout != 2)))
                        ++failures;
                    std::wcout << L"  class=" << r.cls << L" pid=" << r.pid << L" elapsed=" << r.ms << L"ms eligible="
                               << r.eligible << L" ownedAtShowNotification=" << r.ownedAtNotification
                               << L" showNotificationObserved=" << r.showNotification;
                    if (r.showNotification)
                        std::wcout << L" showStyle=" << r.show.style << L" showExtended=" << r.show.extended
                                   << L" showTitleLength=" << r.show.titleLength << L" showCanPrepare="
                                   << r.show.canPrepare << L" showShell=" << r.show.shell << L" showPerPixel="
                                   << r.show.perPixel;
                    if (r.show.commands >= 0)
                        std::wcout << L" showFrame=" << r.show.frameWidth << L"x" << r.show.frameHeight
                                   << L" showClient=" << r.show.clientWidth << L"x" << r.show.clientHeight
                                   << L" showButtons=" << r.show.buttonsWidth << L"x" << r.show.buttonsHeight
                                   << L" showOnMonitor=" << r.show.onMonitor << L" showCommandBits=" << r.show.commands;
                    std::wcout << L" synchronous=" << r.synchronousAtNotification << L" timing=" << r.timing
                               << L" fixtureFirstPaint=" << firstLayout << L" ownedAfterStartup=" << proof.owned
                               << L" adapter=" << r.adapter << L" alive=" << proof.alive << L" originalTitlePlacement="
                               << proof.originalTitlePlacement << L" captionPaints=" << proof.captionPaints
                               << L" metricsKnown=" << proof.metricsKnown << L" presentable=" << proof.presentable
                               << L" moduleOriginVerified=" << proof.moduleOriginVerified << L" frameRestoreError="
                               << proof.nativeFrameRestoreError << L" rendererReady=" << proof.RendererReady()
                               << L" hostedStartupPixelsVerified=" << proof.hostedStartupPixelsVerified
                               << L" originalLayoutReady=" << proof.OriginalLayoutReady() << L" closedAfterLayout="
                               << closedAfterLayout << L" startupPixelAccepted=0" << std::endl;
                    if (r.eligible && proof.alive) {
                        if ((diagnoseFallback || (app.info.dwProcessId && r.pid != app.info.dwProcessId)) &&
                            reportedProcesses.insert(r.pid).second)
                            WriteWindowProcess(r.pid, app.info.dwProcessId);
                        WriteWindowType(r.window, r.pid, diagnoseFallback);
                    }
                    if (dialogText && r.window) {
                        wchar_t caption[512]{};
                        GetWindowTextW(r.window, caption, ARRAYSIZE(caption));
                        std::wcout << L"    caption=" << caption << std::endl;
                        if (r.cls == L"#32770")
                            EnumChildWindows(
                                r.window,
                                [](HWND child, LPARAM) -> BOOL {
                                    wchar_t type[32]{}, text[2048]{};
                                    GetClassNameW(child, type, ARRAYSIZE(type));
                                    if (_wcsicmp(type, L"Static"))
                                        return TRUE;
                                    DWORD_PTR length{};
                                    if (SendMessageTimeoutW(child, WM_GETTEXT, ARRAYSIZE(text),
                                                            reinterpret_cast<LPARAM>(text),
                                                            SMTO_ABORTIFHUNG | SMTO_BLOCK, 300, &length) &&
                                        length)
                                        std::wcout << L"    static=" << text << std::endl;
                                    return TRUE;
                                },
                                0);
                    }
                }
                if (wpfCaption && (aliveOwned != 1 || !wpf.Run(false, wpfNative, wpfView, wpfCycle)))
                    ++failures;
                if (quickChecks && (aliveOwned != 1 || !quickTarget ||
                                    !ExerciseQuick(quickTarget, quickPid,
                                                   quickArrows  ? QuickCheck::Arrows
                                                   : quickFull  ? QuickCheck::FullScreen
                                                   : quickHit   ? QuickCheck::Hit
                                                   : quickFocus ? QuickCheck::FocusGreen
                                                                : QuickCheck::Zoom,
                                                   quickHit ? &quickTrace : nullptr, quickFullScreen, quickRoute)))
                    ++failures;
                if (viewsChecks && !viewsCommandPassed)
                    ++failures;
                const auto registered = Send(owner, metrics, 8);
                std::wcout << L"  hostRegistered=" << registered << L" aliveOwned=" << aliveOwned << std::endl;
                if (registered < aliveOwned) {
                    std::wcerr << L"  Owned windows were not registered by the restoration host." << std::endl;
                    ++failures;
                }
                if (restorationSnapshots) {
                    WriteRestorationSnapshots(L"before");
                    Pump(150);
                    WriteRestorationSnapshots(L"before-repeat");
                    if (!layoutOutput.empty())
                        failures += !WriteCaptionCapabilities(capabilityProbe, layoutOutput / "attached", name.data(),
                                                              false, CurrentScope(), false, true);
                }
                if (idleSampleMs && eligible)
                    WriteIdleSample(idleSampleMs, controller.info.hProcess);
                // Restore only this isolated controller's windows.
                MessageValue restore;
                if (hostedCommandFrames && hostedCommandWindow && IsWindow(hostedCommandWindow)) {
                    failures += !CaptureHostedAction(presentation, hostedCommandWindow, hostedCommandPid,
                                                     captionOutput / L"hosted-detach-frames",
                                                     [&] { restore = ReadMessage(owner, WM_COMMAND, 105); });
                } else if (restoredPixels) {
                    presentation.ObserveSettledCrops(captureScope, captionOutput, pumpPixels, true,
                                                     [](LARGE_INTEGER) {});
                    LARGE_INTEGER phaseStart{}, sent{}, returned{};
                    std::jthread command;
                    presentation.ObserveSettledCrops(captureScope, captionOutput, pumpPixels, false,
                                                     [&](LARGE_INTEGER timing) {
                                                         phaseStart = timing;
                                                         command = std::jthread([&] {
                                                             QueryPerformanceCounter(&sent);
                                                             restore = ReadMessage(owner, WM_COMMAND, 105);
                                                             QueryPerformanceCounter(&returned);
                                                         });
                                                     });
                    command.join();
                    std::wcout << L"restoration-timing capture-start=" << phaseStart.QuadPart << L" command-sent="
                               << sent.QuadPart << L" command-returned=" << returned.QuadPart << std::endl;
                } else {
                    restore = ReadMessage(owner, WM_COMMAND, 105);
                }
                if (restorationSnapshots || restoredPixels)
                    std::wcout << L"restoration-command received=" << restore.received << L" error=" << restore.error
                               << std::endl;
                Pump(100);
                if (wpfGroup && (aliveOwned != 1 || !wpf.Run(true)))
                    ++failures;
                if (restorationSnapshots) {
                    WriteRestorationSnapshots(L"after");
                    Pump(150);
                    WriteRestorationSnapshots(L"after-repeat");
                    if (wpfCaption && (aliveOwned != 1 || !wpf.Run(true, wpfNative)))
                        ++failures;
                    if ((quickFocus || quickHit || quickArrows) && quickTarget &&
                        !ExerciseQuick(quickTarget, quickPid,
                                       quickArrows ? QuickCheck::RestoredArrows
                                       : quickHit  ? QuickCheck::RestoredHit
                                                   : QuickCheck::RestoredFocus,
                                       &quickTrace, {}, quickRoute))
                        ++failures;
                    if (!layoutOutput.empty())
                        failures += !WriteCaptionCapabilities(capabilityProbe, layoutOutput / "restored", name.data(),
                                                              false, CurrentScope(), false, true);
                }
                size_t restored{};
                for (const auto &r : results) {
                    if (!r.window) {
                        if (!r.showNotification)
                            ++failures;
                        continue;
                    }
                    const struct {
                        const wchar_t *label;
                        const wchar_t *property;
                    } restorationProperties[]{
                        {L"owner", styler::OwnerProperty},
                        {L"timing", styler::AttachTimingProperty},
                        {L"synchronous", styler::SynchronousStartupProperty},
                        {L"adapter", styler::AdapterProperty},
                        {L"original-title", styler::chrome::OriginalTitleProperty},
                        {L"caption-surface", styler::testing::LegacyCaptionSurfaceProperty},
                    };
                    bool clean = true;
                    for (const auto &entry : restorationProperties) {
                        if (!GetPropW(r.window, entry.property))
                            continue;
                        clean = false;
                        std::wcout << L"  restoration-property-remains; pid=" << r.pid << L" hwnd=" << r.window
                                   << L" property=" << entry.label << std::endl;
                    }
                    if (titleHitSample && clean && r.eligible && r.owned) {
                        BOOL rendering{};
                        const auto hr =
                            DwmGetWindowAttribute(r.window, DWMWA_NCRENDERING_ENABLED, &rendering, sizeof(rendering));
                        std::wcout << L"  restored-native-rendering; pid=" << r.pid << L" result=" << hr << L" enabled="
                                   << rendering << std::endl;
                    }
                    DWORD pid{};
                    const bool sameWindow = GetWindowThreadProcessId(r.window, &pid) && pid == r.pid;
                    restored += sameWindow && clean && r.eligible && r.owned;
                    if (sameWindow && clean && r.window == hostedCommandWindow) {
                        if (hostedNativeRestore) {
                            bool returned{};
                            failures += !CaptureHostedAction(
                                presentation, r.window, r.pid, captionOutput / L"hosted-native-restore-frames", [&] {
                                    returned = ExerciseNativeRestoreControl(r.window, r.pid, isolatedInputDesktop);
                                });
                            failures += !returned;
                        } else if (hostedMenu) {
                            failures += !ExerciseHostedSystemMenu(r.window, r.pid, false, isolatedInputDesktop);
                        } else {
                            ExerciseRestoredCaptionMaximize(r.window, r.pid, isolatedInputDesktop);
                        }
                    }
                    if (!clean || (!r.showNotification && !sameWindow))
                        ++failures;
                }
                if (diagnoseFallback) reportOuter(L"restored");
                std::wcout << L"  restored=" << restored << L" aliveOwned=" << aliveOwned << std::endl;
                if (!eligible) {
                    std::wcout << L"  No eligible top-level window was observed; coverage is unverified." << std::endl;
                    ++failures;
                }
                if (restartController && restored == 1 && aliveOwned == 1) {
                    // Keep the first watcher paused. Use a fresh test scope so the
                    // second process discovers the already visible window on startup.
                    HWND target{}, second{};
                    for (const auto &r : results)
                        if (r.eligible && r.owned && IsWindow(r.window))
                            target = r.window;
                    Process replacement;
                    const styler::settings::Scope nextScope{id + L"-next"};
                    const bool watching = target && startWatcher(replacement, controllerArgs + L"-next", second);
                    const auto claimed = [&] {
                        const auto host = static_cast<HWND>(GetPropW(target, styler::OwnerProperty));
                        return second && host &&
                               (host == second || GetPropW(host, styler::HostParentProperty) == second) &&
                               GetPropW(target, styler::InlineProperty);
                    };
                    const auto deadline = GetTickCount64() + 2400;
                    while (watching && !claimed() && GetTickCount64() < deadline)
                        Pump(25);
                    const bool rebound = watching && claimed();
                    const auto adapter = UINT_PTR(GetPropW(target, styler::AdapterProperty));
                    const auto kind = UINT_PTR(GetPropW(target, styler::InlineProperty));
                    const auto items = GetMenuItemCount(GetMenu(target));
                    if (second)
                        Send(second, WM_COMMAND, 105);
                    Pump(100);
                    const bool released = IsWindow(target) && !GetPropW(target, styler::OwnerProperty) &&
                                          !GetPropW(target, styler::OwnerLeaseProperty) &&
                                          !GetPropW(target, styler::InlineProperty);
                    std::wcout << L"  replacement-controller ready=" << watching << L" rebound=" << rebound
                               << L" adapter=" << adapter << L" kind=" << kind << L" items=" << items << L" released="
                               << released << std::endl;
                    if (!rebound || !released)
                        ++failures;
                    if (second)
                        Send(second, metrics, 9);
                    if (replacement.info.hProcess &&
                        WaitForSingleObject(replacement.info.hProcess, 3000) != WAIT_OBJECT_0) {
                        TerminateProcess(replacement.info.hProcess, 98);
                        WaitForSingleObject(replacement.info.hProcess, 2000);
                        ++failures;
                    }
                    const auto removed = RegDeleteTreeW(HKEY_CURRENT_USER, nextScope.RegistryPath().c_str());
                    if (removed != ERROR_SUCCESS && removed != ERROR_FILE_NOT_FOUND)
                        ++failures;
                } else if (restartController)
                    ++failures;
                // Some applications flush state after their windows close. Do
                // not immediately kill them and turn the next launch into recovery.
                const auto closeDeadline = GetTickCount64() + 4000;
                std::map<HWND, DWORD> closeRequested;
                while (observedProcess && WaitForSingleObject(observedProcess, 0) == WAIT_TIMEOUT &&
                       GetTickCount64() < closeDeadline) {
                    auto windows = styler::testing::OwnedVisibleWindows(CurrentScope());
                    styler::testing::RemoveCloakedStartupWindows(windows);
                    for (const auto window : windows) {
                        if (!IsWindowEnabled(window))
                            continue;
                        const bool ownsVisiblePopup = std::any_of(windows.begin(), windows.end(), [window](HWND other) {
                            return GetWindow(other, GW_OWNER) == window;
                        });
                        if (ownsVisiblePopup)
                            continue;
                        DWORD pid{};
                        if (!GetWindowThreadProcessId(window, &pid) || !CurrentScope().Owns(pid))
                            continue;
                        const auto previous = closeRequested.find(window);
                        if (previous != closeRequested.end() && previous->second == pid)
                            continue;
                        wchar_t closingClass[256]{};
                        GetClassNameW(window, closingClass, ARRAYSIZE(closingClass));
                        if (PostMessageW(window, WM_CLOSE, 0, 0)) {
                            closeRequested[window] = pid;
                            std::wcout << L"  close-request; hwnd=" << window << L" pid=" << pid << L" class="
                                       << closingClass << std::endl;
                        }
                    }
                    Pump(40);
                }
                std::wcout << L"  exitedAfterClose="
                           << (observedProcess && WaitForSingleObject(observedProcess, 0) == WAIT_OBJECT_0)
                           << std::endl;
                if (wpfGroup) {
                    DWORD result = STILL_ACTIVE;
                    if (!observedProcess || !GetExitCodeProcess(observedProcess, &result) || result)
                        ++failures;
                    std::wcout << L"  wpf-group-exit=" << result << std::endl;
                }
            }
            if (topologyChildClass) {
                Pump(0);
                if (topologyCount != topologyWritten || topologyOverflow)
                    WriteTopology(L"after-close");
            }
            CloseHandle(activeJob);
            activeJob = nullptr;
            shortcutProcess = nullptr;
            if (app.info.hProcess)
                WaitForSingleObject(app.info.hProcess, 3000);
            Pump(150);
            if (!observeOnly) {
                if (Send(owner, metrics, 6) == FALSE)
                    Send(owner, WM_COMMAND, 108);
                if (Send(owner, metrics, 22) != TRUE)
                    ++failures;
            }
        }
        if (cloakHook)
            UnhookWinEvent(cloakHook);
        if (topologyHook)
            UnhookWinEvent(topologyHook);
        if (observer)
            UnhookWinEvent(observer);
    }
    if (activeJob) {
        CloseHandle(activeJob);
        activeJob = nullptr;
    }
    if (owner)
        Send(owner, WM_COMMAND, 123);
    if (controller.info.hProcess && WaitForSingleObject(controller.info.hProcess, 4000) != WAIT_OBJECT_0) {
        TerminateProcess(controller.info.hProcess, 98);
        WaitForSingleObject(controller.info.hProcess, 2000);
        ++failures;
    }
    const auto removed = RegDeleteTreeW(HKEY_CURRENT_USER, scope.RegistryPath().c_str());
    if (removed != ERROR_SUCCESS && removed != ERROR_FILE_NOT_FOUND)
        ++failures;
    if (!currentDesktop && (!SetThreadDesktop(original) || !CloseDesktop(desktop)))
        ++failures;
    std::wcout << L"failures=" << failures << L"; notification provenance does not verify compositor pixels"
               << std::endl;
    return failures ? 1 : 0;
}
