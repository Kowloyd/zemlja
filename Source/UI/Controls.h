#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../PluginProcessor.h"
#include "LookAndFeel.h"

namespace zemlja::ui
{
    const Theme& themeOf (juce::Component& c);

    // Right-click menu shared by all parameter controls: MIDI learn, clear, reset
    void showParamMenu (ZemljaProcessor& proc, P p, juce::Component& target);

    // -------------------------------------------------------------------------
    class LearnableSlider : public juce::Slider
    {
    public:
        std::function<void()> onRightClick;
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { if (onRightClick) onRightClick(); return; }
            juce::Slider::mouseDown (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::Slider::mouseDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override   { if (! e.mods.isPopupMenu()) juce::Slider::mouseUp (e); }
    };

    // Knob with its caption printed ABOVE it (panel lettering, as in the reference).
    // While dragging, the caption shows the value.
    class ParamKnob : public juce::Component
    {
    public:
        ParamKnob (ZemljaProcessor& proc, P param, juce::String caption = {}, int maxKnobSize = 54);
        void resized() override;
        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        P getParam() const noexcept { return param; }

    private:
        ZemljaProcessor& processor;
        P param;
        juce::String caption;
        int maxSize;
        LearnableSlider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        bool showValue = false;
        juce::Rectangle<int> captionArea;
    };

    // Backlit push switch for bool parameters (TRIG, SYNC, KEY FLW, LEGATO ...)
    class ParamToggle : public juce::Component
    {
    public:
        ParamToggle (ZemljaProcessor& proc, P param, juce::String caption = {});
        void resized() override { button.setBounds (getLocalBounds()); }
        void paintOverChildren (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent& e) override;
        P getParam() const noexcept { return param; }
    private:
        ZemljaProcessor& processor;
        P param;
        juce::ToggleButton button;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
    };

    // Row (or column) of equally sized backlit radio buttons
    class ChoiceButtons : public juce::Component
    {
    public:
        ChoiceButtons (ZemljaProcessor& proc, P param, juce::StringArray labels, int valueOffset = 0, bool vertical = false);
        void resized() override;
        void setGridColumns (int cols) { gridCols = cols; resized(); }   // e.g. 2 -> 2x2 block
        int  getNumButtons() const noexcept { return buttons.size(); }
        P    getParam() const noexcept { return param; }
        int  preferredHeight() const noexcept;
    private:
        void update (float v);
        juce::OwnedArray<juce::TextButton> buttons;
        std::unique_ptr<juce::ParameterAttachment> attachment;
        P param;
        int offset;
        bool vertical;
        int gridCols = 0;
    };

    // Backlit latching button bound to a bool parameter (ARP ON, HOLD, ...)
    class ParamPushButton : public juce::Component
    {
    public:
        ParamPushButton (ZemljaProcessor& proc, P param, juce::String text);
        void resized() override { button.setBounds (getLocalBounds()); }
        P getParam() const noexcept { return param; }
    private:
        P param;
        juce::TextButton button;
        std::unique_ptr<juce::ParameterAttachment> attachment;
    };

    // Backlit dropdown bound to a choice parameter
    class ParamCombo : public juce::Component
    {
    public:
        ParamCombo (ZemljaProcessor& proc, P param);
        void resized() override { box.setBounds (getLocalBounds()); }
        P getParam() const noexcept { return param; }
    private:
        P param;
        juce::ComboBox box;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
    };

    // -------------------------------------------------------------------------
    // Module with an engraved title (approved option A). Children are placed
    // in one row (or a grid of `columns`); each child may span several cells.
    class Module : public juce::Component
    {
    public:
        explicit Module (juce::String title, int columns = 0);
        void add (juce::Component* c, int colSpan = 1);    // nullptr = empty cell
        void paint (juce::Graphics&) override;
        void resized() override;
        std::function<void (juce::Rectangle<int>)> customLayout;   // overrides the grid
        int maxCellWidth = 92;                                    // keeps knobs close together
        int maxKnobForCells = 0;                                  // unused placeholder for future tuning
        static constexpr int titleHeight = 22;
    private:
        juce::String title;
        int columns;
        struct Cell { juce::Component* comp; int span; };
        std::vector<Cell> cells;
    };

    // -------------------------------------------------------------------------
    class PatchDisplay : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
    {
    public:
        explicit PatchDisplay (ZemljaProcessor& proc);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        std::function<void()> onClick;
    private:
        void timerCallback() override { repaint(); }
        ZemljaProcessor& processor;
    };

    class VoiceLeds : public juce::Component, private juce::Timer
    {
    public:
        explicit VoiceLeds (ZemljaProcessor& proc) : processor (proc) { startTimerHz (25); }
        void paint (juce::Graphics&) override;
    private:
        void timerCallback() override { const auto m = processor.getVoiceMask(); if (m != last) { last = m; repaint(); } }
        ZemljaProcessor& processor;
        uint32_t last = 0;
    };

    // ---- Performance controls -------------------------------------------------
    class BendLever : public juce::Component, private juce::Timer
    {
    public:
        explicit BendLever (ZemljaProcessor& proc) : processor (proc) { setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); }
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent& e) override { stopTimer(); update (e); }
        void mouseDrag (const juce::MouseEvent& e) override { update (e); }
        void mouseUp (const juce::MouseEvent&) override { startTimerHz (60); }
    private:
        void update (const juce::MouseEvent& e);
        void timerCallback() override;
        ZemljaProcessor& processor;
        float value = 0.0f;
    };

    class ModWheel : public juce::Component, private juce::Timer
    {
    public:
        explicit ModWheel (ZemljaProcessor& proc) : processor (proc) { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); startTimerHz (20); }
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { dragStart = value; }
        void mouseDrag (const juce::MouseEvent& e) override;
        void mouseDoubleClick (const juce::MouseEvent&) override { value = 0.0f; processor.setGuiModWheel (0.0f); repaint(); }
    private:
        void timerCallback() override;
        ZemljaProcessor& processor;
        float value = 0.0f, dragStart = 0.0f;
    };

    class LfoPad : public juce::Component, private juce::Timer
    {
    public:
        explicit LfoPad (ZemljaProcessor& proc) : processor (proc) { startTimerHz (30); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { processor.setLfoPad (true); down = true; repaint(); }
        void mouseUp (const juce::MouseEvent&) override   { processor.setLfoPad (false); down = false; repaint(); }
    private:
        void timerCallback() override { repaint(); }
        ZemljaProcessor& processor;
        bool down = false;
    };
}
