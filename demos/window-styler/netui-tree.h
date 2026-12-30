#pragma once
#include "adapter-api.h"
#include "pe-identity.h"
#include <cstring>
#include <functional>
#include <ostream>
#include <set>
#include <string>
#include <vector>

// GUI-thread discovery, shared by the document binding and the read-only
// inspector. Legacy identities are accepted only by the latter.
namespace {
bool Read(const void *address, void *destination, size_t length) {
    SIZE_T read{};
    return address && ReadProcessMemory(GetCurrentProcess(), address, destination, length, &read) && read == length;
}
template <class T> T Value(const void *address) {
    T value{};
    Read(address, &value, sizeof(value));
    return value;
}
struct Module {
    BYTE *base{};
    size_t size{};
};
thread_local std::vector<Module> modules;
struct CaptionSelection {
    HWND root{};
    BYTE *parent{};
    BYTE *buttons[3]{}; // close, minimize, maximize/restore
    int zoomCommand{};
};
bool Inside(const void *address, size_t length = 1) {
    auto pointer = reinterpret_cast<uintptr_t>(address);
    for (auto module : modules) {
        auto base = reinterpret_cast<uintptr_t>(module.base);
        if (pointer >= base && pointer + length >= pointer && pointer + length <= base + module.size)
            return true;
    }
    return false;
}
bool Runtime(bool allowLegacy = false) {
    modules.clear();
    struct Profile {
        const wchar_t *name;
        GUID id;
    };
    const Profile current[]{
        {L"mso40uiwin32client.dll", {0xf7816cc4, 0xa051, 0x4ed9, {0x8a, 0x5f, 0xe2, 0xae, 0x57, 0x1f, 0xbe, 0x9c}}},
        {L"mso98win32client.dll", {0xaefe25ef, 0xb7cc, 0x4dba, {0xb3, 0xc8, 0x70, 0x99, 0x76, 0x9c, 0xee, 0x42}}},
        {L"mso.dll", {0xf0eec895, 0x0436, 0x419f, {0x9d, 0x0d, 0xd6, 0x49, 0x68, 0x6b, 0xeb, 0x11}}}};
    const Profile legacy[]{
        {L"mso40uiwin32client.dll", {0x2d264595, 0x7ea8, 0x4318, {0x8a, 0xa1, 0x89, 0x76, 0x91, 0xf9, 0xd8, 0xee}}},
        {L"mso98win32client.dll", {0x7da1c564, 0x0bee, 0x44f1, {0x83, 0x3b, 0x50, 0x36, 0x83, 0x82, 0x11, 0xd4}}},
        {L"mso.dll", {0x609d7177, 0x47d3, 0x4508, {0xb5, 0x9d, 0xab, 0x1f, 0xd4, 0xfb, 0x16, 0x24}}}};
    const bool latest = styler::MatchesPdb(GetModuleHandleW(current[0].name), current[0].id, 2);
    if (!latest && !allowLegacy)
        return false;
    const auto &profiles = latest ? current : legacy;
    for (const auto &profile : profiles) {
        auto handle = GetModuleHandleW(profile.name);
        if (!styler::MatchesPdb(handle, profile.id, 2))
            return false;
        auto base = reinterpret_cast<BYTE *>(handle);
        auto dos = reinterpret_cast<IMAGE_DOS_HEADER *>(base);
        auto nt = reinterpret_cast<IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
        modules.push_back({base, nt->OptionalHeader.SizeOfImage});
    }
    BYTE entry[16]{};
    constexpr BYTE expected[]{0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83,
                              0xec, 0x20, 0x48, 0x83, 0x64, 0x24, 0x48, 0x00};
    return Read(modules[0].base + 0x333d0, entry, sizeof(entry)) && !memcmp(entry, expected, sizeof(entry));
}
bool ClassName(BYTE *object, std::string &name) {
    auto table = Value<BYTE **>(object);
    if (!Inside(table, 26 * sizeof(void *)))
        return false;
    auto getter = Value<BYTE *>(table + 25);
    BYTE code[18]{};
    if (!Inside(getter, sizeof(code)) || !Read(getter, code, sizeof(code)))
        return false;
    BYTE *info{};
    int displacement{};
    if (!memcmp(code, "\x48\x8d\x05", 3) && code[7] == 0xc3) {
        memcpy(&displacement, code + 3, 4);
        info = getter + 7 + displacement;
    } else if (!memcmp(code, "\x48\x83\x79\x68\x00\x48\x8d\x05", 8) &&
               !memcmp(code + 12, "\x48\x0f\x45\x41\x68\xc3", 6)) {
        memcpy(&displacement, code + 8, 4);
        info = Value<BYTE *>(object + 0x68);
        if (!info)
            info = getter + 12 + displacement;
    }
    if (!Inside(info, 40))
        return false;
    auto label = Value<const wchar_t *>(info + 0x20);
    wchar_t text[80]{};
    if (!Inside(label, sizeof(text)) || !Read(label, text, sizeof(text)))
        return false;
    name.clear();
    for (size_t i = 0; i < 79 && text[i]; ++i) {
        if (text[i] < 32 || text[i] > 126)
            return false;
        name += static_cast<char>(text[i]);
    }
    return !name.empty();
}
bool IsOfficeNetUIWindow(HWND window) {
    wchar_t name[128]{};
    return GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId() &&
           GetClassNameW(window, name, ARRAYSIZE(name)) && wcscmp(name, L"NetUIHWND") == 0;
}

// An explicit child may still be hidden. The document adapter also needs
// the unique dormant group beneath File or inside an unopened frame.
// Never return a fallback group when the active title is ambiguous.
CaptionSelection FindOfficeCaption(HWND frame, HWND child, std::ostream *report = nullptr,
                                   CaptionSelection *hidden = nullptr, bool reading = false,
                                   CaptionSelection *hiddenReading = nullptr) {
    CaptionSelection found{}, inactive{};
    CaptionSelection dormant{};
    unsigned hiddenGroups{}, dormantGroups{};
    struct Root {
        HWND window;
        BYTE *object;
    };
    std::vector<Root> roots;
    if (child) {
        if (!IsOfficeNetUIWindow(child) || !IsChild(frame, child))
            return {};
        roots.push_back({child, reinterpret_cast<BYTE *>(GetWindowLongPtrW(child, 0))});
    } else {
        EnumChildWindows(
            frame,
            [](HWND window, LPARAM data) -> BOOL {
                if (IsOfficeNetUIWindow(window))
                    reinterpret_cast<std::vector<Root> *>(data)->push_back(
                        {window, reinterpret_cast<BYTE *>(GetWindowLongPtrW(window, 0))});
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&roots));
    }
    const bool trace = report != nullptr;
    if (trace)
        *report << "{\"pid\":" << GetCurrentProcessId() << ",\"guiThread\":" << GetCurrentThreadId()
                << ",\"layoutModified\":false,\"frameHelpers\":[";
    std::set<BYTE *> visited;
    unsigned helperCount{}, errors{}, activeGroups{};
    auto getInt = reinterpret_cast<int (*)(BYTE *, BYTE *, bool *)>(modules[0].base + 0x333d0);
    struct Helper {
        BYTE *object, *parent;
        HWND root;
        int part, command, hit;
        RECT candidate;
    };
    std::vector<Helper> helpers;
    std::function<bool(BYTE *, BYTE *, HWND, unsigned)> walk = [&](BYTE *object, BYTE *parent, HWND root,
                                                                   unsigned depth) {
        if (!object || depth > 64 || visited.size() >= 5000 || !visited.insert(object).second ||
            Value<BYTE *>(object + 8) != parent || !Inside(Value<BYTE **>(object), 26 * sizeof(void *)))
            return false;
        std::string name;
        ClassName(object, name);
        if (name == "AppFrameHelper") {
            if (helperCount++ && trace)
                *report << ',';
            auto part = getInt(object, modules[0].base + 0x837128, nullptr);
            auto command = getInt(object, modules[0].base + 0x8371a0, nullptr);
            auto hit = getInt(object, modules[0].base + 0x948250, nullptr);
            auto point = Value<POINT>(object + 0x78);
            auto size = Value<SIZE>(object + 0x80);
            helpers.push_back(
                {object, parent, root, part, command, hit, {point.x, point.y, point.x + size.cx, point.y + size.cy}});
            if (trace)
                *report << "{\"object\":" << reinterpret_cast<uintptr_t>(object)
                        << ",\"parent\":" << reinterpret_cast<uintptr_t>(parent)
                        << ",\"rootHwnd\":" << reinterpret_cast<uintptr_t>(root)
                        << ",\"rootVisible\":" << (IsWindowVisible(root) ? "true" : "false")
                        << ",\"framePart\":" << part << ",\"sysCommand\":" << command << ",\"hitTest\":" << hit
                        << ",\"localLayoutCandidate\":[" << point.x << ',' << point.y << ',' << size.cx << ','
                        << size.cy << "]}";
        }
        auto first = Value<BYTE *>(object + 0x10);
        for (auto child = first; child;) {
            if (!walk(child, object, root, depth + 1))
                return false;
            auto next = Value<BYTE *>(child + 0x18);
            if (!next)
                return Value<BYTE *>(first + 0x20) == child;
            if (Value<BYTE *>(next + 0x20) != child)
                return false;
            child = next;
        }
        return true;
    };
    for (const auto &root : roots)
        if (!walk(root.object, nullptr, root.window, 0))
            ++errors;
    const int zoomCommand = IsZoomed(frame) ? SC_RESTORE : SC_MAXIMIZE;
    // Only the reading template can omit all three local hit roles.
    // Its caller also requires a sticky action and the navigation row.

    for (const auto &candidate : helpers) {
        if (candidate.part != 1 || candidate.command != SC_MINIMIZE || IsRectEmpty(&candidate.candidate))
            continue;
        const bool active = child || styler::VisibleWithinRoot(candidate.root, frame);
        const bool dormantReading = !active && hiddenReading && candidate.hit == HTNOWHERE;
        if (!active && !hidden && !dormantReading)
            continue;
        auto matchesHit = [=](int hit, int role) {
            if (dormantReading)
                return hit == HTNOWHERE;
            return hit == role || (reading && hit == HTNOWHERE);
        };
        if (!matchesHit(candidate.hit, HTMINBUTTON))
            continue;
        unsigned counts[3]{};
        CaptionSelection group{candidate.root, candidate.parent, {}, zoomCommand};
        const int commands[]{SC_CLOSE, SC_MINIMIZE, zoomCommand};
        constexpr int hits[]{HTCLOSE, HTMINBUTTON, HTMAXBUTTON};
        for (const auto &item : helpers) {
            if (item.parent != candidate.parent || item.root != candidate.root || item.part != 1 ||
                IsRectEmpty(&item.candidate) || item.candidate.top != candidate.candidate.top ||
                item.candidate.bottom != candidate.candidate.bottom)
                continue;
            for (size_t i = 0; i < std::size(commands); ++i) {
                if (item.command != commands[i] || !matchesHit(item.hit, hits[i]))
                    continue;
                ++counts[i];
                group.buttons[i] = item.object;
            }
        }
        if (counts[0] == 1 && counts[1] == 1 && counts[2] == 1) {
            if (active) {
                ++activeGroups;
                found = group;
            } else if (dormantReading) {
                ++dormantGroups;
                dormant = group;
            } else {
                ++hiddenGroups;
                inactive = group;
            }
        }
    }
    if (trace)
        *report << "],\"helperCount\":" << helperCount << ",\"objectsVisited\":" << visited.size()
                << ",\"treeErrors\":" << errors << ",\"treeComplete\":" << (errors ? "false" : "true")
                << ",\"activeCaptionGroups\":" << activeGroups << "}\n";
    if (hiddenReading)
        *hiddenReading = !errors && dormantGroups == 1 ? dormant : CaptionSelection{};
    if (hidden)
        *hidden = !errors && activeGroups <= 1 && hiddenGroups == 1 ? inactive : CaptionSelection{};
    return !errors && activeGroups == 1 ? found : CaptionSelection{};
}
} // namespace
