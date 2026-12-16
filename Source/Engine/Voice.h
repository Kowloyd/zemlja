#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "Params.h"
#include "DSP/Oscillator.h"
#include "DSP/Filters.h"
#include "DSP/Envelope.h"
#include "DSP/Lfo.h"

namespace zemlja
{
    // Values shared by all voices for one control chunk
    struct VoiceContext
    {
        const ParamSnapshot* params = nullptr;
        double osRate      = 96000.0;   // voice (oversampled) sample rate
        double baseRate    = 48000.0;
        float  lfo1Global  = 0.0f;      // free-running panel LFO
        float  lfo2Global  = 0.0f;
        double lfo1Hz      = 4.0;       // effective rates (free or tempo-synced)
        double lfo2Hz      = 0.5;
        float  modWheel    = 0.0f;      // 0..1
        float  aftertouch  = 0.0f;      // 0..1 (channel pressure, master/legacy)
        float  bendRangeForNorm = 48.0f;
    };

    struct VoiceStartInfo
    {
        juce::MPENote note;
        double pitchOffset  = 0.0;   // semitones (chord memory / arp octave)
        float  detuneCents  = 0.0f;  // unison spread
        float  pan          = 0.0f;  // -1..1
        float  gain         = 1.0f;  // unison normalisation
        bool   retrigger    = true;  // false = legato (keep envelopes running)
        bool   glide        = false;
        double glideFrom    = -1.0;  // engine's last played pitch (fallback / mono)
        bool   monoGlide    = false; // true: always glide from glideFrom (SOLO)
        int    groupId      = 0;     // identifies the key/arp step that owns this voice
    };

    // Accumulated per-voice contributions to global (FX) destinations
    struct FxModAccum { float drive = 0, chorus = 0, delay = 0, reverb = 0, weight = 0; };

    class Voice
    {
    public:
        void prepare (double osRate, int voiceIndex);
        void setOversampledRate (double osRate);

        void start (const VoiceStartInfo& info, const VoiceContext& ctx, uint64_t order);
        void release (uint64_t releaseOrderStamp);
        void quickRelease();            // Poly-2: instant release of previous notes
        void kill();

        void updateNote (const juce::MPENote& n) noexcept { note = n; }

        // Render `numOs` oversampled samples, adding into L/R
        void render (float* left, float* right, int numOs, const VoiceContext& ctx, FxModAccum& fx);

        bool     isActive() const noexcept    { return active; }
        bool     isKeyDown() const noexcept   { return keyDown; }
        bool     isReleasing() const noexcept { return active && ! keyDown; }
        uint16_t getNoteID() const noexcept   { return note.noteID; }
        int      getGroupId() const noexcept  { return groupId; }
        uint64_t getOrder() const noexcept    { return order; }
        uint64_t getReleaseOrder() const noexcept { return releaseOrder; }
        double   getTargetPitch() const noexcept { return targetPitch; }
        float    getLevel() const noexcept    { return (float) env2.getValue(); }
        const juce::MPENote& getNote() const noexcept { return note; }

        // Introspection for tests
        double getVco1Hz() const noexcept { return lastVco1Hz; }
        double getCutoffHz() const noexcept { return lastCutoffHz; }
        double getVco2Hz() const noexcept { return lastVco2Hz; }
        float  getLfo1Value() const noexcept { return lfo1Value; }
        double getEnv1Value() const noexcept { return env1.getValue(); }


    private:
        void computeControl (int numOs, const VoiceContext& ctx, FxModAccum& fx);
        float modSource (ModSrc s, const VoiceContext& ctx) const noexcept;

        // Identity
        int index = 0;
        juce::MPENote note;
        int groupId = 0;
        uint64_t order = 0, releaseOrder = 0;
        bool active = false, keyDown = false;

        // Pitch
        double pitchOffset = 0.0, targetPitch = 60.0, currentPitch = 60.0, lastPitch = -1.0;
        bool   glide = false;
        float  detuneCents = 0.0f, pan = 0.0f, gain = 1.0f;
        float  velocity = 0.8f;
        float  randomValue = 0.0f;
        float  envTimeScale = 1.0f;

        // Static "voice variation" and slow drift
        float varDetune = 0, varCutoff = 0, varEnv = 1, varPw = 0;
        float drift1 = 0, drift2 = 0, driftTarget1 = 0, driftTarget2 = 0;
        double driftTimer = 0;

        // Smoothed MPE expression
        float pressure = 0, slide = 0.5f;

        // Sample rate
        double osRate = 96000.0;

        // DSP blocks
        dsp::BlepOscillator vco1, vco2, sub;
        dsp::CascadeLadder ladder;
        dsp::NonlinearSvf svf;
        dsp::OnePoleHighpass hpf;
        dsp::Envelope env1, env2, env3;
        dsp::Lfo lfo1, lfo2;
        dsp::LfoDelay lfo1Delay, lfo2Delay;
        dsp::Random rng;
        dsp::PinkFilter pink;

        float lfo1Value = 0, lfo2Value = 0;
        float vco2Prev = 0;

        // Control-rate ramps (interpolated per oversampled sample)
        dsp::Ramp rInc1, rInc2, rPw, rG1, rG2, rSub, rNoise, rCutG, rRes, rHpG, rAmpL, rAmpR, rDrive, rXmod;
        dsp::Wave wave1 = dsp::Wave::Saw, wave2 = dsp::Wave::Saw;
        int  slope = 0;
        bool syncOn = false, pinkNoise = false, firstControl = true;

        double lastVco1Hz = 0, lastCutoffHz = 0, lastVco2Hz = 0;
    };
}
