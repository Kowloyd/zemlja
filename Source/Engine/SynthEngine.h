#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "EngineConfig.h"
#include "Params.h"
#include "Voice.h"
#include "DSP/Oversampler.h"
#include "FX/Effects.h"
#include <array>
#include <atomic>

namespace zemlja
{
    struct HostInfo
    {
        double bpm = 120.0;
        double ppq = 0.0;
        bool   playing = false;
        bool   hasPpq = false;
    };

    // -------------------------------------------------------------------------
    //  Top-level engine.
    //   MIDI -> MPEInstrument (per-note expression tracking, zones, legacy mode)
    //        -> key table (+ HOLD latch)
    //        -> assigner: SOLO (low-note priority) / UNISON / POLY-1 / POLY-2,
    //           chord memory, arpeggio (Up/Down/U&D/Random/As played, range 1-4)
    //        -> 16 pre-allocated voices rendered at 1x/2x/4x
    //        -> decimation -> effects -> master
    //  Real-time safe: no allocation, no blocking after prepare().
    // -------------------------------------------------------------------------
    class SynthEngine : private juce::MPEInstrument::Listener
    {
    public:
        SynthEngine();
        ~SynthEngine() override;

        void prepare (double sampleRate, int maxBlockSize);
        void reset();

        void setParameters (const ParamSnapshot& p) noexcept;
        // midiOut (optional): receives the arpeggiator's notes (channel 1) with sample positions
        void process (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, const HostInfo& host,
                      juce::MidiBuffer* midiOut = nullptr);

        int  getNumActiveVoices() const noexcept;
        const Voice& getVoice (int i) const noexcept { return voices[(size_t) i]; }
        int  getNumVoices() const noexcept { return config::MaxVoices; }

        // Chord memory learn (message thread requests, audio thread captures)
        void requestChordLearn() noexcept { chordLearnRequested.store (true); }
        bool fetchLearnedChord (std::array<int, 5>& intervals) noexcept;

        // LFO MOD touch pad (0..1, already ramped by the caller) - combined with the mod wheel
        void setPadMod (float v) noexcept { padMod = v; }

        // Fired once per block for UI meters
        double getLfo1Hz() const noexcept { return ctx.lfo1Hz; }
        double getLfo1Phase() const noexcept { return globalLfo1.getPhase(); }

        float getOutputPeak() const noexcept { return outputPeak.load (std::memory_order_relaxed); }

    private:
        static constexpr int ChunkSize = 16;      // control-rate period at base rate
        static constexpr int MaxKeys = 32;

        struct Key
        {
            bool active = false, down = false, latched = false;
            juce::MPENote note;
            uint64_t order = 0;
        };

        // MPEInstrument::Listener
        void noteAdded (juce::MPENote) override;
        void noteReleased (juce::MPENote) override;
        void notePressureChanged (juce::MPENote) override;
        void notePitchbendChanged (juce::MPENote) override;
        void noteTimbreChanged (juce::MPENote) override;
        void noteKeyStateChanged (juce::MPENote) override {}

        void applyMpeConfiguration();
        void handleMidi (const juce::MidiMessage& m);
        void updateVoicesExpression (const juce::MPENote& n);

        // Assigner
        void keyOn (int keyIndex);
        void keyOff (int keyIndex);
        void triggerGroup (const juce::MPENote& note, double offset, int groupId, bool allowGlide);
        void releaseGroup (int groupId);
        void releaseAllVoices();
        int  allocateVoice (int limit);
        float voicePan (int voiceIndex) const noexcept;
        int  chordIntervals (std::array<double, 6>& out) const noexcept;

        // Solo (mono) handling
        void soloUpdate (bool retriggerHint);
        int  soloLowestKey() const noexcept;

        // Arpeggio
        void arpStep();
        void arpNoteOffOut();
        void arpBuildSequence();
        double arpStepSamples() const noexcept;

        void renderChunk (int startBase, int numBase);

        // ---- state -------------------------------------------------------------------
        juce::MPEInstrument instrument;
        std::array<Voice, config::MaxVoices> voices;
        std::array<Key, MaxKeys> keys;
        ParamSnapshot params, prevParams;
        bool mpeDirty = true;

        double sampleRate = 48000.0;
        int maxBlock = 512;
        int osFactor = 2;
        VoiceContext ctx;
        HostInfo hostInfo;

        uint64_t orderCounter = 1, releaseCounter = 1;
        float modWheel = 0.0f, aftertouch = 0.0f;
        double lastPlayedPitch = -1.0;
        float padMod = 0.0f;
        juce::MidiBuffer* arpOut = nullptr;
        int samplePos = 0;            // position in the current host block (for MIDI out)
        int arpOutNote = -1;

        // Panel LFOs (free running, shared)
        dsp::Lfo globalLfo1, globalLfo2;

        // Solo
        int soloKey = -1;
        int soloGroup = -1000;

        // Arpeggio
        bool   arpRunning = false;
        double arpSamplesToStep = 0.0;
        double arpGateRemaining = -1.0;
        int    arpPosition = 0;
        int    arpDirection = 1;
        int    arpGroupCounter = 0;
        int    arpCurrentGroup = -1;
        std::array<int, 64>    arpSeqNote {};
        std::array<uint16_t, 64> arpSeqKeyId {};
        std::array<double, 64> arpSeqOffset {};
        int    arpSeqLen = 0;
        dsp::Random arpRng { 0xA4B3C2D1u };

        // Buffers (allocated in prepare)
        juce::AudioBuffer<float> osBuffer;
        dsp::Decimator decimator;
        EffectsChain effects;
        FxModAccum fxAccum;
        juce::SmoothedValue<float> masterGain;
        dsp::DcBlocker dcL, dcR;    // AC coupling after the voices (pulse waves carry DC)

        // Chord learn
        std::atomic<bool> chordLearnRequested { false }, chordLearnReady { false };
        std::array<std::atomic<int>, 5> learnedChord;

        std::atomic<float> outputPeak { 0.0f };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthEngine)
    };
}
