#pragma once

#include "DspUtils.h"

namespace zemlja::dsp
{
    // -------------------------------------------------------------------------
    //  Band-limited oscillator using 2-point polyBLEP step correction with a
    //  one-sample output delay. Every discontinuity (saw reset, pulse edges,
    //  hard-sync reset, sub-octave flips) is corrected on BOTH neighbouring
    //  samples, which keeps aliasing low even for sync sweeps.
    // -------------------------------------------------------------------------
    enum class Wave { Triangle, Saw, Pulse, Square, Sine, Noise };

    class BlepOscillator
    {
    public:
        void reset (double startPhase = 0.0) noexcept { phase = startPhase; delayed = 0.0f; }

        double getPhase() const noexcept { return phase; }

        // Advance one sample.
        //   inc      : phase increment (freq / sampleRate), 0 < inc < 0.5
        //   pw       : pulse width for Wave::Pulse (0..1)
        //   syncFrac : if >= 0, a hard-sync reset happens this sample; value is
        //              the time since the master's wrap in samples (0..1)
        // Returns the (one-sample delayed) output in [-1, 1].
        // `wrapped` / `wrapFrac` report this oscillator's own wrap (sync master).
        float tick (double inc, Wave wave, double pw, double syncFrac, bool& wrapped, double& wrapFrac) noexcept
        {
            wrapped = false;
            wrapFrac = 0.0;

            float current = 0.0f;
            float corrPrev = 0.0f;   // correction added to the delayed (previous) sample
            float corrCur  = 0.0f;   // correction added to the current sample

            auto addStep = [&] (double height, double x) noexcept   // x: time since step (0..1 samples)
            {
                const double a = 1.0 - x;
                corrCur  += (float) (-0.5 * height * a * a);
                corrPrev += (float) ( 0.5 * height * x * x);
            };

            if (wave != Wave::Noise)
            {
                const double width = wave == Wave::Square ? 0.5 : clamp (pw, 0.02, 0.98);

                if (syncFrac >= 0.0)
                {
                    // Advance to the moment of reset, handle normal edges before it
                    const double before = inc * (1.0 - syncFrac);
                    const double p0 = phase;
                    double p1 = phase + before;
                    handleEdges (p0, p1, inc, wave, width, addStep, wrapped, wrapFrac, syncFrac);
                    if (p1 >= 1.0) p1 -= 1.0;

                    // Value jump caused by the reset itself
                    addStep (naive (0.0, wave, width) - naive (p1, wave, width), syncFrac);

                    phase = syncFrac * inc;
                    current = (float) naive (phase, wave, width);
                }
                else
                {
                    const double p0 = phase;
                    const double p1 = phase + inc;
                    handleEdges (p0, p1, inc, wave, width, addStep, wrapped, wrapFrac, 0.0);
                    phase = p1 >= 1.0 ? p1 - 1.0 : p1;
                    current = (float) naive (phase, wave, width);
                }
            }
            else // Noise
            {
                phase += inc;
                if (phase >= 1.0) { phase -= 1.0; wrapped = true; wrapFrac = phase / inc; }
                current = noise.bipolar();
            }

            const float out = delayed + corrPrev;
            delayed = current + corrCur;
            return out;
        }

        void seedNoise (uint32_t s) noexcept { noise = Random (s); }

    private:
        static double naive (double p, Wave wave, double width) noexcept
        {
            switch (wave)
            {
                case Wave::Saw:      return 2.0 * p - 1.0;
                case Wave::Pulse:
                case Wave::Square:   return p < width ? 1.0 : -1.0;
                case Wave::Triangle: return 1.0 - 4.0 * std::abs (p - 0.5);
                case Wave::Sine:     return std::sin (twoPi * p);
                case Wave::Noise:    break;
            }
            return 0.0;
        }

        // Detects wraps (at 1.0) and pulse falling edges (at width) between p0 and p1.
        // syncFrac >= 0 means the interval ends early due to sync; positions are shifted
        // so that "time since step" is measured to the end of the full sample.
        template <typename AddStep>
        static void handleEdges (double p0, double p1, double inc, Wave wave, double width,
                                 AddStep&& addStep, bool& wrapped, double& wrapFrac, double tail) noexcept
        {
            // p0 -> p1 in unwrapped phase (inc < 0.5 => at most one wrap).
            // "tail" = samples between the end of this interval and the sample point.
            const bool isPulse = (wave == Wave::Pulse || wave == Wave::Square);

            if (isPulse && p0 < width && p1 >= width)
                addStep (-2.0, (p1 - width) / inc + tail);

            if (p1 >= 1.0)
            {
                const double x = (p1 - 1.0) / inc + tail;
                wrapped  = true;
                wrapFrac = x;

                if (wave == Wave::Saw) addStep (-2.0, x);
                else if (isPulse)      addStep ( 2.0, x);

                if (isPulse && (p1 - 1.0) >= width)
                    addStep (-2.0, (p1 - 1.0 - width) / inc + tail);
            }
        }

        double phase = 0.0;
        float  delayed = 0.0f;
        Random noise;
    };
}
