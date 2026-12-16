#pragma once

#include "DspUtils.h"

namespace zemlja::dsp
{
    // -------------------------------------------------------------------------
    //  VCF modelled on an OTA four-stage cascade (IR3109-style): four TPT
    //  one-pole low-passes in series with global resonance feedback, solved
    //  zero-delay, with a tanh non-linearity at the feedback summing node.
    //  - k up to ~4.3 gives stable, amplitude-limited self-oscillation.
    //  - Like the hardware, low end thins out as resonance rises (partly
    //    compensated so presets stay usable).
    //  -12 dB modes use a non-linear TPT state-variable filter.
    // -------------------------------------------------------------------------
    class CascadeLadder
    {
    public:
        void reset() noexcept { s1 = s2 = s3 = s4 = 0.0; }

        // g = tan(pi * fc / fs), k = 0..4.3, drive >= 1
        double process (double x, double g, double k, double drive) noexcept
        {
            const double G  = g / (1.0 + g);
            const double b  = 1.0 / (1.0 + g);
            const double G2 = G * G;
            const double G3 = G2 * G;
            const double G4 = G3 * G;

            const double S = G3 * b * s1 + G2 * b * s2 + G * b * s3 + b * s4;

            // Zero-delay feedback estimate, then saturate the summing node
            double u = (x * drive - k * S) / (1.0 + k * G4);
            u = fastTanh (u);

            const double y1 = stage (u,  s1, G);
            const double y2 = stage (y1, s2, G);
            const double y3 = stage (y2, s3, G);
            const double y4 = stage (y3, s4, G);

            return y4 * (1.0 + 0.35 * k) / drive;
        }

    private:
        static double stage (double in, double& s, double G) noexcept
        {
            const double v = (in - s) * G;
            const double y = v + s;
            s = y + v;
            return y;
        }

        double s1 = 0, s2 = 0, s3 = 0, s4 = 0;
    };

    class NonlinearSvf
    {
    public:
        void reset() noexcept { ic1 = ic2 = 0.0; }

        // res 0..1 (1 = self-oscillation), returns LP or HP
        double process (double x, double g, double res, double drive, bool highpass) noexcept
        {
            const double k  = 2.0 - 1.98 * res;
            const double a1 = 1.0 / (1.0 + g * (g + k));
            const double a2 = g * a1;
            const double a3 = g * a2;

            const double v0 = fastTanh (x * drive);
            const double v3 = v0 - ic2;
            const double v1 = a1 * ic1 + a2 * v3;
            const double v2 = ic2 + a2 * ic1 + a3 * v3;

            ic1 = 2.0 * v1 - ic1;
            ic2 = 2.0 * v2 - ic2;

            // Soft-limit band state so self-oscillation stays bounded
            ic1 = 1.6 * fastTanh (ic1 * 0.625);

            const double out = highpass ? (v0 - k * v1 - v2) : v2;
            return out / drive;
        }

    private:
        double ic1 = 0, ic2 = 0;
    };

    // 6 dB/oct high-pass (the panel HPF), TPT one-pole
    class OnePoleHighpass
    {
    public:
        void reset() noexcept { s = 0.0; }
        double process (double x, double G) noexcept   // G = g/(1+g)
        {
            const double v = (x - s) * G;
            const double lp = v + s;
            s = lp + v;
            return x - lp;
        }
    private:
        double s = 0.0;
    };

    // RBJ biquad (Direct Form II transposed, double state) for EQ
    class Biquad
    {
    public:
        enum class Type { LowShelf, Peak, HighShelf, LowPass, HighPass };
        void reset() noexcept { z1 = z2 = 0.0; }
        void set (Type type, double hz, double q, double gainDb, double sr) noexcept
        {
            const double A = std::pow (10.0, gainDb / 40.0);
            const double w = twoPi * clamp (hz, 10.0, sr * 0.45) / sr;
            const double cw = std::cos (w), sw = std::sin (w), alpha = sw / (2.0 * q);
            double b0, b1, b2, a0, a1, a2;
            switch (type)
            {
                case Type::LowShelf:
                {
                    const double s2 = 2.0 * std::sqrt (A) * alpha;
                    b0 = A * ((A + 1) - (A - 1) * cw + s2); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - s2);
                    a0 = (A + 1) + (A - 1) * cw + s2;       a1 = -2 * ((A - 1) + (A + 1) * cw);    a2 = (A + 1) + (A - 1) * cw - s2;
                    break;
                }
                case Type::HighShelf:
                {
                    const double s2 = 2.0 * std::sqrt (A) * alpha;
                    b0 = A * ((A + 1) + (A - 1) * cw + s2); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - s2);
                    a0 = (A + 1) - (A - 1) * cw + s2;       a1 = 2 * ((A - 1) - (A + 1) * cw);      a2 = (A + 1) - (A - 1) * cw - s2;
                    break;
                }
                case Type::Peak:
                    b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A; a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A; break;
                case Type::LowPass:
                    b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = (1 - cw) / 2; a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; break;
                case Type::HighPass:
                default:
                    b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2; a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; break;
            }
            c0 = b0 / a0; c1 = b1 / a0; c2 = b2 / a0; c3 = a1 / a0; c4 = a2 / a0;
        }
        float process (float x) noexcept
        {
            const double y = c0 * x + z1;
            z1 = c1 * x - c3 * y + z2;
            z2 = c2 * x - c4 * y;
            return (float) y;
        }
    private:
        double c0 = 1, c1 = 0, c2 = 0, c3 = 0, c4 = 0, z1 = 0, z2 = 0;
    };

    // Simple one-pole low-pass, used for tone controls
    class OnePoleLowpass
    {
    public:
        void reset() noexcept { z = 0.0f; }
        void setCutoff (double hz, double sampleRate) noexcept { a = (float) (1.0 - std::exp (-twoPi * hz / sampleRate)); }
        float process (float x) noexcept { z += a * (x - z); return z; }
    private:
        float a = 1.0f, z = 0.0f;
    };
}
