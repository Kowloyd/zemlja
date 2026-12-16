// Headless DSP tests for the ZEMLJA engine (no GUI, no audio device).
// Exit code 0 = all passed.

#include <juce_audio_basics/juce_audio_basics.h>
#include "Engine/SynthEngine.h"
#include "Presets/FactoryPresets.h"

#include <chrono>
#include <cstdio>
#include <cmath>
#include <atomic>
#include <new>
#include <cstdlib>

// ---- Allocation counter: proves the audio path does not allocate --------------------
static std::atomic<bool> countAllocs { false };
static std::atomic<long> allocCount { 0 };
void* operator new (std::size_t n)
{
    if (countAllocs.load (std::memory_order_relaxed)) allocCount.fetch_add (1);
    if (void* p = std::malloc (n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }

using namespace zemlja;

namespace
{
    int failures = 0;

    void check (bool ok, const char* what)
    {
        std::printf ("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
        if (! ok) ++failures;
    }

    struct Stats { float peak = 0.0f; double rms = 0.0; bool finite = true; };

    Stats render (SynthEngine& e, juce::MidiBuffer midi, int numSamples, int blockSize = 256)
    {
        Stats st;
        juce::AudioBuffer<float> buffer (2, blockSize);
        double sum = 0; long count = 0;
        for (int pos = 0; pos < numSamples; pos += blockSize)
        {
            const int n = std::min (blockSize, numSamples - pos);
            buffer.setSize (2, n, false, false, true);
            juce::MidiBuffer bm;
            for (const auto m : midi)
                if (m.samplePosition >= pos && m.samplePosition < pos + n)
                    bm.addEvent (m.getMessage(), m.samplePosition - pos);
            e.process (buffer, bm, HostInfo {});
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                {
                    const float v = buffer.getSample (ch, i);
                    if (! std::isfinite (v)) st.finite = false;
                    st.peak = std::max (st.peak, std::abs (v));
                    sum += (double) v * v; ++count;
                }
        }
        st.rms = count ? std::sqrt (sum / count) : 0.0;
        return st;
    }

    ParamSnapshot cleanParams()
    {
        ParamSnapshot p;
        p[P::Drift] = 0; p[P::VoiceVariation] = 0; p[P::MasterTune] = 0;
        return p;
    }

    const Voice* voiceFor (const SynthEngine& e, int note)
    {
        for (int i = 0; i < e.getNumVoices(); ++i)
            if (e.getVoice (i).isActive() && e.getVoice (i).isKeyDown() && e.getVoice (i).getNote().initialNote == note)
                return &e.getVoice (i);
        return nullptr;
    }

    int countKeyDown (const SynthEngine& e)
    {
        int c = 0;
        for (int i = 0; i < e.getNumVoices(); ++i) if (e.getVoice (i).isActive() && e.getVoice (i).isKeyDown()) ++c;
        return c;
    }

    double cents (double a, double b) { return 1200.0 * std::log2 (a / b); }
    double hz (double note) { return 440.0 * std::pow (2.0, (note - 69.0) / 12.0); }
    juce::MidiMessage on (int ch, int n, int v = 100) { return juce::MidiMessage::noteOn (ch, n, (juce::uint8) v); }
    juce::MidiMessage off (int ch, int n) { return juce::MidiMessage::noteOff (ch, n); }
}

int main()
{
    // ---------------------------------------------------------------------------------
    std::printf ("Stability: all sample rates x oversampling modes, every factory preset\n");
    {
        const double rates[] = { 44100.0, 48000.0, 96000.0, 192000.0 };
        bool allOk = true;
        for (auto sr : rates)
            for (int os = 0; os < 3; ++os)
            {
                SynthEngine e;
                auto p = getFactoryPresets()[1].toSnapshot();
                p[P::Oversampling] = (float) os;
                e.setParameters (p);
                e.prepare (sr, 512);
                juce::MidiBuffer m;
                m.addEvent (on (2, 48), 0); m.addEvent (on (3, 55), 0); m.addEvent (on (4, 64), 0);
                auto st = render (e, m, (int) (sr * 0.4), 512);
                allOk = allOk && st.finite && st.peak > 0.01f && st.peak < 2.0f;
            }
        check (allOk, "44.1/48/96/192 kHz x 1x/2x/4x render finite, audible, bounded");

        bool presetsOk = true;
        for (auto& preset : getFactoryPresets())
        {
            SynthEngine e;
            e.setParameters (preset.toSnapshot());
            e.prepare (48000.0, 256);
            juce::MidiBuffer m;
            m.addEvent (on (2, 48), 0); m.addEvent (on (3, 60), 100); m.addEvent (on (4, 67), 200);
            m.addEvent (juce::MidiMessage::channelPressureChange (2, 100), 4000);
            m.addEvent (juce::MidiMessage::controllerEvent (3, 74, 120), 6000);
            m.addEvent (off (2, 48), 30000); m.addEvent (off (3, 60), 30000); m.addEvent (off (4, 67), 30000);
            auto st = render (e, m, 48000);
            const bool ok = st.finite && st.peak > 0.005f && st.peak < 2.0f;
            if (! ok) std::printf ("      preset '%s' peak=%.3f finite=%d\n", preset.name, st.peak, (int) st.finite);
            presetsOk = presetsOk && ok;
        }
        check (presetsOk, "all factory presets render cleanly with MPE gestures");
    }

    // ---------------------------------------------------------------------------------
    std::printf ("MPE per-note independence\n");
    {
        SynthEngine e;
        e.setParameters (cleanParams());
        e.prepare (48000.0, 256);
        juce::MidiBuffer m;
        m.addEvent (on (2, 60), 0); m.addEvent (on (3, 64), 0);
        render (e, m, 2400);

        juce::MidiBuffer b;
        b.addEvent (juce::MidiMessage::pitchWheel (2, 8192 + 2048), 0);      // +12 st at 48 st range
        render (e, b, 4800);
        auto* a = voiceFor (e, 60); auto* c = voiceFor (e, 64);
        check (a && c, "voices found");
        if (a && c)
        {
            check (std::abs (cents (a->getVco1Hz(), hz (72))) < 2.0, "bend on ch2 moves only that note (+12 st)");
            check (std::abs (cents (c->getVco1Hz(), hz (64))) < 2.0, "note on ch3 unaffected");
        }

        juce::MidiBuffer s;
        s.addEvent (juce::MidiMessage::controllerEvent (3, 74, 127), 0);
        render (e, s, 4800);
        if (a && c) check (c->getCutoffHz() > a->getCutoffHz() * 1.3, "slide (CC74) on ch3 opens only that note's filter");

        juce::MidiBuffer mb;
        mb.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0);           // zone master +2 st
        render (e, mb, 4800);
        if (c) check (std::abs (cents (c->getVco1Hz(), hz (66))) < 3.0, "master-channel bend applies to all notes");
    }

    // ---------------------------------------------------------------------------------
    std::printf ("Assign modes\n");
    {
        // Poly: default 8 voices like the original
        SynthEngine e; e.setParameters (cleanParams()); e.prepare (48000.0, 256);
        juce::MidiBuffer m;
        for (int i = 0; i < 10; ++i) m.addEvent (on (2 + i, 48 + i * 2), i);
        render (e, m, 2400);
        check (countKeyDown (e) == 8, "Poly: 10 keys -> 8 voices (oldest stolen)");

        // Unison
        auto p = cleanParams(); p[P::AssignMode] = 1; p[P::UnisonVoices] = 4; p[P::Polyphony] = 16;
        SynthEngine u; u.setParameters (p); u.prepare (48000.0, 256);
        juce::MidiBuffer m2; m2.addEvent (on (2, 50), 0);
        render (u, m2, 2400);
        check (countKeyDown (u) == 4, "Unison: one key -> 4 stacked voices");

        // Solo: low-note priority
        p = cleanParams(); p[P::AssignMode] = 0;
        SynthEngine s; s.setParameters (p); s.prepare (48000.0, 256);
        juce::MidiBuffer m3; m3.addEvent (on (2, 60), 0); m3.addEvent (on (3, 55), 100); m3.addEvent (on (4, 67), 200);
        render (s, m3, 2400);
        check (countKeyDown (s) == 1 && voiceFor (s, 55) != nullptr, "Solo: single voice, low-note priority");
        juce::MidiBuffer m4; m4.addEvent (off (3, 55), 0);
        render (s, m4, 2400);
        check (voiceFor (s, 60) != nullptr, "Solo: releasing low note falls back to next lowest");

        // Poly-2: previous releases cut
        p = cleanParams(); p[P::AssignMode] = 3; p[P::Env2Release] = 5.0f;
        SynthEngine q; q.setParameters (p); q.prepare (48000.0, 256);
        juce::MidiBuffer m5; m5.addEvent (on (2, 60), 0); m5.addEvent (off (2, 60), 1000); m5.addEvent (on (3, 64), 2000);
        render (q, m5, 4800);
        check (q.getNumActiveVoices() == 1, "Poly-2: long release of previous note is cut by new note");

        p[P::AssignMode] = 2;
        SynthEngine r; r.setParameters (p); r.prepare (48000.0, 256);
        render (r, m5, 4800);
        check (r.getNumActiveVoices() == 2, "Poly-1: previous note keeps its natural release");
    }

    // ---------------------------------------------------------------------------------
    std::printf ("Performance features\n");
    {
        auto p = cleanParams(); p[P::ChordOn] = 1; p[P::Chord1] = 7; p[P::Chord2] = 12;
        SynthEngine e; e.setParameters (p); e.prepare (48000.0, 256);
        juce::MidiBuffer m; m.addEvent (on (2, 48), 0);
        render (e, m, 2400);
        check (countKeyDown (e) == 3 && voiceFor (e, 48) != nullptr, "Chord memory: one key -> 3-note chord");

        p = cleanParams(); p[P::Hold] = 1;
        SynthEngine h; h.setParameters (p); h.prepare (48000.0, 256);
        juce::MidiBuffer hm; hm.addEvent (on (2, 60), 0); hm.addEvent (off (2, 60), 500);
        render (h, hm, 9600);
        check (countKeyDown (h) == 1, "Hold: note sustains after key release");
        p[P::Hold] = 0; h.setParameters (p);
        render (h, {}, 48000 * 2);
        check (h.getNumActiveVoices() == 0, "Hold off: latched notes release");

        p = cleanParams(); p[P::ArpOn] = 1; p[P::ArpRate] = 10.0f; p[P::ArpRange] = 2; p[P::ArpGate] = 0.5f;
        SynthEngine a; a.setParameters (p); a.prepare (48000.0, 256);
        juce::MidiBuffer am; am.addEvent (on (2, 60), 0); am.addEvent (on (3, 64), 0);
        int distinct = 0, last = -1;
        for (int step = 0; step < 40; ++step)
        {
            render (a, step == 0 ? am : juce::MidiBuffer(), 1200);
            for (int i = 0; i < a.getNumVoices(); ++i)
                if (a.getVoice (i).isKeyDown())
                {
                    const int n = (int) std::lround (a.getVoice (i).getTargetPitch());
                    if (n != last) { ++distinct; last = n; }
                }
        }
        check (distinct >= 6, "Arpeggio: steps through notes over 2 octaves");

        p = cleanParams(); p[P::PortaMode] = 1; p[P::PortaTime] = 1.0f; p[P::AssignMode] = 0;
        SynthEngine g; g.setParameters (p); g.prepare (48000.0, 256);
        juce::MidiBuffer gm; gm.addEvent (on (2, 48), 0); gm.addEvent (off (2, 48), 4800); gm.addEvent (on (2, 60), 4900);
        render (g, gm, 7200);
        auto* gv = voiceFor (g, 60);
        check (gv && gv->getVco1Hz() < hz (59) && gv->getVco1Hz() > hz (48.5), "Portamento: pitch glides between notes");
    }

    // ---------------------------------------------------------------------------------
    std::printf ("Filter & oscillators\n");
    {
        auto p = cleanParams(); p[P::VcfResonance] = 1.0f; p[P::SourceMix] = 0.0f; p[P::Vco1Wave] = 0;
        p[P::VcfCutoff] = 0.55f; p[P::VcfEnvMod] = 0.0f; p[P::Env2Sustain] = 1.0f;
        SynthEngine e; e.setParameters (p); e.prepare (48000.0, 256);
        juce::MidiBuffer m; m.addEvent (on (2, 36, 127), 0);
        auto st = render (e, m, 48000);
        check (st.finite && st.peak < 1.5f && st.rms > 0.01, "self-oscillating resonance is stable and bounded");

        // Aliasing: high saw at 1x vs 2x. With BLEP the 1x energy above 18 kHz must stay small
        p = cleanParams(); p[P::VcfCutoff] = 1.0f; p[P::VcfEnvMod] = 0; p[P::SourceMix] = 0; p[P::Oversampling] = 0;
        p[P::Saturation] = 0; p[P::VcfDrive] = 0;
        SynthEngine a; a.setParameters (p); a.prepare (48000.0, 4096);
        juce::MidiBuffer am; am.addEvent (on (2, 100), 0);
        juce::AudioBuffer<float> buf (2, 4096);
        a.process (buf, am, HostInfo {});
        a.process (buf, {}, HostInfo {});
        // Goertzel at an alias-prone non-harmonic frequency vs fundamental
        auto goertzel = [&] (double f) {
            const double w = 2.0 * juce::MathConstants<double>::pi * f / 48000.0, c = 2.0 * std::cos (w);
            double s1 = 0, s2 = 0;
            for (int i = 0; i < 4096; ++i) { const double s0 = buf.getSample (0, i) * (0.5 - 0.5 * std::cos (2 * juce::MathConstants<double>::pi * i / 4095)) + c * s1 - s2; s2 = s1; s1 = s0; }
            return std::sqrt (s1 * s1 + s2 * s2 - c * s1 * s2);
        };
        const double f0 = hz (100);
        const double fundamental = goertzel (f0);
        double worstAlias = 0;
        for (double f = 300; f < 20000; f += 37.0)
        {
            const double k = f / f0;
            if (std::abs (k - std::round (k)) < 0.08) continue;   // skip true harmonics
            worstAlias = std::max (worstAlias, goertzel (f));
        }
        const double aliasDb = 20.0 * std::log10 (worstAlias / fundamental);
        char msg[128]; std::snprintf (msg, sizeof msg, "BLEP saw (2.6 kHz, 1x): worst alias %.1f dB re fundamental", aliasDb);
        check (aliasDb < -35.0, msg);
    }

    // ---------------------------------------------------------------------------------
    std::printf ("Master effects\n");
    {
        // Every effect at extreme settings, all delay modes / chorus levels: stays finite & bounded
        bool ok = true;
        for (int dm = 0; dm < 3; ++dm)
            for (int cm = 1; cm < 4; ++cm)
            {
                auto p = cleanParams();
                p[P::OdDrive] = 1; p[P::DistLow] = 12; p[P::DistMid] = 12; p[P::DistHigh] = 12;
                p[P::ChorusMode] = (float) cm; p[P::ChorusMix] = 1;
                p[P::DelayMode] = (float) dm; p[P::DelayMix] = 1; p[P::DelayFeedback] = 0.95f; p[P::DelayChar] = 1; p[P::DelayTime] = 0.05f;
                p[P::ReverbMix] = 1; p[P::ReverbTime] = 15; p[P::ReverbSize] = 1;
                p[P::Saturation] = 1; p[P::TapeWow] = 1; p[P::TapeTone] = 1;
                SynthEngine e; e.setParameters (p); e.prepare (48000.0, 256);
                juce::MidiBuffer m; m.addEvent (on (2, 48, 127), 0); m.addEvent (on (3, 60, 127), 0); m.addEvent (off (2, 48), 24000); m.addEvent (off (3, 60), 24000);
                auto st = render (e, m, 48000 * 4);
                ok = ok && st.finite && st.peak < 4.0f && st.peak > 0.01f;
            }
        check (ok, "distortion/chorus/delay(tape,digital,lofi)/reverb/tape at max: finite and bounded");

        // Reverb decay time follows the Time control (RT60 ~ setting)
        for (float rt : { 1.0f, 4.0f })
        {
            auto p = cleanParams();
            p[P::ReverbMix] = 1.0f; p[P::ReverbTime] = rt; p[P::Env2Release] = 0.01f; p[P::Env2Attack] = 0.001f;
            p[P::Saturation] = 0;
            SynthEngine e; e.setParameters (p); e.prepare (48000.0, 256);
            juce::MidiBuffer m; m.addEvent (on (2, 60, 127), 0); m.addEvent (off (2, 60), 2400);
            juce::AudioBuffer<float> buf (2, 256);
            std::vector<double> energy;
            for (int b = 0; b < 48000 * 6 / 256; ++b)
            {
                juce::MidiBuffer bm;
                for (const auto ev : m) if (ev.samplePosition >= b * 256 && ev.samplePosition < (b + 1) * 256) bm.addEvent (ev.getMessage(), ev.samplePosition - b * 256);
                e.process (buf, bm, HostInfo {});
                double sum = 0; for (int i = 0; i < 256; ++i) sum += buf.getSample (0, i) * buf.getSample (0, i);
                energy.push_back (sum);
            }
            auto dbAt = [&] (double t0, double t1) {
                double s2 = 0; int n = 0;
                for (int b = (int) (t0 * 48000 / 256); b < (int) (t1 * 48000 / 256); ++b) { s2 += energy[(size_t) b]; ++n; }
                return 10.0 * std::log10 (s2 / std::max (1, n) + 1e-20); };
            const double t0 = 0.3, t1 = 0.3 + rt * 0.5;
            const double measured = (dbAt (t0 - 0.05, t0 + 0.05) - dbAt (t1 - 0.05, t1 + 0.05)) / (t1 - t0) ;  // dB per second
            const double rtMeasured = 60.0 / measured;
            char msg[128]; std::snprintf (msg, sizeof msg, "reverb Time %.1f s -> measured RT60 %.2f s", rt, rtMeasured);
            check (rtMeasured > rt * 0.6 && rtMeasured < rt * 1.5, msg);
        }

        // Delay modes produce a clear echo at the delay time
        for (int dm = 0; dm < 3; ++dm)
        {
            auto p = cleanParams();
            p[P::DelayMode] = (float) dm; p[P::DelayMix] = 1; p[P::DelayTime] = 0.25f; p[P::DelayFeedback] = 0.3f; p[P::DelayPingPong] = 0;
            p[P::Env2Release] = 0.005f; p[P::Saturation] = 0;
            SynthEngine e; e.setParameters (p); e.prepare (48000.0, 256);
            juce::MidiBuffer m; m.addEvent (on (2, 60, 127), 0); m.addEvent (off (2, 60), 1200);
            juce::AudioBuffer<float> buf (2, 48000);
            e.process (buf, m, HostInfo {});
            double dry = 0, gap = 0, echo = 0;
            for (int i = 0; i < 1200; ++i) dry += buf.getSample (0, i) * buf.getSample (0, i);
            for (int i = 4000; i < 10000; ++i) gap += buf.getSample (0, i) * buf.getSample (0, i);
            for (int i = 12000; i < 13200; ++i) echo += buf.getSample (0, i) * buf.getSample (0, i);
            const char* names[] = { "Tape", "Digital", "LoFi" };
            char msg[96]; std::snprintf (msg, sizeof msg, "delay %s: echo at 250 ms (%.1f dB above gap)", names[dm], 10 * std::log10 ((echo / 1200 + 1e-20) / (gap / 6000 + 1e-20)));
            check (echo > gap * 20.0 && echo > dry * 0.01, msg);
        }
    }

    // ---------------------------------------------------------------------------------
    std::printf ("Audit: panel switches & MIDI\n");
    {
        auto renderHost = [] (SynthEngine& e, juce::MidiBuffer midi, int n, HostInfo h)
        {
            juce::AudioBuffer<float> b (2, n);
            e.process (b, midi, h);
            return b;
        };

        // LFO SYNC: rate from host tempo, phase locked to song position, follows tempo changes
        {
            auto p = cleanParams(); p[P::Lfo1Sync] = 1; p[P::Lfo1Division] = 5;   // 1/4
            SynthEngine e; e.setParameters (p); e.prepare (48000.0, 64);
            renderHost (e, {}, 64, HostInfo { 120.0, 0.25, true, true });
            const double hz120 = e.getLfo1Hz(), ph = e.getLfo1Phase();
            renderHost (e, {}, 64, HostInfo { 90.0, 3.5, true, true });
            const double hz90 = e.getLfo1Hz(), ph2 = e.getLfo1Phase();
            char msg[160];
            std::snprintf (msg, sizeof msg, "LFO SYNC 1/4: 120 BPM -> %.3f Hz (2.000), 90 BPM -> %.3f Hz (1.500); phase follows song position (%.3f, %.3f)",
                           hz120, hz90, ph, ph2);
            check (std::abs (hz120 - 2.0) < 1e-6 && std::abs (hz90 - 1.5) < 1e-6 && std::abs (ph - 0.25) < 0.02 && std::abs (ph2 - 0.5) < 0.02, msg);

            renderHost (e, {}, 64, HostInfo { 90.0, 3.5, false, true });     // transport stopped
            const double ph3 = e.getLfo1Phase();
            renderHost (e, {}, 4800, HostInfo { 90.0, 3.5, false, true });
            check (std::abs (e.getLfo1Phase() - ph3) > 0.05, "LFO SYNC with transport stopped: keeps running at tempo rate (free)");
        }

        // LFO TRIG: phase restarts at each note; without TRIG notes share the free LFO
        {
            auto p = cleanParams(); p[P::Lfo1KeyTrig] = 1; p[P::Lfo1Wave] = 5; p[P::Lfo1Rate] = 3.0f;  // saw up
            SynthEngine e; e.setParameters (p); e.prepare (48000.0, 64);
            juce::MidiBuffer a; a.addEvent (on (2, 60), 0);
            renderHost (e, a, 64, HostInfo {});
            renderHost (e, {}, 9600, HostInfo {});
            juce::MidiBuffer b; b.addEvent (on (3, 64), 0);
            renderHost (e, b, 64, HostInfo {});
            auto* v1 = voiceFor (e, 60); auto* v2 = voiceFor (e, 64);
            check (v1 && v2 && v2->getLfo1Value() < -0.9f && v1->getLfo1Value() > -0.6f, "LFO TRIG: new note starts its LFO from the beginning of the cycle");
            p[P::Lfo1KeyTrig] = 0; e.setParameters (p);
            juce::MidiBuffer c; c.addEvent (on (4, 67), 0);
            renderHost (e, c, 64, HostInfo {});
            renderHost (e, {}, 64, HostInfo {});
            auto* v3 = voiceFor (e, 67); auto* v1b = voiceFor (e, 60);
            check (v3 && v1b && std::abs (v3->getLfo1Value() - v1b->getLfo1Value()) < 1e-4, "LFO TRIG off: all notes share one free-running LFO");
        }

        // VCO-2 LOW F: not keyboard-tracked, sub-audio; VCO-2 SYNC: VCO-1 sets the pitch
        {
            auto p = cleanParams(); p[P::Vco2LowFreq] = 1; p[P::Vco2Range] = 0;
            SynthEngine e; e.setParameters (p); e.prepare (48000.0, 64);
            juce::MidiBuffer m; m.addEvent (on (2, 36), 0); m.addEvent (on (3, 84), 0);
            renderHost (e, m, 256, HostInfo {});
            auto* lo = voiceFor (e, 36); auto* hi = voiceFor (e, 84);
            char msg[128];
            std::snprintf (msg, sizeof msg, "VCO-2 LOW F: %.2f Hz on C2 and %.2f Hz on C6 (fixed, sub-audio)", lo ? lo->getVco2Hz() : 0.0, hi ? hi->getVco2Hz() : 0.0);
            check (lo && hi && std::abs (lo->getVco2Hz() - hi->getVco2Hz()) < 1e-9 && lo->getVco2Hz() < 5.0, msg);

            for (int r : { 0, 7, 19 })
            {
                auto q = cleanParams(); q[P::Vco2Sync] = 1; q[P::Vco2Range] = (float) r; q[P::SourceMix] = 1.0f;
                q[P::VcfCutoff] = 1.0f; q[P::VcfEnvMod] = 0; q[P::Saturation] = 0; q[P::VcfDrive] = 0;
                SynthEngine s2; s2.setParameters (q); s2.prepare (48000.0, 4800);
                juce::MidiBuffer mm; mm.addEvent (on (2, 45), 0);
                renderHost (s2, mm, 4800, HostInfo {});
                auto buf = renderHost (s2, {}, 9600, HostInfo {});
                // Period check: synced VCO-2 repeats at VCO-1's period (110 Hz -> 436.4 samples)
                const int per = 436;
                double diff = 0, ref = 0;
                for (int i = 2000; i < 9000; ++i) { const double a1 = buf.getSample (0, i), a2 = buf.getSample (0, i + per); diff += (a1 - a2) * (a1 - a2); ref += a1 * a1; }
                std::snprintf (msg, sizeof msg, "VCO-2 SYNC (VCO-2 +%d st): output repeats at VCO-1 pitch (residual %.1f dB)", r, 10 * std::log10 (diff / ref + 1e-12));
                check (diff < ref * 0.02, msg);
            }
        }

        // ENV KEY FLW: higher notes shorter; ENV-1 and ENV-2 independent
        {
            auto timeTo = [&] (bool kf1, bool kf2, int note, bool useEnv1)
            {
                auto p = cleanParams();
                p[P::Env1KeyFollow] = kf1 ? 1.0f : 0.0f; p[P::Env2KeyFollow] = kf2 ? 1.0f : 0.0f;
                p[P::Env1Attack] = 0.001f; p[P::Env1Decay] = 1.0f; p[P::Env1Sustain] = 0.0f;
                p[P::Env2Attack] = 0.001f; p[P::Env2Decay] = 1.0f; p[P::Env2Sustain] = 0.0f;
                SynthEngine e; e.setParameters (p); e.prepare (48000.0, 48);
                juce::MidiBuffer m; m.addEvent (on (2, note), 0);
                renderHost (e, m, 48, HostInfo {});
                for (int i = 1; i < 2000; ++i)
                {
                    auto* v = voiceFor (e, note);
                    const double val = v ? (useEnv1 ? v->getEnv1Value() : (double) v->getLevel()) : 0.0;
                    if (val < 0.1) return i * 0.001;
                    renderHost (e, {}, 48, HostInfo {});
                }
                return 2.0;
            };
            const double e1lo = timeTo (true, false, 36, true), e1mid = timeTo (true, false, 60, true), e1hi = timeTo (true, false, 84, true);
            const double e2fixed = timeTo (true, false, 84, false), e2ref = timeTo (false, false, 84, false), e2kf = timeTo (false, true, 84, false);
            char msg[200];
            std::snprintf (msg, sizeof msg, "ENV-1 KEY FLW decay to -20 dB: C2 %.2f s, C4 %.2f s, C6 %.2f s (shorter going up)", e1lo, e1mid, e1hi);
            check (e1lo > e1mid * 1.5 && e1mid > e1hi * 1.5, msg);
            std::snprintf (msg, sizeof msg, "ENV-2 independent of ENV-1 KEY FLW (%.2f s = %.2f s); ENV-2 KEY FLW alone shortens C6 to %.2f s", e2fixed, e2ref, e2kf);
            check (std::abs (e2fixed - e2ref) < 0.01 && e2kf < e2ref * 0.7, msg);
        }

        // Sustain pedal (CC64): notes hold after key release, release when pedal goes up
        {
            auto p = cleanParams(); p[P::MpeEnabled] = 0;
            SynthEngine e; e.setParameters (p); e.prepare (48000.0, 256);
            juce::MidiBuffer m;
            m.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 0);
            m.addEvent (on (1, 60), 10); m.addEvent (off (1, 60), 100);
            renderHost (e, m, 4800, HostInfo {});
            const bool held = countKeyDown (e) == 1;
            juce::MidiBuffer u; u.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 0);
            renderHost (e, u, 4800, HostInfo {});
            check (held && countKeyDown (e) == 0, "Sustain pedal (CC64) holds released notes and lets them go on pedal up");
        }
    }

    // ---------------------------------------------------------------------------------
    std::printf ("Real-time safety & buffer handling\n");
    {
        auto p = getFactoryPresets()[61].toSnapshot();   // Poly Synth with chorus/reverb
        p[P::ReverbMix] = 0.3f; p[P::DelayMix] = 0.3f; p[P::DelayMode] = 0; p[P::OdDrive] = 0.3f; p[P::TapeWow] = 0.3f;
        p[P::Polyphony] = 16; p[P::ArpOn] = 0;
        SynthEngine e; e.setParameters (p); e.prepare (48000.0, 256);
        juce::AudioBuffer<float> buf (2, 256);

        auto play = [&] (int firstChannel)
        {
            juce::MidiBuffer m;
            for (int i = 0; i < 16; ++i) m.addEvent (on (firstChannel + (i % 15), 36 + i * 3), i);
            m.addEvent (juce::MidiMessage::pitchWheel (2, 12000), 40);
            m.addEvent (juce::MidiMessage::channelPressureChange (3, 90), 60);
            m.addEvent (juce::MidiMessage::controllerEvent (4, 74, 20), 80);
            m.addEvent (juce::MidiMessage::controllerEvent (1, 1, 100), 90);
            m.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 100);
            e.process (buf, m, HostInfo {});
            for (int b = 0; b < 100; ++b) e.process (buf, {}, HostInfo { 120.0, b * 0.01, true, true });
            juce::MidiBuffer offs;
            for (int i = 0; i < 16; ++i) offs.addEvent (off (firstChannel + (i % 15), 36 + i * 3), i);
            offs.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 50);
            e.process (buf, offs, HostInfo {});
            for (int b = 0; b < 400; ++b) e.process (buf, {}, HostInfo {});
        };
        play (2);                          // warm-up (JUCE's MPE note list grows once here)
        allocCount = 0; countAllocs = true;
        play (2); play (2); play (2);
        countAllocs = false;
        char msg[128]; std::snprintf (msg, sizeof msg, "no memory allocation in the audio path after warm-up (%ld allocations)", allocCount.load());
        check (allocCount.load() == 0, msg);

        // Block-size independence: 1, 7, 64, 512 and 2048 (> prepared size) give the same sound
        auto rmsWithBlock = [&] (int block)
        {
            auto q = cleanParams(); q[P::Saturation] = 0;
            SynthEngine x; x.setParameters (q); x.prepare (48000.0, 512);
            juce::MidiBuffer m; m.addEvent (on (2, 48), 0); m.addEvent (on (3, 55), 0); m.addEvent (on (4, 64), 0);
            return render (x, m, 48000, block);
        };
        const auto ref = rmsWithBlock (512);
        bool same = true;
        for (int block : { 1, 7, 64, 2048 })
        {
            const auto st = rmsWithBlock (block);
            same = same && st.finite && std::abs (20.0 * std::log10 (st.rms / ref.rms)) < 0.2;
        }
        check (same, "block sizes 1 / 7 / 64 / 512 / 2048 give the same level (< 0.2 dB)");

        // Sample-rate change while running
        SynthEngine s; s.setParameters (cleanParams()); s.prepare (44100.0, 256);
        juce::MidiBuffer m; m.addEvent (on (2, 60), 0);
        render (s, m, 4410);
        s.prepare (96000.0, 512);
        juce::MidiBuffer m2; m2.addEvent (on (2, 64), 0);
        const auto after = render (s, m2, 9600, 512);
        check (after.finite && after.peak > 0.01f && after.peak < 1.0f, "sample-rate change 44.1 -> 96 kHz while running");
    }

    // ---------------------------------------------------------------------------------
    std::printf ("CPU\n");
    {
        auto p = getFactoryPresets()[2].toSnapshot();   // strings with chorus/reverb
        p[P::Polyphony] = 16; p[P::Oversampling] = 1;
        SynthEngine e; e.setParameters (p); e.prepare (48000.0, 256);
        juce::MidiBuffer m;
        for (int i = 0; i < 16; ++i) m.addEvent (on (2 + (i % 15), 36 + i * 3), 0);
        const auto t0 = std::chrono::steady_clock::now();
        render (e, m, 48000 * 10);
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        char msg[128]; std::snprintf (msg, sizeof msg, "16 voices, 2x OS, FX: %.1f%% of one core (10 s audio in %.2f s)", secs * 10.0, secs);
        check (secs < 10.0 * 0.5, msg);

        p[P::ReverbMix] = 0.4f; p[P::DelayMix] = 0.3f; p[P::DelayMode] = 0; p[P::ChorusMode] = 3; p[P::OdDrive] = 0.3f; p[P::TapeWow] = 0.3f;
        SynthEngine f; f.setParameters (p); f.prepare (48000.0, 256);
        const auto t1 = std::chrono::steady_clock::now();
        render (f, m, 48000 * 10);
        const double s2 = std::chrono::duration<double> (std::chrono::steady_clock::now() - t1).count();
        std::snprintf (msg, sizeof msg, "16 voices + all master effects on: %.1f%% of one core", s2 * 10.0);
        check (s2 < 10.0 * 0.5, msg);
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
