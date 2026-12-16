#include "LookAndFeel.h"
#include "BinaryData.h"

namespace zemlja::ui
{
    // =========================================================================
    //  Fonts: Montserrat (OFL) embedded in three weights
    // =========================================================================
    namespace
    {
        juce::Typeface::Ptr loadEmbedded (const char* fileNamePart)
        {
            for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
            {
                const juce::String original (BinaryData::getNamedResourceOriginalFilename (BinaryData::namedResourceList[i]));
                if (original.containsIgnoreCase (fileNamePart))
                {
                    int bytes = 0;
                    if (auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], bytes))
                        return juce::Typeface::createSystemTypefaceFor (data, (size_t) bytes);
                }
            }
            return {};
        }

        juce::Typeface::Ptr typeface (ZemljaLookAndFeel::Weight w)
        {
            static juce::Typeface::Ptr light  = loadEmbedded ("Montserrat-Light");
            static juce::Typeface::Ptr semi   = loadEmbedded ("Montserrat-SemiBold");
            static juce::Typeface::Ptr xbold  = loadEmbedded ("Montserrat-ExtraBold");
            switch (w)
            {
                case ZemljaLookAndFeel::Weight::Light:     return light;
                case ZemljaLookAndFeel::Weight::SemiBold:  return semi;
                case ZemljaLookAndFeel::Weight::ExtraBold: return xbold;
            }
            return {};
        }
    }

    juce::Font ZemljaLookAndFeel::brandFont (float size, Weight w, float tracking)
    {
        if (auto tf = typeface (w))
            return juce::Font (juce::FontOptions (tf).withHeight (size)).withExtraKerningFactor (tracking);
        return juce::Font (juce::FontOptions (size, w == Weight::Light ? juce::Font::plain : juce::Font::bold)).withExtraKerningFactor (tracking);
    }

    juce::Font ZemljaLookAndFeel::font (float size, bool bold)
    {
        return brandFont (size, bold ? Weight::SemiBold : Weight::Light, 0.02f);
    }

    // =========================================================================
    ZemljaLookAndFeel::ZemljaLookAndFeel() { setTheme (0); }

    void ZemljaLookAndFeel::setTheme (int index)
    {
        t = &theme (index);
        const auto menuBg = t->litOn.withMultipliedBrightness (0.97f);
        setColour (juce::Label::textColourId, t->label);
        setColour (juce::ComboBox::backgroundColourId, t->litOn);
        setColour (juce::ComboBox::textColourId, t->litText);
        setColour (juce::ComboBox::outlineColourId, t->engraveShadow);
        setColour (juce::ComboBox::arrowColourId, t->litText);
        setColour (juce::PopupMenu::backgroundColourId, menuBg);
        setColour (juce::PopupMenu::textColourId, t->litText);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, t->panelBottom);
        setColour (juce::PopupMenu::highlightedTextColourId, t->litOn);
        setColour (juce::PopupMenu::headerTextColourId, t->litText.withAlpha (0.6f));
        setColour (juce::TextButton::textColourOffId, t->litText);
        setColour (juce::TextButton::textColourOnId, t->litText);
        setColour (juce::TextButton::buttonColourId, t->litOff);
        setColour (juce::TextButton::buttonOnColourId, t->litOn);
        setColour (juce::TextEditor::backgroundColourId, t->panelInset);
        setColour (juce::TextEditor::textColourId, t->text);
        setColour (juce::TextEditor::outlineColourId, t->divider);
        setColour (juce::TextEditor::focusedOutlineColourId, t->litOn);
        setColour (juce::AlertWindow::backgroundColourId, t->panelTop);
        setColour (juce::AlertWindow::textColourId, t->text);
        setColour (juce::AlertWindow::outlineColourId, t->divider);
        setColour (juce::TooltipWindow::backgroundColourId, t->panelInset);
        setColour (juce::TooltipWindow::textColourId, t->text);
        setColour (juce::BubbleComponent::backgroundColourId, t->panelInset);
        setColour (juce::BubbleComponent::outlineColourId, t->litOn);
    }

    // =========================================================================
    //  Knob
    // =========================================================================
    void ZemljaLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                              float a0, float a1, juce::Slider& s)
    {
        const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        const float size = std::min (bounds.getWidth(), bounds.getHeight());
        const auto c = bounds.getCentre();
        const float r = size * 0.5f;
        const float angle = a0 + pos * (a1 - a0);
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        const bool stepped = s.getInterval() >= 1.0 && (s.getMaximum() - s.getMinimum()) <= 8.0;

        // ---- engraved tick scale; ticks up to the value are lit -------------------
        const int steps = stepped ? juce::roundToInt (s.getMaximum() - s.getMinimum()) : 20;
        const float centrePos = bipolar ? 0.5f : 0.0f;
        for (int i = 0; i <= steps; ++i)
        {
            const float p = (float) i / (float) std::max (1, steps);
            const float a = a0 + p * (a1 - a0);
            const bool lit = stepped ? (std::abs (p - pos) < 0.5f / std::max (1, steps))
                                     : ((p >= std::min (centrePos, pos) - 1e-4f) && (p <= std::max (centrePos, pos) + 1e-4f));
            const bool major = stepped || i % 5 == 0;
            const float rin = r * (major ? 0.84f : 0.87f), rout = r * 0.97f;
            g.setColour (lit ? t->label : t->scale.withAlpha (0.35f));
            g.drawLine ({ c.getPointOnCircumference (rin, a), c.getPointOnCircumference (rout, a) }, major ? 1.4f : 1.0f);
        }

        // ---- fluted black skirt ----------------------------------------------------
        const float skirt = r * 0.78f;
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillEllipse (c.x - skirt + 1.5f, c.y - skirt + 3.0f, skirt * 2.0f, skirt * 2.0f);

        juce::Path flutes;
        const int lobes = 12;
        for (int i = 0; i <= 96; ++i)
        {
            const float th = juce::MathConstants<float>::twoPi * (float) i / 96.0f + angle;
            const float rr = skirt * (0.955f + 0.045f * std::cos ((float) lobes * th));
            const auto pt = c.getPointOnCircumference (rr, th);
            if (i == 0) flutes.startNewSubPath (pt); else flutes.lineTo (pt);
        }
        flutes.closeSubPath();
        g.setGradientFill (juce::ColourGradient (t->knobRim, c.x - skirt * 0.5f, c.y - skirt,
                                                 t->knobBody, c.x + skirt * 0.4f, c.y + skirt, false));
        g.fillPath (flutes);
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.strokePath (flutes, juce::PathStrokeType (0.8f));

        // ---- cap ---------------------------------------------------------------------
        const float cap = skirt * 0.72f;
        juce::ColourGradient capGrad (t->knobRim.brighter (0.25f), c.x - cap * 0.3f, c.y - cap * 0.9f,
                                      t->knobBody, c.x + cap * 0.3f, c.y + cap * 0.9f, false);
        g.setGradientFill (capGrad);
        g.fillEllipse (c.x - cap, c.y - cap, cap * 2.0f, cap * 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawEllipse (c.x - cap, c.y - cap, cap * 2.0f, cap * 2.0f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawEllipse (c.x - cap + 1.0f, c.y - cap + 1.0f, cap * 2.0f - 2.0f, cap * 2.0f - 2.0f, 0.7f);

        // ---- white position dot ---------------------------------------------------------
        const auto dot = c.getPointOnCircumference (cap * 0.72f, angle);
        const float dr = std::max (1.6f, size * 0.045f);
        g.setColour (t->knobPointer);
        g.fillEllipse (dot.x - dr, dot.y - dr, dr * 2.0f, dr * 2.0f);
    }

    // =========================================================================
    //  Backlit buttons
    // =========================================================================
    void ZemljaLookAndFeel::drawBacklitPanel (juce::Graphics& g, juce::Rectangle<float> r, bool lit, bool over, bool down, const Theme& th)
    {
        r = r.reduced (1.0f);
        // bezel
        g.setColour (juce::Colours::black.withAlpha (0.65f));
        g.fillRoundedRectangle (r.expanded (1.0f).translated (0.0f, 1.0f), 3.0f);
        if (lit)
        {
            g.setColour (th.litOn.withAlpha (0.16f));                 // soft glow, never bright
            g.fillRoundedRectangle (r.expanded (2.5f), 4.0f);
        }
        auto base = lit ? th.litOn : th.litOff;
        if (over) base = base.brighter (0.06f);
        if (down) base = base.darker (0.15f);
        g.setGradientFill (juce::ColourGradient (base.brighter (lit ? 0.04f : 0.0f), r.getX(), r.getY(),
                                                 base.darker (lit ? 0.08f : 0.18f), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 2.5f);
        // diffuser highlight + inner edge
        g.setColour (juce::Colours::white.withAlpha (lit ? 0.35f : 0.12f));
        g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 2.0f, r.getRight() - 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.drawRoundedRectangle (r, 2.5f, 0.8f);
    }

    void ZemljaLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
    {
        drawBacklitPanel (g, b.getLocalBounds().toFloat(), b.getToggleState(), over, down, *t);
    }

    void ZemljaLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
    {
        auto r = b.getLocalBounds().reduced (3, 1);
        g.setColour (t->litText.withAlpha (b.getToggleState() ? 1.0f : 0.78f));
        g.setFont (font (std::min (11.0f, std::max (8.0f, (float) r.getHeight() * 0.55f)), true));
        g.drawFittedText (b.getButtonText(), r, juce::Justification::centred, 1, 0.8f);
    }

    void ZemljaLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool down)
    {
        drawBacklitPanel (g, b.getLocalBounds().toFloat(), b.getToggleState(), over, down, *t);
        g.setColour (t->litText.withAlpha (b.getToggleState() ? 1.0f : 0.78f));
        auto r = b.getLocalBounds().reduced (3, 1);
        g.setFont (font (std::min (11.0f, std::max (8.0f, (float) r.getHeight() * 0.55f)), true));
        g.drawFittedText (b.getButtonText(), r, juce::Justification::centred, 1, 0.8f);
    }

    // =========================================================================
    //  Backlit dropdowns
    // =========================================================================
    void ZemljaLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool down, int, int, int, int, juce::ComboBox& box)
    {
        drawBacklitPanel (g, juce::Rectangle<float> (0, 0, (float) w, (float) h), true, box.isMouseOver(), down, *t);
        juce::Path arrow;
        const float ax = (float) w - 10.0f, ay = (float) h * 0.5f;
        arrow.addTriangle (ax - 3.5f, ay - 1.8f, ax + 3.5f, ay - 1.8f, ax, ay + 2.5f);
        g.setColour (t->litText);
        g.fillPath (arrow);
    }

    juce::Font ZemljaLookAndFeel::getComboBoxFont (juce::ComboBox& b) { return font (std::min (11.5f, b.getHeight() * 0.55f), true); }
    juce::Font ZemljaLookAndFeel::getPopupMenuFont() { return font (13.0f, true); }

    void ZemljaLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
    {
        g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
        g.setColour (t->engraveShadow.withAlpha (0.5f));
        g.drawRect (0, 0, w, h, 1);
    }

    void ZemljaLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
    {
        label.setBounds (4, 0, box.getWidth() - 18, box.getHeight());
        label.setFont (getComboBoxFont (box));
        label.setColour (juce::Label::textColourId, t->litText);
    }

    // =========================================================================
    //  Engraved section titles (approved option A): letter-spaced caps with
    //  rules either side, drawn as an engraving (dark offset + pearl stroke)
    // =========================================================================
    void ZemljaLookAndFeel::drawEngravedTitle (juce::Graphics& g, juce::Rectangle<float> area, const juce::String& title, const Theme& th)
    {
        const auto f = brandFont (12.5f, Weight::SemiBold, 0.22f);
        const float textW = juce::GlyphArrangement::getStringWidth (f, title) + 18.0f;
        const float cy = area.getCentreY();
        const float left = area.getX() + 4.0f, right = area.getRight() - 4.0f;
        const float tx0 = area.getCentreX() - textW * 0.5f, tx1 = area.getCentreX() + textW * 0.5f;

        auto rule = [&] (float x0, float x1)
        {
            if (x1 - x0 < 4.0f) return;
            g.setColour (th.engraveShadow.withAlpha (0.8f));
            g.drawLine (x0, cy + 1.0f, x1, cy + 1.0f, 1.0f);
            g.setColour (th.engrave.withAlpha (0.55f));
            g.drawLine (x0, cy, x1, cy, 1.0f);
        };
        rule (left, tx0);
        rule (tx1, right);

        g.setFont (f);
        g.setColour (th.engraveShadow);
        g.drawText (title, area.translated (0.0f, 1.0f), juce::Justification::centred, false);
        g.setColour (th.engrave);
        g.drawText (title, area, juce::Justification::centred, false);
    }

    void ZemljaLookAndFeel::drawScrew (juce::Graphics& g, juce::Point<float> c, float r, float angle, const Theme& th)
    {
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (c.x - r, c.y - r + 1.0f, r * 2.0f, r * 2.0f);
        g.setGradientFill (juce::ColourGradient (th.screw.brighter (0.5f), c.x - r, c.y - r, th.screw.darker (0.5f), c.x + r, c.y + r, false));
        g.fillEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        const auto d = juce::Point<float> (std::cos (angle), std::sin (angle)) * (r * 0.75f);
        g.drawLine ({ c - d, c + d }, 1.2f);
    }
}
