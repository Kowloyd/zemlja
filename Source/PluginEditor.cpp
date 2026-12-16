#include "PluginEditor.h"
#include "BinaryData.h"

using namespace zemlja;
using namespace zemlja::ui;

namespace
{
    const float zoomSteps[] = { 0.5f, 0.75f, 1.0f, 1.25f, 1.5f };

    // Section in the lower half: engraved title + free layout callback
    struct Panel : public juce::Component
    {
        explicit Panel (juce::String t) : title (std::move (t)) {}
        juce::String title;
        std::function<void (juce::Rectangle<int>)> layout;
        void paint (juce::Graphics& g) override
        {
            ZemljaLookAndFeel::drawEngravedTitle (g, getLocalBounds().removeFromTop (Module::titleHeight).toFloat(), title, themeOf (*this));
        }
        void resized() override { if (layout) layout (getLocalBounds().withTrimmedTop (Module::titleHeight + 4)); }
    };

    // Vertical stack of equal parts (switch pairs etc.)
    struct Stack : public juce::Component
    {
        std::vector<juce::Component*> items;
        void resized() override
        {
            const int n = std::max (1, (int) items.size());
            const int h = std::min (24, (getHeight() - 6 * (n - 1)) / n);
            const int total = h * n + 6 * (n - 1);
            int y = (getHeight() - total) / 2;
            for (auto* c : items) { c->setBounds (getLocalBounds().withY (y).withHeight (h).withSizeKeepingCentre (std::min (getWidth() - 4, 64), h)); y += h + 6; }
        }
    };

    // Horizontal group of modules with relative widths
    struct HRow : public juce::Component
    {
        std::vector<std::pair<juce::Component*, float>> items;
        void addItem (juce::Component* c, float w) { items.push_back ({ c, w }); addAndMakeVisible (c); }
        void resized() override
        {
            float total = 0; for (auto& i : items) total += i.second;
            auto r = getLocalBounds();
            const int gap = 8;
            const float avail = (float) (r.getWidth() - gap * ((int) items.size() - 1));
            for (auto& i : items) { i.first->setBounds (r.removeFromLeft ((int) (avail * i.second / total))); r.removeFromLeft (gap); }
        }
    };

    // Vertical group with relative heights
    struct VCol : public juce::Component
    {
        std::vector<std::pair<juce::Component*, float>> items;
        void addItem (juce::Component* c, float h) { items.push_back ({ c, h }); addAndMakeVisible (c); }
        void resized() override
        {
            float total = 0; for (auto& i : items) total += i.second;
            auto r = getLocalBounds();
            const int gap = 4;
            const float avail = (float) (r.getHeight() - gap * ((int) items.size() - 1));
            for (auto& i : items) { i.first->setBounds (r.removeFromTop ((int) (avail * i.second / total))); r.removeFromTop (gap); }
        }
    };

    struct Caption : juce::Component
    {
        juce::String text;
        explicit Caption (juce::String t) : text (std::move (t)) { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override
        {
            g.setColour (themeOf (*this).label);
            g.setFont (ZemljaLookAndFeel::font (9.5f, true));
            g.drawText (text, getLocalBounds(), juce::Justification::centred);
        }
    };

    // Lays out equally sized buttons in fixed slots (same size across rows)
    void slotRow (juce::Rectangle<int> r, std::initializer_list<juce::Component*> comps, int slots, int gap = 4)
    {
        const int w = (r.getWidth() - gap * (slots - 1)) / slots;
        int i = 0;
        for (auto* c : comps) { if (c) c->setBounds (r.getX() + i * (w + gap), r.getY(), w, r.getHeight()); ++i; }
    }

