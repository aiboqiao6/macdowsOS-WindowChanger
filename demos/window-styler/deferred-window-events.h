#pragma once
#include <windows.h>
#include <map>
#include <compare>

namespace styler {
// All callbacks run on the controller UI thread. A window waits for only
// its next transition. Siblings on one UI thread share the same hook.
class DeferredWindowEvents {
    struct Key {
        DWORD pid, tid, event;
        auto operator<=>(const Key &) const = default;
    };
    struct Group {
        HWINEVENTHOOK hook{};
        size_t users{};
    };
    std::map<Key, Group> groups;
    std::map<HWND, Key> windows;

  public:
    bool Await(HWND window, DWORD pid, DWORD event, WINEVENTPROC callback) {
        DWORD current{};
        const auto tid = GetWindowThreadProcessId(window, &current);
        if (!tid || current != pid) {
            // A late request must not remove a new owner's valid wait.
            auto it = windows.find(window);
            if (it != windows.end() && (it->second.pid != current || it->second.tid != tid))
                Forget(window);
            return false;
        }
        const Key key{pid, tid, event};
        const auto old = windows.find(window);
        if (old != windows.end() && old->second == key)
            return true;
        Forget(window);
        auto [group, inserted] = groups.try_emplace(key);
        if (inserted) {
            group->second.hook = SetWinEventHook(event, event, nullptr, callback, pid, tid,
                                                 WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
            if (!group->second.hook) {
                groups.erase(group);
                return false;
            }
        }
        windows.emplace(window, key);
        ++group->second.users;
        return true;
    }
    bool Waiting(HWND window, DWORD event, HWINEVENTHOOK hook = nullptr) const {
        const auto entry = windows.find(window);
        if (entry == windows.end() || entry->second.event != event)
            return false;
        return !hook || groups.at(entry->second).hook == hook;
    }
    void Forget(HWND window) {
        const auto entry = windows.find(window);
        if (entry == windows.end())
            return;
        const auto group = groups.find(entry->second);
        windows.erase(entry);
        if (!--group->second.users) {
            UnhookWinEvent(group->second.hook);
            groups.erase(group);
        }
    }
    // A hidden window can be destroyed without ever reaching first show.
    // Reclaim its one-shot subscription on the next creation or explicit refresh.
    void ForgetRetired() {
        for (auto it = windows.begin(); it != windows.end();) {
            const auto [window, key] = *it++;
            DWORD pid{};
            if (GetWindowThreadProcessId(window, &pid) != key.tid || pid != key.pid)
                Forget(window);
        }
    }
    void Prune(const std::map<HWND, DWORD> &alive) {
        for (auto it = windows.begin(); it != windows.end();) {
            const auto [window, key] = *it++;
            DWORD pid{};
            const auto thread = GetWindowThreadProcessId(window, &pid);
            const bool hidden = key.event == EVENT_OBJECT_NAMECHANGE || key.event == EVENT_OBJECT_SHOW;
            if (thread != key.tid || pid != key.pid || hidden == alive.contains(window))
                Forget(window);
        }
    }
    void Clear() {
        windows.clear();
        for (const auto &[key, group] : groups)
            UnhookWinEvent(group.hook);
        groups.clear();
    }
    size_t Count() const {
        return groups.size();
    }
};
} // namespace styler
