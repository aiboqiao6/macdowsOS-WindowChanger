#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

namespace styler {
// Discovery scheduling only: no layout/pixel following. All times are injected
// monotonic milliseconds so retries and visibility transitions can be tested
// without sleeps or touching unrelated application windows.
class AutoManageQueue {
    static constexpr unsigned RetryLimit = 3;
    // A due item is transferred to the controller's pending set exactly
    // once. It stays ready there, but no longer owns a timer deadline.
    static constexpr uint64_t Pending = 0;
    struct State {
        uint32_t pid{};
        uint64_t next{};
        unsigned failures{};
        bool visible{}, activationUsed{};
    };
    std::map<uintptr_t, State> states_;

  public:
    bool Ready(uintptr_t window, uint32_t pid, uint64_t now, bool visible) {
        auto it = states_.try_emplace(window, State{pid, now}).first;
        auto &state = it->second;
        if (state.pid != pid)
            state = {pid, now};
        if (!visible) {
            state.visible = false;
            return false;
        }
        if (!state.visible) {
            state = {pid, now, 0, true};
        }
        return state.next != UINT64_MAX && now >= state.next;
    }
    bool Failed(uintptr_t window, uint64_t now) {
        // A synchronous host operation can dispatch a hide or destruction
        // before returning its failure. Do not recreate a retired retry.
        auto it = states_.find(window);
        if (it == states_.end())
            return false;
        auto &state = it->second;
        if (state.failures >= RetryLimit) {
            state.next = UINT64_MAX;
            return false;
        }
        state.next = now + (5000ull << state.failures++);
        return true;
    }
    void WaitForWindowEvent(uintptr_t window) {
        if (auto it = states_.find(window); it != states_.end())
            it->second.next = UINT64_MAX;
    }
    // One activation may finish a still-loading title. Repeated focus
    // switches must not reopen the timer budget for an unchanged layout.
    bool CanAwaitActivation(uintptr_t window, uint32_t pid) const {
        auto it = states_.find(window);
        return it != states_.end() && it->second.pid == pid && it->second.visible && it->second.next == UINT64_MAX &&
               !it->second.activationUsed;
    }
    bool ActivateOnce(uintptr_t window, uint32_t pid) {
        if (!CanAwaitActivation(window, pid))
            return false;
        auto &state = states_.at(window);
        state.activationUsed = true;
        state.next = Pending;
        state.failures = RetryLimit;
        return true;
    }
    void RearmDeferred(uintptr_t window) {
        if (auto it = states_.find(window); it != states_.end() && it->second.next == UINT64_MAX)
            states_.erase(it);
    }
    void Allow(uintptr_t window) {
        states_.erase(window);
    }
    void Reset() {
        states_.clear();
    }
    void Forget(uintptr_t window) {
        states_.erase(window);
    }
    uint64_t NextDeadline() const {
        uint64_t next = UINT64_MAX;
        for (const auto &[window, state] : states_)
            if (state.visible && state.failures && state.next != Pending)
                next = std::min(next, state.next);
        return next;
    }
    std::vector<uintptr_t> TakeDue(uint64_t now) {
        std::vector<uintptr_t> windows;
        for (auto &[window, state] : states_) {
            if (!state.visible || !state.failures || state.next == Pending || state.next == UINT64_MAX ||
                now < state.next)
                continue;
            windows.push_back(window);
            state.next = Pending;
        }
        return windows;
    }
    void Prune(const std::vector<std::pair<uintptr_t, uint32_t>> &alive) {
        auto sorted = alive;
        std::sort(sorted.begin(), sorted.end());
        std::erase_if(states_, [&](const auto &entry) {
            return !std::binary_search(sorted.begin(), sorted.end(), std::pair{entry.first, entry.second.pid});
        });
    }
    size_t Size() const {
        return states_.size();
    }
};
} // namespace styler
