#pragma once
#include "../../pe-identity.h"
#undef GetCurrentTime
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <wrl/client.h>
#include <vector>

namespace styler::research::winui {
namespace x = winrt::Microsoft::UI::Xaml;
namespace c = x::Controls;

using RootObjects = std::vector<Microsoft::WRL::ComPtr<::IInspectable>>;
using EnumerateRoots = HRESULT (*)(RootObjects &);

inline std::vector<x::Hosting::DesktopWindowXamlSource> ReadRootSources(EnumerateRoots enumerate) {
    RootObjects values;
    winrt::check_hresult(enumerate(values));
    std::vector<x::Hosting::DesktopWindowXamlSource> result;
    for (auto const &value : values) {
        winrt::Windows::Foundation::IInspectable object{nullptr};
        winrt::copy_from_abi(object, value.Get());
        if (auto source = object.try_as<x::Hosting::DesktopWindowXamlSource>())
            result.push_back(source);
    }
    return result;
}
inline bool MatchesRuntime27(HMODULE module) {
    constexpr GUID codeView{0x41eea12d, 0x41b0, 0xd03d, {0x61, 0x64, 0x8a, 0xbb, 0x28, 0x99, 0x62, 0x70}};
    return styler::MatchesPdb(module, codeView, 2);
}
// Call only for an exact x64 image identified by its CodeView GUID and age.
// DiagnosticsInterop requires a XAML core on this thread, even at first show.
template<size_t N>
inline std::vector<x::Hosting::DesktopWindowXamlSource> CheckedSources(
    HMODULE module, DWORD currentOffset, DWORD rootsOffset, const BYTE (&currentBytes)[N]) {
    const auto base = reinterpret_cast<const BYTE *>(module);
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(module);
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
    constexpr BYTE enumerateBytes[]{0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x55,
                                    0x57, 0x41, 0x56, 0x48, 0x8b, 0xec, 0x48, 0x83, 0xec, 0x40};
    if (nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        uint64_t(currentOffset) + N > nt->OptionalHeader.SizeOfImage ||
        uint64_t(rootsOffset) + sizeof(enumerateBytes) > nt->OptionalHeader.SizeOfImage)
        winrt::throw_hresult(E_NOTIMPL);
    const auto current = base + currentOffset;
    const auto enumerate = base + rootsOffset;
    if (memcmp(current, currentBytes, sizeof(currentBytes)) ||
        memcmp(enumerate, enumerateBytes, sizeof(enumerateBytes)))
        winrt::throw_hresult(E_NOTIMPL);
    if (!reinterpret_cast<void *(*)()>(current)())
        winrt::throw_hresult(E_ILLEGAL_METHOD_CALL);
    return ReadRootSources(reinterpret_cast<EnumerateRoots>(enumerate));
}

inline std::vector<x::Hosting::DesktopWindowXamlSource> ReadRuntime27Sources() {
    const auto module = GetModuleHandleW(L"Microsoft.UI.Xaml.dll");
    if (!MatchesRuntime27(module))
        winrt::throw_hresult(E_NOTIMPL);
    constexpr BYTE currentBytes[]{0x48, 0x83, 0xec, 0x28, 0x48, 0x8d, 0x4c, 0x24, 0x30,
                                  0x48, 0xc7, 0x44, 0x24, 0x30, 0, 0, 0, 0, 0xe8, 0x41, 0xf6, 0xfe, 0xff};
    return CheckedSources(module, 0x5edb8, 0x7420e8, currentBytes);
}

inline std::vector<x::Hosting::DesktopWindowXamlSource> Roots() {
    auto module = GetModuleHandleW(L"Microsoft.UI.Xaml.dll");
    if (MatchesRuntime27(module))
        return ReadRuntime27Sources();
    // App-local and shared WinUI 1.8 binaries report the same file version.
    // Neither identifies the other. Recognize only the exact framework image.
    constexpr GUID local18{0x3a43a9d5, 0x8e4c, 0xe3c0, {0x8f, 0xc4, 0x8f, 0xcb, 0xc3, 0xe3, 0x16, 0x62}};
    if (styler::MatchesPdb(module, local18, 1)) {
        constexpr BYTE current[]{0x48, 0x83, 0xec, 0x28, 0x8b, 0x0d, 0x42, 0xb0, 0xcb, 0x00, 0x83, 0xf9, 0xff,
                                 0x74, 0x1d, 0x48, 0x89, 0x5c, 0x24, 0x20, 0xff, 0x15, 0x06, 0x02, 0x98, 0x00};
        return CheckedSources(module, 0x5a210, 0x72110c, current);
    }
    constexpr GUID shared18{0x72f0bfb0, 0xe2d3, 0xcb2c, {0x5f, 0x24, 0xfe, 0x09, 0x0e, 0xae, 0x26, 0x08}};
    if (styler::MatchesPdb(module, shared18, 2)) {
        constexpr BYTE current[]{0x48, 0x83, 0xec, 0x28, 0x8b, 0x0d, 0x22, 0x0a, 0xcc, 0x00, 0x83, 0xf9, 0xff,
                                 0x74, 0x1d, 0x48, 0x89, 0x5c, 0x24, 0x20, 0xff, 0x15, 0xe6, 0x2b, 0x98, 0x00};
        return CheckedSources(module, 0x5c830, 0x7290c8, current);
    }
    constexpr GUID id{0x4acdbe85, 0xd668, 0x192e, {0xb8, 0xb6, 0xa9, 0x33, 0x4a, 0xc9, 0x1b, 0x79}};
    if (!styler::MatchesPdb(module, id))
        return {};
    constexpr BYTE bytes[]{0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x55,
                           0x57, 0x41, 0x56, 0x48, 0x8b, 0xec, 0x48, 0x83, 0xec, 0x40};
    auto address = reinterpret_cast<BYTE *>(module) + 0x731804;
    if (memcmp(address, bytes, sizeof(bytes)))
        return {};
    return ReadRootSources(reinterpret_cast<EnumerateRoots>(address));
}
inline void Candidates(x::DependencyObject const &node, std::vector<c::Grid> &list, int depth = 0, bool beforeShow = false) {
    if (!node || depth > 12)
        return;
    if (auto grid = node.try_as<c::Grid>(); grid && grid.Name() == L"PART_TitleBar" &&
        (beforeShow || grid.IsLoaded()) && grid.Visibility() == x::Visibility::Visible) {
        list.push_back(grid);
        return;
    }
    // WindowChrome can own declared content before it has loaded its
    // visual template. Follow one tree only, avoiding duplicate candidates.
    if (beforeShow) {
        if (auto host = node.try_as<c::ContentControl>()) {
            auto content = host.Content();
            if (auto item = content ? content.try_as<x::UIElement>() : nullptr) {
                Candidates(item, list, depth + 1, true);
                return;
            }
        }
        if (auto panel = node.try_as<c::Panel>()) {
            for (auto child : panel.Children())
                Candidates(child, list, depth + 1, true);
            return;
        }
    }
    const auto count = x::Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < count && list.size() < 2; i++)
        Candidates(x::Media::VisualTreeHelper::GetChild(node, i), list, depth + 1, beforeShow);
}
} // namespace styler::research::winui
