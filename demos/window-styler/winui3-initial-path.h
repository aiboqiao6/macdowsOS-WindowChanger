#pragma once
// Optional host-side construction for the stock WinUI 3 1.8 TitleBar.
// Call on the XAML thread with a fresh, static, unshared PathIconSource.
// Never detach Data from a title already in use by the application.
#include <windows.h>
#include <unknwn.h>
#pragma push_macro("GetCurrentTime")
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#pragma pop_macro("GetCurrentTime")

namespace styler {
inline winrt::Microsoft::UI::Xaml::Controls::TitleBar CreateTitleBarWithInitialPath18(
    winrt::Microsoft::UI::Xaml::Controls::PathIconSource const &source) {
    namespace x = winrt::Microsoft::UI::Xaml;
    namespace c = x::Controls;
    if (!source || !source.Data())
        winrt::throw_hresult(E_INVALIDARG);
    const auto geometry = source.Data();
    c::TitleBar bar;
    bar.IconSource(source);
    // Setting IconSource and applying the template both create a PathIcon.
    // The first, unparented element must release the geometry before the
    // template can use it. Keep the source and its geometry unchanged.
    auto initial = bar.TemplateSettings().IconElement().try_as<c::PathIcon>();
    if (!initial || initial.IsLoaded() || initial.XamlRoot() || x::Media::VisualTreeHelper::GetParent(initial) ||
        initial.Data() != geometry || initial.GetBindingExpression(c::PathIcon::DataProperty()))
        winrt::throw_hresult(E_UNEXPECTED);
    initial.Data(nullptr);
    if (initial.Data() || bar.IconSource() != source || source.Data() != geometry)
        winrt::throw_hresult(E_CHANGED_STATE);
    return bar;
}
} // namespace styler
