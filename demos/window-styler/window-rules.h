#pragma once
#include "controller-settings.h"
#include <algorithm>
#include <iomanip>
#include <sstream>
#include <vector>

namespace styler::settings {
// Zero inherits the global value (and preserves the original for the global rule).
struct Appearance {
    unsigned theme{}, backdrop{}, corner{};
    UINT_PTR Packed() const {
        return theme | (backdrop << 4) | (corner << 8);
    }
};
struct WindowRule {
    unsigned kind{}; // 0: global, 1: exact process basename, 2: exact window class
    std::wstring pattern;
    bool inject{true};
    Appearance appearance;
};
inline bool ValidRules(const std::vector<WindowRule> &rules) {
    if (rules.empty() || rules.size() > 256 || rules.front().kind != 0)
        return false;
    for (size_t i = 0; i < rules.size(); ++i) {
        const auto &r = rules[i];
        if (r.kind > 2 || (i && (!r.kind || r.pattern.empty())) || r.pattern.size() > 256 ||
            r.pattern.find_first_of(L"\r\n\t") != std::wstring::npos || r.appearance.theme > 3 ||
            r.appearance.backdrop > 4 || r.appearance.corner > 3)
            return false;
    }
    return true;
}
inline std::wstring EncodeRules(const std::vector<WindowRule> &rules) {
    std::wostringstream stream;
    stream << 1 << L'\n';
    for (const auto &r : rules)
        stream << r.kind << L' ' << r.inject << L' ' << r.appearance.theme << L' ' << r.appearance.backdrop << L' '
               << r.appearance.corner << L' ' << std::quoted(r.pattern) << L'\n';
    return stream.str();
}
inline std::vector<WindowRule> DecodeRules(const std::wstring &text) {
    std::wistringstream stream(text);
    unsigned version{};
    if (!(stream >> version) || version != 1)
        return {};
    std::vector<WindowRule> rules;
    for (;;) {
        stream >> std::ws;
        if (stream.eof())
            break;
        WindowRule r;
        unsigned enabled{};
        if (!(stream >> r.kind >> enabled >> r.appearance.theme >> r.appearance.backdrop >> r.appearance.corner >>
              std::quoted(r.pattern)) ||
            enabled > 1 || rules.size() >= 256)
            return {};
        r.inject = enabled != 0;
        rules.push_back(std::move(r));
    }
    return ValidRules(rules) ? rules : std::vector<WindowRule>{};
}
inline std::vector<WindowRule> LoadRules(const Scope &scope) {
    DWORD bytes{}, type{};
    const auto path = scope.RegistryPath();
    auto result = RegGetValueW(HKEY_CURRENT_USER, path.c_str(), L"WindowRules", RRF_RT_REG_SZ, &type, nullptr, &bytes);
    if (result == ERROR_SUCCESS && bytes >= sizeof(wchar_t) && bytes <= 512 * 1024) {
        std::wstring text(bytes / sizeof(wchar_t), L'\0');
        if (RegGetValueW(HKEY_CURRENT_USER, path.c_str(), L"WindowRules", RRF_RT_REG_SZ, &type, text.data(), &bytes) ==
            ERROR_SUCCESS) {
            text.resize(wcsnlen(text.c_str(), text.size()));
            auto rules = DecodeRules(text);
            if (!rules.empty())
                return rules;
        }
    }
    return {WindowRule{}};
}
inline DWORD SaveRules(const Scope &scope, const std::vector<WindowRule> &rules) {
    if (!ValidRules(rules))
        return ERROR_INVALID_DATA;
    HKEY key{};
    auto result = RegCreateKeyExW(HKEY_CURRENT_USER, scope.RegistryPath().c_str(), 0, nullptr, 0, KEY_SET_VALUE,
                                  nullptr, &key, nullptr);
    if (result == ERROR_SUCCESS) {
        auto text = EncodeRules(rules);
        result = RegSetValueExW(key, L"WindowRules", 0, REG_SZ, reinterpret_cast<const BYTE *>(text.c_str()),
                                static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
    }
    return result;
}
inline std::wstring ProcessBasename(DWORD pid) {
    auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return {};
    wchar_t path[32768]{};
    DWORD size = static_cast<DWORD>(std::size(path));
    auto ok = QueryFullProcessImageNameW(process, 0, path, &size);
    CloseHandle(process);
    if (!ok)
        return {};
    std::wstring name(path, size);
    auto slash = name.find_last_of(L"\\/");
    return slash == std::wstring::npos ? name : name.substr(slash + 1);
}
inline WindowRule ResolveRule(const std::vector<WindowRule> &rules, const std::wstring &process,
                              const std::wstring &className) {
    WindowRule result = rules.empty() ? WindowRule{} : rules.front();
    // Explicit user rules customize appearance; they never supply an injector ABI.
    for (unsigned kind : {1u, 2u})
        for (const auto &r : rules)
            if (r.kind == kind && !_wcsicmp(r.pattern.c_str(), (kind == 1 ? process : className).c_str())) {
                result.inject = r.inject;
                if (r.appearance.theme)
                    result.appearance.theme = r.appearance.theme;
                if (r.appearance.backdrop)
                    result.appearance.backdrop = r.appearance.backdrop;
                if (r.appearance.corner)
                    result.appearance.corner = r.appearance.corner;
            }
    return result;
}
} // namespace styler::settings