    juce::String byLine() { return juce::String (juce::CharPointer_UTF8 ("by fiftONE\xc2\xb3")); }
}

// =============================================================================
juce::Component* ZemljaPanel::knob (P p, const juce::String& caption, int maxSize) { return make<ParamKnob> (processor, p, caption, maxSize); }
juce::Component* ZemljaPanel::toggle (P p, const juce::String& caption)            { return make<ParamToggle> (processor, p, caption); }

juce::Component* ZemljaPanel::stack (std::initializer_list<juce::Component*> items)
{
    auto* s = make<Stack>();
    for (auto* c : items) { s->items.push_back (c); s->addAndMakeVisible (c); }
    return s;
}

ZemljaPanel::ZemljaPanel (ZemljaProcessor& p)
    : processor (p), display (p), voiceLeds (p)
{
    logo = juce::ImageCache::getFromMemory (BinaryData::zemlja_logo_png, BinaryData::zemlja_logo_pngSize);

    // ---- Header ----------------------------------------------------------------------
    addAndMakeVisible (display);
    display.onClick = [this] { showPresetMenu(); };
    for (auto* b : { &prevButton, &nextButton, &saveButton }) addAndMakeVisible (b);
    prevButton.onClick = [this] { processor.getPresets().loadPrevious(); };
    nextButton.onClick = [this] { processor.getPresets().loadNext(); };
    saveButton.onClick = [this] { savePresetDialog(); };
    prevButton.setTooltip ("Previous preset");
    nextButton.setTooltip ("Next preset");
    saveButton.setTooltip ("Save the current sound into user memory (A11-E88)");
    addAndMakeVisible (voiceLeds);

    for (int i = 0; i < ui::NumThemes; ++i) paletteBox.addItem (ui::theme (i).name, i + 1);
    paletteBox.setSelectedId (processor.getUiPalette() + 1, juce::dontSendNotification);
    paletteBox.onChange = [this] { if (onPaletteChanged) onPaletteChanged (paletteBox.getSelectedId() - 1); };
    paletteBox.setTooltip ("Panel colours");
    addAndMakeVisible (paletteBox);

    for (int i = 0; i < (int) std::size (zoomSteps); ++i)
        zoomBox.addItem (juce::String (juce::roundToInt (zoomSteps[i] * 100)) + "%", i + 1);
    zoomBox.onChange = [this] { if (onZoomChanged) onZoomChanged (zoomSteps[zoomBox.getSelectedId() - 1]); };
    zoomBox.setTooltip ("Interface size (you can also drag the bottom-right corner)");
    addAndMakeVisible (zoomBox);
    timerCallback();   // show the current size immediately

    buildUpperRows();
    buildLowerSection();

    setSize (baseWidth, baseHeight);
    startTimerHz (10);
}

// =============================================================================
//  Upper section: three rows of modules
// =============================================================================
void ZemljaPanel::buildUpperRows()
{
    auto module = [this] (int row, const char* title, int cells)
    {
        auto* m = make<Module> (title);
        rows[row].push_back ({ m, cells });
        addAndMakeVisible (m);
        return m;
    };

    // Row 1 ----------------------------------------------------------------------------
    auto* lfo = module (0, "LFO", 5);
    lfo->add (knob (P::Lfo1Rate, "Rate")); lfo->add (knob (P::Lfo1Delay, "Delay")); lfo->add (knob (P::Lfo1Division, "Beat"));
    lfo->add (knob (P::Lfo1Wave, "Wave")); lfo->add (stack ({ toggle (P::Lfo1KeyTrig, "Trig"), toggle (P::Lfo1Sync, "Sync") }));

    auto* vmod = module (0, "VCO MODULATOR", 5);
    vmod->add (knob (P::VcoModLfo, "LFO Mod")); vmod->add (knob (P::VcoModEnv, "Env Mod")); vmod->add (knob (P::VcoModDest, "VCO-1/2"));
    vmod->add (knob (P::PwmAmount, "PW Mod"));  vmod->add (knob (P::PwmSource, "PWM Src"));

    auto* vco1 = module (0, "VCO-1", 3);
    vco1->add (knob (P::Vco1CrossMod, "X-Mod")); vco1->add (knob (P::Vco1Range, "Range")); vco1->add (knob (P::Vco1Wave, "Wave"));

    auto* vco2 = module (0, "VCO-2", 4);
    vco2->add (knob (P::Vco2Range, "Range")); vco2->add (knob (P::Vco2Fine, "Fine")); vco2->add (knob (P::Vco2Wave, "Wave"));
    vco2->add (stack ({ toggle (P::Vco2Sync, "Sync"), toggle (P::Vco2LowFreq, "Low F") }));

    // Row 2 ----------------------------------------------------------------------------
    auto* mix = module (1, "MIX", 1);
    mix->add (knob (P::SourceMix, "Source"));

    auto* hpf = module (1, "HPF", 1);
    hpf->add (knob (P::HpfCutoff, "Cutoff"));

    auto* vcf = module (1, "VCF", 8);
    vcf->add (knob (P::VcfCutoff, "Cutoff")); vcf->add (knob (P::VcfResonance, "Res")); vcf->add (knob (P::VcfEnvMod, "Env Mod"));
    vcf->add (knob (P::VcfEnvSelect, "ENV-1/2")); vcf->add (knob (P::VcfLfoMod, "LFO Mod")); vcf->add (knob (P::VcfKeyFollow, "Key Flw"));
    vcf->add (knob (P::VcfSlope, "Slope")); vcf->add (knob (P::VcfDrive, "Drive"));

    auto* vca = module (1, "VCA", 2);
    vca->add (knob (P::VcaLevel, "Level")); vca->add (knob (P::VcaLfoMod, "LFO Mod"));

    // Row 3 ----------------------------------------------------------------------------
    auto* env1 = module (2, "ENV-1", 6);
    env1->add (knob (P::Env1Attack, "A")); env1->add (knob (P::Env1Decay, "D")); env1->add (knob (P::Env1Sustain, "S")); env1->add (knob (P::Env1Release, "R"));
    env1->add (stack ({ toggle (P::Env1KeyFollow, "Key Flw") }));
    env1->add (make<ChoiceButtons> (processor, P::Env1Polarity, juce::StringArray { "NORMAL", "INVERT" }, 0, true));

    auto* env2 = module (2, "ENV-2", 5);
    env2->add (knob (P::Env2Attack, "A")); env2->add (knob (P::Env2Decay, "D")); env2->add (knob (P::Env2Sustain, "S")); env2->add (knob (P::Env2Release, "R"));
    env2->add (stack ({ toggle (P::Env2KeyFollow, "Key Flw") }));
}

// =============================================================================
//  Lower section
// =============================================================================
void ZemljaPanel::buildLowerSection()
{
    // ---- PERFORMANCE (narrow): LFO MOD pad, mod wheel, bender, sensitivities -------------
    {
        auto* perf = make<Panel> ("PERFORMANCE");
        auto* pad = make<LfoPad> (processor);
        auto* wheel = make<ModWheel> (processor);
        auto* lever = make<BendLever> (processor);
        auto* capWheel = make<Caption> ("MOD");
        auto* capBend = make<Caption> ("BENDER");
        auto* capTo = make<Caption> ("BEND TO");
        auto* capPorta = make<Caption> ("PORTAMENTO");
        auto* bendTo = make<ChoiceButtons> (processor, P::BendTarget, juce::StringArray { "VCO-1", "VCO-2", "BOTH" });
        auto* porta = make<ChoiceButtons> (processor, P::PortaMode, juce::StringArray { "OFF", "ON", "LEG" });
        juce::Component* knobs[] = { knob (P::BendRange, "VCO Bend", 40), knob (P::BendVcf, "VCF Bend", 40), knob (P::PortaTime, "Porta", 40),
                                     knob (P::WheelVco, "LFO>VCO", 40), knob (P::WheelVcf, "LFO>VCF", 40), knob (P::LfoModRise, "Rise", 40),
                                     knob (P::MasterVolume, "Volume", 40), knob (P::MasterTune, "Tune", 40) };
        for (auto* c : std::initializer_list<juce::Component*> { pad, wheel, lever, capWheel, capBend, capTo, capPorta, bendTo, porta }) perf->addAndMakeVisible (c);
        for (auto* k : knobs) perf->addAndMakeVisible (k);

        perf->layout = [=] (juce::Rectangle<int> r)
        {
            auto left = r.removeFromLeft (74);
            pad->setBounds (left.removeFromTop (24));
            left.removeFromTop (6);
            auto bend = left.removeFromBottom (40);
            capBend->setBounds (bend.removeFromBottom (12));
            lever->setBounds (bend);
            left.removeFromBottom (4);
            capWheel->setBounds (left.removeFromBottom (12));
            wheel->setBounds (left.withSizeKeepingCentre (30, left.getHeight()));

            r.removeFromLeft (8);
            capTo->setBounds (r.removeFromTop (12));
            bendTo->setBounds (r.removeFromTop (22));
            auto bottom = r.removeFromBottom (36);
            capPorta->setBounds (bottom.removeFromTop (12));
            porta->setBounds (bottom.removeFromTop (22));
            r.reduce (0, 2);
            const int cw = r.getWidth() / 3, rh = r.getHeight() / 3;
            for (int i = 0; i < 8; ++i)
                knobs[i]->setBounds (r.getX() + (i % 3) * cw, r.getY() + (i / 3) * rh, cw, rh);
        };
        perfPanel = perf;
        addAndMakeVisible (perf);
    }

    // ---- ARPEGGIO -----------------------------------------------------------------------------
    {
        auto* arp = make<Panel> ("ARPEGGIO");
        auto* on    = make<ParamPushButton> (processor, P::ArpOn, "ON");
        auto* sync  = make<ParamPushButton> (processor, P::ArpSync, "SYNC");
        auto* range = make<ChoiceButtons> (processor, P::ArpRange, juce::StringArray { "1", "2", "3", "4" }, 1);
        auto* mode  = make<ChoiceButtons> (processor, P::ArpMode, juce::StringArray { "UP", "DOWN", "U&D", "RAND", "PLAY" });
        auto* rate = knob (P::ArpRate, "Rate", 44); auto* beat = knob (P::ArpDivision, "Beat", 44); auto* gate = knob (P::ArpGate, "Gate", 44);
        for (auto* c : std::initializer_list<juce::Component*> { on, sync, range, mode, rate, beat, gate }) arp->addAndMakeVisible (c);
        arp->layout = [=] (juce::Rectangle<int> r)
        {
            // two aligned button rows, 6 equal slots each
            const int slots = 6, gap = 4, bw = (r.getWidth() - gap * (slots - 1)) / slots;
            auto row1 = r.removeFromTop (22);
            slotRow (row1, { on, sync }, slots, gap);
            range->setBounds (row1.getX() + 2 * (bw + gap), row1.getY(), 4 * bw + 3 * gap, 22);
            r.removeFromTop (5);
            auto row2 = r.removeFromTop (22);
            mode->setBounds (row2.getX(), row2.getY(), 5 * bw + 4 * gap, 22);
            r.removeFromTop (2);
            const int w = r.getWidth() / 3;
            rate->setBounds (r.removeFromLeft (w)); beat->setBounds (r.removeFromLeft (w)); gate->setBounds (r);
        };
        arpPanel = arp;
        addAndMakeVisible (arp);
    }

    // ---- ASSIGN MODE (with HOLD and LEGATO as equal backlit buttons) -----------------------
    {
        auto* as = make<Panel> ("ASSIGN MODE");
        auto* modes  = make<ChoiceButtons> (processor, P::AssignMode, juce::StringArray { "SOLO", "UNISON", "POLY 1", "POLY 2" });
        auto* hold   = make<ParamPushButton> (processor, P::Hold, "HOLD");
        auto* legato = toggle (P::Legato, "LEGATO");   // acts in SOLO mode: no envelope retrigger on overlapping notes
        auto* voices = knob (P::Polyphony, "Voices", 44); auto* uni = knob (P::UnisonVoices, "Unison", 44);
        auto* det = knob (P::UnisonDetune, "Detune", 44); auto* spread = knob (P::StereoSpread, "Spread", 44);
        for (auto* c : std::initializer_list<juce::Component*> { modes, hold, legato, voices, uni, det, spread }) as->addAndMakeVisible (c);
        as->layout = [=] (juce::Rectangle<int> r)
        {
            const int slots = 4, gap = 4;
            modes->setBounds (r.removeFromTop (22));
            r.removeFromTop (5);
            slotRow (r.removeFromTop (22), { hold, legato }, slots, gap);
            r.removeFromTop (2);
            const int w = r.getWidth() / 4;
            voices->setBounds (r.removeFromLeft (w)); uni->setBounds (r.removeFromLeft (w)); det->setBounds (r.removeFromLeft (w)); spread->setBounds (r);
        };
        assignPanel = as;
        addAndMakeVisible (as);
    }

    // ---- MASTER EFFECTS (enlarged): three rows of modules ---------------------------------
    {
        auto* fx = make<Panel> ("MASTER EFFECTS");
        auto* col = make<VCol>();

        auto* delay = make<Module> ("DELAY", 8);
        delay->maxCellWidth = 70;
        delay->add (make<ChoiceButtons> (processor, P::DelayMode, juce::StringArray { "TAPE", "DIGITAL", "LOFI" }, 0, true));
        delay->add (knob (P::DelayTime, "Time", 46)); delay->add (knob (P::DelayFeedback, "Fdbk", 46)); delay->add (knob (P::DelayMix, "Mix", 46));
        delay->add (knob (P::DelayTone, "Tone", 46)); delay->add (knob (P::DelayChar, "Charact", 46)); delay->add (knob (P::DelayDivision, "Beat", 46));
        delay->add (stack ({ toggle (P::DelaySync, "Sync"), toggle (P::DelayPingPong, "Ping") }));

        auto* rowB = make<HRow>();
        auto* dist = make<Module> ("DISTORTION", 5); dist->maxCellWidth = 70;
        dist->add (knob (P::OdDrive, "Drive", 46)); dist->add (knob (P::DistMix, "Mix", 46));
        dist->add (knob (P::DistLow, "Low", 46)); dist->add (knob (P::DistMid, "Mid", 46)); dist->add (knob (P::DistHigh, "High", 46));
        auto* tape = make<Module> ("TAPE", 3); tape->maxCellWidth = 70;
        tape->add (knob (P::Saturation, "Drive", 46)); tape->add (knob (P::TapeTone, "Tone", 46)); tape->add (knob (P::TapeWow, "Wow", 46));
        rowB->addItem (dist, 5.0f); rowB->addItem (tape, 3.0f);

        auto* rowC = make<HRow>();
        auto* chorus = make<Module> ("CHORUS", 3); chorus->maxCellWidth = 70;
        auto* chModes = make<ChoiceButtons> (processor, P::ChorusMode, juce::StringArray { "OFF", "I", "II", "I+II" });
        chModes->setGridColumns (2);
        chorus->add (chModes, 2); chorus->add (knob (P::ChorusMix, "Mix", 46));
        auto* rev = make<Module> ("REVERB", 5); rev->maxCellWidth = 70;
        rev->add (knob (P::ReverbMix, "Mix", 46)); rev->add (knob (P::ReverbTime, "Time", 46)); rev->add (knob (P::ReverbSize, "Size", 46));
        rev->add (knob (P::ReverbLowCut, "Lo Cut", 46)); rev->add (knob (P::ReverbHighCut, "Hi Cut", 46));
        rowC->addItem (chorus, 3.0f); rowC->addItem (rev, 5.0f);

        col->addItem (delay, 1.25f); col->addItem (rowB, 1.0f); col->addItem (rowC, 1.0f);
        fx->addAndMakeVisible (col);
        fx->layout = [col] (juce::Rectangle<int> r) { col->setBounds (r); };
        fxPanel = fx;
        addAndMakeVisible (fx);
    }

    // ---- Tab pages (narrow): MOD MATRIX | MPE / MIDI | EXTEND ------------------------------
    {
        struct MatrixPage : juce::Component
        {
            std::vector<std::array<juce::Component*, 4>> rows;
            void resized() override
            {
                auto r = getLocalBounds();
                r.removeFromTop (16);
                const int rh = r.getHeight() / 8;
                for (size_t i = 0; i < rows.size(); ++i)
                {
                    auto rr = r.removeFromTop (rh);
                    rr.removeFromLeft (14);
                    const int w = rr.getWidth();
                    rows[i][0]->setBounds (rr.removeFromLeft ((int) (w * 0.34f)).withSizeKeepingCentre ((int) (w * 0.34f) - 3, 22));
                    rows[i][1]->setBounds (rr.removeFromLeft ((int) (w * 0.34f)).withSizeKeepingCentre ((int) (w * 0.34f) - 3, 22));
                    rows[i][2]->setBounds (rr.removeFromLeft ((int) (w * 0.12f)).withSizeKeepingCentre ((int) (w * 0.12f), rh));
                    rows[i][3]->setBounds (rr.withSizeKeepingCentre (rr.getWidth() - 3, 22));
                }
            }
            void paint (juce::Graphics& g) override
            {
                const auto& t = themeOf (*this);
                g.setFont (ZemljaLookAndFeel::font (9.5f, true));
                g.setColour (t.label);
                const int x = 14, w = getWidth() - 14;
                g.drawText ("SOURCE", x, 0, (int) (w * 0.34f), 14, juce::Justification::centred);
                g.drawText ("DESTINATION", x + (int) (w * 0.34f), 0, (int) (w * 0.34f), 14, juce::Justification::centred);
                g.drawText ("AMT", x + (int) (w * 0.68f), 0, (int) (w * 0.12f), 14, juce::Justification::centred);
                g.drawText ("MODE", x + (int) (w * 0.80f), 0, (int) (w * 0.20f), 14, juce::Justification::centred);
                const int rh = (getHeight() - 16) / 8;
                for (int i = 0; i < 8; ++i)
                    g.drawText (juce::String (i + 1), 0, 16 + i * rh, 14, rh, juce::Justification::centred);
            }
        };
        auto* m = make<MatrixPage>();
        for (int s = 0; s < NumModSlots; ++s)
        {
            std::array<juce::Component*, 4> row { make<ParamCombo> (processor, modSlotParam (s, 0)), make<ParamCombo> (processor, modSlotParam (s, 1)),
                                                 make<ParamKnob> (processor, modSlotParam (s, 2), " ", 26), make<ParamCombo> (processor, modSlotParam (s, 3)) };
            for (auto* c : row) m->addAndMakeVisible (c);
            m->rows.push_back (row);
        }
        pages.add (m);

        // MPE / MIDI
        auto* mpeCol = make<VCol>();
        auto* mpe = make<Module> ("MPE", 5); mpe->maxCellWidth = 60;
        mpe->add (stack ({ toggle (P::MpeEnabled, "MPE") })); mpe->add (knob (P::MpeZone, "Zone", 38)); mpe->add (knob (P::MpeChannels, "Chans", 38));
        mpe->add (knob (P::MpeNoteBend, "Note Bnd", 38)); mpe->add (knob (P::MpeMasterBend, "Mst Bnd", 38));
        auto* vel = make<Module> ("VELOCITY", 2); vel->maxCellWidth = 60;
        vel->add (knob (P::VelToAmp, "> VCA", 38)); vel->add (knob (P::VelToVcf, "> VCF", 38));
        auto* midi = make<Module> ("MIDI / SYNC", 4); midi->maxCellWidth = 60;
        midi->add (knob (P::ClockSource, "Clock", 38)); midi->add (knob (P::Tempo, "Tempo", 38));
        midi->add (stack ({ toggle (P::SendClock, "Clk Out") })); midi->add (knob (P::MidiOut, "MIDI Out", 38));
        mpeCol->addItem (mpe, 1.0f); mpeCol->addItem (vel, 1.0f); mpeCol->addItem (midi, 1.0f);
        pages.add (mpeCol);

        // EXTEND
        auto* ext = make<VCol>();
        auto* l2 = make<Module> ("LFO-2", 5); l2->maxCellWidth = 60;
        l2->add (knob (P::Lfo2Rate, "Rate", 34)); l2->add (knob (P::Lfo2Delay, "Delay", 34)); l2->add (knob (P::Lfo2Wave, "Wave", 34));
        l2->add (knob (P::Lfo2Division, "Beat", 34)); l2->add (stack ({ toggle (P::Lfo2KeyTrig, "Trig"), toggle (P::Lfo2Sync, "Sync") }));
        auto* rowE = make<HRow>();
        auto* e3 = make<Module> ("ENV-3", 4); e3->maxCellWidth = 44;
        e3->add (knob (P::Env3Attack, "A", 34)); e3->add (knob (P::Env3Decay, "D", 34)); e3->add (knob (P::Env3Sustain, "S", 34)); e3->add (knob (P::Env3Release, "R", 34));
        auto* src = make<Module> ("SUB / NOISE", 3); src->maxCellWidth = 44;
        src->add (knob (P::SubLevel, "Sub", 34)); src->add (knob (P::NoiseLevel, "Noise", 34)); src->add (knob (P::NoiseColor, "Color", 34));
        rowE->addItem (e3, 4.0f); rowE->addItem (src, 3.0f);
        auto* chord = make<Module> ("CHORD MEMORY", 6); chord->maxCellWidth = 50;
        auto* learn = make<juce::TextButton> ("LEARN");
        learn->setTooltip ("Hold a chord on your keyboard, then press LEARN");
        learn->onClick = [this] { processor.getEngine().requestChordLearn(); };
        chord->add (stack ({ toggle (P::ChordOn, "On"), learn }));
        chord->add (knob (P::Chord1, "Note 1", 34)); chord->add (knob (P::Chord2, "Note 2", 34)); chord->add (knob (P::Chord3, "Note 3", 34));
        chord->add (knob (P::Chord4, "Note 4", 34)); chord->add (knob (P::Chord5, "Note 5", 34));
        auto* vint = make<Module> ("VINTAGE / OUTPUT", 4); vint->maxCellWidth = 60;
        vint->add (knob (P::Drift, "Drift", 34)); vint->add (knob (P::VoiceVariation, "Variation", 34));
        vint->add (knob (P::Oversampling, "Oversmpl", 34)); vint->add (knob (P::StereoWidth, "Width", 34));
        ext->addItem (l2, 1.0f); ext->addItem (rowE, 1.0f); ext->addItem (chord, 1.0f); ext->addItem (vint, 1.0f);
        pages.add (ext);

        const char* tabNames[] = { "MOD MATRIX", "MPE / MIDI", "EXTEND" };
        for (int i = 0; i < 3; ++i)
        {
            auto* b = tabButtons.add (new juce::TextButton (tabNames[i]));
            b->onClick = [this, i] { showPage (i); };
            addAndMakeVisible (b);
        }
        for (auto* pg : pages) addChildComponent (pg);
        showPage (0);
       #if ZEMLJA_DEV_TOOLS   // developer builds only: open a given tab for automated screenshots
        if (auto* e = std::getenv ("ZEMLJA_PAGE")) showPage (juce::jlimit (0, 2, std::atoi (e)));
       #endif
    }
}

void ZemljaPanel::showPage (int index)
{
    currentPage = index;
    for (int i = 0; i < pages.size(); ++i) pages[i]->setVisible (i == index);
    for (int i = 0; i < tabButtons.size(); ++i) tabButtons[i]->setToggleState (i == index, juce::dontSendNotification);
}

void ZemljaPanel::timerCallback()
{
    const float z = processor.getUiZoom();
    int closest = 1;
    for (int i = 0; i < (int) std::size (zoomSteps); ++i)
        if (std::abs (zoomSteps[i] - z) < std::abs (zoomSteps[closest - 1] - z)) closest = i + 1;
    zoomBox.setSelectedId (closest, juce::dontSendNotification);
    repaint();
}

namespace
{
    void showError (const juce::Result& r)
    {
        if (r.failed())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "ZEMLJA", r.getErrorMessage());
    }

