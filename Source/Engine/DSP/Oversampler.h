#pragma once

#include "DspUtils.h"
#include <vector>

namespace zemlja::dsp
{
    // Linear-phase half-band FIR decimator (2:1), Kaiser-windowed.
    // Zero taps are skipped, so a 63-tap filter costs ~32 MACs per output.
    class HalfbandDecimator
    {
    public:
        void design (int numTaps, double beta)
        {
            taps = numTaps | 1;
            const int M = (taps - 1) / 2;
            std::vector<double> h ((size_t) taps);
            double sum = 0.0;
            for (int n = 0; n < taps; ++n)
            {
                const double t = n - M;
                const double sinc = t == 0.0 ? 1.0 : std::sin (pi * t * 0.5) / (pi * t * 0.5);
                const double r = (2.0 * n) / (taps - 1) - 1.0;
                const double w = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / besselI0 (beta);
                h[(size_t) n] = 0.5 * sinc * w;
                sum += h[(size_t) n];
            }
            nzIndex.clear(); nzCoef.clear();
            for (int n = 0; n < taps; ++n)
                if (std::abs (h[(size_t) n]) > 1.0e-12)
                {
                    nzIndex.push_back (n);
                    nzCoef.push_back ((float) (h[(size_t) n] / sum));
                }
        }

        void prepare (int maxInputLength)
        {
            work.assign ((size_t) (taps - 1 + maxInputLength), 0.0f);
        }

        void reset() { std::fill (work.begin(), work.end(), 0.0f); }

        // in: `len` samples (even), out: len/2 samples. In-place safe (out may equal in).
        void process (const float* in, float* out, int len) noexcept
        {
            const int H = taps - 1;
            float* w = work.data();
            std::copy (in, in + len, w + H);

            const int nz = (int) nzIndex.size();
            const int* idx = nzIndex.data();
            const float* c = nzCoef.data();

            for (int j = 0; j < len / 2; ++j)
            {
                const float* base = w + H + 2 * j + 1;
                float acc = 0.0f;
                for (int k = 0; k < nz; ++k)
                    acc += c[k] * base[-idx[k]];
                out[j] = acc;
            }
            std::copy (w + len, w + len + H, w);   // keep history
        }

    private:
        static double besselI0 (double x)
        {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 30; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; }
            return sum;
        }

        int taps = 63;
        std::vector<int> nzIndex;
        std::vector<float> nzCoef;
        std::vector<float> work;
    };

    // 1x / 2x / 4x decimation chain for a stereo signal
    class Decimator
    {
    public:
        void prepare (int maxBaseBlock)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                stage2[ch].design (71, 9.0);    // 2x -> 1x (steep, protects up to ~20 kHz)
                stage4[ch].design (31, 8.0);    // 4x -> 2x (relaxed)
                stage2[ch].prepare (maxBaseBlock * 2);
                stage4[ch].prepare (maxBaseBlock * 4);
            }
        }

        void reset() { for (int ch = 0; ch < 2; ++ch) { stage2[ch].reset(); stage4[ch].reset(); } }

        // data: oversampled samples (len = numBase * factor); result written to data[0..numBase)
        void process (int ch, float* data, int numBase, int factor) noexcept
        {
            if (factor >= 4)
            {
                stage4[ch].process (data, data, numBase * 4);
                stage2[ch].process (data, data, numBase * 2);
            }
            else if (factor == 2)
            {
                stage2[ch].process (data, data, numBase * 2);
            }
        }

    private:
        HalfbandDecimator stage2[2], stage4[2];
    };
}
