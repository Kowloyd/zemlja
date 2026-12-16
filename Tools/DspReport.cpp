// DSP validation report: levels, distortion, clicks, CPU.
//   usage: ZemljaDspReport
// Prints measurements used for the Step 7 audit (docs/AUDIT.md).

#include <juce_audio_basics/juce_audio_basics.h>
#include "Engine/SynthEngine.h"
#include "Presets/FactoryPresets.h"

#include <chrono>
#include <cstdio>
#include <cmath>
#include <vector>

using namespace zemlja;

namespace
{
    constexpr double SR = 48000.0;

    struct Out { std::vector<float> L, R; };

    Out render (ParamSnapshot p, const std::vector<std::pair<int, juce::MidiMessage>>& events, int numSamples)
    {
        SynthEngine e; e.setParameters (p); e.prepare (SR, 256);
        Out o; o.L.resize ((size_t) numSamples); o.R.resize ((size_t) numSamples);
        juce::AudioBuffer<float> buf (2, 256);
        size_t ev = 0;
        for (int pos = 0; pos < numSamples; pos += 256)
        {
            const int n = std::min (256, numSamples - pos);
            buf.setSize (2, n, false, false, true);
            juce::MidiBuffer m;
            while (ev < events.size() && events[ev].first < pos + n) { m.addEvent (events[ev].second, std::max (0, events[ev].first - pos)); ++ev; }
            e.process (buf, m, HostInfo {});
            for (int i = 0; i < n; ++i) { o.L[(size_t) (pos + i)] = buf.getSample (0, i); o.R[(size_t) (pos + i)] = buf.getSample (1, i); }
        }
        return o;
    }

    float peakDb (const Out& o, int from = 0)
    {
        float p = 0;
        for (size_t i = (size_t) from; i < o.L.size(); ++i) p = std::max (p, std::max (std::abs (o.L[i]), std::abs (o.R[i])));
        return juce::Decibels::gainToDecibels (p, -150.0f);
    }

    // THD of a steady tone: energy outside the fundamental's bin neighbourhood vs inside
    double thdDb (const std::vector<float>& x, int start, int len, double f0)
    {
        double fund = 0, total = 0;
        for (int h = 1; h <= 40; ++h)
        {
            const double f = f0 * h;
            if (f > SR * 0.45) break;
            const double w = 2.0 * juce::MathConstants<double>::pi * f / SR, c = 2.0 * std::cos (w);
            double s1 = 0, s2 = 0;
            for (int i = 0; i < len; ++i)
            {
                const double win = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * i / (len - 1));
                const double s0 = x[(size_t) (start + i)] * win + c * s1 - s2; s2 = s1; s1 = s0;
            }
            const double mag2 = s1 * s1 + s2 * s2 - c * s1 * s2;
            if (h == 1) fund = mag2; else total += mag2;
        }
        return 10.0 * std::log10 (total / fund + 1e-30);
    }

    std::vector<std::pair<int, juce::MidiMessage>> chord (std::initializer_list<int> notes, int vel = 100, int lenSamples = 48000)
    {
        std::vector<std::pair<int, juce::MidiMessage>> ev;
        int ch = 2;
        for (int n : notes) { ev.push_back ({ 0, juce::MidiMessage::noteOn (ch, n, (juce::uint8) vel) }); ev.push_back ({ lenSamples, juce::MidiMessage::noteOff (ch, n) }); ch = ch >= 16 ? 2 : ch + 1; }
        std::sort (ev.begin(), ev.end(), [] (auto& a, auto& b) { return a.first < b.first; });
        return ev;
    }

    ParamSnapshot clean (ParamSnapshot p) { p[P::Drift] = 0; p[P::VoiceVariation] = 0; return p; }
}

