#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"

namespace zemlja::ui
{
    class ZemljaLookAndFeel final : public juce::LookAndFeel_V4
    {
    public:
        enum class Weight { Light, SemiBold, ExtraBold };

        ZemljaLookAndFeel();
        void setTheme (int index);
        const Theme& getTheme() const noexcept { return *t; }

        // Black fluted knob with white dot and engraved tick scale (reference photo)
        void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                               float startAngle, float endAngle, juce::Slider&) override;

        // Pale-yellow backlit buttons (lit = active, dim = inactive)
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
        void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
        void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;

        // Backlit dropdowns
        void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override;
        void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
        juce::Font getPopupMenuFont() override;
        void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;

        // Shared drawing helpers
        static void drawBacklitPanel (juce::Graphics&, juce::Rectangle<float>, bool lit, bool over, bool down, const Theme&);
        static void drawEngravedTitle (juce::Graphics&, juce::Rectangle<float> area, const juce::String& title, const Theme&);
        static void drawScrew (juce::Graphics&, juce::Point<float> centre, float radius, float angle, const Theme&);

        static juce::Font font (float size, bool bold = false);            // UI labels (Montserrat SemiBold/Light)
        static juce::Font brandFont (float size, Weight w = Weight::ExtraBold, float tracking = -0.03f);

    private:
        const Theme* t = nullptr;
    };
}
