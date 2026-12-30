#include "measured-candidate.h"
#include "inline.h"
#include "adapter-registry.h"
#include "framework.h"
#include <algorithm>

namespace styler {
void PrepareInlineProfiles() {
    // Both immutable registries are shared with subsequent eligibility checks.
    // Read the INI files once before subscribing to new windows.
    (void)InlineProfiles(false);
}

void DescribeInline(Candidate &c) {
    auto framework = DetectFramework(c.window);
    c.framework = framework.name;
    c.runtime = framework.runtime;
}

Candidate InspectInline(HWND window, AttachTiming timing) {
    // Preflight filters the runtime registry. The target GUI thread probes the actual layout.
    auto c = Inspect(window, true, true, timing);
    if (!c.supported)
        return c;
    const auto &registrations = InlineProfiles(c.differentArchitecture);
    if (!GetPropW(window, OwnerProperty) && c.adapterMode != static_cast<Adapter>(299) &&
        (timing != AttachTiming::Visible || measured::Candidate(window) == measured::Family::None) &&
        std::none_of(registrations.begin(), registrations.end(),
                     [window](const auto &profile) { return profile.existingTitle && profile.Matches(window); })) {
        c.supported = false;
        c.reason = L"窗口未匹配原标题栏布局适配器";
    }
    // The descriptive child walk is only for the UI. A hidden window may
    // be shown while that walk runs. Leave registry and role checks intact.
    if (timing != AttachTiming::BeforeShow)
        DescribeInline(c);
    return c;
}
std::vector<Candidate> EnumerateInline() {
    std::vector<Candidate> windows;
    EnumWindows(
        [](HWND window, LPARAM data) -> BOOL {
            DWORD pid{};
            GetWindowThreadProcessId(window, &pid);
            if (pid != GetCurrentProcessId() && IsWindowVisible(window))
                reinterpret_cast<std::vector<Candidate> *>(data)->push_back(InspectInline(window));
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&windows));
    std::stable_sort(windows.begin(), windows.end(),
                     [](const auto &a, const auto &b) { return a.supported > b.supported; });
    return windows;
}
} // namespace styler
