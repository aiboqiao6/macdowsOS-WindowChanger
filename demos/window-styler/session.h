#pragma once
#include "protocol.h"
#include "startup-hook.h"
#include <array>
#include <map>
#include <string>
#include <vector>

namespace styler {
struct AdapterRegistration;
const std::vector<AdapterRegistration> &InlineProfiles(bool otherArchitecture);

struct Candidate {
    HWND window{};
    DWORD pid{};
    std::wstring title;
    std::wstring className;
    std::wstring framework;
    std::wstring runtime;
    std::wstring adapter;
    std::wstring reason;
    Adapter adapterMode = Adapter::Native;
    bool supported{}, differentArchitecture{};
    UINT visualMask{};
    bool cloaked{}, outerAllowed{};
};
struct Result {
    bool ok{};
    std::wstring message;
    bool appearanceAccepted{true};
    bool layoutDeclined{};
    bool waitingForShow{};
};
std::wstring ExecutableDirectory();
std::wstring WindowTitle(HWND window);
const wchar_t *OriginalTitlePendingReason(HWND window, Adapter adapter);
bool HiddenMinimizedFrame(HWND window);
Candidate Inspect(HWND window, bool forInjection = false, bool allowOtherArchitecture = false,
                  AttachTiming timing = AttachTiming::Visible);

enum class StartupTransport {
    BeforeShowMessages,
    WinEventOnly
};

class Session {
  public:
    explicit Session(HWND controller, bool bootstrapOnly = false);
    ~Session();
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;
    Result Apply(HWND window, Adapter requested = static_cast<Adapter>(0), UINT_PTR appearance = DefaultAppearance,
                 AttachTiming timing = AttachTiming::Visible);
    bool WatchStartup(DWORD pid, const std::wstring &rules);
    bool WatchStartup(DWORD pid, const std::wstring &rules, const std::wstring &verifiedOrigin,
                      StartupTransport transport = StartupTransport::BeforeShowMessages);
    void StopStartup();
    void AdoptStartup(HWND window);
#if defined(STYLER_ULTRA_TOOLBARS)
    bool AdoptReopenedToolbar(HWND window);
#endif
    Result Restore(HWND window);
    Result RestoreAll();
    // A queued request is enough to let the host exit, but is not an
    // acknowledgement for a user-initiated restore.
    bool RestoreForExit();
    bool Owns(HWND window) const;
    size_t Count() const;

  private:
    Result ApplySingle(HWND window, Adapter requested, UINT_PTR appearance, AttachTiming timing, HWND frame = nullptr);
    HWND controller_{};
    bool bootstrapOnly_{};
    struct StartupWatch {
        HWINEVENTHOOK hook{};
        HANDLE policy{}, bridgePolicy{};
    };
    std::array<StartupWatch, std::size(StartupEvents)> startupWatches_{};
    std::array<HHOOK, 2> startupMessageHooks_{};
    bool startupMessageFilterAllowed_{};
    DWORD startupPid_{};
    HANDLE startupBridgeLock_{INVALID_HANDLE_VALUE}, startupImplementationLock_{INVALID_HANDLE_VALUE};
    DWORD HookSource(DWORD pid, HMODULE &module, HOOKPROC &procedure);
    std::map<std::wstring, HMODULE> modules_;
    struct Attachment {
        HHOOK hook{};
        DWORD pid{};
        DWORD thread{};
        HANDLE queuedLease{};
        bool Matches(HWND window) const;
    };
    bool RestoreBatch(bool exiting);
    void TrackOwnedDialogs() const;
    mutable std::map<HWND, Attachment> attachments_;
};
} // namespace styler
