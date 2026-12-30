#pragma once
#include "session.h"
#include <memory>

namespace styler {
inline UINT HostMessage() {
    static UINT id = RegisterWindowMessageW(L"Macdows.WindowStyler.Host.v2");
    return id;
}
enum class HostCommand : UINT {
    Apply = 1,
    Restore,
    RestoreAll,
    Count,
    Stop,
    Query,
    StopStartup
};
enum class HostApplyReply : LRESULT {
    Failed = 0,
    Attached = 1,
    AppearanceIncomplete = 2,
    LayoutDeclined = 3,
    WaitingForShow = 4
};
// The hidden helper owns all originals; it restores them if this process dies.
class GuardedSession {
  public:
    explicit GuardedSession(HWND controller, bool visualOnly = false, const std::wstring &helper = {});
    ~GuardedSession();
    GuardedSession(const GuardedSession &) = delete;
    GuardedSession &operator=(const GuardedSession &) = delete;
    Result Apply(HWND window, UINT_PTR appearance = DefaultAppearance, AttachTiming timing = AttachTiming::Visible);
    Result Restore(HWND window);
    DWORD StartStartupWatch(DWORD pid, const std::wstring &rules);
    void StopStartup();
    // True only for HWND-level preparation evidence from the matching live host.
    bool CoversStartup(HWND window) const;
    Result RestoreAll();
    bool Owns(HWND window) const;
    size_t Count() const;
    DWORD HostPid() const {
        return processId_;
    }

  private:
    LRESULT Request(HostCommand command, HWND target = nullptr, UINT_PTR appearance = 0) const;
    HWND controller_{}, host_{};
    HANDLE process_{};
    DWORD processId_{};
    bool direct_{};
    bool remote_{};
    bool startupReady_{};
    DWORD startupTarget_{};
    std::unique_ptr<GuardedSession> peer_;
};
} // namespace styler
