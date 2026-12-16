#pragma once

#include "DspUtils.h"

namespace zemlja::dsp
{
    // Shapes: Sine, Saw Down (inverted saw, as on the panel), Square, Random (S&H),
    // Triangle, Saw Up, Smooth random. Output is bipolar [-1, 1].
    class Lfo
    {
    public:
        enum class Shape { Sine, SawDown, Square, Random, Triangle, SawUp, Smooth };

        void seed (uint32_t s) noexcept { rng = Random (s); held = rng.bipolar(); prevHeld = held; }
        void setPhase (double p) noexcept { phase = p - std::floor (p); }
        double getPhase() const noexcept { return phase; }

        // Advance by `seconds` worth of time at `hz`, return value at the new position
        float advance (double hz, double seconds, Shape shape) noexcept
        {
            phase += hz * seconds;
            if (phase >= 1.0)
            {
                phase -= std::floor (phase);
                prevHeld = held;
                held = rng.bipolar();
            }
            return valueAt (shape);
        }

        float valueAt (Shape shape) const noexcept
        {
            switch (shape)
            {
                case Shape::Sine:     return (float) std::sin (twoPi * phase);
                case Shape::SawDown:  return (float) (1.0 - 2.0 * phase);
                case Shape::Square:   return phase < 0.5 ? 1.0f : -1.0f;
                case Shape::Random:   return held;
                case Shape::Triangle: return (float) (1.0 - 4.0 * std::abs (phase - 0.5));
                case Shape::SawUp:    return (float) (2.0 * phase - 1.0);
                case Shape::Smooth:
                {
                    const double t = phase * phase * (3.0 - 2.0 * phase);
                    return (float) (prevHeld + (held - prevHeld) * t);
                }
            }
            return 0.0f;
        }

    private:
        double phase = 0.0;
        Random rng;
        float held = 0.0f, prevHeld = 0.0f;
    };

    // LFO delay as on the panel: the LFO output is withheld for the first half
    // of the delay time, then fades in over the second half.
    struct LfoDelay
    {
        double elapsed = 0.0;
        void restart() noexcept { elapsed = 0.0; }
        float gain (double delaySeconds, double dt) noexcept
        {
            elapsed += dt;
            if (delaySeconds <= 0.001) return 1.0f;
            const double hold = delaySeconds * 0.5;
            if (elapsed <= hold) return 0.0f;
            return (float) clamp ((elapsed - hold) / (delaySeconds - hold), 0.0, 1.0);
        }
    };
}
