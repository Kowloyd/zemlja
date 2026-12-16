#pragma once

#include "DspUtils.h"

namespace zemlja::dsp
{
    // -------------------------------------------------------------------------
    //  Analog-style ADSR: RC curves (exponential approach to an overshooting
    //  target), so attack is convex and decay/release are exponential like
    //  the original's envelope generators. Re-triggering starts the attack
    //  from the current level (no clicks). Times are 1 ms .. 5/10 s.
    // -------------------------------------------------------------------------
    class Envelope
    {
    public:
        enum class Stage { Idle, Attack, Decay, Sustain, Release };

        void setSampleRate (double sr) noexcept { sampleRate = sr; }

        void setParameters (double a, double d, double s, double r) noexcept
        {
            sustain = clamp (s, 0.0, 1.0);
            // Attack overshoots to 1.3 and stops at 1.0 (classic RC attack shape)
            attackCoef  = attackCoefFor (a);
            decayCoef   = expCoefFor (d);
            releaseCoef = expCoefFor (r);
        }

        void noteOn() noexcept  { stage = Stage::Attack; }
        void noteOff() noexcept { if (stage != Stage::Idle) stage = Stage::Release; }
        void reset() noexcept   { stage = Stage::Idle; value = 0.0; }

        // Fast damp used for Poly-2 "previous notes release instantly"
        void quickRelease (double seconds) noexcept
        {
            if (stage == Stage::Idle) return;
            stage = Stage::Release;
            releaseCoef = expCoefFor (seconds);
        }

        bool isActive() const noexcept  { return stage != Stage::Idle; }
        bool isReleasing() const noexcept { return stage == Stage::Release; }
        double getValue() const noexcept { return value; }

        double next() noexcept
        {
            switch (stage)
            {
                case Stage::Attack:
                    value = attackTarget + (value - attackTarget) * attackCoef;
                    if (value >= 1.0) { value = 1.0; stage = Stage::Decay; }
                    break;
                case Stage::Decay:
                    value = sustain + (value - sustain) * decayCoef;
                    if (value - sustain < 1.0e-5) { value = sustain; stage = Stage::Sustain; }
                    break;
                case Stage::Sustain:
                    value = sustain;
                    break;
                case Stage::Release:
                    value *= releaseCoef;
                    if (value < 1.0e-5) { value = 0.0; stage = Stage::Idle; }
                    break;
                case Stage::Idle:
                    break;
            }
            return value;
        }

        // Advance n samples cheaply (used for control-rate envelopes)
        double advance (int n) noexcept
        {
            for (int i = 0; i < n; ++i) next();
            return value;
        }

    private:
        // Attack: value(n) = T (1 - c^n) reaches 1.0 after `seconds`
        double attackCoefFor (double seconds) const noexcept
        {
            const double samples = std::max (1.0, seconds * sampleRate);
            return std::exp (std::log ((attackTarget - 1.0) / attackTarget) / samples);
        }

        // Decay/release: distance to target falls to -60 dB after `seconds`
        double expCoefFor (double seconds) const noexcept
        {
            const double samples = std::max (1.0, seconds * sampleRate);
            return std::exp (std::log (0.001) / samples);
        }

        static constexpr double attackTarget = 1.3;
        double sampleRate = 48000.0;
        double sustain = 1.0;
        double attackCoef = 0.0, decayCoef = 0.0, releaseCoef = 0.0;
        double value = 0.0;
        Stage stage = Stage::Idle;
    };
}
