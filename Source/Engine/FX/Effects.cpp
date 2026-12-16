#include "Effects.h"

namespace zemlja
{
    using namespace dsp;

    // =========================================================================
    float DelayLine::readLinear (double d) const noexcept
    {
        const int size = (int) buf.size();
        double p = pos - 1 - d;
        while (p < 0) p += size;
        const int i0 = (int) p % size, i1 = (i0 + 1) % size;
        const float f = (float) (p - std::floor (p));
        return buf[(size_t) i0] + f * (buf[(size_t) i1] - buf[(size_t) i0]);
    }

    float DelayLine::readHermite (double d) const noexcept
    {
        const int size = (int) buf.size();
        double p = pos - 1 - d;
        while (p < 0) p += size;
        const int i0 = (int) p % size;
        const float f = (float) (p - std::floor (p));
        const float y0 = buf[(size_t) ((i0 - 1 + size) % size)], y1 = buf[(size_t) i0];
        const float y2 = buf[(size_t) ((i0 + 1) % size)], y3 = buf[(size_t) ((i0 + 2) % size)];
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    // =========================================================================
    //  DISTORTION
    // =========================================================================
    void Distortion::prepare (double sr)
    {
        sampleRate = sr;
        for (int c = 0; c < 2; ++c) { dc[c].setup (sr); pre[c].set (Biquad::Type::HighPass, 40.0, 0.707, 0.0, sr); }
        mixSm.reset (sr, 0.03); gainSm.reset (sr, 0.03);
        lastLow = lastMid = lastHigh = 99;
        reset();
    }

    void Distortion::reset()
    {
        for (int c = 0; c < 2; ++c) { low[c].reset(); mid[c].reset(); high[c].reset(); pre[c].reset(); dc[c].reset(); }
    }

    void Distortion::process (float* L, float* R, int n, float drive, float mix, float lowDb, float midDb, float highDb) noexcept
    {
        drive = clamp (drive, 0.0f, 1.0f);
        mixSm.setTargetValue (drive <= 0.0005f ? 0.0f : clamp (mix, 0.0f, 1.0f));
        gainSm.setTargetValue (1.0f + drive * drive * 45.0f);
        if (! mixSm.isSmoothing() && mixSm.getTargetValue() <= 0.0f) return;

        if (lowDb != lastLow || midDb != lastMid || highDb != lastHigh)
        {
            for (int c = 0; c < 2; ++c)
            {
                low[c].set  (Biquad::Type::LowShelf, 180.0, 0.707, lowDb, sampleRate);
                mid[c].set  (Biquad::Type::Peak, 1000.0, 0.8, midDb, sampleRate);
                high[c].set (Biquad::Type::HighShelf, 4500.0, 0.707, highDb, sampleRate);
            }
            lastLow = lowDb; lastMid = midDb; lastHigh = highDb;
        }

        float* ch[2] = { L, R };
        for (int i = 0; i < n; ++i)
        {
            const float m = mixSm.getNextValue();
            const float g = gainSm.getNextValue();
            const float comp = 1.0f / std::pow (g, 0.6f);
            for (int c = 0; c < 2; ++c)
            {
                const float x = ch[c][i];
                const float driven = (float) (fastTanh (pre[c].process (x) * g + 0.2) - fastTanh (0.2)) * comp * 1.8f;
                const float eq = high[c].process (mid[c].process (low[c].process (dc[c].process (driven))));
                ch[c][i] = x + m * (eq - x);
            }
        }
    }

    // =========================================================================
    //  CHORUS (I: 0.513 Hz, II: 0.863 Hz, I+II: fast shallow)
    // =========================================================================
    void BbdChorus::prepare (double sr)
    {
        sampleRate = sr;
        for (auto& d : dl) d.prepare ((int) (sr * 0.03) + 4);
        for (auto& c : lp) for (auto& f : c) f.setCutoff (9000.0, sr);
        mixSm.reset (sr, 0.05);
        reset();
    }

    void BbdChorus::reset()
    {
        for (auto& d : dl) d.reset();
        for (auto& c : lp) for (auto& f : c) f.reset();
    }

    void BbdChorus::process (float* L, float* R, int n, int mode, float mix) noexcept
    {
        mixSm.setTargetValue (mode == 0 ? 0.0f : clamp (mix, 0.0f, 1.0f));
        if (mode != 0) lastMode = mode;
        if (! mixSm.isSmoothing() && mixSm.getTargetValue() <= 0.0f) return;

        double rate = 0.513, minMs = 1.66, maxMs = 5.35;
        if (lastMode == 2) rate = 0.863;
        if (lastMode == 3) { rate = 9.75; minMs = 3.3; maxMs = 3.7; }

        const double inc = rate / sampleRate;
        const double centre = 0.5 * (minMs + maxMs) * 0.001 * sampleRate;
        const double depth  = 0.5 * (maxMs - minMs) * 0.001 * sampleRate;

        for (int i = 0; i < n; ++i)
        {
            const double tri = 1.0 - 4.0 * std::abs (lfoPhase - 0.5);
            lfoPhase += inc; if (lfoPhase >= 1.0) lfoPhase -= 1.0;

            dl[0].push ((float) fastTanh (L[i] * 0.9) / 0.9f);
            dl[1].push ((float) fastTanh (R[i] * 0.9) / 0.9f);
            const float wetL = lp[0][1].process (lp[0][0].process (dl[0].readHermite (centre + depth * tri)));
            const float wetR = lp[1][1].process (lp[1][0].process (dl[1].readHermite (centre - depth * tri)));

            const float m = mixSm.getNextValue();
            const float norm = 1.0f / (1.0f + 0.5f * m);
            L[i] = (L[i] + m * wetL) * norm;
            R[i] = (R[i] + m * wetR) * norm;
        }
    }

    // =========================================================================
    //  DELAY
    //   Tape    : wow & flutter on the read head, saturating darker repeats
    //   Digital : clean, precise repeats (tone = simple low-pass)
    //   LoFi    : bit-crushed, sample-rate-reduced, band-limited repeats
    //   Character = wow depth (Tape) / crush amount (LoFi) / stereo spread (Digital)
    // =========================================================================
    void StereoDelay::prepare (double sr)
    {
        sampleRate = sr;
        for (auto& d : dl) d.prepare ((int) (sr * 2.7) + 8);
        for (int c = 0; c < 2; ++c)
        {
            dc[c].setup (sr);
            hp[c].set (Biquad::Type::HighPass, 90.0, 0.707, 0.0, sr);
            bp[c].set (Biquad::Type::LowPass, 3800.0, 0.707, 0.0, sr);
        }
        mixSm.reset (sr, 0.05);
        reset();
    }

    void StereoDelay::reset()
    {
        for (auto& d : dl) d.reset();
        for (int c = 0; c < 2; ++c) { damp[c].reset(); hp[c].reset(); bp[c].reset(); dc[c].reset(); held[c] = 0; }
        currentDelay = 0.0;
    }

    void StereoDelay::process (float* L, float* R, int n, int mode, float mix, double timeSeconds, float feedback,
                               float tone, float character, bool pingPong) noexcept
    {
        mixSm.setTargetValue (clamp (mix, 0.0f, 1.0f));
        if (! mixSm.isSmoothing() && mixSm.getTargetValue() <= 0.0f) { currentDelay = 0.0; return; }
        if (mode != lastMode) { for (int c = 0; c < 2; ++c) { hp[c].reset(); bp[c].reset(); } lastMode = mode; }

        const double target = clamp (timeSeconds, 0.005, 2.5) * sampleRate;
        if (currentDelay <= 0.0) currentDelay = target;
        // Tape slews like a motor; digital jumps quickly
        const double glide = 1.0 - std::exp (-1.0 / ((mode == Tape ? 0.25 : 0.05) * sampleRate));

        double toneHz = 1200.0 * std::pow (14.0, (double) tone);
        if (mode == Tape) toneHz *= 0.6;
        for (auto& d : damp) d.setCutoff (toneHz, sampleRate);

        const double wowDepth = mode == Tape ? character * 0.006 * sampleRate : 0.0;
        const double spread   = mode == Digital ? character * 0.012 * sampleRate : 0.0;
        const int holdLen = mode == LoFi ? 1 + (int) (character * 7.0f) : 1;
        const float levels = mode == LoFi ? std::pow (2.0f, 12.0f - 8.0f * character) : 0.0f;

        for (int i = 0; i < n; ++i)
        {
            currentDelay += (target - currentDelay) * glide;

            double mod = 0.0;
            if (mode == Tape)
            {
                wowPhase += 0.55 / sampleRate;     if (wowPhase >= 1.0) wowPhase -= 1.0;
                flutterPhase += 6.3 / sampleRate;  if (flutterPhase >= 1.0) flutterPhase -= 1.0;
                mod = wowDepth * (0.75 * std::sin (twoPi * wowPhase) + 0.25 * std::sin (twoPi * flutterPhase));
            }

            float d[2] = { dl[0].readHermite (currentDelay + mod), dl[1].readHermite (currentDelay + mod + spread) };

            float fb[2];
            for (int c = 0; c < 2; ++c)
            {
                float x = d[c];
                if (mode == Tape)
                    x = (float) fastTanh (x * feedback * 1.4) / 1.1f;
                else if (mode == LoFi)
                {
                    x = bp[c].process (hp[c].process (x * feedback));
                    x = std::round (x * levels) / levels;
                }
                else
                    x *= feedback;

                x = damp[c].process (x);
                if (mode == Tape) x = hp[c].process (x);
                fb[c] = dc[c].process (x);
            }

            // LoFi: sample-and-hold the feedback (sample-rate reduction)
            if (mode == LoFi)
            {
                if (++holdCount >= holdLen) { holdCount = 0; held[0] = fb[0]; held[1] = fb[1]; }
                fb[0] = held[0]; fb[1] = held[1];
            }

            if (mode == Tape)   // a touch of hiss in the loop
            {
                const float hiss = rng.bipolar() * 0.0004f * character;
                fb[0] += hiss; fb[1] += hiss;
            }

            if (pingPong)
            {
                dl[0].push (0.5f * (L[i] + R[i]) + fb[1]);
                dl[1].push (fb[0]);
            }
            else
            {
                dl[0].push (L[i] + fb[0]);
                dl[1].push (R[i] + fb[1]);
            }

            const float m = mixSm.getNextValue() * 0.8f;
            L[i] += m * d[0];
            R[i] += m * d[1];
        }
    }

    // =========================================================================
    //  REVERB: 8-line FDN, Householder feedback, per-line RT60 gains & damping,
    //  slow delay modulation against metallic ringing, low/high cut on the wet
    // =========================================================================
    void FdnReverb::prepare (double sr)
    {
        sampleRate = sr;
        static constexpr double ms[N] = { 29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1 };
        for (int i = 0; i < N; ++i)
        {
            baseLen[(size_t) i] = ms[i] * 0.001 * sr;
            lines[(size_t) i].prepare ((int) (baseLen[(size_t) i] * 2.2) + 64);
            modPhase[(size_t) i] = (double) i / N;
        }
        for (auto& p : predelay) p.prepare ((int) (0.1 * sr) + 8);
        mixSm.reset (sr, 0.05);
        lastLow = lastHigh = lastSize = -1;
        reset();
    }

    void FdnReverb::reset()
    {
        for (auto& l : lines) l.reset();
        for (auto& d : damping) d.reset();
        for (auto& p : predelay) p.reset();
        for (int c = 0; c < 2; ++c) { lowCut[c].reset(); highCut[c].reset(); }
    }

    void FdnReverb::process (float* L, float* R, int n, float mix, float rt60, float size, float lowCutHz, float highCutHz) noexcept
    {
        mixSm.setTargetValue (clamp (mix, 0.0f, 1.0f));
        if (! mixSm.isSmoothing() && mixSm.getTargetValue() <= 0.0f) return;

        if (lowCutHz != lastLow || highCutHz != lastHigh)
        {
            for (int c = 0; c < 2; ++c)
            {
                lowCut[c].set (Biquad::Type::HighPass, lowCutHz, 0.707, 0.0, sampleRate);
                highCut[c].set (Biquad::Type::LowPass, highCutHz, 0.707, 0.0, sampleRate);
            }
            for (auto& d : damping) d.setCutoff (std::min (highCutHz * 1.5, sampleRate * 0.45), sampleRate);
            lastLow = lowCutHz; lastHigh = highCutHz;
        }

        const double scale = 0.5 + 1.5 * size;               // room size scales all line lengths
        double gain[N];
        for (int i = 0; i < N; ++i)
        {
            lineLen[i] = baseLen[(size_t) i] * scale;
            gain[i] = std::pow (10.0, -3.0 * lineLen[i] / (std::max (0.1f, rt60) * sampleRate));
        }
        const double preDelay = (0.005 + 0.03 * size) * sampleRate;
        const double modInc = 0.3 / sampleRate;

        for (int s = 0; s < n; ++s)
        {
            predelay[0].push (L[s]); predelay[1].push (R[s]);
            const float inL = predelay[0].readLinear (preDelay);
            const float inR = predelay[1].readLinear (preDelay);

            double out[N];
            double sum = 0.0;
            for (int i = 0; i < N; ++i)
            {
                modPhase[(size_t) i] += modInc * (1.0 + 0.13 * i);
                if (modPhase[(size_t) i] >= 1.0) modPhase[(size_t) i] -= 1.0;
                const double m = 6.0 * std::sin (twoPi * modPhase[(size_t) i]);
                out[i] = damping[(size_t) i].process (lines[(size_t) i].readLinear (lineLen[i] + m)) * gain[i];
                sum += out[i];
            }
            // Householder reflection: x - (2/N) * sum(x)
            const double h = sum * (2.0 / N);
            for (int i = 0; i < N; ++i)
            {
                const double input = (i % 2 == 0 ? inL : inR) * 0.35;
                lines[(size_t) i].push ((float) (out[i] - h + input));
            }

            float wetL = (float) (out[0] - out[2] + out[4] - out[6] + out[1] * 0.5) * 0.6f;
            float wetR = (float) (out[1] - out[3] + out[5] - out[7] + out[2] * 0.5) * 0.6f;
            wetL = highCut[0].process (lowCut[0].process (wetL));
            wetR = highCut[1].process (lowCut[1].process (wetR));

            const float m = mixSm.getNextValue();
            L[s] = L[s] * (1.0f - 0.4f * m) + wetL * m;
            R[s] = R[s] * (1.0f - 0.4f * m) + wetR * m;
        }
    }

    // =========================================================================
    //  TAPE: saturation with soft knee and slight asymmetry, head bump,
    //  HF roll-off (Tone), wow & flutter (Wow). Unity gain at low drive.
    // =========================================================================
    void TapeSaturator::prepare (double sr)
    {
        sampleRate = sr;
        for (auto& d : dl) d.prepare ((int) (0.02 * sr) + 8);
        for (auto& d : dc) d.setup (sr);
        driveSm.reset (sr, 0.05); wowSm.reset (sr, 0.1);
        lastTone = -1;
        reset();
    }

    void TapeSaturator::reset()
    {
        for (auto& d : dl) d.reset();
        for (int c = 0; c < 2; ++c) { bump[c].reset(); rolloff[c].reset(); dc[c].reset(); }
    }

    void TapeSaturator::process (float* L, float* R, int n, float drive, float tone, float wow) noexcept
    {
        driveSm.setTargetValue (clamp (drive, 0.0f, 1.0f));
        wowSm.setTargetValue (clamp (wow, 0.0f, 1.0f));
        if (! driveSm.isSmoothing() && ! wowSm.isSmoothing() && driveSm.getTargetValue() < 0.0005f && wowSm.getTargetValue() < 0.0005f)
            return;

        if (tone != lastTone)
        {
            for (int c = 0; c < 2; ++c)
            {
                bump[c].set (Biquad::Type::Peak, 85.0, 1.1, 1.0 + tone * 3.5, sampleRate);
                rolloff[c].set (Biquad::Type::LowPass, 20000.0 - tone * 13000.0, 0.6, 0.0, sampleRate);
            }
            lastTone = tone;
        }

        float* ch[2] = { L, R };
        for (int i = 0; i < n; ++i)
        {
            const float a = driveSm.getNextValue();
            const float w = wowSm.getNextValue();

            wowPhase += 0.7 / sampleRate;      if (wowPhase >= 1.0) wowPhase -= 1.0;
            flutterPhase += 7.1 / sampleRate;  if (flutterPhase >= 1.0) flutterPhase -= 1.0;
            const double delay = 0.004 * sampleRate + w * sampleRate * (0.0018 * std::sin (twoPi * wowPhase) + 0.0004 * std::sin (twoPi * flutterPhase));

            for (int c = 0; c < 2; ++c)
            {
                float x = ch[c][i];
                if (w > 0.0005f)
                {
                    dl[c].push (x);
                    x = dl[c].readHermite (delay);
                }
                if (a > 0.0005f)
                {
                    const float k = 1.0f + 4.0f * a;
                    const float y = (float) fastTanh (x * k + 0.08f * a) - (float) fastTanh (0.08f * a);
                    x = dc[c].process (y / std::pow (k, 0.75f));
                    x = rolloff[c].process (bump[c].process (x));
                }
                ch[c][i] = x;
            }
        }
    }

    // =========================================================================
    //  Chain
    // =========================================================================
    void EffectsChain::prepare (double sr, int)
    {
        distortion.prepare (sr);
        chorus.prepare (sr);
        delay.prepare (sr);
        reverb.prepare (sr);
        tape.prepare (sr);
        widthSm.reset (sr, 0.05);
    }

    void EffectsChain::reset()
    {
        distortion.reset(); chorus.reset(); delay.reset(); reverb.reset(); tape.reset();
    }

    void EffectsChain::process (float* L, float* R, int n, const ParamSnapshot& p, const FxModOffsets& mod, const HostTempo& tempo) noexcept
    {
        distortion.process (L, R, n, p[P::OdDrive] + mod.drive, p[P::DistMix], p[P::DistLow], p[P::DistMid], p[P::DistHigh]);
        chorus.process (L, R, n, p.i (P::ChorusMode), p[P::ChorusMix] + mod.chorus);

        double delaySeconds = p[P::DelayTime];
        if (p.b (P::DelaySync))
        {
            static constexpr double beats[] = { 1.0, 0.5, 0.75, 1.0 / 3.0, 0.25, 1.5, 2.0 };
            delaySeconds = beats[clamp (p.i (P::DelayDivision), 0, 6)] * 60.0 / std::max (20.0, tempo.bpm);
        }
        delay.process (L, R, n, p.i (P::DelayMode), p[P::DelayMix] + mod.delay, delaySeconds, p[P::DelayFeedback],
                       p[P::DelayTone], p[P::DelayChar], p.b (P::DelayPingPong));

        reverb.process (L, R, n, p[P::ReverbMix] + mod.reverb, p[P::ReverbTime], p[P::ReverbSize], p[P::ReverbLowCut], p[P::ReverbHighCut]);
        tape.process (L, R, n, p[P::Saturation], p[P::TapeTone], p[P::TapeWow]);

        widthSm.setTargetValue (p[P::StereoWidth]);
        for (int i = 0; i < n; ++i)
        {
            const float w = widthSm.getNextValue();
            const float mid = 0.5f * (L[i] + R[i]);
            const float side = 0.5f * (L[i] - R[i]) * w;
            L[i] = mid + side;
            R[i] = mid - side;
        }
    }
}