    // Asks "are you sure?" and runs `onYes` only on confirmation
    void confirm (const juce::String& title, const juce::String& text, const juce::String& yes, std::function<void()> onYes)
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle (title).withMessage (text)
                                          .withButton (yes).withButton ("Cancel"),
                                      [onYes] (int result) { if (result == 1 && onYes) onYes(); });
    }

    // Bank (A..E) + slot (11..88) pickers showing what is stored where
    void addSlotPickers (juce::AlertWindow& w, PresetManager& pm, int defaultSlot)
    {
        juce::StringArray banks;
        for (int b = 0; b < PresetManager::NumUserBanks; ++b) banks.add (juce::String ("Bank ") + "ABCDE"[b]);
        w.addComboBox ("bank", banks, "User bank:");
        w.addComboBox ("slot", {}, "Patch number:");
        auto* bankBox = w.getComboBoxComponent ("bank");
        auto* slotBox = w.getComboBoxComponent ("slot");

        auto fillSlots = [&pm, bankBox, slotBox] (int selectSlot)
        {
            slotBox->clear (juce::dontSendNotification);
            const int bank = bankBox->getSelectedItemIndex();
            for (int i = 0; i < PresetManager::SlotsPerBank; ++i)
            {
                const int slot = PresetManager::slotFromIndex (bank * PresetManager::SlotsPerBank + i);
                const auto used = pm.getUserSlotName (slot);
                slotBox->addItem (PresetManager::slotLabel (slot) + (used.isEmpty() ? "   (empty)" : "   " + used), slot);
            }
            slotBox->setSelectedId (selectSlot > 0 ? selectSlot : PresetManager::slotFromIndex (bank * PresetManager::SlotsPerBank), juce::dontSendNotification);
        };
        bankBox->setSelectedItemIndex (PresetManager::bankOf (defaultSlot), juce::dontSendNotification);
        fillSlots (defaultSlot);
        bankBox->onChange = [fillSlots] { fillSlots (0); };
    }
}

