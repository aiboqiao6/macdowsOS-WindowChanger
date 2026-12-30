#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "caption-light.h"

// JUCE owns the buttons, listeners, shortcuts and window commands. Share a
// Look between document windows and keep it alive until the last one closes.
namespace styler::juce_title {
class Lamp final : public juce::Button {
    const unsigned role;
  public:
    explicit Lamp(unsigned index)
        : Button(juce::translate(index == 0 ? "Close" : index == 1 ? "Minimise" : "Maximise")), role(index) {}

    void paintButton(juce::Graphics &g, bool over, bool down) override {
        const auto *window = findParentComponentOfClass<juce::DocumentWindow>();
        const light::Face face{role, isEnabled(), window && window->isActiveWindow(), over, down};
        const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
        const int side = juce::jmin(getWidth(), getHeight());
        if (side <= 0 || scale <= 0) return;
        const int extent = juce::jmax(1, juce::roundToInt(side * scale));
        const double radius = juce::jmin(6.0, side * 0.45) * scale;
        juce::Image image(juce::Image::ARGB, extent, extent, false, juce::SoftwareImageType{});
        {
            juce::Image::BitmapData pixels(image, juce::Image::BitmapData::writeOnly);
            const double center = (extent - 1) * .5;
            for (int y = 0; y < extent; ++y) {
                auto *row = reinterpret_cast<juce::PixelARGB *>(pixels.getLinePointer(y));
                for (int x = 0; x < extent; ++x) {
                    const auto p = face.pixel(x - center, y - center, radius);
                    row[x].setARGB(juce::uint8(p >> 24), juce::uint8(p >> 16), juce::uint8(p >> 8), juce::uint8(p));
                }
            }
        }
        g.drawImage(image, getLocalBounds().toFloat());
    }
};

template<class Base = juce::LookAndFeel_V4>
class Look : public Base {
  public:
    using Base::Base;
    juce::Button *createDocumentWindowButton(int kind) override {
        using Doc = juce::DocumentWindow;
        switch (kind) {
        case Doc::closeButton:    return new Lamp(0);
        case Doc::minimiseButton: return new Lamp(1);
        case Doc::maximiseButton: return new Lamp(2);
        default: return Base::createDocumentWindowButton(kind);
        }
    }
    void positionDocumentWindowButtons(juce::DocumentWindow &, int x, int y, int w, int h,
                                       juce::Button *minimise, juce::Button *maximise,
                                       juce::Button *close, bool) override {
        const int count = int(!!close) + int(!!minimise) + int(!!maximise);
        if (!count) return;
        int left = juce::jmax(x, 8);
        const int width = juce::jmax(0, juce::jmin(20, h, (x + w - left) / count));
        for (auto *button : {close, minimise, maximise})
            if (button) {
                button->setBounds(left, y, width, h);
                left += width;
            }
    }
};

class Window : public juce::DocumentWindow {
  public:
    template<class Base>
    Window(Look<Base> &look, const juce::String &name, juce::Colour background, int buttons, bool desktop = true)
        : DocumentWindow(name, background, 0, desktop) {
        setLookAndFeel(&look);
        setTitleBarButtonsRequired(buttons, true);
    }
    // The stock DocumentWindow toggles all three buttons on activation.
    // Leave application permissions intact while retaining its menu policy.
    void activeWindowStatusChanged() override {
        juce::ResizableWindow::activeWindowStatusChanged();
        if (auto *menu = getMenuBarComponent()) menu->setEnabled(isActiveWindow());
        for (auto *button : {getCloseButton(), getMinimiseButton(), getMaximiseButton()})
            if (button) button->repaint();
    }
};
} // namespace styler::juce_title
