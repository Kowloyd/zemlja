#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "UI/LookAndFeel.h"
#include "UI/Controls.h"

// =============================================================================
//  The panel is laid out once in base coordinates and scaled with an
//  AffineTransform for zoom (50-150 %), so every element stays vector-sharp
//  and proportions never change.
//
//  Base size: 19" rack width x 7U  (482.6 mm : 311.15 mm = 1.551 : 1)
//
//   header   : logo + ZEMLJA + subtitle | patch display | voices, tempo, palette, size
//   upper    : three rows of modules with engraved titles
//              LFO | VCO MODULATOR | VCO-1 | VCO-2
//              MIX | HPF | VCF | VCA
//              ENV-1 | ENV-2
//   lower    : PERFORMANCE | ARPEGGIO / ASSIGN MODE | MASTER EFFECTS | MOD MATRIX - MPE/MIDI - EXTEND
// =============================================================================
class ZemljaPanel final : public juce::Component, private juce::Timer
{
public:
    explicit ZemljaPanel (ZemljaProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void (int)> onPaletteChanged;
    std::function<void (float)> onZoomChanged;

    static constexpr int baseWidth  = 1302;
    static constexpr int baseHeight = 839;     // 7U
    static constexpr int headerH    = 80;
    static constexpr int rowY[3]    = { 90, 232, 374 };
    static constexpr int rowH       = 136;
    static constexpr int lowerY     = 522;

private:
    void timerCallback() override;
    void showPresetMenu();
    void savePresetDialog();
    void showPage (int index);
    void buildUpperRows();
    void buildLowerSection();

    template <typename T, typename... Args> T* make (Args&&... args)
    {
        auto* c = new T (std::forward<Args> (args)...);
        owned.add (c);
        return c;
    }
    juce::Component* knob (zemlja::P p, const juce::String& caption = {}, int maxSize = 54);
    juce::Component* toggle (zemlja::P p, const juce::String& caption = {});
    juce::Component* stack (std::initializer_list<juce::Component*> items);

    ZemljaProcessor& processor;
    juce::OwnedArray<juce::Component> owned;
    juce::Image logo;

    // Header
    zemlja::ui::PatchDisplay display;
    juce::TextButton prevButton { "<" }, nextButton { ">" }, saveButton { "WRITE" };
    zemlja::ui::VoiceLeds voiceLeds;
    juce::ComboBox paletteBox, zoomBox;

    // Upper rows: modules per row with their cell counts
    struct RowItem { juce::Component* module; int cells; };
    std::vector<RowItem> rows[3];

    // Lower section
    juce::Component* perfPanel = nullptr;
    juce::Component* arpPanel = nullptr;
    juce::Component* assignPanel = nullptr;
    juce::Component* fxPanel = nullptr;
    juce::OwnedArray<juce::TextButton> tabButtons;
    juce::Array<juce::Component*> pages;
    int currentPage = 0;

    juce::TooltipWindow tooltips { this, 700 };
};

class ZemljaEditor final : public juce::AudioProcessorEditor
{
public:
    explicit ZemljaEditor (ZemljaProcessor&);
    ~ZemljaEditor() override;
    void resized() override;

private:
    void applyZoom (float zoom);

    ZemljaProcessor& processor;
    zemlja::ui::ZemljaLookAndFeel lnf;
    ZemljaPanel panel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZemljaEditor)
};