void ZemljaPanel::showPresetMenu()
{
    auto& pm = processor.getPresets();
    pm.refresh();
    const auto& entries = pm.getEntries();

    juce::PopupMenu menu;
    std::map<juce::String, juce::PopupMenu> factoryBanks;
    juce::StringArray order;
    juce::PopupMenu userBanks[PresetManager::NumUserBanks];
    int userCount[PresetManager::NumUserBanks] = {};

    for (int i = 0; i < entries.size(); ++i)
    {
        const auto& e = entries.getReference (i);
        const bool ticked = i == pm.getCurrentIndex();
        if (e.factory)
        {
            if (! factoryBanks.count (e.category)) order.add (e.category);
            factoryBanks[e.category].addItem (i + 1, e.number + "   " + e.name, true, ticked);
        }
        else
        {
            const int bank = e.slot ? PresetManager::bankOf (e.slot) : 0;
            userBanks[bank].addItem (i + 1, e.number + "   " + e.name, true, ticked);
            ++userCount[bank];
        }
    }

    juce::PopupMenu factory;
    for (auto& c : order)
    {
        juce::String title = c;
        if (c.startsWith ("Bank ")) { const int b = c.getTrailingIntValue(); title = c + "   (" + juce::String (b * 10 + 1) + "-" + juce::String (b * 10 + 8) + ")"; }
        factory.addSubMenu (title, factoryBanks[c]);
    }
    menu.addSectionHeader ("FACTORY");
    menu.addSubMenu ("Factory presets (11-88)", factory);
    menu.addSectionHeader ("USER  (" + juce::String (pm.getNumUserPresets()) + " / " + juce::String (PresetManager::UserCapacity) + ")");
    for (int b = 0; b < PresetManager::NumUserBanks; ++b)
        menu.addSubMenu (juce::String ("User bank ") + "ABCDE"[b] + "   (" + juce::String (userCount[b]) + " / 64)", userBanks[b], userCount[b] > 0);

    const bool isUser = juce::isPositiveAndBelow (pm.getCurrentIndex(), entries.size()) && ! entries[pm.getCurrentIndex()].factory;
    menu.addSeparator();
    menu.addItem (10001, "Write (save) preset...");
    menu.addItem (10004, "Rename current user preset...", isUser);
    menu.addItem (10005, "Move current user preset to another slot...", isUser);
    menu.addItem (10002, "Delete current user preset...", isUser);
    menu.addSeparator();
    menu.addItem (10003, "Show user preset folder");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&display), [this] (int r)
    {
        auto& p = processor.getPresets();
        const int cur = p.getCurrentIndex();
        if (r > 0 && r <= p.getEntries().size()) p.load (r - 1);
        else if (r == 10001) savePresetDialog();
        else if (r == 10003) PresetManager::getUserDirectory().revealToUser();
        else if (r == 10002)
        {
            const auto e = p.getEntries()[cur];
            confirm ("Delete preset", "Delete user preset " + e.number + " \"" + e.name + "\"?\nThis cannot be undone.", "Delete",
                     [this, cur] { showError (processor.getPresets().deleteUser (cur)); });
        }
        else if (r == 10004)
        {
            auto* w = new juce::AlertWindow ("Rename preset", "New name for " + p.getEntries()[cur].number + ":", juce::MessageBoxIconType::NoIcon);
            w->addTextEditor ("name", p.getEntries()[cur].name);
            w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
            w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, cur] (int res)
            {
                if (res == 1) showError (processor.getPresets().renameUser (cur, w->getTextEditorContents ("name")));
            }), true);
        }
        else if (r == 10005)
        {
            auto* w = new juce::AlertWindow ("Move preset", "Move " + p.getEntries()[cur].number + " \"" + p.getEntries()[cur].name + "\" to:", juce::MessageBoxIconType::NoIcon);
            addSlotPickers (*w, p, p.getEntries()[cur].slot);
            w->addButton ("Move", 1, juce::KeyPress (juce::KeyPress::returnKey));
            w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, cur] (int res)
            {
                if (res != 1) return;
                auto& pm2 = processor.getPresets();
                const int slot = w->getComboBoxComponent ("slot")->getSelectedId();
                const auto used = pm2.getUserSlotName (slot);
                auto doMove = [this, cur, slot] (bool overwrite) { showError (processor.getPresets().moveUser (cur, slot, overwrite)); };
                if (used.isNotEmpty() && slot != pm2.getEntries()[cur].slot)
                    confirm ("Overwrite preset", PresetManager::slotLabel (slot) + " already holds \"" + used + "\". Replace it?", "Replace",
                             [doMove] { doMove (true); });
                else
                    doMove (false);
            }), true);
        }
    });
}

