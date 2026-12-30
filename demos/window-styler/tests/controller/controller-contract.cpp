#include "../../auto-manage.h"
#include "../../window-rules.h"
#include "../../controller-settings.h"
#include "../../files-alert.h"
#include <shellapi.h>
#include <iostream>

int wmain() {
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *name) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
    };
    const auto exe = styler::FilesAlertExecutable(LR"(D:\Program Files\WindowChanger)");
    check(exe == LR"(D:\Program Files\WindowChanger\Files\macdowsOS Files.exe)" &&
              styler::FilesAlertExecutable(L"relative").empty() && styler::FilesAlertExecutable(L"").empty(),
          "alert helper resolves only inside the absolute deployment directory");
    const std::wstring title = LR"(Fixture "test")";
    const std::wstring message = LR"(-- text with \\"quotes" and a trailing \)";
    for (const auto owner : {HWND{}, reinterpret_cast<HWND>(1234)}) {
        const auto command = styler::FilesAlertCommand(exe, owner, title, message);
        int count{};
        const auto args = CommandLineToArgvW(command.c_str(), &count);
        const int titleFlag = owner ? 4 : 2;
        check(args && count == titleFlag + 4 && exe.native() == args[0] &&
                  std::wstring_view(args[1]) == L"--show-alert" &&
                  (!owner || (std::wstring_view(args[2]) == L"--owner-hwnd" && std::wstring_view(args[3]) == L"1234")) &&
                  std::wstring_view(args[titleFlag]) == L"--alert-title" && title == args[titleFlag + 1] &&
                  std::wstring_view(args[titleFlag + 2]) == L"--" && message == args[titleFlag + 3],
              owner ? "owned alert preserves literal arguments" : "unowned alert preserves literal arguments");
        if (args)
            LocalFree(args);
    }
    check(styler::FilesAlertDismissed(0) && styler::FilesAlertDismissed(1) &&
              !styler::FilesAlertDismissed(2) && !styler::FilesAlertDismissed(0xC0000005),
          "alert acknowledgement and cancellation suppress fallback, failures allow it");

    styler::AutoManageQueue queue;
    check(queue.Ready(1, 10, 1000, true), "newly supported windows are immediately eligible");
    check(queue.Ready(99, 990, 1000, true), "unseen products need no tested-product record");
    check(queue.Ready(1, 10, 1500, true), "stable supported window becomes eligible");
    queue.Failed(1, 1500);
    check(!queue.Ready(1, 10, 6499, true) && queue.Ready(1, 10, 6500, true),
          "temporary failure is retried after five seconds");
    queue.Failed(1, 6500);
    check(!queue.Ready(1, 10, 16499, true) && queue.Ready(1, 10, 16500, true),
          "retry delay backs off instead of busy polling");
    check(queue.Failed(1, 16500) && queue.NextDeadline() == 36500, "the last timed retry waits twenty seconds");
    queue.RearmDeferred(1);
    check(!queue.Ready(1, 10, 36499, true) && queue.Ready(1, 10, 36500, true),
          "repeated window events do not override an active backoff");
    check(!queue.Failed(1, 36500) && queue.NextDeadline() == UINT64_MAX &&
              queue.TakeDue(UINT64_MAX).empty() && !queue.Ready(1, 10, 999999, true),
          "exhausted windows stop scheduling timers");
    queue.RearmDeferred(1);
    check(queue.Ready(1, 10, 999999, true) && queue.Failed(1, 999999) && queue.NextDeadline() == 1004999,
          "a new window event restores the initial retry budget");
    check(queue.Ready(1, 11, 1000000, true), "a reused HWND with a new PID is immediately eligible");
    check(!queue.Ready(2, 20, 2000, false) && !queue.Ready(2, 20, 9000, false),
          "minimized or hidden windows remain deferred");
    check(queue.Ready(2, 20, 9001, true), "restored supported windows have no artificial grace period");
    queue.Failed(2, 9500);
    queue.Allow(2);
    check(queue.Ready(2, 20, 10000, true), "explicit retry has no per-window exclusion");
    queue.Prune({{2, 20}});
    check(queue.Size() == 1, "destroyed windows and reused PIDs are pruned");
    queue.Reset();
    check(queue.Size() == 0, "resuming automatic mode resets discovery state");
    check(styler::settings::ValidTestId(L"controller-test-123"), "test settings accept a scoped safe identifier");
    check(!styler::settings::ValidTestId(L"..\\OtherTask") && !styler::settings::ValidTestId(L"") &&
              !styler::settings::ValidTestId(std::wstring(65, L'a')),
          "test identifiers cannot escape their settings namespace");
    check(queue.NextDeadline() == UINT64_MAX && queue.TakeDue(1000).empty(), "no retry timer is needed when idle");
    queue.Ready(5, 50, 1000, true);
    queue.Failed(5, 1000);
    check(queue.NextDeadline() == 6000 && queue.TakeDue(5999).empty() && queue.TakeDue(6000) == std::vector<uintptr_t>{5},
          "only due windows are returned for deadline-driven retries");
    check(queue.TakeDue(6000).empty() && queue.NextDeadline() == UINT64_MAX && queue.Ready(5, 50, 6000, true),
          "taking a retry once cannot rearm an expired deadline while dispatch is pending");
    queue.Ready(7, 70, 2000, true);
    queue.Failed(7, 2000);
    check(queue.NextDeadline() == 7000 && queue.TakeDue(6999).empty(),
          "an already dispatched retry cannot starve another window");
    check(queue.Failed(5, 6000) && queue.TakeDue(7000) == std::vector<uintptr_t>{7} &&
              queue.NextDeadline() == 16000, "a second failure preserves backoff after dispatch");
    queue.Allow(7);
    check(queue.TakeDue(16000) == std::vector<uintptr_t>{5} && queue.TakeDue(999999).empty(),
          "ownership change and skipped work leave no repeated wakeups");
    queue.Forget(5);
    queue.WaitForWindowEvent(5);
    check(!queue.Failed(5, 16000) && queue.Size() == 0,
          "a late result cannot reschedule a window removed during dispatch");
    check(queue.NextDeadline() == UINT64_MAX, "destroyed windows release their retry timer");
    queue.Ready(6, 60, 1000, true);
    queue.Failed(6, 1000);
    queue.WaitForWindowEvent(6);
    check(queue.NextDeadline() == UINT64_MAX && queue.TakeDue(6000).empty() && !queue.Ready(6, 60, 6000, true),
          "a declined layout cancels any scheduled retry");
    queue.RearmDeferred(6);
    check(queue.Ready(6, 60, 6000, true), "a new window event can retry a declined layout");
    queue.WaitForWindowEvent(6);
    check(queue.CanAwaitActivation(6,60) && !queue.ActivateOnce(6,61) && queue.ActivateOnce(6,60) &&
          !queue.ActivateOnce(6,60) && queue.Ready(6,60,6001,true),
          "only one foreground retry for the same owner");
    check(!queue.Failed(6,6001) && !queue.CanAwaitActivation(6,60) && queue.NextDeadline()==UINT64_MAX &&
          !queue.Ready(6,60,999999,true),"activation failure cannot start another timer cycle");
    queue.WaitForWindowEvent(6);
    check(!queue.CanAwaitActivation(6,60) && !queue.ActivateOnce(6,60),
          "second decline cannot subscribe to further foreground changes");
    queue.Forget(6);
    check(queue.Ready(6,60,6002,true) && queue.Failed(6,6002) && !queue.ActivateOnce(6,60),
          "real hide and show start a fresh budget without bypassing a scheduled retry");
    queue.WaitForWindowEvent(6);
    check(queue.ActivateOnce(6,60) && queue.Ready(6,61,6003,true) && queue.Failed(6,6003),
          "reused handle does not inherit a foreground limit");
    using styler::settings::WindowRule;
    std::vector<WindowRule> rules{{}, {1, L"unseen.exe", true, {3, 2, 0}}, {2, L"AnyClass", false, {0, 3, 1}}};
    auto rule = styler::settings::ResolveRule(rules, L"UNSEEN.EXE", L"AnyClass");
    check(!rule.inject && rule.appearance.theme == 3 && rule.appearance.backdrop == 3 && rule.appearance.corner == 1,
          "class rules override process rules and inherit unspecified global values");
    check(styler::settings::ResolveRule(rules, L"other.exe", L"OtherClass").inject,
          "unseen processes use the global injection rule");
    auto decoded = styler::settings::DecodeRules(styler::settings::EncodeRules(rules));
    check(decoded.size() == 3 && decoded[1].pattern == L"unseen.exe" && !decoded[2].inject,
          "user rules round-trip as one versioned configuration");
    check(styler::settings::DecodeRules(L"1\n0 1 99 0 0 \"bad\"\n").empty() &&
              styler::settings::DecodeRules(L"1\n0 1 0 0 2 \"\"\nbroken").empty(),
          "invalid enum values and truncated configurations are rejected");
    auto original = styler::settings::LoadAutoManage({});
    styler::settings::Scope scope{L"unit-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                  std::to_wstring(GetTickCount64())};
    const auto initialRules = styler::settings::LoadRules(scope);
    check(initialRules.size() == 1 && initialRules.front().inject && initialRules.front().appearance.Packed() == 0,
          "a new title layout rule preserves the application's theme, material and corners");
    rules.front().appearance.corner = 2;
    check(styler::settings::SaveRules(scope, rules) == ERROR_SUCCESS &&
              styler::settings::EncodeRules(styler::settings::LoadRules(scope)) == styler::settings::EncodeRules(rules),
          "explicit appearance settings and window rules persist inside the isolated user scope");
    check(styler::settings::LoadAutoManage(scope), "first run enables automatic management by default");
    check(styler::settings::SaveAutoManage(scope, false) == ERROR_SUCCESS && !styler::settings::LoadAutoManage(scope),
          "paused auto preference is persisted per user");
    check(styler::settings::SaveAutoManage(scope, true) == ERROR_SUCCESS && styler::settings::LoadAutoManage(scope),
          "automatic preference can be enabled again");
    HKEY malformed{};
    auto opened = RegOpenKeyExW(HKEY_CURRENT_USER, scope.RegistryPath().c_str(), 0, KEY_SET_VALUE, &malformed);
    const wchar_t invalid[] = L"not-a-boolean";
    auto written = opened == ERROR_SUCCESS ? RegSetValueExW(malformed, L"AutoManage", 0, REG_SZ,
                                                            reinterpret_cast<const BYTE *>(invalid), sizeof(invalid))
                                           : opened;
    if (malformed)
        RegCloseKey(malformed);
    check(written == ERROR_SUCCESS && !styler::settings::LoadAutoManage(scope),
          "corrupt automatic preferences fail closed instead of silently enabling takeover");
    check(RegDeleteTreeW(HKEY_CURRENT_USER, scope.RegistryPath().c_str()) == ERROR_SUCCESS,
          "remove only the fixture-created settings key");
    check(styler::settings::LoadAutoManage({}) == original, "real user automatic preference remains unchanged");
    std::cout << "checks=" << checks << "; failures=" << failures << '\n';
    return failures ? 1 : 0;
}
