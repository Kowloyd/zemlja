// Offline demo renderer: plays scripted MPE performances through the real
// ZEMLJA engine and writes a 48 kHz / 24-bit stereo WAV.
//   usage: ZemljaDemoRender out.wav

#include <juce_audio_basics/juce_audio_basics.h>
#include "Engine/SynthEngine.h"
#include "Presets/FactoryPresets.h"

#include <cstdio>
#include <cmath>
#include <functional>
#include <vector>

using namespace zemlja;

namespace
{
    constexpr double SR = 48000.0;

    const FactoryPreset& preset (const char* name)
    {
        for (auto& p : getFactoryPresets()) if (juce::String (p.name) == name) return p;
        return getFactoryPresets()[0];
    }

    // A performance = one engine + timed MIDI, MPE lower zone (members ch 2..16)
    struct Part
    {
        ParamSnapshot params;
        float gainDb = 0.0f;
        std::vector<std::pair<double, juce::MidiMessage>> events;
        int nextChannel = 2;

        int channel() { const int c = nextChannel; nextChannel = nextChannel >= 16 ? 2 : nextChannel + 1; return c; }

        void add (double t, const juce::MidiMessage& m) { events.emplace_back (t, m); }

        // Plays a note on its own MPE channel; returns the channel for expression curves
        int note (double t, double dur, int pitch, int vel = 100)
        {
            const int ch = channel();
            add (t - 0.0005, juce::MidiMessage::pitchWheel (ch, 8192));
            add (t - 0.0005, juce::MidiMessage::controllerEvent (ch, 74, 64));
            add (t - 0.0005, juce::MidiMessage::channelPressureChange (ch, 0));
            add (t, juce::MidiMessage::noteOn (ch, pitch, (juce::uint8) vel));
            add (t + dur, juce::MidiMessage::noteOff (ch, pitch));
            return ch;
        }

        void curve (double t0, double t1, const std::function<juce::MidiMessage (double)>& make)
        {
            for (double t = t0; t <= t1; t += 0.01)
                add (t, make ((t - t0) / std::max (1.0e-6, t1 - t0)));
        }

        void pressure (int ch, double t0, double t1, std::function<double (double)> f)
        {
            curve (t0, t1, [ch, f] (double x) { return juce::MidiMessage::channelPressureChange (ch, juce::jlimit (0, 127, (int) std::lround (f (x) * 127))); });
        }
        void slide (int ch, double t0, double t1, std::function<double (double)> f)
        {
            curve (t0, t1, [ch, f] (double x) { return juce::MidiMessage::controllerEvent (ch, 74, juce::jlimit (0, 127, (int) std::lround (f (x) * 127))); });
        }
        void bend (int ch, double t0, double t1, std::function<double (double)> semis)   // 48 st range
        {
            curve (t0, t1, [ch, semis] (double x) { return juce::MidiMessage::pitchWheel (ch, juce::jlimit (0, 16383, (int) std::lround (8192 + semis (x) / 48.0 * 8192))); });
        }
    };

    struct Section { double start; std::vector<Part> parts; double length; };

    void renderPart (Part& part, std::vector<float>& L, std::vector<float>& R, double start, double length)
    {
        SynthEngine engine;
        engine.setParameters (part.params);
        engine.prepare (SR, 512);

        std::sort (part.events.begin(), part.events.end(), [] (auto& a, auto& b) { return a.first < b.first; });
        const int total = (int) (length * SR);
        const int offset = (int) (start * SR);
        juce::AudioBuffer<float> buf (2, 512);
        const float g = juce::Decibels::decibelsToGain (part.gainDb);
        size_t ev = 0;

        for (int pos = 0; pos < total; pos += 512)
        {
            const int n = std::min (512, total - pos);
            buf.setSize (2, n, false, false, true);
            juce::MidiBuffer midi;
            while (ev < part.events.size() && part.events[ev].first * SR < pos + n)
            {
                midi.addEvent (part.events[ev].second, juce::jlimit (0, n - 1, (int) (part.events[ev].first * SR) - pos));
                ++ev;
            }
            engine.process (buf, midi, HostInfo { 112.0, 0.0, false, false });
            for (int i = 0; i < n; ++i)
            {
                const size_t idx = (size_t) (offset + pos + i);
                if (idx < L.size()) { L[idx] += buf.getSample (0, i) * g; R[idx] += buf.getSample (1, i) * g; }
            }
        }
    }

