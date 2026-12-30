#pragma once
// Optional WinUI 1.8 host workaround. Call on the UI thread at the end of
// Window.Closed, only after the host has accepted closure. The host chooses
// a safe, existing button on this window. Never call from a title click,
// WM_CLOSE or AppWindow.Closing, which may still be cancelled.
#include <windows.h>
#include <unknwn.h>
#pragma push_macro("GetCurrentTime")
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#pragma pop_macro("GetCurrentTime")

namespace styler {
inline bool ReleaseClosingEditorFocus(winrt::Microsoft::UI::Xaml::WindowEventArgs const &args,
                                      winrt::Microsoft::UI::Xaml::Controls::TextBox const &editor,
                                      winrt::Microsoft::UI::Xaml::Controls::Button const &destination) noexcept {
    using namespace winrt::Microsoft::UI::Xaml;
    try {
        if (!args || args.Handled() || !editor || !destination || !editor.IsLoaded() ||
            editor.FocusState() == FocusState::Unfocused || !destination.IsLoaded() || !destination.IsEnabled() ||
            destination.Visibility() != Visibility::Visible || !destination.IsTabStop() || !editor.XamlRoot() ||
            editor.XamlRoot() != destination.XamlRoot())
            return false;
        return destination.Focus(FocusState::Programmatic) && editor.FocusState() == FocusState::Unfocused &&
               destination.FocusState() != FocusState::Unfocused;
    } catch (...) {
        return false;
    }
}
} // namespace styler