void ZemljaPanel::savePresetDialog()
{
    auto& pm = processor.getPresets();
    pm.refresh();
    const int currentSlot = pm.getCurrentUserSlot();
    const int freeSlot = pm.firstFreeUserSlot();
    const int defaultSlot = currentSlot != 0 ? currentSlot : (freeSlot != 0 ? freeSlot : PresetManager::slotFromIndex (0));

    auto* w = new juce::AlertWindow ("WRITE", "Save the current sound into your user memory ("
                                         + juce::String (pm.getNumUserPresets()) + " / " + juce::String (PresetManager::UserCapacity) + " used).",
                                     juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", pm.getCurrentName(), "Name:");
    addSlotPickers (*w, pm, defaultSlot);
    w->addButton ("Write", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int result)
    {
        if (result != 1) return;
        auto& p = processor.getPresets();
        const int slot = w->getComboBoxComponent ("slot")->getSelectedId();
        const auto name = w->getTextEditorContents ("name").trim();
        const auto used = p.getUserSlotName (slot);
        auto doSave = [this, name, slot] (bool overwrite) { showError (processor.getPresets().saveUser (name, slot, overwrite)); };

        if (used.isNotEmpty())
            confirm ("Overwrite preset", PresetManager::slotLabel (slot) + " already holds \"" + used + "\".\nReplace it with \"" + name + "\"?",
                     "Replace", [doSave] { doSave (true); });
        else
            doSave (false);
    }), true);
}

