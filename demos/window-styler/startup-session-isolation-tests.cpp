// Public Session lifecycle contract. Fake tokens belong only to this fixture;
// no invalid token is ever installed as or passed to a system hook.
#include "session.h"
#include <iostream>
int wmain() {
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *text) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << text << std::endl;
        return ok;
    };
    const auto previous = GetThreadDesktop(GetCurrentThreadId());
    const auto name =
        std::wstring(styler::StartupTestDesktopPrefix) + L"session-isolation-" + std::to_wstring(GetCurrentProcessId());
    auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!check(desktop && SetThreadDesktop(desktop), "enter the owned Session isolation desktop"))
        return 1;
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = styler::HostClass;
    const bool registered = RegisterClassW(&cls) != 0;
    auto owner = registered ? CreateWindowW(cls.lpszClassName, L"Owned policy isolation fixture", 0, 0, 0, 0, 0,
                                            nullptr, nullptr, instance, nullptr)
                            : nullptr;
    if (check(owner != nullptr, "create only the owned controller fixture")) {
        {
            styler::Session session(owner);
            auto target =
                CreateWindowW(cls.lpszClassName, L"Delayed title", 0, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
            if (check(target && SetPropW(target, styler::OwnerProperty, owner) &&
                          SetPropW(target, styler::chrome::OriginalTitleProperty, reinterpret_cast<HANDLE>(2)),
                      "publish an owned title awaiting its framework")) {
                const auto initial = session.Apply(target);
                check(!initial.ok && initial.waitingForShow && !initial.layoutDeclined && session.Owns(target),
                      "a pending title is cancellable but not reported as applied");
                RemovePropW(target, styler::chrome::OriginalTitleProperty);
                const auto ready = session.Apply(target);
                check(ready.ok && !ready.waitingForShow, "a completed title no longer reports waiting");
            }
            if (target) {
                RemovePropW(target, styler::OwnerProperty);
                const auto selector = reinterpret_cast<HANDLE>(UINT_PTR(301));
                const auto result = reinterpret_cast<HANDLE>(UINT_PTR(1));
                SetPropW(target, styler::AdapterProperty, selector);
                SetPropW(target, styler::ResultProperty, result);
                SetPropW(target, styler::RequestProperty, owner);
                auto beforeShow = [&] {
                    return session.Apply(target, styler::Adapter::Automatic, styler::DefaultAppearance,
                                         styler::AttachTiming::BeforeShow);
                };
                const auto busy = beforeShow();
                check(!busy.ok && busy.waitingForShow && !session.Owns(target) &&
                          GetPropW(target, styler::RequestProperty) == owner &&
                          GetPropW(target, styler::AdapterProperty) == selector &&
                          GetPropW(target, styler::ResultProperty) == result,
                      "a live startup probe keeps its request before publishing a pending slot");
                SetPropW(target, styler::RequestProperty, target);
                const auto foreign = beforeShow();
                check(!foreign.ok && !foreign.waitingForShow && GetPropW(target, styler::RequestProperty) == target,
                      "another live request is neither replaced nor adopted");
                RemovePropW(target, styler::RequestProperty);
                check(!beforeShow().waitingForShow, "a withdrawn request does not block fallback");
                DestroyWindow(target);
            }
        }
        const auto create = styler::StartupHookProperty(EVENT_OBJECT_CREATE),
                   nameChange = styler::StartupHookProperty(EVENT_OBJECT_NAMECHANGE);
        const auto first = reinterpret_cast<HANDLE>(UINT_PTR(0x27180001)),
                   second = reinterpret_cast<HANDLE>(UINT_PTR(0x27180002));
        check(SetPropW(owner, create, first) && SetPropW(owner, nameChange, second),
              "publish distinct fixture-owned policy tokens");
        auto unchanged = [&] { return GetPropW(owner, create) == first && GetPropW(owner, nameChange) == second; };
        {
            styler::Session unrelated(owner);
            unrelated.StopStartup();
            check(unchanged(), "stopping an unwatched Session preserves another publisher's exact tokens");
        }
        check(unchanged(), "destruction of an unwatched Session preserves another publisher's exact tokens");
        {
            styler::Session invalid(owner);
            const bool started = invalid.WatchStartup(0, L"invalid target");
            const auto error = GetLastError();
            check(!started && error == ERROR_INVALID_PARAMETER && unchanged(),
                  "failed startup setup leaves another publisher's policies intact");
        }
        RemovePropW(owner, create);
        {
            styler::Session unrelated(owner);
            unrelated.StopStartup();
        }
        check(!GetPropW(owner, create) && GetPropW(owner, nameChange) == second,
              "a partial unrelated publication also survives Session teardown");
        check(RemovePropW(owner, nameChange) == second && !GetPropW(owner, create) && !GetPropW(owner, nameChange),
              "remove only this fixture's synthetic publication");
        DestroyWindow(owner);
    }
    if (registered)
        UnregisterClassW(cls.lpszClassName, instance);
    check(SetThreadDesktop(previous) && CloseDesktop(desktop), "release the owned Session isolation desktop");
    std::cout << "checks=" << checks << "; failures=" << failures << "; real-system-registration=false" << std::endl;
    return failures ? 1 : 0;
}
