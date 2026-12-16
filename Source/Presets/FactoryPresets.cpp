#include "FactoryPresets.h"

// =============================================================================
//  64-patch factory memory, numbered 11..88 like the original (8 banks x 8).
//  Banks 1-4 recreate the classic factory sounds by name and character; the
//  exact original panel settings are not published, so these are voiced by ear
//  on this engine's architecture. Banks 5-8 are new patches in the same spirit.
//
//  Cheat sheet:
//   Cutoff knob: Hz = 20 * 1000^x   (0.3=160 Hz, 0.4=316, 0.5=630, 0.6=1.3k, 0.7=2.5k)
//   Env Mod: 10 octaves at 1.0      VCO-1 range idx: 0=16' 1=8' 2=4' 3=2'
//   VCO-1 wave: 0 Tri 1 Saw 2 Pulse 3 Square 4 Sine
//   VCO-2 wave: 0 Sine 1 Saw 2 Pulse 3 Noise 4 Tri 5 Square   (range in semitones)
//   Assign: 0 Solo 1 Unison 2 Poly1 3 Poly2
// =============================================================================

namespace zemlja
{
    namespace
    {
        using V = std::vector<std::pair<P, float>>;

        V operator+ (V a, const V& b) { a.insert (a.end(), b.begin(), b.end()); return a; }

        V osc (int w1, int r1, int w2, int r2, float fine, float mix)
        {
            return { { P::Vco1Wave, (float) w1 }, { P::Vco1Range, (float) r1 }, { P::Vco2Wave, (float) w2 },
                     { P::Vco2Range, (float) r2 }, { P::Vco2Fine, fine }, { P::SourceMix, mix } };
        }
        V vcf (float cutoff, float res, float env, float key, int slope = 0)
        {
            return { { P::VcfCutoff, cutoff }, { P::VcfResonance, res }, { P::VcfEnvMod, env },
                     { P::VcfKeyFollow, key }, { P::VcfSlope, (float) slope } };
        }
        V env1 (float a, float d, float s, float r) { return { { P::Env1Attack, a }, { P::Env1Decay, d }, { P::Env1Sustain, s }, { P::Env1Release, r } }; }
        V env2 (float a, float d, float s, float r) { return { { P::Env2Attack, a }, { P::Env2Decay, d }, { P::Env2Sustain, s }, { P::Env2Release, r } }; }
        V vib (float depth, float rate, float delay) { return { { P::VcoModLfo, depth }, { P::Lfo1Rate, rate }, { P::Lfo1Delay, delay } }; }
        V solo (float porta = 0.0f) { return { { P::AssignMode, 0 }, { P::PortaMode, porta > 0 ? 2.0f : 0.0f }, { P::PortaTime, porta } }; }
        V dry() { return { { P::Saturation, 0.08f } }; }
    }

    static std::vector<FactoryPreset> buildFactoryPresets();

    const std::vector<FactoryPreset>& getFactoryPresets()
    {
        static const std::vector<FactoryPreset> presets = []
        {
            auto list = buildFactoryPresets();
            // Version 1.0 had a 10 % tape-saturation default and a -6 dB master default.
            // INIT is now clean and 1 dB quieter (16-voice headroom, Step 7); every factory
            // patch that relied on the old defaults keeps them explicitly, so its sound is unchanged.
            for (size_t i = 1; i < list.size(); ++i)
            {
                bool hasSat = false, hasVol = false;
                for (auto& pv : list[i].values)
                {
                    hasSat = hasSat || pv.first == P::Saturation;
                    hasVol = hasVol || pv.first == P::MasterVolume;
                }
                if (! hasSat) list[i].values.push_back ({ P::Saturation, 0.1f });
                if (! hasVol) list[i].values.push_back ({ P::MasterVolume, -6.0f });
            }
            return list;
        }();
        return presets;
    }

