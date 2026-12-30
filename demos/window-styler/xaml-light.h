#pragma once
#include "caption-light.h"
#include <windows.h>
#include <unknwn.h>
#pragma push_macro("GetCurrentTime")
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.h>
#pragma pop_macro("GetCurrentTime")

namespace styler::light {
// One visual implementation for both Windows.UI.Xaml and Microsoft.UI.Xaml.
// The SDK types differ, but their button properties and shapes are equivalent.
template<class Button, class ButtonBase, class Grid, class Ellipse, class Rectangle, class Brush, class Rotation>
struct Xaml {
    static Grid Panel(Button const &button) {
        auto panel = button.Content().template as<Grid>();
        if (panel.Children().Size() == 2)
            panel = panel.Children().GetAt(1).template as<Grid>();
        return panel;
    }
    static Ellipse Dot(Button const &button) {
        return Panel(button).Children().GetAt(0).template as<Ellipse>();
    }
    static void Paint(Button const &button, unsigned role, int active = -1) noexcept {
        try {
            if (!button) return;
            auto panel = Panel(button);
            if (active >= 0) panel.Tag(winrt::box_value(active != 0));
            const Face face{role, button.IsEnabled(), winrt::unbox_value<bool>(panel.Tag()),
                            button.IsPointerOver(), button.IsPressed()};
            const auto rgb = face.fill();
            auto children = panel.Children();
            auto brush = children.GetAt(0).template as<Ellipse>().Fill().template as<Brush>();
            winrt::Windows::UI::Color color{255, BYTE(rgb >> 16), BYTE(rgb >> 8), BYTE(rgb)};
            if (brush.Color() != color) brush.Color(color);
            const bool mark = face.enabled && (face.hot || face.pressed);
            children.GetAt(1).Opacity(mark ? 1 : 0);
            children.GetAt(2).Opacity(mark && role != 1 ? 1 : 0);
        } catch (...) {}
    }
    static auto Configure(Button const &key, unsigned role, HWND frame = nullptr) {
        key.MinWidth(0);
        key.MinHeight(0);
        key.Width(20);
        key.Height(24);
        Mount(key, role, frame);
        return [weak = winrt::make_weak(key), role]() noexcept {
            if (auto button = weak.get()) Paint(button, role);
        };
    }
    static void Mount(Button const &key, unsigned role, HWND frame = nullptr) {
        if (role >= 3) throw winrt::hresult_invalid_argument();
        Grid panel;
        panel.Width(12);
        panel.Height(12);
        panel.IsHitTestVisible(false);
        Ellipse dot;
        dot.Width(12);
        dot.Height(12);
        dot.Fill(Brush{});
        panel.Children().Append(dot);
        for (int i = 0; i < 2; ++i) {
            Rectangle stroke;
            stroke.Width(7);
            stroke.Height(1.35);
            stroke.Fill(Brush(winrt::Windows::UI::Color{255, 76, 63, 49}));
            stroke.RenderTransformOrigin({.5f, .5f});
            Rotation rotation;
            rotation.Angle((role == 0 ? 45 : 0) + 90 * i);
            stroke.RenderTransform(rotation);
            panel.Children().Append(stroke);
        }
        key.Content(panel);
        auto update = [role](auto const &sender, auto const &) noexcept {
            try { Paint(sender.template as<Button>(), role); } catch (...) {}
        };
        key.IsEnabledChanged(update);
        key.RegisterPropertyChangedCallback(ButtonBase::IsPointerOverProperty(), update);
        key.RegisterPropertyChangedCallback(ButtonBase::IsPressedProperty(), update);
        const HWND foreground = GetForegroundWindow();
        Paint(key, role, frame ? foreground == frame :
              GetWindowThreadProcessId(foreground, nullptr) == GetCurrentThreadId());
    }
};
} // namespace styler::light

// Include after the platform's WinRT controls headers. Windows.UI.Xaml
// hosts do not need to install the Windows App SDK.
#ifdef WINRT_Microsoft_UI_Xaml_Controls_H
namespace styler::winui_light {
namespace x = winrt::Microsoft::UI::Xaml;
using XamlLight = styler::light::Xaml<x::Controls::Button, x::Controls::Primitives::ButtonBase,
                                    x::Controls::Grid, x::Shapes::Ellipse,
                                      x::Shapes::Rectangle, x::Media::SolidColorBrush, x::Media::RotateTransform>;
} // namespace styler::winui_light
#endif