void ZemljaPanel::paint (juce::Graphics& g)
{
    const auto& t = themeOf (*this);
    const auto r = getLocalBounds().toFloat();

    // ---- panel: matte anthracite with a faint vertical brush --------------------------------
    g.setGradientFill (juce::ColourGradient (t.panelTop, 0, 0, t.panelBottom, 0, r.getHeight(), false));
    g.fillAll();
    juce::Random grain (7);
    for (int x = 0; x < getWidth(); x += 2)
    {
        g.setColour (juce::Colours::white.withAlpha (0.006f + 0.012f * grain.nextFloat()));
        g.drawVerticalLine (x, 0.0f, r.getHeight());
    }
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.drawRect (getLocalBounds(), 2);

    // ---- corner screws -------------------------------------------------------------------
    const float sr = 6.0f;
    ZemljaLookAndFeel::drawScrew (g, { 14.0f, 14.0f }, sr, 0.6f, t);
    ZemljaLookAndFeel::drawScrew (g, { r.getRight() - 14.0f, 14.0f }, sr, 2.1f, t);
    ZemljaLookAndFeel::drawScrew (g, { 14.0f, r.getBottom() - 14.0f }, sr, 1.2f, t);
    ZemljaLookAndFeel::drawScrew (g, { r.getRight() - 14.0f, r.getBottom() - 14.0f }, sr, 0.2f, t);

    // ---- header: LOGO + ZEMLJA (same visual height) + thin subtitle ------------------------
    const float logoH = 46.0f, logoY = 17.0f, logoX = 34.0f;
    float x = logoX;
    if (logo.isValid())
    {
        const float lw = logoH * (float) logo.getWidth() / (float) logo.getHeight();
        g.drawImage (logo, juce::Rectangle<float> (logoX, logoY, lw, logoH), juce::RectanglePlacement::stretchToFit);
        x += lw + 12.0f;
    }

    // Scale the wordmark so its ink height equals the logo height exactly
    {
        auto f = ZemljaLookAndFeel::brandFont (100.0f, ZemljaLookAndFeel::Weight::ExtraBold, -0.035f);
        juce::GlyphArrangement ga;
        ga.addLineOfText (f, "ZEMLJA", 0.0f, 0.0f);
        const auto ink = ga.getBoundingBox (0, -1, true);
        const float scale = logoH / ink.getHeight();
        ga.clear();
        f = f.withHeight (100.0f * scale);
        ga.addLineOfText (f, "ZEMLJA", 0.0f, 0.0f);
        const auto ink2 = ga.getBoundingBox (0, -1, true);
        ga.moveRangeOfGlyphs (0, -1, x - ink2.getX(), logoY - ink2.getY());
        g.setColour (juce::Colours::white);
        ga.draw (g);
        x += ink2.getWidth() + 16.0f;
    }

    g.setColour (t.label);
    g.setFont (ZemljaLookAndFeel::brandFont (14.0f, ZemljaLookAndFeel::Weight::Light, 0.18f));
    g.drawText ("POLYPHONIC MPE SYNTHESIZER", juce::Rectangle<float> (x, logoY + 6.0f, 330.0f, 18.0f), juce::Justification::centredLeft);
    g.setColour (t.dimLabel);
    g.setFont (ZemljaLookAndFeel::brandFont (11.0f, ZemljaLookAndFeel::Weight::Light, 0.06f));
    g.drawText (byLine(), juce::Rectangle<float> (x, logoY + logoH - 15.0f, 200.0f, 14.0f), juce::Justification::centredLeft);

    // ---- tempo / voices legend ----------------------------------------------------------
    {
        const char* kinds[] = { "HOST", "MIDI CLOCK", "INTERNAL" };
        const auto txt = juce::String (processor.getCurrentBpm(), 1) + " BPM  " + kinds[(int) processor.getClockKind()];
        g.setColour (processor.isTransportRunning() ? t.label : t.dimLabel);
        g.setFont (ZemljaLookAndFeel::font (9.5f, true));
        g.drawText ("VOICES", 990, 14, 180, 12, juce::Justification::centred);
        g.drawText (txt, 990, 52, 180, 12, juce::Justification::centred);
        g.setColour (t.dimLabel);

    }

    // ---- engraved dividers --------------------------------------------------------------
    auto engravedLine = [&] (float y, float x0, float x1)
    {
        g.setColour (t.engraveShadow.withAlpha (0.9f)); g.drawLine (x0, y, x1, y, 1.0f);
        g.setColour (t.engrave.withAlpha (0.18f));      g.drawLine (x0, y + 1.0f, x1, y + 1.0f, 1.0f);
    };
    engravedLine ((float) headerH, 24.0f, r.getRight() - 24.0f);
    engravedLine ((float) lowerY - 8.0f, 24.0f, r.getRight() - 24.0f);

    // vertical engraved separators between lower sections
    auto vline = [&] (float xx)
    {
        g.setColour (t.engraveShadow.withAlpha (0.9f)); g.drawLine (xx, (float) lowerY, xx, r.getBottom() - 26.0f, 1.0f);
        g.setColour (t.engrave.withAlpha (0.14f));      g.drawLine (xx + 1.0f, (float) lowerY, xx + 1.0f, r.getBottom() - 26.0f, 1.0f);
    };
    vline (perfPanel->getRight() + 7.0f);
    vline (arpPanel->getRight() + 7.0f);
    vline (fxPanel->getRight() + 7.0f);

    // recessed window behind the tab pages
    if (! pages.isEmpty())
    {
        auto pr = pages[0]->getBounds().toFloat().expanded (5.0f, 5.0f);
        g.setColour (t.panelInset.withAlpha (0.65f));
        g.fillRoundedRectangle (pr, 3.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawRoundedRectangle (pr, 3.0f, 1.0f);
    }
}

void ZemljaPanel::resized()
{
    // ---- header ----------------------------------------------------------------------------
    display.setBounds (640, 17, 300, 46);
    prevButton.setBounds (948, 17, 32, 21);
    nextButton.setBounds (948, 42, 32, 21);
    saveButton.setBounds (570, 29, 62, 22);
    voiceLeds.setBounds (994, 28, 172, 20);
    paletteBox.setBounds (1184, 14, 84, 20);   // palette above size
    zoomBox.setBounds (1184, 40, 84, 20);

    // ---- upper rows: modules share the row width in proportion to their cells -------------
    const int x0 = 30, x1 = baseWidth - 30, gap = 18;
    for (int row = 0; row < 3; ++row)
    {
        int cells = 0;
        for (auto& it : rows[row]) cells += it.cells;
        const float unit = (float) (x1 - x0 - gap * ((int) rows[row].size() - 1)) / (float) std::max (1, cells);
        float x = (float) x0;
        for (auto& it : rows[row])
        {
            const float w = unit * (float) it.cells;
            it.module->setBounds ((int) x, rowY[row], (int) w, rowH);
            x += w + (float) gap;
        }
    }

    // ---- lower section ---------------------------------------------------------------------
    const int y = lowerY, h = baseHeight - lowerY - 22;
    perfPanel->setBounds (30, y, 236, h);
    arpPanel->setBounds (282, y, 244, 146);
    assignPanel->setBounds (282, y + 154, 244, h - 154);
    fxPanel->setBounds (542, y, 448, h);

    auto tabs = juce::Rectangle<int> (1006, y, baseWidth - 1006 - 30, 22);
    const int tw = (tabs.getWidth() - 8) / 3;
    for (int i = 0; i < tabButtons.size(); ++i) tabButtons[i]->setBounds (tabs.getX() + i * (tw + 4), tabs.getY(), tw, 22);
    for (auto* pg : pages) pg->setBounds (1010, y + 34, baseWidth - 1010 - 34, h - 38);
}

// =============================================================================
ZemljaEditor::ZemljaEditor (ZemljaProcessor& p)
    : AudioProcessorEditor (p), processor (p), panel (p)
{
    const float initialZoom = p.getUiZoom();
    lnf.setTheme (p.getUiPalette());
    setLookAndFeel (&lnf);
    addAndMakeVisible (panel);

    panel.onPaletteChanged = [this] (int idx)
    {
        processor.setUiPalette (idx);
        lnf.setTheme (idx);
        sendLookAndFeelChange();
        repaint();
    };
    panel.onZoomChanged = [this] (float z) { applyZoom (z); };

    setResizable (true, true);
    setResizeLimits ((int) (ZemljaPanel::baseWidth * ZemljaProcessor::minZoom), (int) (ZemljaPanel::baseHeight * ZemljaProcessor::minZoom),
                     (int) (ZemljaPanel::baseWidth * ZemljaProcessor::maxZoom), (int) (ZemljaPanel::baseHeight * ZemljaProcessor::maxZoom));
    getConstrainer()->setFixedAspectRatio ((double) ZemljaPanel::baseWidth / ZemljaPanel::baseHeight);
    applyZoom (initialZoom);
}

ZemljaEditor::~ZemljaEditor()
{
    setLookAndFeel (nullptr);
}

void ZemljaEditor::applyZoom (float zoom)
{
    zoom = juce::jlimit (ZemljaProcessor::minZoom, ZemljaProcessor::maxZoom, zoom);
    setSize (juce::roundToInt (ZemljaPanel::baseWidth * zoom), juce::roundToInt (ZemljaPanel::baseHeight * zoom));
}

void ZemljaEditor::resized()
{
    if (getWidth() <= 0) return;
    const float scale = (float) getWidth() / (float) ZemljaPanel::baseWidth;
    panel.setBounds (0, 0, ZemljaPanel::baseWidth, ZemljaPanel::baseHeight);
    panel.setTransform (juce::AffineTransform::scale (scale));
    processor.setUiZoom (scale);
}

juce::AudioProcessorEditor* ZemljaProcessor::createEditor()
{
    return new ZemljaEditor (*this);
}
