#include "Controls.h"
#include "../Plugin/ParameterLayout.h"

namespace zemlja::ui
{
    const Theme& themeOf (juce::Component& c)
    {
        if (auto* lf = dynamic_cast<ZemljaLookAndFeel*> (&c.getLookAndFeel())) return lf->getTheme();
        return theme (0);
    }

    void showParamMenu (ZemljaProcessor& proc, P p, juce::Component& target)
    {
        juce::PopupMenu m;
        const int cc = proc.getMidiLearnCC (p);
        m.addSectionHeader (spec (p).name);
        m.addItem (1, proc.isLearning (p) ? "Cancel MIDI Learn" : "MIDI Learn");
        m.addItem (2, cc >= 0 ? "Clear MIDI CC " + juce::String (cc) : "Clear MIDI", cc >= 0);
        m.addSeparator();
        m.addItem (3, "Reset to default");

        juce::Component::SafePointer<juce::Component> safe (&target);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target),
            [&proc, p, safe] (int r)
            {
                if (r == 1) { if (proc.isLearning (p)) proc.cancelMidiLearn(); else proc.startMidiLearn (p); }
                if (r == 2) proc.clearMidiLearn (p);
                if (r == 3)
                    if (auto* param = proc.getAPVTS().getParameter (spec (p).id))
                        param->setValueNotifyingHost (param->getDefaultValue());
                if (safe != nullptr) safe->repaint();
            });
    }

    // =========================================================================
    //  Knob
    // =========================================================================
    ParamKnob::ParamKnob (ZemljaProcessor& proc, P p, juce::String cap, int maxKnobSize)
        : processor (proc), param (p), caption (cap.isEmpty() ? juce::String (spec (p).name) : cap), maxSize (maxKnobSize)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider.setMouseDragSensitivity (220);
        slider.onRightClick = [this] { showParamMenu (processor, param, *this); };
        slider.onDragStart = [this] { showValue = true; repaint(); };
        slider.onDragEnd   = [this] { showValue = false; repaint(); };
        slider.onValueChange = [this] { if (showValue) repaint(); };
        addAndMakeVisible (slider);

        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.getAPVTS(), spec (p).id, slider);
        slider.setDoubleClickReturnValue (true, spec (p).def);
        slider.setTooltip (juce::String (spec (p).name) + "  (double-click: default, right-click: MIDI learn)");
    }

    void ParamKnob::resized()
    {
        auto r = getLocalBounds();
        const int capH = caption.trim().isEmpty() ? 0 : 14;
        const int size = std::min ({ r.getWidth(), r.getHeight() - capH - 2, maxSize });
        const int top = r.getY() + (r.getHeight() - (size + capH + 2)) / 2;
        captionArea = juce::Rectangle<int> (r.getX(), top, r.getWidth(), capH);
        slider.setBounds (r.getCentreX() - size / 2, top + capH + 2, size, size);
    }

    void ParamKnob::paint (juce::Graphics& g)
    {
        if (captionArea.isEmpty()) return;
        const auto& t = themeOf (*this);
        const bool learning = processor.isLearning (param);
        g.setFont (ZemljaLookAndFeel::font (10.0f, true));
        if (showValue)
        {
            g.setColour (t.litOn);
            g.drawFittedText (displayValue (param, (float) slider.getValue()), captionArea, juce::Justification::centred, 1);
        }
        else
        {
            g.setColour (learning ? t.litOn : t.label);
            g.drawFittedText (learning ? juce::String ("LEARN") : caption.toUpperCase(), captionArea, juce::Justification::centred, 1, 0.75f);
        }
    }

    void ParamKnob::paintOverChildren (juce::Graphics& g)
    {
        const auto& t = themeOf (*this);
        if (processor.isLearning (param))
        {
            g.setColour (t.litOn);
            g.drawEllipse (slider.getBounds().toFloat().reduced (1.0f), 1.2f);
        }
        else if (processor.getMidiLearnCC (param) >= 0)
        {
            g.setColour (t.litOn.withAlpha (0.9f));
            g.fillEllipse ((float) slider.getRight() - 5.0f, (float) slider.getY() + 1.0f, 4.0f, 4.0f);
        }
    }

    // =========================================================================
    ParamToggle::ParamToggle (ZemljaProcessor& proc, P p, juce::String cap)
        : processor (proc), param (p)
    {
        button.setButtonText ((cap.isEmpty() ? juce::String (spec (p).name) : cap).toUpperCase());
        addAndMakeVisible (button);
        button.addMouseListener (this, false);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.getAPVTS(), spec (p).id, button);
        button.setTooltip (juce::String (spec (p).name) + "  (right-click: MIDI learn)");
    }

    void ParamToggle::mouseDown (const juce::MouseEvent& e)
    {
        if (e.mods.isPopupMenu()) showParamMenu (processor, param, *this);
    }

    void ParamToggle::paintOverChildren (juce::Graphics& g)
    {
        if (processor.isLearning (param))
        {
            g.setColour (themeOf (*this).text);
            g.drawRect (getLocalBounds(), 1);
        }
    }

    // =========================================================================
    ChoiceButtons::ChoiceButtons (ZemljaProcessor& proc, P p, juce::StringArray labels, int valueOffset, bool vert)
        : param (p), offset (valueOffset), vertical (vert)
    {
        auto* param = proc.getAPVTS().getParameter (spec (p).id);
        for (int i = 0; i < labels.size(); ++i)
        {
            auto* b = buttons.add (new juce::TextButton (labels[i]));
            b->setClickingTogglesState (false);
            b->onClick = [this, i] { if (attachment) attachment->setValueAsCompleteGesture ((float) (i + offset)); };
            addAndMakeVisible (b);
        }
        attachment = std::make_unique<juce::ParameterAttachment> (*param, [this] (float v) { update (v); });
        attachment->sendInitialUpdate();
    }

    void ChoiceButtons::update (float v)
    {
        const int sel = juce::roundToInt (v) - offset;
        for (int i = 0; i < buttons.size(); ++i)
            buttons[i]->setToggleState (i == sel, juce::dontSendNotification);
    }

    int ChoiceButtons::preferredHeight() const noexcept
    {
        const int n = std::max (1, buttons.size());
        const int rows = gridCols > 0 ? (n + gridCols - 1) / gridCols : (vertical ? n : 1);
        return rows * 22 + (rows - 1) * 4;
    }

    void ChoiceButtons::resized()
    {
        // identical button sizes, evenly spaced
        const int n = std::max (1, buttons.size());
        const int gap = 4;
        if (gridCols > 0)
        {
            const int rows = (n + gridCols - 1) / gridCols;
            const int w = (getWidth() - gap * (gridCols - 1)) / gridCols;
            const int h = (getHeight() - gap * (rows - 1)) / rows;
            for (int i = 0; i < buttons.size(); ++i) buttons[i]->setBounds ((i % gridCols) * (w + gap), (i / gridCols) * (h + gap), w, h);
            return;
        }
        if (vertical)
        {
            const int h = (getHeight() - gap * (n - 1)) / n;
            for (int i = 0; i < buttons.size(); ++i) buttons[i]->setBounds (0, i * (h + gap), getWidth(), h);
        }
        else
        {
            const int w = (getWidth() - gap * (n - 1)) / n;
            for (int i = 0; i < buttons.size(); ++i) buttons[i]->setBounds (i * (w + gap), 0, w, getHeight());
        }
    }

    // =========================================================================
    ParamPushButton::ParamPushButton (ZemljaProcessor& proc, P p, juce::String text) : param (p)
    {
        button.setButtonText (text);
        auto* param = proc.getAPVTS().getParameter (spec (p).id);
        attachment = std::make_unique<juce::ParameterAttachment> (*param,
            [this] (float v) { button.setToggleState (v >= 0.5f, juce::dontSendNotification); });
        button.onClick = [this] { attachment->setValueAsCompleteGesture (button.getToggleState() ? 0.0f : 1.0f); };
        attachment->sendInitialUpdate();
        addAndMakeVisible (button);
    }

    // =========================================================================
    ParamCombo::ParamCombo (ZemljaProcessor& proc, P p) : param (p)
    {
        box.addItemList (choicesFor (p), 1);
        addAndMakeVisible (box);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.getAPVTS(), spec (p).id, box);
    }

    // =========================================================================
    //  Module with engraved title
    // =========================================================================
    Module::Module (juce::String t, int cols) : title (std::move (t)), columns (cols) {}

    void Module::add (juce::Component* c, int colSpan)
    {
        cells.push_back ({ c, colSpan });
        if (c != nullptr) addAndMakeVisible (c);
    }

    void Module::paint (juce::Graphics& g)
    {
        if (title.isNotEmpty())
            ZemljaLookAndFeel::drawEngravedTitle (g, getLocalBounds().removeFromTop (titleHeight).toFloat(), title, themeOf (*this));
    }

    void Module::resized()
    {
        auto r = getLocalBounds();
        if (title.isNotEmpty()) r.removeFromTop (titleHeight + 2);
        r = r.reduced (2, 0);
        if (customLayout) { customLayout (r); return; }

        int totalSpan = 0;
        for (auto& c : cells) totalSpan += c.span;
        const int cols = columns > 0 ? columns : std::max (1, totalSpan);
        const int rows = std::max (1, (totalSpan + cols - 1) / cols);
        const float cw = std::min ((float) r.getWidth() / (float) cols, (float) maxCellWidth);
        const float rh = (float) r.getHeight() / (float) rows;
        r.setX (r.getX() + (int) (((float) r.getWidth() - cw * (float) cols) * 0.5f));   // centre the group

        int col = 0, row = 0;
        for (auto& c : cells)
        {
            if (col + c.span > cols) { col = 0; ++row; }
            if (c.comp != nullptr)
            {
                auto cell = juce::Rectangle<float> (r.getX() + cw * (float) col, r.getY() + rh * (float) row, cw * (float) c.span, rh).toNearestInt();
                if (dynamic_cast<ParamToggle*> (c.comp) != nullptr || dynamic_cast<juce::Button*> (c.comp) != nullptr
                    || dynamic_cast<ParamPushButton*> (c.comp) != nullptr)
                    cell = cell.withSizeKeepingCentre (std::min (cell.getWidth() - 6, 64), 24);   // all switches one size
                else if (auto* cb = dynamic_cast<ChoiceButtons*> (c.comp))
                    cell = cell.withSizeKeepingCentre (std::min (cell.getWidth() - 6, 64 * c.span), std::min (cell.getHeight(), cb->preferredHeight()));
                else
                    cell = cell.reduced (2, 0);
                c.comp->setBounds (cell);
            }
            col += c.span;
            if (col >= cols) { col = 0; ++row; }
        }
    }

    // =========================================================================
    //  Patch display
    // =========================================================================
    PatchDisplay::PatchDisplay (ZemljaProcessor& proc) : processor (proc)
    {
        startTimerHz (8);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Click to browse, write, rename or delete presets");
    }

    void PatchDisplay::mouseDown (const juce::MouseEvent&) { if (onClick) onClick(); }

    void PatchDisplay::paint (juce::Graphics& g)
    {
        const auto& t = themeOf (*this);
        auto r = getLocalBounds().toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRoundedRectangle (r.translated (0, 1.5f), 3.0f);
        g.setColour (t.lcdBg);
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (juce::Colours::black);
        g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);

        auto inner = r.reduced (12.0f, 4.0f);
        const auto num = processor.getPresets().getCurrentNumber();
        auto numArea = inner.removeFromLeft (num.length() > 2 ? 62.0f : 46.0f);
        const auto mono = juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 26.0f, juce::Font::bold));
        g.setFont (mono);
        g.setColour (t.lcdText.withAlpha (0.08f));
        g.drawText (num.length() > 2 ? "888" : "88", numArea, juce::Justification::centredLeft);
        g.setColour (t.lcdText);
        g.drawText (num, numArea, juce::Justification::centredLeft);

        g.setFont (ZemljaLookAndFeel::brandFont (17.0f, ZemljaLookAndFeel::Weight::SemiBold, 0.06f));
        g.drawFittedText (processor.getPresets().getCurrentName().toUpperCase(), inner.toNearestInt(), juce::Justification::centredLeft, 1);
        g.setColour (juce::Colours::white.withAlpha (0.035f));
        g.fillRect (r.reduced (2.0f).removeFromTop (r.getHeight() * 0.45f));
    }

    // =========================================================================
    void VoiceLeds::paint (juce::Graphics& g)
    {
        const auto& t = themeOf (*this);
        const float w = (float) getWidth() / 16.0f;
        const float d = std::min (w * 0.5f, (float) getHeight() * 0.42f);
        for (int i = 0; i < 16; ++i)
        {
            const bool on = (last >> i) & 1u;
            const auto c = juce::Rectangle<float> (d, d).withCentre ({ w * ((float) i + 0.5f), (float) getHeight() * 0.5f });
            if (on) { g.setColour (t.ledOn.withAlpha (0.25f)); g.fillEllipse (c.expanded (2.0f)); }
            g.setColour (on ? t.ledOn : t.ledOff);
            g.fillEllipse (c);
            g.setColour (juce::Colours::black.withAlpha (0.7f));
            g.drawEllipse (c, 0.8f);
        }
    }

    // =========================================================================
    void BendLever::update (const juce::MouseEvent& e)
    {
        value = juce::jlimit (-1.0f, 1.0f, (e.position.x / (float) getWidth()) * 2.0f - 1.0f);
        processor.setGuiBend (value);
        repaint();
    }

    void BendLever::timerCallback()
    {
        value *= 0.55f;                         // spring back to centre
        if (std::abs (value) < 0.01f) { value = 0.0f; stopTimer(); }
        processor.setGuiBend (value);
        repaint();
    }

    void BendLever::paint (juce::Graphics& g)
    {
        const auto& t = themeOf (*this);
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        auto slot = r.withSizeKeepingCentre (r.getWidth(), 12.0f);
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.fillRoundedRectangle (slot, 4.0f);
        g.setColour (t.engrave.withAlpha (0.35f));
        g.drawVerticalLine ((int) r.getCentreX(), slot.getY() - 6.0f, slot.getY() - 1.0f);

        const float x = r.getCentreX() + value * (r.getWidth() * 0.5f - 12.0f);
        auto lever = juce::Rectangle<float> (18.0f, r.getHeight() - 2.0f).withCentre ({ x, r.getCentreY() });
        g.setGradientFill (juce::ColourGradient (t.knobRim.brighter (0.3f), lever.getX(), 0, t.knobBody, lever.getRight(), 0, false));
        g.fillRoundedRectangle (lever, 3.0f);
        g.setColour (t.knobPointer);
        g.fillRect (lever.withSizeKeepingCentre (2.0f, lever.getHeight() - 8.0f));
    }

    // =========================================================================
    void ModWheel::mouseDrag (const juce::MouseEvent& e)
    {
        value = juce::jlimit (0.0f, 1.0f, dragStart - (float) e.getDistanceFromDragStartY() / (float) getHeight());
        processor.setGuiModWheel (value);
        repaint();
    }

    void ModWheel::timerCallback()
    {
        if (! isMouseButtonDown())
        {
            const float ext = processor.getModWheelDisplay();
            if (std::abs (ext - value) > 0.004f) { value = ext; repaint(); }
        }
    }

    void ModWheel::paint (juce::Graphics& g)
    {
        const auto& t = themeOf (*this);
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.75f));
        g.fillRoundedRectangle (r, 4.0f);
        auto wheel = r.reduced (4.0f, 4.0f);
        juce::ColourGradient grad (t.knobBody, 0, wheel.getY(), t.knobBody, 0, wheel.getBottom(), false);
        grad.addColour (0.5, t.knobRim.brighter (0.3f));
        g.setGradientFill (grad);
        g.fillRoundedRectangle (wheel, 3.0f);

        const float spacing = 6.0f, offset = std::fmod (value * 120.0f, spacing);
        for (float y = wheel.getY() + offset; y < wheel.getBottom(); y += spacing)
        {
            const float rel = (y - wheel.getCentreY()) / (wheel.getHeight() * 0.5f);
            g.setColour (juce::Colours::black.withAlpha (0.2f + 0.4f * std::abs (rel)));
            g.drawHorizontalLine ((int) y, wheel.getX() + 2.0f, wheel.getRight() - 2.0f);
        }
        const float my = wheel.getBottom() - value * wheel.getHeight();
        g.setColour (t.knobPointer);
        g.fillRect (wheel.getX() + 2.0f, my - 1.0f, wheel.getWidth() - 4.0f, 2.0f);
    }

    // =========================================================================
    void LfoPad::paint (juce::Graphics& g)
    {
        const auto& t = themeOf (*this);
        const float lvl = processor.getPadLevel();
        auto r = getLocalBounds().toFloat();
        ZemljaLookAndFeel::drawBacklitPanel (g, r, down || lvl > 0.01f, false, down, t);
        g.setColour (t.litOn.withAlpha (0.55f * lvl));
        g.fillRoundedRectangle (r.reduced (2.0f).withTrimmedTop (r.getHeight() * (1.0f - lvl)), 2.5f);
        g.setColour (t.litText);
        g.setFont (ZemljaLookAndFeel::font (10.5f, true));
        g.drawFittedText ("LFO MOD", r.toNearestInt(), juce::Justification::centred, 1);
    }
}
