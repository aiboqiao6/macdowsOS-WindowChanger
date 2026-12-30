#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

namespace styler {
// Eligibility changes only when the controller receives an event. No
// deadlines, periodic scans or retries on a clock.
class AutoManageQueue {
    struct State {
        uint32_t pid{};
        bool visible{}, deferred{}, activationUsed{};
    };
    std::map<uintptr_t, State> states_;

  public:
    bool Ready(uintptr_t window, uint32_t pid, bool visible) {
        auto &state = states_[window];
        if (state.pid != pid || state.visible != visible)
            state = {pid, visible};
        return visible && !state.deferred;
    }
    void WaitForWindowEvent(uintptr_t window) {
        if (auto it = states_.find(window); it != states_.end())
            it->second.deferred = true;
    }
    bool CanAwaitActivation(uintptr_t window, uint32_t pid) const {
        auto it = states_.find(window);
        return it != states_.end() && it->second.pid == pid && it->second.visible && it->second.deferred &&
               !it->second.activationUsed;
    }
    bool ActivateOnce(uintptr_t window, uint32_t pid) {
        if (!CanAwaitActivation(window, pid))
            return false;
        auto &state = states_.at(window);
        state.activationUsed = true;
        state.deferred = false;
        return true;
    }
    void RearmDeferred(uintptr_t window) {
        if (auto it = states_.find(window); it != states_.end() && it->second.deferred)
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
