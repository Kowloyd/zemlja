#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "../Params.h"
#include "../DSP/Filters.h"
#include <array>
#include <vector>

namespace zemlja
{
    // Offsets from voice modulation (MPE etc.) applied to global effects
    struct FxModOffsets { float drive = 0, chorus = 0, delay = 0, reverb = 0; };

    struct HostTempo { double bpm = 120.0; };

    // Fractional delay line with linear / Hermite reads
    struct DelayLine
    {
        std::vector<float> buf;
        int pos = 0;
        void prepare (int size) { buf.assign ((size_t) std::max (8, size), 0.0f); pos = 0; }
        void reset() { std::fill (buf.begin(), buf.end(), 0.0f); pos = 0; }
        void push (float x) noexcept { buf[(size_t) pos] = x; pos = (pos + 1) % (int) buf.size(); }
        float readLinear (double d) const noexcept;
        float readHermite (double d) const noexcept;
    };

    // ---- DISTORTION: asymmetric drive into a 3-band EQ ---------------------------
    class Distortion
    {
    public:
        void prepare (double sr);
        void reset();
        void process (float* L, float* R, int n, float drive, float mix, float lowDb, float midDb, float highDb) noexcept;
    private:
        double sampleRate = 48000.0;
        dsp::Biquad low[2], mid[2], high[2], pre[2];
        dsp::DcBlocker dc[2];
        juce::SmoothedValue<float> mixSm, gainSm;
        float lastLow = 99, lastMid = 99, lastHigh = 99;
    };

    // ---- CHORUS: classic BBD stereo chorus, modes I / II / I+II ---------------------
    class BbdChorus
    {
    public:
        void prepare (double sr);
        void reset();
        void process (float* L, float* R, int n, int mode, float mix) noexcept;
    private:
        double sampleRate = 48000.0;
        DelayLine dl[2];
        double lfoPhase = 0.0;
        dsp::OnePoleLowpass lp[2][2];
        juce::SmoothedValue<float> mixSm;
        int lastMode = 1;
    };

    // ---- DELAY: Tape / Digital / LoFi -----------------------------------------
    class StereoDelay
    {
    public:
        enum Mode { Tape = 0, Digital = 1, LoFi = 2 };
        void prepare (double sr);
        void reset();
        void process (float* L, float* R, int n, int mode, float mix, double timeSeconds, float feedback,
                      float tone, float character, bool pingPong) noexcept;
    private:
        double sampleRate = 48000.0;
        DelayLine dl[2];
        double currentDelay = 0.0, wowPhase = 0.0, flutterPhase = 0.0;
        dsp::OnePoleLowpass damp[2];
        dsp::Biquad hp[2], bp[2];
        dsp::DcBlocker dc[2];
        dsp::Random rng { 0xDE1A7u };
        float held[2] = { 0, 0 };
        int holdCount = 0;
        juce::SmoothedValue<float> mixSm;
        int lastMode = -1;
    };

    // ---- REVERB: 8-line feedback delay network with RT60 decay + EQ -----------------
    class FdnReverb
    {
    public:
        void prepare (double sr);
        void reset();
        void process (float* L, float* R, int n, float mix, float timeSeconds, float size, float lowCutHz, float highCutHz) noexcept;
    private:
        static constexpr int N = 8;
        double sampleRate = 48000.0;
        std::array<DelayLine, N> lines;
        std::array<double, N> baseLen {};
        std::array<double, N> modPhase {};
        std::array<dsp::OnePoleLowpass, N> damping;
        DelayLine predelay[2];
        dsp::Biquad lowCut[2], highCut[2];
        juce::SmoothedValue<float> mixSm;
        float lastLow = -1, lastHigh = -1, lastSize = -1;
        double lineLen[N] {};
    };

    // ---- TAPE: saturation, head bump, HF roll-off, wow & flutter -------------------
    class TapeSaturator
    {
    public:
        void prepare (double sr);
        void reset();
        void process (float* L, float* R, int n, float drive, float tone, float wow) noexcept;
    private:
        double sampleRate = 48000.0;
        DelayLine dl[2];
        double wowPhase = 0.0, flutterPhase = 0.0;
        dsp::Biquad bump[2], rolloff[2];
        dsp::DcBlocker dc[2];
        juce::SmoothedValue<float> driveSm, wowSm;
        float lastTone = -1;
    };

    // ---- Master chain: Distortion -> Chorus -> Delay -> Reverb -> Tape -> Width ------
    class EffectsChain
    {
    public:
        void prepare (double sampleRate, int maxBlock);
        void reset();
        void process (float* L, float* R, int n, const ParamSnapshot& p, const FxModOffsets& mod, const HostTempo& tempo) noexcept;

    private:
        Distortion distortion;
        BbdChorus chorus;
        StereoDelay delay;
        FdnReverb reverb;
        TapeSaturator tape;
        juce::SmoothedValue<float> widthSm;
    };
}