    static std::vector<FactoryPreset> buildFactoryPresets()
    {
        return
        {
            { "INIT", "Init", {}, "--" },

            // ================= BANK 1 =================================================
            { "NEG SYNC", "Bank 1", osc (1, 1, 1, 12, 0, 1.0f) + vcf (0.62f, 0.12f, 0.2f, 0.5f) + env1 (0.001f, 0.9f, 0.25f, 0.5f) + env2 (0.002f, 1.2f, 0.6f, 0.45f)
                + V { { P::Vco2Sync, 1 }, { P::VcoModEnv, 0.42f }, { P::VcoModDest, 2 }, { P::Env1Polarity, 1 }, { P::VcfEnvSelect, 1 } }, "11" },
            { "NEG PLUCK", "Bank 1", osc (2, 1, 2, 0, 8, 0.5f) + vcf (0.66f, 0.28f, 0.32f, 0.6f) + env1 (0.001f, 0.3f, 0.0f, 0.25f) + env2 (0.001f, 0.9f, 0.0f, 0.35f)
                + V { { P::Env1Polarity, 1 }, { P::PwmAmount, 0.3f } }, "12" },
            { "SYNC SWEEP", "Bank 1", osc (1, 1, 1, 7, 0, 1.0f) + vcf (0.6f, 0.1f, 0.1f, 0.5f) + env2 (0.05f, 1.0f, 1.0f, 0.8f)
                + V { { P::Vco2Sync, 1 }, { P::VcoModLfo, 0.42f }, { P::VcoModDest, 2 }, { P::Lfo1Rate, 0.35f }, { P::Lfo1Wave, 4 } }, "13" },
            { "CARS SYNC", "Bank 1", osc (1, 1, 1, 5, 0, 0.8f) + vcf (0.55f, 0.1f, 0.25f, 0.6f) + env1 (0.001f, 0.45f, 0.2f, 0.3f) + env2 (0.002f, 0.6f, 0.8f, 0.3f)
                + V { { P::Vco2Sync, 1 }, { P::VcoModEnv, 0.38f }, { P::VcoModDest, 2 } }, "14" },
            { "SYNC LEAD", "Bank 1", solo (0.06f) + osc (1, 1, 1, 7, 0, 0.75f) + vcf (0.62f, 0.18f, 0.2f, 0.5f) + env1 (0.002f, 0.7f, 0.25f, 0.3f) + env2 (0.002f, 0.5f, 1.0f, 0.25f)
                + vib (0.1f, 5.8f, 0.6f) + V { { P::Vco2Sync, 1 }, { P::VcoModEnv, 0.42f }, { P::VcoModDest, 2 }, { P::Legato, 1 } }, "15" },
            { "HONKY TONK", "Bank 1", osc (2, 1, 2, 0, 18, 0.5f) + vcf (0.45f, 0.05f, 0.4f, 0.8f) + env1 (0.001f, 0.9f, 0.1f, 0.4f) + env2 (0.001f, 1.6f, 0.0f, 0.5f)
                + V { { P::PwmAmount, 0.3f }, { P::Env1KeyFollow, 1 }, { P::Env2KeyFollow, 1 }, { P::VelToAmp, 0.7f } }, "16" },
            { "HARP", "Bank 1", osc (1, 1, 0, 12, 0, 0.35f) + vcf (0.4f, 0.1f, 0.45f, 1.0f) + env1 (0.001f, 0.7f, 0.0f, 0.6f) + env2 (0.001f, 2.5f, 0.0f, 1.5f)
                + V { { P::Env1KeyFollow, 1 }, { P::Env2KeyFollow, 1 }, { P::VelToAmp, 0.6f } }, "17" },
            { "LO STRINGS", "Bank 1", osc (1, 0, 1, 0, 7, 0.5f) + vcf (0.52f, 0.05f, 0.05f, 0.6f, 1) + env2 (0.3f, 1.0f, 1.0f, 0.9f)
                + vib (0.06f, 5.5f, 1.0f) + V { { P::HpfCutoff, 0.12f } }, "18" },

            // ================= BANK 2 =================================================
            { "MID STRINGS", "Bank 2", osc (1, 1, 1, 0, 7, 0.5f) + vcf (0.6f, 0.05f, 0.05f, 0.7f, 1) + env2 (0.28f, 1.0f, 1.0f, 0.9f)
                + vib (0.07f, 5.6f, 0.9f) + V { { P::HpfCutoff, 0.25f } }, "21" },
            { "HI STRINGS", "Bank 2", osc (1, 2, 1, 12, 8, 0.5f) + vcf (0.7f, 0.08f, 0.05f, 0.8f, 1) + env2 (0.25f, 1.0f, 1.0f, 1.0f)
                + vib (0.08f, 5.8f, 0.8f) + V { { P::HpfCutoff, 0.4f } }, "22" },
            { "MELLOW STRINGS", "Bank 2", osc (1, 1, 2, 0, 6, 0.5f) + vcf (0.42f, 0.05f, 0.08f, 0.6f) + env2 (0.6f, 1.2f, 1.0f, 1.5f)
                + V { { P::PwmSource, 0 }, { P::PwmAmount, 0.45f }, { P::Lfo1Rate, 0.6f } }, "23" },
            { "LO BRASS", "Bank 2", osc (1, 0, 1, 0, 5, 0.5f) + vcf (0.25f, 0.1f, 0.45f, 0.5f) + env1 (0.08f, 0.8f, 0.5f, 0.3f) + env2 (0.04f, 0.5f, 0.9f, 0.3f)
                + vib (0.08f, 5.2f, 1.0f), "24" },
            { "HI BRASS", "Bank 2", osc (1, 1, 1, 12, 6, 0.45f) + vcf (0.38f, 0.12f, 0.4f, 0.6f) + env1 (0.05f, 0.7f, 0.5f, 0.3f) + env2 (0.03f, 0.5f, 0.9f, 0.3f)
                + vib (0.1f, 5.5f, 0.9f), "25" },
            { "S&H BRASS", "Bank 2", osc (1, 1, 1, 0, 7, 0.5f) + vcf (0.34f, 0.25f, 0.4f, 0.5f) + env1 (0.05f, 0.7f, 0.45f, 0.3f) + env2 (0.03f, 0.5f, 0.9f, 0.3f)
                + V { { P::Lfo1Wave, 3 }, { P::Lfo1Rate, 8.0f }, { P::VcfLfoMod, 0.25f } }, "26" },
            { "SYNTH BRASS", "Bank 2", osc (1, 1, 1, 0, 8, 0.5f) + vcf (0.3f, 0.2f, 0.5f, 0.6f) + env1 (0.03f, 0.6f, 0.35f, 0.3f) + env2 (0.02f, 0.6f, 0.85f, 0.35f), "27" },
            { "BELL ORGAN", "Bank 2", osc (3, 1, 0, 19, 0, 0.5f) + vcf (0.7f, 0.0f, 0.1f, 0.6f) + env1 (0.001f, 0.8f, 0.0f, 0.3f) + env2 (0.001f, 0.1f, 1.0f, 0.08f)
                + V { { P::Mod4Src, 9 }, { P::Mod4Dst, 6 }, { P::Mod4Amt, 0.5f } }, "28" },

            // ================= BANK 3 =================================================
            { "COMBO ORGAN", "Bank 3", osc (3, 1, 5, 12, 0, 0.5f) + vcf (0.65f, 0.0f, 0.0f, 0.6f) + env2 (0.001f, 0.1f, 1.0f, 0.05f)
                + vib (0.07f, 6.5f, 0.0f), "31" },
            { "PIPE ORGAN", "Bank 3", osc (3, 1, 0, 19, 0, 0.45f) + vcf (0.6f, 0.0f, 0.0f, 0.6f) + env2 (0.05f, 0.2f, 1.0f, 0.4f)
                + V { { P::HpfCutoff, 0.1f }, { P::SubLevel, 0.25f } }, "32" },
            { "ELECTRIC ORGAN", "Bank 3", osc (2, 1, 5, 12, 0, 0.5f) + vcf (0.7f, 0.0f, 0.0f, 0.6f) + env2 (0.001f, 0.1f, 1.0f, 0.06f)
                + V { { P::PwmAmount, 0.5f }, { P::VcaLfoMod, 1 }, { P::Lfo1Rate, 6.0f } }, "33" },
            { "SOLO VOICE", "Bank 3", solo (0.1f) + osc (2, 1, 1, 0, 5, 0.4f) + vcf (0.45f, 0.45f, 0.1f, 0.5f, 1) + env2 (0.08f, 0.3f, 0.9f, 0.3f)
                + vib (0.12f, 5.5f, 0.7f) + V { { P::PwmSource, 0 }, { P::PwmAmount, 0.3f } }, "34" },
            { "CHOIR VOICES", "Bank 3", osc (2, 1, 1, 0, 9, 0.5f) + vcf (0.48f, 0.3f, 0.05f, 0.6f, 1) + env2 (0.4f, 1.0f, 1.0f, 1.2f)
                + V { { P::PwmSource, 0 }, { P::PwmAmount, 0.5f }, { P::Lfo1Rate, 0.8f } }, "35" },
            { "CHIME", "Bank 3", osc (4, 1, 0, 24, 0, 0.25f) + vcf (0.72f, 0.0f, 0.15f, 1.0f) + env1 (0.001f, 1.5f, 0.0f, 1.5f) + env2 (0.001f, 3.0f, 0.0f, 2.5f)
                + V { { P::Vco1CrossMod, 0.4f }, { P::Env2KeyFollow, 1 } }, "36" },
            { "SOLAR WINDS", "Bank 3", osc (1, 1, 3, 0, 0, 0.85f) + vcf (0.4f, 0.7f, 0.0f, 0.3f, 1) + env2 (1.5f, 1.0f, 1.0f, 3.0f)
                + V { { P::VcfLfoMod, 0.4f }, { P::Lfo1Rate, 0.15f }, { P::Lfo1Wave, 4 }, { P::VcaLevel, 1.0f }, { P::VcfDrive, 0.6f } }, "37" },
            { "FUZZY FIFTHS", "Bank 3", solo (0.04f) + osc (1, 1, 1, 7, 0, 0.5f) + vcf (0.5f, 0.15f, 0.2f, 0.5f) + env2 (0.005f, 0.4f, 1.0f, 0.2f)
                + V { { P::VcfDrive, 0.7f }, { P::OdDrive, 0.25f }, { P::VcaLevel, 0.6f } }, "38" },

            // ================= BANK 4 =================================================
            { "DOWN FOURTH", "Bank 4", solo (0.05f) + osc (1, 1, 1, -5, 0, 0.5f) + vcf (0.48f, 0.15f, 0.25f, 0.5f) + env1 (0.01f, 0.5f, 0.3f, 0.3f) + env2 (0.005f, 0.4f, 1.0f, 0.25f)
                + vib (0.08f, 5.5f, 0.8f), "41" },
            { "MELLOW BLIP", "Bank 4", osc (3, 1, 0, 12, 0, 0.3f) + vcf (0.35f, 0.1f, 0.4f, 0.7f) + env1 (0.001f, 0.15f, 0.0f, 0.15f) + env2 (0.001f, 0.25f, 0.0f, 0.2f), "42" },
            { "HARD BLIP", "Bank 4", osc (1, 1, 2, 0, 5, 0.5f) + vcf (0.32f, 0.45f, 0.55f, 0.7f) + env1 (0.001f, 0.12f, 0.0f, 0.12f) + env2 (0.001f, 0.2f, 0.0f, 0.15f), "43" },
            { "CLARINET", "Bank 4", solo (0.03f) + osc (3, 1, 0, 0, 0, 0.0f) + vcf (0.45f, 0.1f, 0.1f, 0.7f) + env1 (0.04f, 0.3f, 0.7f, 0.15f) + env2 (0.04f, 0.3f, 0.9f, 0.12f)
                + vib (0.06f, 5.0f, 0.8f), "44" },
            { "FLUTE", "Bank 4", solo (0.03f) + osc (0, 1, 0, 12, 0, 0.2f) + vcf (0.5f, 0.05f, 0.08f, 0.7f, 1) + env2 (0.06f, 0.3f, 0.85f, 0.15f)
                + vib (0.1f, 5.2f, 0.6f) + V { { P::NoiseLevel, 0.06f } }, "45" },
            { "VIOLIN", "Bank 4", solo (0.05f) + osc (1, 1, 1, 0, 4, 0.3f) + vcf (0.55f, 0.15f, 0.05f, 0.7f, 1) + env2 (0.15f, 0.4f, 0.95f, 0.3f)
                + vib (0.14f, 6.0f, 0.5f) + V { { P::HpfCutoff, 0.25f } }, "46" },
            { "CELLO", "Bank 4", solo (0.06f) + osc (1, 0, 1, 0, 4, 0.3f) + vcf (0.4f, 0.12f, 0.05f, 0.6f, 1) + env2 (0.2f, 0.4f, 0.95f, 0.35f)
                + vib (0.1f, 5.5f, 0.6f) + V { { P::HpfCutoff, 0.12f } }, "47" },
            { "HARMONICA", "Bank 4", solo (0.03f) + osc (2, 1, 2, 0, 3, 0.2f) + vcf (0.5f, 0.3f, 0.2f, 0.7f) + env1 (0.05f, 0.3f, 0.5f, 0.2f) + env2 (0.05f, 0.3f, 0.9f, 0.15f)
                + vib (0.1f, 5.5f, 0.4f) + V { { P::PwmAmount, 0.6f } }, "48" },

            // ================= BANK 5 — Bass ==========================================
            { "Funk Bass", "Bank 5", osc (1, 0, 2, 0, 5, 0.4f) + vcf (0.25f, 0.35f, 0.45f, 0.4f) + env1 (0.001f, 0.25f, 0.1f, 0.15f) + env2 (0.001f, 0.4f, 0.7f, 0.1f) + dry(), "51" },
            { "Rez Bass", "Bank 5", solo (0.0f) + osc (1, 0, 1, -12, 0, 0.3f) + vcf (0.2f, 0.65f, 0.5f, 0.3f) + env1 (0.001f, 0.3f, 0.0f, 0.2f) + env2 (0.001f, 0.5f, 0.8f, 0.1f)
                + V { { P::VcfDrive, 0.5f } }, "52" },
            { "Unison Bass", "Bank 5", osc (1, 0, 5, -12, 0, 0.45f) + vcf (0.22f, 0.28f, 0.48f, 0.4f) + env1 (0.001f, 0.32f, 0.0f, 0.2f) + env2 (0.001f, 0.6f, 0.7f, 0.12f)
                + V { { P::AssignMode, 1 }, { P::UnisonVoices, 4 }, { P::UnisonDetune, 14 }, { P::Polyphony, 16 }, { P::VcfDrive, 0.5f }, { P::Saturation, 0.3f } }, "53" },
            { "Sub Bass", "Bank 5", solo() + osc (0, 0, 0, 0, 0, 0.0f) + vcf (0.3f, 0.0f, 0.2f, 0.3f) + env1 (0.001f, 0.3f, 0.2f, 0.1f) + env2 (0.002f, 0.5f, 1.0f, 0.1f)
                + V { { P::SubLevel, 0.8f }, { P::Saturation, 0.35f } }, "54" },
            { "Pluck Bass", "Bank 5", osc (2, 0, 1, 0, 6, 0.5f) + vcf (0.28f, 0.2f, 0.5f, 0.5f) + env1 (0.001f, 0.18f, 0.0f, 0.15f) + env2 (0.001f, 0.6f, 0.0f, 0.2f)
                + V { { P::PwmAmount, 0.35f } }, "55" },
            { "Sync Bass", "Bank 5", solo (0.03f) + osc (1, 0, 1, 10, 0, 0.7f) + vcf (0.35f, 0.2f, 0.35f, 0.4f) + env1 (0.001f, 0.25f, 0.1f, 0.15f) + env2 (0.001f, 0.5f, 0.8f, 0.1f)
                + V { { P::Vco2Sync, 1 }, { P::VcoModEnv, 0.35f }, { P::VcoModDest, 2 } }, "56" },
            { "Saw Bass", "Bank 5", osc (1, 0, 1, 0, 10, 0.5f) + vcf (0.3f, 0.15f, 0.35f, 0.5f) + env1 (0.001f, 0.4f, 0.2f, 0.2f) + env2 (0.001f, 0.6f, 0.85f, 0.15f), "57" },
            { "Fat Pulse Bass", "Bank 5", osc (2, 0, 5, -12, 0, 0.5f) + vcf (0.26f, 0.25f, 0.4f, 0.4f) + env1 (0.001f, 0.3f, 0.15f, 0.15f) + env2 (0.001f, 0.5f, 0.8f, 0.12f)
                + V { { P::PwmSource, 2 }, { P::PwmAmount, 0.4f }, { P::VcfDrive, 0.45f } }, "58" },

            // ================= BANK 6 — Poly / keys ===================================
            { "Poly Synth", "Bank 6", osc (1, 1, 5, -12, 5, 0.5f) + vcf (0.42f, 0.22f, 0.38f, 0.6f) + env1 (0.001f, 0.45f, 0.15f, 0.25f) + env2 (0.001f, 0.8f, 0.5f, 0.3f)
                + V { { P::AssignMode, 3 }, { P::ChorusMode, 1 }, { P::ChorusMix, 0.5f }, { P::ReverbMix, 0.2f } }, "61" },
            { "Pulse Stab", "Bank 6", osc (2, 1, 2, 12, 0, 0.4f) + vcf (0.4f, 0.3f, 0.45f, 0.6f) + env1 (0.001f, 0.25f, 0.0f, 0.2f) + env2 (0.001f, 0.4f, 0.2f, 0.25f)
                + V { { P::PwmAmount, 0.35f }, { P::AssignMode, 3 } }, "62" },
            { "Electric Piano", "Bank 6", osc (0, 1, 0, 12, 0, 0.3f) + vcf (0.55f, 0.0f, 0.2f, 0.8f) + env1 (0.001f, 1.2f, 0.0f, 0.5f) + env2 (0.002f, 2.2f, 0.25f, 0.6f)
                + V { { P::Env1KeyFollow, 1 }, { P::Env2KeyFollow, 1 }, { P::VcaLfoMod, 1 }, { P::Lfo1Rate, 4.5f }, { P::ChorusMode, 1 }, { P::ChorusMix, 0.6f }, { P::VelToAmp, 0.8f } }, "63" },
            { "Clav", "Bank 6", osc (2, 1, 2, 12, 0, 0.4f) + vcf (0.45f, 0.3f, 0.35f, 0.8f) + env1 (0.001f, 0.25f, 0.05f, 0.1f) + env2 (0.001f, 0.5f, 0.0f, 0.1f)
                + V { { P::PwmAmount, 0.75f }, { P::HpfCutoff, 0.3f }, { P::VelToVcf, 0.6f } }, "64" },
            { "Glass Keys", "Bank 6", osc (2, 1, 0, 12, 0, 0.42f) + vcf (0.52f, 0.35f, 0.25f, 0.7f) + env1 (0.001f, 1.6f, 0.2f, 1.2f) + env2 (0.002f, 2.0f, 0.4f, 1.5f)
                + V { { P::PwmSource, 0 }, { P::PwmAmount, 0.5f }, { P::Lfo1Rate, 0.4f }, { P::ChorusMode, 2 }, { P::ChorusMix, 0.5f }, { P::ReverbMix, 0.3f } }, "65" },
            { "Echo Keys", "Bank 6", osc (1, 1, 2, 0, 7, 0.5f) + vcf (0.42f, 0.2f, 0.4f, 0.7f) + env1 (0.001f, 0.6f, 0.1f, 0.4f) + env2 (0.001f, 1.2f, 0.2f, 0.5f)
                + V { { P::DelayMix, 0.35f }, { P::DelaySync, 1 }, { P::DelayDivision, 2 }, { P::DelayFeedback, 0.45f }, { P::ReverbMix, 0.2f } }, "66" },
            { "Chord Stab", "Bank 6", solo() + osc (1, 1, 1, 0, 8, 0.5f) + vcf (0.36f, 0.3f, 0.42f, 0.5f) + env1 (0.001f, 0.35f, 0.05f, 0.25f) + env2 (0.001f, 0.5f, 0.2f, 0.3f)
                + V { { P::ChordOn, 1 }, { P::Chord1, 7 }, { P::Chord2, 12 }, { P::Chord3, 15 }, { P::DelayMix, 0.25f }, { P::DelaySync, 1 }, { P::DelayDivision, 2 } }, "67" },
            { "Arp Sequence", "Bank 6", osc (2, 1, 1, 12, 0, 0.35f) + vcf (0.4f, 0.4f, 0.45f, 0.6f) + env1 (0.001f, 0.22f, 0.0f, 0.2f) + env2 (0.001f, 0.4f, 0.0f, 0.25f)
                + V { { P::ArpOn, 1 }, { P::ArpMode, 2 }, { P::ArpRange, 2 }, { P::ArpRate, 8.0f }, { P::ArpGate, 0.45f }, { P::AssignMode, 3 }, { P::PwmAmount, 0.35f },
                      { P::DelayMix, 0.3f }, { P::DelaySync, 1 }, { P::DelayDivision, 3 }, { P::ReverbMix, 0.2f } }, "68" },

            // ================= BANK 7 — Pads / FX =====================================
            { "Warm Pad", "Bank 7", osc (1, 1, 1, 0, 9, 0.5f) + vcf (0.4f, 0.12f, 0.15f, 0.5f) + env1 (0.8f, 2.0f, 0.4f, 2.0f) + env2 (0.7f, 1.5f, 1.0f, 2.2f)
                + V { { P::ChorusMode, 1 }, { P::ChorusMix, 0.5f }, { P::ReverbMix, 0.35f }, { P::StereoSpread, 0.8f } }, "71" },
            { "PWM Pad", "Bank 7", osc (2, 1, 2, 0, 6, 0.5f) + vcf (0.5f, 0.1f, 0.05f, 0.6f, 1) + env2 (0.5f, 1.0f, 1.0f, 1.8f)
                + V { { P::PwmSource, 0 }, { P::PwmAmount, 0.6f }, { P::Lfo1Rate, 0.5f }, { P::ChorusMode, 3 }, { P::ChorusMix, 0.5f }, { P::ReverbMix, 0.3f } }, "72" },
            { "Sweep Pad", "Bank 7", osc (1, 1, 2, 12, 0, 0.45f) + vcf (0.3f, 0.45f, 0.4f, 0.5f) + env1 (2.5f, 3.0f, 0.3f, 2.5f) + env2 (1.0f, 2.0f, 0.9f, 2.5f)
                + V { { P::ChorusMode, 2 }, { P::ChorusMix, 0.5f }, { P::DelayMix, 0.2f }, { P::ReverbMix, 0.45f } }, "73" },
            { "Dark Drone", "Bank 7", osc (1, 0, 1, -12, 4, 0.5f) + vcf (0.28f, 0.55f, 0.0f, 0.2f) + env2 (2.0f, 2.0f, 1.0f, 4.0f)
                + V { { P::Mod4Src, 8 }, { P::Mod4Dst, 9 }, { P::Mod4Amt, 0.3f }, { P::Lfo2Rate, 0.08f }, { P::Lfo2KeyTrig, 0 }, { P::ReverbMix, 0.5f }, { P::ReverbSize, 0.9f } }, "74" },
            { "Noise Wind", "Bank 7", osc (1, 1, 3, 0, 0, 1.0f) + vcf (0.45f, 0.75f, 0.0f, 0.3f, 1) + env2 (1.5f, 1.0f, 1.0f, 2.5f)
                + V { { P::VcaLevel, 1.0f }, { P::VcfDrive, 0.5f }, { P::NoiseLevel, 0.4f }, { P::NoiseColor, 1 }, { P::Mod4Src, 8 }, { P::Mod4Dst, 9 }, { P::Mod4Amt, 0.5f }, { P::Lfo2Rate, 0.12f }, { P::Lfo2Wave, 6 },
                      { P::ReverbMix, 0.5f }, { P::ReverbSize, 0.9f } }, "75" },
            { "Space S&H", "Bank 7", osc (1, 1, 2, 7, 0, 0.5f) + vcf (0.45f, 0.7f, 0.1f, 0.5f) + env2 (0.01f, 1.0f, 1.0f, 1.5f)
                + V { { P::Lfo1Wave, 3 }, { P::Lfo1Rate, 7.0f }, { P::VcfLfoMod, 0.45f }, { P::DelayMix, 0.35f }, { P::DelayFeedback, 0.55f }, { P::ReverbMix, 0.35f } }, "76" },
            { "X-Mod Bells", "Bank 7", osc (0, 1, 0, 19, 0, 0.2f) + vcf (0.7f, 0.0f, 0.2f, 1.0f) + env1 (0.001f, 1.8f, 0.0f, 1.5f) + env2 (0.001f, 2.6f, 0.0f, 2.2f)
                + V { { P::Vco1CrossMod, 0.42f }, { P::Env2KeyFollow, 1 }, { P::ReverbMix, 0.4f }, { P::DelayMix, 0.15f }, { P::Mod1Dst, 6 }, { P::Mod1Amt, 0.3f } }, "77" },
            { "Resonant Sweep", "Bank 7", osc (1, 1, 2, 7, 0, 0.5f) + vcf (0.4f, 0.82f, 0.0f, 0.5f) + env2 (0.2f, 1.0f, 1.0f, 1.2f)
                + V { { P::Mod4Src, 8 }, { P::Mod4Dst, 9 }, { P::Mod4Amt, 0.45f }, { P::Lfo2Rate, 0.15f }, { P::Lfo2Wave, 4 }, { P::Lfo2KeyTrig, 0 },
                      { P::DelayMix, 0.3f }, { P::ReverbMix, 0.35f } }, "78" },

            // ================= BANK 8 — MPE ===========================================
            { "MPE Sweep Pad", "Bank 8", osc (1, 1, 1, 0, 12, 0.5f) + vcf (0.38f, 0.45f, 0.1f, 0.5f) + env2 (0.35f, 1.0f, 1.0f, 1.8f)
                + V { { P::SubLevel, 0.25f }, { P::Mod1Amt, 0.7f }, { P::Mod2Amt, 0.35f }, { P::Mod3Amt, 0.45f },
                      { P::Mod4Src, 1 }, { P::Mod4Dst, 15 }, { P::Mod4Amt, 0.6f }, { P::Mod5Src, 3 }, { P::Mod5Dst, 13 }, { P::Mod5Amt, 0.5f },
                      { P::Lfo1Rate, 5.2f }, { P::Lfo1KeyTrig, 1 }, { P::ChorusMode, 2 }, { P::ChorusMix, 0.5f }, { P::ReverbMix, 0.42f }, { P::ReverbSize, 0.8f },
                      { P::DelayMix, 0.18f }, { P::StereoSpread, 0.9f } }, "81" },
            { "MPE Expressive Lead", "Bank 8", osc (2, 1, 1, 0, -6, 0.5f) + vcf (0.45f, 0.3f, 0.25f, 0.5f) + env1 (0.01f, 0.5f, 0.3f, 0.4f) + env2 (0.01f, 0.5f, 1.0f, 0.4f)
                + V { { P::PwmAmount, 0.4f }, { P::VcfDrive, 0.4f }, { P::Mod1Amt, 0.45f }, { P::Mod2Amt, 0.55f }, { P::Mod3Amt, 0.5f },
                      { P::Mod4Src, 1 }, { P::Mod4Dst, 15 }, { P::Mod4Amt, 0.7f }, { P::Mod5Src, 2 }, { P::Mod5Dst, 10 }, { P::Mod5Amt, 0.35f }, { P::Mod5Mode, 2 },
                      { P::Lfo1Rate, 5.6f }, { P::Lfo1KeyTrig, 1 }, { P::DelayMix, 0.22f }, { P::DelayTime, 0.38f }, { P::ReverbMix, 0.25f }, { P::OdDrive, 0.1f } }, "82" },
            { "MPE Brass", "Bank 8", osc (1, 1, 1, 0, 7, 0.5f) + vcf (0.3f, 0.15f, 0.3f, 0.6f) + env1 (0.05f, 0.8f, 0.5f, 0.3f) + env2 (0.03f, 0.6f, 0.9f, 0.35f)
                + vib (0.1f, 5.5f, 1.0f) + V { { P::Mod1Amt, 0.3f }, { P::Mod2Amt, 0.5f }, { P::Mod3Amt, 0.4f }, { P::ReverbMix, 0.18f } }, "83" },
            { "MPE Strings", "Bank 8", osc (1, 1, 1, 0, 7, 0.5f) + vcf (0.5f, 0.05f, 0.05f, 0.7f, 1) + env2 (0.25f, 1.0f, 1.0f, 1.2f)
                + V { { P::HpfCutoff, 0.2f }, { P::Mod1Amt, 0.4f }, { P::Mod2Amt, 0.2f }, { P::Mod3Amt, 0.6f }, { P::Mod4Src, 1 }, { P::Mod4Dst, 15 }, { P::Mod4Amt, 0.5f },
                      { P::Lfo1KeyTrig, 1 }, { P::Lfo1Rate, 5.6f }, { P::ChorusMode, 3 }, { P::ChorusMix, 0.5f }, { P::ReverbMix, 0.35f } }, "84" },
            { "MPE Bass", "Bank 8", osc (1, 0, 5, -12, 0, 0.45f) + vcf (0.24f, 0.35f, 0.4f, 0.4f) + env1 (0.001f, 0.3f, 0.1f, 0.2f) + env2 (0.001f, 0.6f, 0.8f, 0.12f)
                + V { { P::Mod1Amt, 0.5f }, { P::Mod2Amt, 0.4f }, { P::Mod3Amt, 0.0f }, { P::VcfDrive, 0.5f } }, "85" },
            { "MPE Bells", "Bank 8", osc (0, 1, 0, 19, 0, 0.25f) + vcf (0.7f, 0.0f, 0.15f, 1.0f) + env1 (0.001f, 1.6f, 0.0f, 1.5f) + env2 (0.001f, 2.8f, 0.0f, 2.4f)
                + V { { P::Vco1CrossMod, 0.3f }, { P::Mod1Dst, 6 }, { P::Mod1Amt, 0.5f }, { P::Mod3Amt, 0.3f }, { P::ReverbMix, 0.4f } }, "86" },
            { "MPE Glide", "Bank 8", osc (1, 1, 2, 0, 0, 0.5f) + vcf (0.4f, 0.35f, 0.3f, 0.6f) + env1 (0.02f, 0.6f, 0.4f, 0.5f) + env2 (0.02f, 0.5f, 1.0f, 0.6f)
                + V { { P::PortaMode, 1 }, { P::PortaTime, 0.25f }, { P::Mod1Amt, 0.5f }, { P::Mod2Amt, 0.4f }, { P::DelayMix, 0.25f }, { P::ReverbMix, 0.3f } }, "87" },
            { "MPE Choir", "Bank 8", osc (2, 1, 1, 0, 9, 0.5f) + vcf (0.48f, 0.35f, 0.05f, 0.6f, 1) + env2 (0.45f, 1.0f, 1.0f, 1.5f)
                + V { { P::PwmSource, 0 }, { P::PwmAmount, 0.5f }, { P::Lfo1Rate, 0.8f }, { P::Mod1Dst, 10 }, { P::Mod1Amt, 0.4f }, { P::Mod3Amt, 0.5f },
                      { P::ChorusMode, 1 }, { P::ChorusMix, 0.5f }, { P::ReverbMix, 0.4f } }, "88" },
        };
    }
}
