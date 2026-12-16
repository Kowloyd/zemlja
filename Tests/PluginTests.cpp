// Plugin-level tests: processor + APVTS + presets + MIDI learn + state round-trip
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Plugin/PresetManager.h"
#include "UI/Controls.h"
#include <map>
#include <cstdio>

using namespace zemlja;
static int failures = 0;
static void check (bool ok, const char* what) { std::printf ("  [%s] %s\n", ok ? "PASS" : "FAIL", what); if (! ok) ++failures; }

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;

    // Never touch the real user preset folder from tests
    juce::TemporaryFile tempDirHolder;
    const auto testDir = tempDirHolder.getFile().getSiblingFile ("ZemljaPresetTest_" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    PresetManager::overrideUserDirectory (testDir);
    std::unique_ptr<juce::AudioProcessor> base (createPluginFilter());
    auto& p = dynamic_cast<ZemljaProcessor&> (*base);
    p.setPlayConfigDetails (0, 2, 48000.0, 256);
    p.prepareToPlay (48000.0, 256);

    std::printf ("Processor\n");
    juce::AudioBuffer<float> buf (2, 256);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (2, 60, (juce::uint8) 100), 0);
    float peak = 0;
    for (int i = 0; i < 40; ++i) { p.processBlock (buf, midi); midi.clear(); peak = std::max (peak, buf.getMagnitude (0, 256)); }
    check (peak > 0.01f, "processBlock produces sound");
    check (p.getNumPrograms() == (int) getFactoryPresets().size(), "factory presets exposed as host programs");

    std::printf ("Presets\n");
    {
        auto& pm = p.getPresets();
        auto compareAll = [&] (const ParamSnapshot& expected, int& mismatches, juce::String& first)
        {
            mismatches = 0;
            for (int i = 0; i < NumParams; ++i)
            {
                auto* prm = p.getAPVTS().getParameter (paramSpecs[i].id);
                // what the parameter can represent after normalisation (ints/choices snap, floats ~exact)
                const float representable = prm->convertFrom0to1 (prm->convertTo0to1 (expected.v[(size_t) i]));
                const float actual = p.getAPVTS().getRawParameterValue (paramSpecs[i].id)->load();
                const float tol = 1.0e-4f * std::max (1.0f, std::abs (paramSpecs[i].max - paramSpecs[i].min));
                if (std::abs (actual - representable) > tol || std::abs (representable - expected.v[(size_t) i]) > tol)
                {
                    if (mismatches++ == 0) first = juce::String (paramSpecs[i].id) + " expected " + juce::String (expected.v[(size_t) i]) + " got " + juce::String (actual);
                }
            }
        };

        // Every factory preset restores all 156 parameters exactly
        int badPresets = 0;
        juce::String firstBad;
        for (int i = 0; i < (int) getFactoryPresets().size(); ++i)
        {
            pm.load (i);
            int mm = 0; juce::String first;
            compareAll (getFactoryPresets()[(size_t) i].toSnapshot(), mm, first);
            if (mm > 0 && badPresets++ == 0) firstBad = juce::String (getFactoryPresets()[(size_t) i].name) + ": " + first;
        }
        char msg[256];
        std::snprintf (msg, sizeof msg, "all %d factory presets restore all %d parameters %s", (int) getFactoryPresets().size(), NumParams, firstBad.toRawUTF8());
        check (badPresets == 0, msg);
        check (p.getNumPrograms() == 65 && pm.getEntries()[5].number == "15" && pm.getEntries()[5].name == "SYNC LEAD", "64 factory patches 11-88 + INIT, numbering intact");

        // Factory list is unchanged in content and order (names + numbers)
        bool namesOk = true;
        for (int i = 1; i < 65; ++i)
        {
            const auto num = juce::String (getFactoryPresets()[(size_t) i].number);
            const int b = (i - 1) / 8 + 1, n = (i - 1) % 8 + 1;
            namesOk = namesOk && num == juce::String (b * 10 + n);
        }
        check (namesOk, "factory patch numbers run 11..88 without gaps or duplicates");

        // INIT is clean, factory patches keep the former 10 % tape drive
        check (getFactoryPresets()[0].toSnapshot()[P::Saturation] == 0.0f && getFactoryPresets()[27].toSnapshot()[P::Saturation] == 0.1f,
               "INIT has no tape saturation; factory patches keep theirs");

        // User round trip with every parameter randomised
        juce::Random rng (1234);
        ParamSnapshot randomVals;
        for (int i = 0; i < NumParams; ++i)
        {
            auto* prm = p.getAPVTS().getParameter (paramSpecs[i].id);
            prm->setValueNotifyingHost (rng.nextFloat());
            randomVals.v[(size_t) i] = p.getAPVTS().getRawParameterValue (paramSpecs[i].id)->load();
        }
        auto r = pm.saveUser ("Random Test", PresetManager::makeSlot (1, 37), false);
        check (r.wasOk(), "save user preset to B37");
        pm.load (0);
        pm.load (pm.findUserEntry (PresetManager::makeSlot (1, 37)));
        int mm = 0; juce::String first;
        compareAll (randomVals, mm, first);
        std::snprintf (msg, sizeof msg, "user preset restores all %d randomised parameters %s", NumParams, first.toRawUTF8());
        check (mm == 0 && pm.getCurrentNumber() == "B37" && pm.getCurrentName() == "Random Test", msg);

        // Overwrite protection
        check (pm.saveUser ("Other", PresetManager::makeSlot (1, 37), false).failed(), "occupied slot is protected without confirmation");
        check (pm.saveUser ("Other", PresetManager::makeSlot (1, 37), true).wasOk() && pm.getUserSlotName (PresetManager::makeSlot (1, 37)) == "Other",
               "confirmed overwrite replaces the slot");

        // Rename / move / delete
        int idx = pm.findUserEntry (PresetManager::makeSlot (1, 37));
        check (pm.renameUser (idx, "Renamed / Pad?").wasOk() && pm.getUserSlotName (PresetManager::makeSlot (1, 37)) == "Renamed / Pad?",
               "rename keeps slot and stores any name (unsafe file characters handled)");
        idx = pm.findUserEntry (PresetManager::makeSlot (1, 37));
        check (pm.moveUser (idx, PresetManager::makeSlot (4, 88), false).wasOk() && pm.getUserSlotName (PresetManager::makeSlot (4, 88)).isNotEmpty()
               && pm.getUserSlotName (PresetManager::makeSlot (1, 37)).isEmpty(), "move to E88 frees B37");
        idx = pm.findUserEntry (PresetManager::makeSlot (4, 88));
        check (pm.deleteUser (idx).wasOk() && pm.getNumUserPresets() == 0, "delete removes the preset");
        check (pm.deleteUser (3).failed(), "factory presets cannot be deleted");

        // Capacity: fill all 320 slots, measure speed
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        bool allSaved = true;
        for (int i = 0; i < PresetManager::UserCapacity; ++i)
            allSaved = allSaved && pm.saveUser ("Preset " + juce::String (i + 1), PresetManager::slotFromIndex (i), false).wasOk();
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        pm.refresh();
        const auto t2 = juce::Time::getMillisecondCounterHiRes();
        pm.load (pm.findUserEntry (PresetManager::slotFromIndex (319)));
        const auto t3 = juce::Time::getMillisecondCounterHiRes();
        std::snprintf (msg, sizeof msg, "320 user presets: saved all (%.1f ms each), full rescan %.0f ms, load %.1f ms",
                       (t1 - t0) / 320.0, t2 - t1, t3 - t2);
        check (allSaved && pm.getNumUserPresets() == 320 && pm.firstFreeUserSlot() == 0 && (t2 - t1) < 2000 && (t3 - t2) < 200, msg);
        check (pm.getCurrentNumber() == "E88" && pm.getCurrentName() == "Preset 320", "slot E88 holds preset 320");
        check (pm.saveUser ("Too many", PresetManager::slotFromIndex (5), false).failed(), "full memory never overwrites silently");

        // Survives a new plugin instance (persistence)
        {
            std::unique_ptr<juce::AudioProcessor> other (createPluginFilter());
            auto& o = dynamic_cast<ZemljaProcessor&> (*other);
            check (o.getPresets().getNumUserPresets() == 320, "user presets are found again by a new plugin instance");
        }

        // Legacy-folder migration copies, never deletes or overwrites
        const auto legacy = testDir.getSiblingFile (testDir.getFileName() + "_legacy");
        legacy.createDirectory();
        legacy.getChildFile ("U23 Old.zpreset").replaceWithText ("<ZemljaPreset presetName=\"Old\" slot=\"23\"/>");
        legacy.getChildFile ("A11 Preset 1.zpreset").replaceWithText ("<ZemljaPreset presetName=\"Clash\" slot=\"11\"/>");
        const int copied = PresetManager::migrateLegacyPresets (legacy, testDir);
        check (copied == 1 && legacy.getChildFile ("U23 Old.zpreset").existsAsFile()
               && testDir.getChildFile ("A11 Preset 1.zpreset").loadFileAsString().contains ("Preset 1"),
               "migration copies old presets, keeps originals, never overwrites");
        legacy.deleteRecursively();
    }

    std::printf ("State\n");
    p.getAPVTS().getParameter ("vcfCutoff")->setValueNotifyingHost (0.123f);
    p.startMidiLearn (P::VcfResonance);
    juce::MidiBuffer cc; cc.addEvent (juce::MidiMessage::controllerEvent (1, 21, 64), 0);
    p.processBlock (buf, cc);
    check (p.getMidiLearnCC (P::VcfResonance) == 21, "MIDI learn assigns CC21 to Resonance");
    juce::MemoryBlock state; p.getStateInformation (state);

    std::unique_ptr<juce::AudioProcessor> base2 (createPluginFilter());
    auto& p2 = dynamic_cast<ZemljaProcessor&> (*base2);
    p2.setStateInformation (state.getData(), (int) state.getSize());
    check (std::abs (p2.getAPVTS().getParameter ("vcfCutoff")->getValue() - 0.123f) < 0.001f, "parameters restored from state");
    check (p2.getMidiLearnCC (P::VcfResonance) == 21, "MIDI learn mapping restored from state");

    std::printf ("MIDI / sync\n");
    {
        std::unique_ptr<juce::AudioProcessor> b3 (createPluginFilter());
        auto& q = dynamic_cast<ZemljaProcessor&> (*b3);
        q.setPlayConfigDetails (0, 2, 48000.0, 480);
        q.prepareToPlay (48000.0, 480);
        auto set = [&q] (const char* id, float v) { auto* prm = q.getAPVTS().getParameter (id); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); };
        juce::AudioBuffer<float> b (2, 480);

        // Internal clock at 120 BPM, sending MIDI clock: 1 s -> Start + 48 ticks
        set ("clockSource", 3); set ("tempo", 120); set ("sendClock", 1);
        int ticks = 0, starts = 0;
        for (int i = 0; i < 100; ++i)
        {
            juce::MidiBuffer mb; q.processBlock (b, mb);
            for (const auto m : mb) { ticks += m.getMessage().isMidiClock(); starts += m.getMessage().isMidiStart(); }
        }
        char msg[128];
        std::snprintf (msg, sizeof msg, "sends MIDI clock: Start + %d ticks in 1 s at 120 BPM (expect 48)", ticks);
        check (starts == 1 && std::abs (ticks - 48) <= 1, msg);

        // Receiving MIDI clock at 125 BPM (960 samples per tick at 48 kHz)
        set ("sendClock", 0); set ("clockSource", 0);
        int64_t t = 0;
        for (int i = 0; i < 300; ++i)
        {
            juce::MidiBuffer mb;
            if (i == 0) mb.addEvent (juce::MidiMessage::midiStart(), 0);
            for (; t < (int64_t) (i + 1) * 480; t += 960) mb.addEvent (juce::MidiMessage::midiClock(), (int) (t - i * 480));
            q.processBlock (b, mb);
        }
        std::snprintf (msg, sizeof msg, "follows incoming MIDI clock: %.2f BPM (sent 125)", q.getCurrentBpm());
        check (q.getClockKind() == ZemljaProcessor::ClockKind::MidiClock && std::abs (q.getCurrentBpm() - 125.0) < 0.5 && q.isTransportRunning(), msg);

        // MIDI out: THRU
        set ("midiOut", 1); set ("clockSource", 3);
        juce::MidiBuffer thru; thru.addEvent (juce::MidiMessage::noteOn (2, 64, (juce::uint8) 90), 10);
        q.processBlock (b, thru);
        bool found = false; for (const auto m : thru) found |= m.getMessage().isNoteOn() && m.getMessage().getNoteNumber() == 64;
        check (found, "MIDI Thru passes incoming notes to the output");

        // MIDI out: arpeggiator notes
        set ("midiOut", 2); set ("arpOn", 1); set ("arpRate", 10);
        int arpNotes = 0;
        for (int i = 0; i < 100; ++i)
        {
            juce::MidiBuffer mb;
            if (i == 0) mb.addEvent (juce::MidiMessage::noteOn (2, 60, (juce::uint8) 100), 0);
            q.processBlock (b, mb);
            for (const auto m : mb) arpNotes += m.getMessage().isNoteOn() && m.getMessage().getChannel() == 1;
        }
        std::snprintf (msg, sizeof msg, "arpeggiator notes sent to MIDI out (%d notes in 1 s at 10 Hz)", arpNotes);
        check (arpNotes >= 8 && arpNotes <= 12, msg);
    }

    if (auto* dir = std::getenv ("ZEMLJA_SNAPSHOT_DIR"))   // dev: clean INIT panel snapshot
    {
        std::unique_ptr<juce::AudioProcessor> fresh (createPluginFilter());
        std::unique_ptr<juce::AudioProcessorEditor> fe (fresh->createEditor());
        const juce::String page (std::getenv ("ZEMLJA_PAGE") ? std::getenv ("ZEMLJA_PAGE") : "0");
        juce::PNGImageFormat().writeImageToStream (fe->createComponentSnapshot (fe->getLocalBounds(), true, 2.0f),
            *juce::File (dir).getChildFile ("panel_page" + page + ".png").createOutputStream());
    }

    std::printf ("Editor\n");
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        check (ed != nullptr && ed->getWidth() > 0, "editor opens");
        const double ratio = (double) ed->getWidth() / ed->getHeight();
        check (std::abs (ratio - 1302.0 / 839.0) < 0.01, "editor uses 7U rack proportion (5U + 2U)");
        // Every parameter has exactly one control, and every control drives a real parameter
        std::map<int, int> uses;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            using namespace zemlja::ui;
            int prm = -1;
            if (auto* k = dynamic_cast<ParamKnob*> (&c))            prm = (int) k->getParam();
            else if (auto* t = dynamic_cast<ParamToggle*> (&c))     prm = (int) t->getParam();
            else if (auto* b = dynamic_cast<ChoiceButtons*> (&c))   prm = (int) b->getParam();
            else if (auto* pb = dynamic_cast<ParamPushButton*> (&c)) prm = (int) pb->getParam();
            else if (auto* cb = dynamic_cast<ParamCombo*> (&c))     prm = (int) cb->getParam();
            if (prm >= 0) ++uses[prm];
            for (auto* child : c.getChildren()) walk (*child);
        };
        walk (*ed);
        juce::StringArray missing, doubled;
        for (int i = 0; i < NumParams; ++i)
        {
            if (uses[i] == 0) missing.add (paramSpecs[i].id);
            if (uses[i] > 1)  doubled.add (paramSpecs[i].id);
        }
        char gmsg[512];
        std::snprintf (gmsg, sizeof gmsg, "GUI exposes all %d parameters once (missing: %s; duplicated: %s)", NumParams,
                       missing.joinIntoString (",").toRawUTF8(), doubled.joinIntoString (",").toRawUTF8());
        check (missing.isEmpty() && doubled.isEmpty(), gmsg);

        for (float z : { 0.5f, 1.0f, 1.5f })
        {
            ed->setSize (juce::roundToInt (1302 * z), juce::roundToInt (839 * z));
            if (auto* dir = std::getenv ("ZEMLJA_SNAPSHOT_DIR"))
                juce::PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds()),
                    *juce::File (dir).getChildFile ("zoom" + juce::String (juce::roundToInt (z * 100)) + ".png").createOutputStream());
        }
        check (std::abs (p.getUiZoom() - 1.5f) < 0.02f, "zoom 150 % stored in state");
        ed->setBoundsConstrained ({ 0, 0, 100, 60 });           // as when dragging the corner
        const int small = ed->getWidth();
        ed->setBoundsConstrained ({ 0, 0, 5000, 3200 });
        const int large = ed->getWidth();
        check (small >= 1302 / 2 - 2 && large <= 1302 * 3 / 2 + 2, "resizing by the corner stays within 50-150 %");
    }

    testDir.deleteRecursively();
    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