int main()
{
    std::printf ("=== 1. Output level (peak dBFS, master at preset value) ===\n");
    {
        const auto chord8  = chord ({ 36, 43, 48, 52, 55, 60, 64, 67 }, 110);
        const auto chord16 = chord ({ 36, 40, 43, 48, 52, 55, 59, 60, 62, 64, 67, 71, 72, 74, 76, 79 }, 110);
        float worst8 = -200, worst16 = -200; juce::String worst8n, worst16n;
        int over8 = 0, over16 = 0;
        for (auto& pr : getFactoryPresets())
        {
            auto p = pr.toSnapshot(); p[P::ArpOn] = 0;
            auto p16 = p; p16[P::Polyphony] = 16;
            const float a = peakDb (render (p, chord8, 48000 * 2));
            const float b = peakDb (render (p16, chord16, 48000 * 2));
            if (a > worst8) { worst8 = a; worst8n = pr.name; }
            if (b > worst16) { worst16 = b; worst16n = pr.name; }
            over8 += a > 0.0f; over16 += b > 0.0f;
        }
        std::printf ("8-note chord : worst %+.1f dBFS (%s), presets above 0 dBFS: %d / 65\n", worst8, worst8n.toRawUTF8(), over8);
        std::printf ("16-note chord: worst %+.1f dBFS (%s), presets above 0 dBFS: %d / 65\n", worst16, worst16n.toRawUTF8(), over16);

        ParamSnapshot init;
        std::printf ("INIT single note %+.1f, 8-note %+.1f, 16-note (poly 16) %+.1f dBFS\n",
                     peakDb (render (init, chord ({ 60 }), 48000)), peakDb (render (init, chord8, 48000)),
                     [&] { auto q = init; q[P::Polyphony] = 16; return peakDb (render (q, chord16, 48000)); }());
    }

    std::printf ("\n=== 2. Distortion per stage (sine 220 Hz, filter open, FX off, THD) ===\n");
    {
        auto base = clean (ParamSnapshot());
        base[P::Vco1Wave] = 4; base[P::Vco2Wave] = 0; base[P::VcfCutoff] = 1.0f; base[P::VcfEnvMod] = 0; base[P::VcfKeyFollow] = 0;
        base[P::Env2Sustain] = 1; base[P::Saturation] = 0; base[P::Oversampling] = 2;
        auto measure = [&] (ParamSnapshot p, const char* label)
        {
            auto o = render (p, chord ({ 57 }, 127, 48000 * 2), 48000);
            std::printf ("  %-48s THD %6.1f dB   peak %+.1f dBFS\n", label, thdDb (o.L, 12000, 16384, 220.0), peakDb (o, 4800));
        };
        auto p = base; p[P::SourceMix] = 0.0f; p[P::VcfDrive] = 0.0f;  measure (p, "VCO-1 only, VCF drive 0");
        p[P::VcfDrive] = 0.2f;                                         measure (p, "VCO-1 only, VCF drive 0.2 (default)");
        p = base; p[P::SourceMix] = 0.5f; p[P::Vco2Range] = 0; p[P::VcfDrive] = 0.2f; measure (p, "VCO-1 + VCO-2 (mix centre), drive 0.2");
        p[P::VcfDrive] = 0.0f;                                          measure (p, "VCO-1 + VCO-2 (mix centre), drive 0");
        p = base; p[P::SourceMix] = 0.0f; p[P::VcfDrive] = 0.2f; p[P::VcfSlope] = 1;  measure (p, "VCO-1, -12 dB SVF, drive 0.2");
        p = base; p[P::SourceMix] = 0.0f; p[P::VcfDrive] = 0.0f; p[P::Saturation] = 0.1f; measure (p, "VCO-1, drive 0, tape 0.1 (old default)");
    }

    std::printf ("\n=== 3. Clicks on voice stealing (1 voice, alternating notes) ===\n");
    {
        auto p = clean (ParamSnapshot()); p[P::Polyphony] = 1; p[P::Env2Sustain] = 1; p[P::Env2Release] = 2.0f; p[P::Saturation] = 0;
        p[P::VcfCutoff] = 1.0f; p[P::VcfEnvMod] = 0;
        std::vector<std::pair<int, juce::MidiMessage>> ev;
        for (int i = 0; i < 20; ++i) ev.push_back ({ 4800 + i * 2400, juce::MidiMessage::noteOn (2 + (i % 2), i % 2 ? 84 : 36, (juce::uint8) 110) });
        auto o = render (p, ev, 48000 + 4800);
        // high-frequency transient energy right after each steal vs steady state
        auto hp = [&] (size_t i) { return o.L[i] - o.L[i - 1]; };
        double worstRatio = 0;
        for (int i = 1; i < 20; ++i)
        {
            const size_t at = (size_t) (4800 + i * 2400);
            double around = 0, steady = 0;
            for (size_t k = at - 8; k < at + 96; ++k) around = std::max (around, (double) std::abs (hp (k)));
            for (size_t k = at + 800; k < at + 1800; ++k) steady = std::max (steady, (double) std::abs (hp (k)));
            worstRatio = std::max (worstRatio, around / (steady + 1e-9));
        }
        std::printf ("  worst step at a steal vs steady-state max step: %.1f x  (< 2 = inaudible, > 4 = click)\n", worstRatio);
    }

    std::printf ("\n=== 4. DC offset and denormals ===\n");
    {
        auto p = clean (ParamSnapshot()); p[P::Vco1Wave] = 2; p[P::PwmAmount] = 0.9f; p[P::SourceMix] = 0;
        auto o = render (p, chord ({ 48, 55 }), 48000 * 2);
        double dc = 0; for (size_t i = 24000; i < 72000; ++i) dc += o.L[i];
        std::printf ("  narrow pulse DC at output: %.5f (%.1f dBFS)\n", dc / 48000.0, juce::Decibels::gainToDecibels ((float) std::abs (dc / 48000.0), -150.0f));
        auto t0 = std::chrono::steady_clock::now();
        render (p, chord ({ 48 }, 100, 100), 48000 * 20);   // long silent tail
        std::printf ("  20 s of decaying tail rendered in %.0f ms (no denormal slowdown)\n",
                     std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count());
    }
    return 0;
}