    bool writeWav (const char* path, const std::vector<float>& L, const std::vector<float>& R)
    {
        FILE* f = std::fopen (path, "wb");
        if (! f) return false;
        const uint32_t n = (uint32_t) L.size(), dataBytes = n * 2 * 3;
        auto u32 = [f] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
        auto u16 = [f] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
        std::fwrite ("RIFF", 1, 4, f); u32 (36 + dataBytes); std::fwrite ("WAVEfmt ", 1, 8, f);
        u32 (16); u16 (1); u16 (2); u32 ((uint32_t) SR); u32 ((uint32_t) SR * 6); u16 (6); u16 (24);
        std::fwrite ("data", 1, 4, f); u32 (dataBytes);
        for (uint32_t i = 0; i < n; ++i)
            for (float s : { L[i], R[i] })
            {
                const int32_t v = (int32_t) std::lround (juce::jlimit (-1.0f, 1.0f, s) * 8388607.0f);
                const uint8_t b[3] = { (uint8_t) (v & 0xFF), (uint8_t) ((v >> 8) & 0xFF), (uint8_t) ((v >> 16) & 0xFF) };
                std::fwrite (b, 1, 3, f);
            }
        std::fclose (f);
        return true;
    }
}

int main (int argc, char** argv)
{
    const char* out = argc > 1 ? argv[1] : "zemlja_demo.wav";

    if (argc > 2 && juce::String (argv[2]) == "presets")   // 10-preset tour
    {
        const double beat = 60.0 / 110.0;
        struct Item { const char* name; int kind; float gain; };   // kind: 0 chords, 1 bass, 2 lead, 3 arp, 4 bells, 5 mpe lead
        const Item items[] = {
            { "SYNTH BRASS", 0, 0 }, { "MID STRINGS", 0, 0 }, { "CARS SYNC", 0, -1 }, { "SYNC LEAD", 2, 6 },
            { "HONKY TONK", 0, 0 }, { "CHIME", 4, 3 }, { "Unison Bass", 1, 3 }, { "Arp Sequence", 3, 6 },
            { "PWM Pad", 0, 0 }, { "MPE Expressive Lead", 5, -1 } };
        const int chords[4][4] = { { 57, 60, 64, 69 }, { 53, 57, 60, 65 }, { 55, 60, 64, 67 }, { 52, 55, 59, 64 } };
        const double seg = 8 * beat + 1.6;      // phrase + tail
        std::vector<float> L ((size_t) ((seg * 10 + 1.0) * SR)), R (L.size());
        std::printf ("Track list:\n");
        for (int k = 0; k < 10; ++k)
        {
            Part p { preset (items[k].name).toSnapshot(), items[k].gain };
            const double t0 = 0.05;
            switch (items[k].kind)
            {
                case 0:
                    for (int c = 0; c < 4; ++c)
                        for (int n = 0; n < 4; ++n) p.note (t0 + c * 2 * beat + n * 0.008, 1.9 * beat, chords[c][n], 96);
                    break;
                case 1:
                {
                    const int roots[] = { 33, 33, 29, 31 };
                    for (int c = 0; c < 4; ++c)
                        for (int s8 = 0; s8 < 4; ++s8) p.note (t0 + (c * 2 + s8 * 0.5) * beat, 0.42 * beat, roots[c] + (s8 == 3 ? 12 : 0), s8 % 2 ? 90 : 120);
                    break;
                }
                case 2: case 5:
                {
                    const int mel[] = { 69, 72, 74, 76, 79, 76, 74, 72, 74 };
                    const double len[] = { 1, 0.5, 0.5, 1, 1.5, 0.5, 1, 0.5, 1.5 };
                    double mt = 0;
                    for (int i = 0; i < 9; ++i)
                    {
                        const int c = p.note (t0 + mt * beat, len[i] * beat * 1.02, mel[i], 105);
                        if (items[k].kind == 5)
                        {
                            p.pressure (c, t0 + mt * beat + 0.05, t0 + (mt + len[i]) * beat, [] (double x) { return 0.3 + 0.6 * std::sin (3.14159 * x); });
                            if (i == 4) p.bend (c, t0 + (mt + 0.6) * beat, t0 + (mt + 1.2) * beat, [] (double x) { return 2.0 * x * x * (3 - 2 * x); });
                            if (i == 8) p.bend (c, t0 + (mt + 0.8) * beat, t0 + (mt + 1.5) * beat, [] (double x) { return -2.0 * x; });
                        }
                        mt += len[i];
                    }
                    break;
                }
                case 3:
                    p.params[P::ArpRate] = (float) (1.0 / (beat / 4.0));
                    for (int c = 0; c < 4; ++c)
                        for (int n = 0; n < 3; ++n) p.note (t0 + c * 2 * beat + 0.001 * n, 2 * beat - 0.02, chords[c][n], 100);
                    break;
                case 4:
                {
                    const int notes[] = { 72, 79, 76, 84, 81, 74, 77, 72 };
                    for (int i = 0; i < 8; ++i) p.note (t0 + i * beat, 0.6 * beat, notes[i], 100);
                    break;
                }
            }
            const double start = k * seg;
            renderPart (p, L, R, start, seg + 1.0);
            std::printf ("  %d:%02d  %s\n", (int) start / 60, (int) start % 60, items[k].name);
        }
        float peak = 0; for (size_t i = 0; i < L.size(); ++i) peak = std::max (peak, std::max (std::abs (L[i]), std::abs (R[i])));
        const float g = juce::Decibels::decibelsToGain (-1.0f) / std::max (1.0e-6f, peak);
        for (size_t i = 0; i < L.size(); ++i) { L[i] *= g; R[i] *= g; }
        return writeWav (out, L, R) ? 0 : 1;
    }

    if (argc > 3 && juce::String (argv[2]) == "tone")   // debug: single note of a preset
    {
        Part p { preset (argv[3]).toSnapshot(), 0.0f };
        p.note (0.1, 2.5, 40, 100);
        std::vector<float> L ((size_t) (4 * SR)), R ((size_t) (4 * SR));
        renderPart (p, L, R, 0.0, 4.0);
        return writeWav (out, L, R) ? 0 : 1;
    }
    std::vector<Section> sections;
    double t = 0.0;
    const double beat = 60.0 / 112.0;   // 112 BPM

    // 1) Brass: classic poly brass, each chord note swells with its own pressure ---------
    {
        Part p { preset ("SYNTH BRASS").toSnapshot(), -1.0f };
        const int chords[4][4] = { { 57, 60, 64, 69 }, { 53, 57, 60, 65 }, { 55, 60, 64, 67 }, { 55, 59, 62, 67 } };
        for (int c = 0; c < 4; ++c)
        {
            const double t0 = c * 4 * beat;
            for (int k = 0; k < 4; ++k)
            {
                const int ch = p.note (t0 + k * 0.012, 3.6 * beat, chords[c][k], 92 + k * 6);
                const double phase = k * 0.7;
                p.pressure (ch, t0 + 0.2, t0 + 3.5 * beat, [phase] (double x) { return 0.25 + 0.55 * std::sin (juce::MathConstants<double>::pi * x) * (0.75 + 0.25 * std::sin (phase + x * 6)); });
            }
            p.note (t0, 3.8 * beat, chords[c][0] - 12, 100);
        }
        sections.push_back ({ t, { p }, 16 * beat + 2.5 });
        t += 16 * beat + 0.4;
    }

    // 2) Strings: slow ensemble pad -----------------------------------------------------
    {
        Part p { preset ("MID STRINGS").toSnapshot(), 0.0f };
        const int chords[3][4] = { { 50, 57, 62, 65 }, { 46, 53, 62, 65 }, { 48, 55, 60, 64 } };
        for (int c = 0; c < 3; ++c)
            for (int k = 0; k < 4; ++k)
                p.note (c * 3.2 + k * 0.03, 3.1, chords[c][k], 85);
        sections.push_back ({ t, { p }, 9.6 + 2.5 });
        t += 9.6 + 0.6;
    }

    // 3) MPE showcase: held chord, every note shaped independently -----------------------
    {
        Part p { preset ("MPE Sweep Pad").toSnapshot(), 0.5f };
        const int notes[4] = { 45, 52, 57, 60 };
        int ch[4];
        for (int k = 0; k < 4; ++k) ch[k] = p.note (0.05 * k, 11.0, notes[k], 90);
        // note 1: slow slide sweep (filter opens) ; note 2: pressure swells ;
        // note 3: bends up a whole tone and back ; note 4: slide wobble + pressure vibrato
        p.slide (ch[0], 0.5, 9.5, [] (double x) { return 0.15 + 0.8 * std::sin (juce::MathConstants<double>::pi * x); });
        p.pressure (ch[1], 1.0, 10.0, [] (double x) { return 0.5 + 0.5 * std::sin (x * 14.0); });
        p.bend (ch[2], 3.0, 4.0, [] (double x) { return 2.0 * x * x * (3 - 2 * x); });
        p.bend (ch[2], 6.5, 7.5, [] (double x) { return 2.0 * (1 - x * x * (3 - 2 * x)); });
        p.slide (ch[3], 2.0, 10.0, [] (double x) { return 0.5 + 0.35 * std::sin (x * 22.0); });
        p.pressure (ch[3], 5.0, 10.0, [] (double x) { return std::min (1.0, x * 1.5); });
        sections.push_back ({ t, { p }, 11.0 + 3.0 });
        t += 11.0 + 0.8;
    }

    // 4) Sync lead over unison bass ------------------------------------------------------
    {
        Part lead { preset ("SYNC LEAD").toSnapshot(), -1.0f };
        Part bass { preset ("Unison Bass").toSnapshot(), -2.0f };
        const int melody[] = { 69, 72, 74, 76, 74, 72, 76, 79, 81, 79, 76, 74 };
        const double lens[] = { 1, 0.5, 0.5, 1.5, 0.5, 1, 1, 0.5, 1.5, 0.5, 1, 2 };
        double mt = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            const int c = lead.note (mt * beat, lens[i] * beat * 1.02, melody[i], 105);
            if (lens[i] >= 1.5)
                lead.pressure (c, mt * beat + 0.2, (mt + lens[i]) * beat, [] (double x) { return 0.3 + 0.6 * x; });
            mt += lens[i];
        }
        const int roots[] = { 33, 29, 31, 28 };
        for (int bar = 0; bar < 3; ++bar)
            for (int s = 0; s < 8; ++s)
                bass.note ((bar * 4 + s * 0.5) * beat, 0.42 * beat, roots[bar] + (s % 4 == 3 ? 12 : 0), s % 2 ? 90 : 120);
        sections.push_back ({ t, { lead, bass }, 12 * beat + 2.5 });
        t += 12 * beat + 0.3;
    }

    // 5) Arpeggio + chord stabs ---------------------------------------------------------
    {
        Part arp { preset ("Arp Sequence").toSnapshot(), 8.0f };
        arp.params[P::ArpRate] = (float) (1.0 / (beat / 4.0));     // 16ths at 112 BPM
        const int chords[4][3] = { { 57, 60, 64 }, { 53, 57, 60 }, { 55, 59, 62 }, { 52, 55, 59 } };
        for (int c = 0; c < 4; ++c)
            for (int k = 0; k < 3; ++k)
                arp.note (c * 4 * beat + 0.001 * k, 4 * beat - 0.02, chords[c][k], 100);

        Part stab { preset ("Chord Stab").toSnapshot(), 2.0f };
        const int roots[] = { 45, 41, 43, 40 };
        for (int c = 0; c < 4; ++c)
        {
            stab.note ((c * 4 + 0) * beat, 0.3 * beat, roots[c], 110);
            stab.note ((c * 4 + 2.5) * beat, 0.3 * beat, roots[c], 95);
        }
        sections.push_back ({ t, { arp, stab }, 16 * beat + 3.0 });
        t += 16 * beat + 0.6;
    }

    // 6) Cross-mod bells ----------------------------------------------------------------
    {
        Part p { preset ("X-Mod Bells").toSnapshot(), 9.0f };
        const int notes[] = { 72, 79, 76, 84, 81, 74 };
        for (int i = 0; i < 6; ++i)
        {
            const int c = p.note (i * 0.6, 0.5, notes[i], 100);
            p.slide (c, i * 0.6, i * 0.6 + 0.5, [i] (double x) { return 0.5 + 0.08 * i * x; });
        }
        sections.push_back ({ t, { p }, 3.6 + 3.0 });
        t += 3.6 + 0.8;
    }

    // 7) Expressive MPE lead: slides between notes, pressure vibrato -------------------
    {
        Part p { preset ("MPE Expressive Lead").toSnapshot(), -1.0f };
        int c = p.note (0.0, 2.6, 64, 100);
        p.bend (c, 0.0, 0.25, [] (double x) { return -1.0 + x; });                // scoop in
        p.pressure (c, 0.3, 2.5, [] (double x) { return 0.2 + 0.7 * x; });
        c = p.note (2.6, 1.4, 67, 95);
        p.slide (c, 2.6, 4.0, [] (double x) { return 0.4 + 0.5 * x; });
        c = p.note (4.0, 3.0, 69, 110);
        p.bend (c, 5.2, 5.8, [] (double x) { return 3.0 * x * x * (3 - 2 * x); }); // slide up to C
        p.pressure (c, 4.2, 7.0, [] (double x) { return 0.4 + 0.55 * std::sin (juce::MathConstants<double>::pi * x); });
        c = p.note (7.0, 2.8, 71, 90);
        p.bend (c, 8.6, 9.8, [] (double x) { return -2.0 * x; });                  // fall-off
        p.pressure (c, 7.2, 9.8, [] (double x) { return 0.8 - 0.8 * x; });
        Part pad { preset ("Glass Keys").toSnapshot(), -9.0f };
        for (int n : { 48, 55, 60, 64 }) pad.note (0.0, 9.5, n, 70);
        sections.push_back ({ t, { p, pad }, 10.0 + 3.5 });
        t += 10.0 + 0.5;
    }

    // 8) Ending: resonant sweep chord ------------------------------------------------------
    {
        Part p { preset ("Resonant Sweep").toSnapshot(), -2.0f };
        for (int n : { 45, 52, 57, 64 }) p.note (0.0, 6.0, n, 90);
        sections.push_back ({ t, { p }, 6.0 + 4.0 });
        t += 6.0 + 4.0;
    }

    const double total = t + 1.0;
    std::vector<float> L ((size_t) (total * SR), 0.0f), R ((size_t) (total * SR), 0.0f);
    for (auto& s : sections)
        for (auto& part : s.parts)
            renderPart (part, L, R, s.start, s.length);

    // Normalise to -1 dBFS
    float peak = 0.0f;
    for (size_t i = 0; i < L.size(); ++i) peak = std::max (peak, std::max (std::abs (L[i]), std::abs (R[i])));
    const float norm = peak > 0.0f ? juce::Decibels::decibelsToGain (-1.0f) / peak : 1.0f;
    for (size_t i = 0; i < L.size(); ++i) { L[i] *= norm; R[i] *= norm; }

    // Fade-out over the final second
    const size_t fade = (size_t) SR;
    for (size_t i = 0; i < fade; ++i) { const float g = 1.0f - (float) i / fade; L[L.size() - fade + i] *= g; R[R.size() - fade + i] *= g; }

    std::printf ("Rendered %.1f s, raw peak %.3f, normalised by %.2f dB\n", total, peak, juce::Decibels::gainToDecibels (norm));
    return writeWav (out, L, R) ? 0 : 1;
}
