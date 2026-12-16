#pragma once

#include <juce_graphics/juce_graphics.h>

// =============================================================================
//  All UI colours. Two palettes; "Antracit" is the default.
//  Visual language: vintage laboratory hardware (anthracite panel, engraved
//  pearl lettering, black fluted knobs) + pale-yellow backlit buttons.
// =============================================================================
namespace zemlja::ui
{
    struct Theme
    {
        const char* name;
        juce::Colour panelTop, panelBottom;   // main panel gradient
        juce::Colour panelInset;              // recessed areas (display, matrix rows)
        juce::Colour engrave;                 // section titles + rules (engraved lettering)
        juce::Colour engraveShadow;           // 1 px dark line under engraved strokes
        juce::Colour text, label, dimLabel;   // white / control captions / hints
        juce::Colour knobBody, knobRim, knobPointer, scale;
        juce::Colour divider;
        juce::Colour lcdBg, lcdText;
        juce::Colour litOn, litOff, litText;  // backlit buttons & dropdowns
        juce::Colour ledOn, ledOff;
        juce::Colour screw;
    };

    inline const Theme& theme (int index)
    {
        // Antracit: anthracite, black, white, pearl, cashmere + pale-yellow backlight
        static const Theme antracit {
            "Antracit",
            juce::Colour (0xff2d3033), juce::Colour (0xff232629),
            juce::Colour (0xff17181a),
            juce::Colour (0xffeae6df), juce::Colour (0xff0e0f10),
            juce::Colour (0xffffffff), juce::Colour (0xffe4ddd2), juce::Colour (0xff8f8a83),
            juce::Colour (0xff111213), juce::Colour (0xff2a2b2e), juce::Colour (0xfff7f4ee), juce::Colour (0xffbdb3a4),
            juce::Colour (0xff45484c),
            juce::Colour (0xff0b0b0c), juce::Colour (0xfff3ece0),
            juce::Colour (0xfff6e6a6), juce::Colour (0xffb9ae86), juce::Colour (0xff141414),
            juce::Colour (0xfffff3cf), juce::Colour (0xff1f2022),
            juce::Colour (0xff595c60) };

        // Onyx: F2F1EE / C9C3B8 / 8C8478 / 4A4C55 / 2B3A4A
        static const Theme onyx {
            "Onyx",
            juce::Colour (0xff2b3a4a), juce::Colour (0xff222e3b),
            juce::Colour (0xff1c2530),
            juce::Colour (0xfff2f1ee), juce::Colour (0xff141a22),
            juce::Colour (0xfff2f1ee), juce::Colour (0xffc9c3b8), juce::Colour (0xff8c8478),
            juce::Colour (0xff15181d), juce::Colour (0xff2c3038), juce::Colour (0xfff2f1ee), juce::Colour (0xffc9c3b8),
            juce::Colour (0xff4a4c55),
            juce::Colour (0xff12161c), juce::Colour (0xfff2f1ee),
            juce::Colour (0xfff6e6a6), juce::Colour (0xffb9ae86), juce::Colour (0xff141414),
            juce::Colour (0xfffff3cf), juce::Colour (0xff1f2022),
            juce::Colour (0xff5d6470) };

        return index == 1 ? onyx : antracit;
    }

    inline constexpr int NumThemes = 2;
}
