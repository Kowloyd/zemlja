#pragma once

#include <cmath>
#include <cstdint>
#include <algorithm>

namespace zemlja::dsp
{
    inline constexpr double pi    = 3.14159265358979323846;
    inline constexpr double twoPi = 2.0 * pi;

    inline double semitonesToRatio (double st) noexcept { return std::exp2 (st * (1.0 / 12.0)); }
    inline double midiToHz (double note) noexcept       { return 440.0 * std::exp2 ((note - 69.0) * (1.0 / 12.0)); }
    inline float  dbToGain (float db) noexcept          { return db <= -100.0f ? 0.0f : std::pow (10.0f, db * 0.05f); }

    template <typename T> inline T clamp (T v, T lo, T hi) noexcept { return std::min (hi, std::max (lo, v)); }

    // Pade-style tanh approximation, accurate to ~1e-3, saturates cleanly to +-1
    inline double fastTanh (double x) noexcept
    {
        if (x > 4.97) return 1.0;
        if (x < -4.97) return -1.0;
        const double x2 = x * x;
        const double a = x * (135135.0 + x2 * (17325.0 + x2 * (378.0 + x2)));
        const double b = 135135.0 + x2 * (62370.0 + x2 * (3150.0 + x2 * 28.0));
        return a / b;
    }

    // Small, fast, deterministic PRNG (xorshift32). Real-time safe.
    struct Random
    {
        uint32_t state = 0x9E3779B9u;
        explicit Random (uint32_t seed = 0x9E3779B9u) noexcept : state (seed ? seed : 1u) {}
        uint32_t next() noexcept { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }
        float bipolar() noexcept  { return (float) ((int32_t) next()) * (1.0f / 2147483648.0f); }   // [-1, 1)
        float unipolar() noexcept { return (float) (next() >> 8) * (1.0f / 16777216.0f); }        // [0, 1)
    };

    // Paul Kellet's economy pink noise filter
    struct PinkFilter
    {
        float b0 = 0, b1 = 0, b2 = 0;
        float process (float white) noexcept
        {
            b0 = 0.99765f * b0 + white * 0.0990460f;
            b1 = 0.96300f * b1 + white * 0.2965164f;
            b2 = 0.57000f * b2 + white * 1.0526913f;
            return (b0 + b1 + b2 + white * 0.1848f) * 0.25f;
        }
        void reset() noexcept { b0 = b1 = b2 = 0; }
    };

    struct DcBlocker
    {
        double x1 = 0, y1 = 0, r = 0.9995;
        void setup (double sampleRate) noexcept { r = std::exp (-twoPi * 10.0 / sampleRate); }
        float process (float x) noexcept { const double y = x - x1 + r * y1; x1 = x; y1 = y; return (float) y; }
        void reset() noexcept { x1 = y1 = 0; }
    };

    // Linear ramp used for control-rate -> audio-rate interpolation
    struct Ramp
    {
        double value = 0, step = 0;
        void set (double target, int numSteps) noexcept { step = numSteps > 0 ? (target - value) / numSteps : 0.0; if (numSteps <= 0) value = target; }
        void snap (double v) noexcept { value = v; step = 0; }
        double next() noexcept { value += step; return value; }
    };

    // One-pole smoothing coefficient for a given time constant
    inline double onePoleCoeff (double seconds, double sampleRate) noexcept
    {
        return seconds <= 0.0 ? 0.0 : std::exp (-1.0 / (seconds * sampleRate));
    }
}
