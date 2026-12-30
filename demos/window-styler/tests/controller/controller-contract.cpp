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
    check(queue.Ready(1, 10, true) && queue.Ready(99, 990, true), "new frames are immediately eligible");
    queue.WaitForWindowEvent(1);
    check(!queue.Ready(1, 10, true) && !queue.ActivateOnce(1, 11) && queue.ActivateOnce(1, 10) &&
              queue.Ready(1, 10, true), "only the matching activation releases a deferred frame");
    queue.WaitForWindowEvent(1);
    check(!queue.ActivateOnce(1, 10) && !queue.Ready(1, 10, true), "focus changes cannot loop on a decline");
    queue.RearmDeferred(1);
    check(queue.Ready(1, 10, true), "a new layout event enables another attempt");
    queue.WaitForWindowEvent(1);
    check(queue.Ready(1, 11, true), "reused handles cannot inherit an old deferral");
    check(!queue.Ready(2, 20, false) && queue.Ready(2, 20, true), "restore needs no grace period");
    queue.Prune({{2, 20}});
    check(queue.Size() == 1, "prune stale identities");
    queue.Forget(2);
    queue.WaitForWindowEvent(2);
    check(!queue.Size(), "a late result cannot recreate a retired entry");
    queue.Ready(3, 30, true);
    queue.Reset();
    check(!queue.Size(), "pause clears discovery state");
    check(styler::settings::ValidTestId(L"controller-test-123"), "test settings accept a scoped safe identifier");
    check(!styler::settings::ValidTestId(L"..\\OtherTask") && !styler::settings::ValidTestId(L"") &&
              !styler::settings::ValidTestId(std::wstring(65, L'a')),
          "test identifiers cannot escape their settings namespace");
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
