#include "Voice.h"

namespace zemlja
{
    using namespace dsp;

    namespace
    {
        constexpr double rangeSemis[] = { -12.0, 0.0, 12.0, 24.0 };          // 16' 8' 4' 2'
        constexpr float  vcaLfoDepth[] = { 0.0f, 0.15f, 0.35f, 0.6f };      // VCA LFO MOD 0..3

        Wave vco1Wave (int i) noexcept
        {
            switch (i) { case 0: return Wave::Triangle; case 1: return Wave::Saw; case 2: return Wave::Pulse;
                         case 3: return Wave::Square;   default: return Wave::Sine; }
        }
        Wave vco2Wave (int i) noexcept
        {
            switch (i) { case 0: return Wave::Sine;  case 1: return Wave::Saw;      case 2: return Wave::Pulse;
                         case 3: return Wave::Noise; case 4: return Wave::Triangle; default: return Wave::Square; }
        }
        bool isNativeBipolar (ModSrc s) noexcept
        {
            return s == ModSrc::MpePitch || s == ModSrc::Lfo1 || s == ModSrc::Lfo2
                || s == ModSrc::KeyTrack || s == ModSrc::Random;
        }
    }

    void Voice::prepare (double rate, int voiceIndex)
    {
        index = voiceIndex;
        rng = Random (0x51ED270Bu * (uint32_t) (voiceIndex + 1));
        vco2.seedNoise (0xA511E9B3u + (uint32_t) voiceIndex * 7919u);

        // Fixed per-voice component tolerances ("voice variation")
        Random tol (0xC0FFEEu + (uint32_t) voiceIndex * 104729u);
        varDetune = tol.bipolar() * 4.0f;       // cents
        varCutoff = tol.bipolar() * 0.18f;      // octaves
        varEnv    = 1.0f + tol.bipolar() * 0.12f;
        varPw     = tol.bipolar() * 0.03f;

        lfo1.seed (0x1F0u + (uint32_t) voiceIndex);
        lfo2.seed (0x2F0u + (uint32_t) voiceIndex);

        setOversampledRate (rate);
        kill();
    }

    void Voice::setOversampledRate (double rate)
    {
        osRate = rate;
        env1.setSampleRate (rate);
        env2.setSampleRate (rate);
        env3.setSampleRate (rate);
        firstControl = true;
    }

    void Voice::start (const VoiceStartInfo& info, const VoiceContext& ctx, uint64_t newOrder)
    {
        const auto& p = *ctx.params;
        const bool wasActive = active;

        note        = info.note;
        groupId     = info.groupId;
        order       = newOrder;
        pitchOffset = info.pitchOffset;
        detuneCents = info.detuneCents;
        pan         = info.pan;
        gain        = info.gain;
        glide       = info.glide;
        velocity    = note.noteOnVelocity.asUnsignedFloat();
        targetPitch = note.initialNote + pitchOffset;

        if (info.glide)
        {
            const double from = (info.monoGlide || lastPitch < 0.0) ? info.glideFrom : lastPitch;
            currentPitch = from >= 0.0 ? from : targetPitch;
        }
        else
        {
            currentPitch = targetPitch;
        }

        if (info.retrigger || ! wasActive)
        {
            randomValue = rng.bipolar();
            pressure = note.pressure.asUnsignedFloat();
            slide    = note.timbre.asUnsignedFloat();

            env1.noteOn(); env2.noteOn(); env3.noteOn();
            lfo1Delay.restart(); lfo2Delay.restart();
            if (p.b (P::Lfo1KeyTrig)) lfo1.setPhase (0.0);
            if (p.b (P::Lfo2KeyTrig)) lfo2.setPhase (0.0);
        }

        if (! wasActive)
        {
            // Free-running analog oscillators: random start phase
            vco1.reset (rng.unipolar());
            vco2.reset (rng.unipolar());
            sub.reset (0.0);
            ladder.reset(); svf.reset(); hpf.reset(); pink.reset();
            vco2Prev = 0.0f;
            firstControl = true;
        }

        active  = true;
        keyDown = true;
    }

    void Voice::release (uint64_t releaseOrderStamp)
    {
        if (! active || ! keyDown) return;
        keyDown = false;
        releaseOrder = releaseOrderStamp;
        env1.noteOff(); env2.noteOff(); env3.noteOff();
    }

    void Voice::quickRelease()
    {
        if (! active) return;
        keyDown = false;
        env1.quickRelease (0.008); env2.quickRelease (0.008); env3.quickRelease (0.008);
    }

    void Voice::kill()
    {
        active = keyDown = false;
        env1.reset(); env2.reset(); env3.reset();
    }

    float Voice::modSource (ModSrc s, const VoiceContext& ctx) const noexcept
    {
        switch (s)
        {
            case ModSrc::Pressure:   return pressure;
            case ModSrc::Slide:      return slide;
            case ModSrc::MpePitch:   return clamp ((float) note.totalPitchbendInSemitones / std::max (1.0f, ctx.bendRangeForNorm), -1.0f, 1.0f);
            case ModSrc::Velocity:   return velocity;
            case ModSrc::ModWheel:   return ctx.modWheel;
            case ModSrc::Aftertouch: return ctx.aftertouch;
            case ModSrc::Lfo1:       return lfo1Value;
            case ModSrc::Lfo2:       return lfo2Value;
            case ModSrc::Env1:       return (float) env1.getValue();
            case ModSrc::Env2:       return (float) env2.getValue();
            case ModSrc::Env3:       return (float) env3.getValue();
            case ModSrc::KeyTrack:   return clamp ((float) (targetPitch - 60.0) / 60.0f, -1.0f, 1.0f);
            case ModSrc::Random:     return randomValue;
            case ModSrc::Off:
            case ModSrc::Count:      break;
        }
        return 0.0f;
    }

    void Voice::computeControl (int numOs, const VoiceContext& ctx, FxModAccum& fx)
    {
        const auto& p = *ctx.params;
        const double dt = numOs / osRate;

        // ---- MPE expression smoothing (~5 ms) -----------------------------------
        const float ea = (float) (1.0 - std::exp (-dt / 0.005));
        pressure += ea * (note.pressure.asUnsignedFloat() - pressure);
        slide    += ea * (note.timbre.asUnsignedFloat()   - slide);

        // ---- Envelopes (key follow shortens times for higher notes) --------------
        const double variation = p[P::VoiceVariation];
        const double envVar = 1.0 + (varEnv - 1.0) * variation;
        const double kf = std::exp2 (-(targetPitch - 60.0) / 24.0);
        const double kf1 = (p.b (P::Env1KeyFollow) ? kf : 1.0) * envVar;
        const double kf2 = (p.b (P::Env2KeyFollow) ? kf : 1.0) * envVar;

        if (! env2.isReleasing() || keyDown)
        {
            env1.setParameters (p[P::Env1Attack] * kf1, p[P::Env1Decay] * kf1, p[P::Env1Sustain], p[P::Env1Release] * kf1);
            env2.setParameters (p[P::Env2Attack] * kf2, p[P::Env2Decay] * kf2, p[P::Env2Sustain], p[P::Env2Release] * kf2);
            env3.setParameters (p[P::Env3Attack] * envVar, p[P::Env3Decay] * envVar, p[P::Env3Sustain], p[P::Env3Release] * envVar);
        }
        env1.advance (numOs);
        env3.advance (numOs);

        // ---- Mod matrix (uses LFO values from the previous chunk) -------------------
        float dst[(int) ModDst::Count] = {};
        for (int s = 0; s < NumModSlots; ++s)
        {
            const auto src = (ModSrc) p.i (modSlotParam (s, 0));
            const auto d   = (ModDst) p.i (modSlotParam (s, 1));
            const float amt = p[modSlotParam (s, 2)];
            if (src == ModSrc::Off || d == ModDst::Off || amt == 0.0f) continue;

            float v = modSource (src, ctx);
            const int mode = p.i (modSlotParam (s, 3));
            const bool bip = isNativeBipolar (src);
            if (mode == 1 && bip)  v = 0.5f * (v + 1.0f);     // force unipolar
            if (mode == 2 && ! bip) v = 2.0f * v - 1.0f;       // force bipolar
            dst[(int) d] += amt * v;
        }
        auto D = [&dst] (ModDst d) { return dst[(int) d]; };

        // ---- LFOs ---------------------------------------------------------------
        const auto shape1 = (Lfo::Shape) p.i (P::Lfo1Wave);
        const auto shape2 = (Lfo::Shape) p.i (P::Lfo2Wave);
        const float raw1 = p.b (P::Lfo1KeyTrig) ? lfo1.advance (ctx.lfo1Hz * std::exp2 (3.0 * D (ModDst::Lfo1Rate)), dt, shape1)
                                                : ctx.lfo1Global;
        const float raw2 = p.b (P::Lfo2KeyTrig) ? lfo2.advance (ctx.lfo2Hz * std::exp2 (3.0 * D (ModDst::Lfo2Rate)), dt, shape2)
                                                : ctx.lfo2Global;
        lfo1Value = raw1 * lfo1Delay.gain (p[P::Lfo1Delay], dt);
        lfo2Value = raw2 * lfo2Delay.gain (p[P::Lfo2Delay], dt);

        // ---- Portamento (polyphonic, RC-style) -------------------------------------
        const double portaTime = p[P::PortaTime];
        if (! glide || portaTime <= 0.0005)
            currentPitch = targetPitch;
        else
            currentPitch = targetPitch + (currentPitch - targetPitch) * std::exp (-dt / (portaTime * 0.25));
        lastPitch = currentPitch;

        // ---- Vintage drift (slow random walk per oscillator) ------------------------
        driftTimer -= dt;
        if (driftTimer <= 0.0)
        {
            driftTarget1 = rng.bipolar();
            driftTarget2 = rng.bipolar();
            driftTimer = 0.3 + 0.9 * rng.unipolar();
        }
        const float da = (float) (1.0 - std::exp (-dt / 0.7));
        drift1 += da * (driftTarget1 - drift1);
        drift2 += da * (driftTarget2 - drift2);
        const double driftCents = p[P::Drift] * 7.0;

        // ---- Pitch --------------------------------------------------------------
        const double bend = note.totalPitchbendInSemitones;
        const int bendTarget = p.i (P::BendTarget);           // 0 VCO-1, 1 VCO-2, 2 Both
        const double env1Signed = p.i (P::Env1Polarity) == 1 ? -env1.getValue() : env1.getValue();

        const double vcoLfoDepth = p[P::VcoModLfo] * p[P::VcoModLfo] * 12.0
                                 + ctx.modWheel * p[P::WheelVco] * p[P::WheelVco] * 3.0
                                 + std::max (0.0f, D (ModDst::VibratoDepth)) * 1.5;
        const double vcoMod = lfo1Value * vcoLfoDepth + env1Signed * p[P::VcoModEnv] * p[P::VcoModEnv] * 48.0;
        const int modDest = p.i (P::VcoModDest);               // 0 VCO-1, 1 Both, 2 VCO-2

        const double common = currentPitch
                            + p[P::MasterTune] * 0.01
                            + (detuneCents + varDetune * variation) * 0.01
                            + 24.0 * D (ModDst::Pitch);

        const double pitch1 = common + rangeSemis[clamp (p.i (P::Vco1Range), 0, 3)]
                            + (bendTarget != 1 ? bend : 0.0)
                            + (modDest != 2 ? vcoMod : 0.0)
                            + drift1 * driftCents * 0.01
                            + 24.0 * D (ModDst::Vco1Pitch);

        const bool lowFreq = p.b (P::Vco2LowFreq);
        const double vco2Offset = p.i (P::Vco2Range) + p[P::Vco2Fine] * 0.01
                                + (modDest != 0 ? vcoMod : 0.0) + 24.0 * D (ModDst::Vco2Pitch);
        double hz2;
        if (lowFreq)
            hz2 = 0.6 * std::exp2 (vco2Offset / 12.0);          // not keyboard-tracked
        else
            hz2 = midiToHz (common + vco2Offset + (bendTarget != 0 ? bend : 0.0) + drift2 * driftCents * 0.01);

        lastVco2Hz = hz2;
        const double hz1 = midiToHz (pitch1);
        lastVco1Hz = hz1;
        const double maxInc = 0.45;
        const double inc1 = clamp (hz1 / osRate, 1.0e-7, maxInc);
        const double inc2 = clamp (hz2 / osRate, 1.0e-7, maxInc);

        // ---- Pulse width (PWM source: LFO / Manual / ENV-1) -------------------------
        double pwModSrc = 1.0;
        switch (p.i (P::PwmSource))
        {
            case 0: pwModSrc = 0.5 + 0.5 * lfo1Value; break;
            case 2: pwModSrc = env1Signed < 0 ? 1.0 + env1Signed : env1Signed; break;
            default: break;
        }
        const double pw = clamp (0.5 - 0.45 * p[P::PwmAmount] * pwModSrc + varPw * variation - 0.45 * D (ModDst::PulseWidth), 0.03, 0.97);

        // ---- Source mix (equal at 12 o'clock) + extensions ----------------------------
        const double m = clamp ((double) p[P::SourceMix] + D (ModDst::SourceMix), 0.0, 1.0);
        const double g1 = std::min (1.0, 2.0 * (1.0 - m));
        const double g2 = lowFreq ? 0.0 : std::min (1.0, 2.0 * m);
        const double subLvl   = clamp ((double) p[P::SubLevel] + D (ModDst::SubLevel), 0.0, 1.0);
        const double noiseLvl = clamp ((double) p[P::NoiseLevel] + D (ModDst::NoiseLevel), 0.0, 1.0);
        const double xmod = clamp ((double) p[P::Vco1CrossMod] + D (ModDst::CrossMod), 0.0, 1.0);

        // ---- HPF (6 dB/oct) ----------------------------------------------------------
        const double hpHz = clamp (12.0 * std::exp2 ((p[P::HpfCutoff] + D (ModDst::HpfCutoff)) * 8.0), 5.0, osRate * 0.45);
        const double hpg = std::tan (pi * hpHz / osRate);
        const double hpG = hpg / (1.0 + hpg);

        // ---- VCF ---------------------------------------------------------------------
        const double envSel = p.i (P::VcfEnvSelect) == 0 ? env1Signed : env2.getValue();
        const double bendNorm = clamp (bend / std::max (1.0f, ctx.bendRangeForNorm), -1.0, 1.0);
        double cutOct = std::log2 (20.0) + p[P::VcfCutoff] * std::log2 (1000.0)
                      + p[P::VcfKeyFollow] * ((currentPitch + bend) - 60.0) / 12.0
                      + (p[P::VcfEnvMod] + D (ModDst::VcfEnvAmount)) * 10.0 * envSel
                      + lfo1Value * (p[P::VcfLfoMod] * 4.0 + ctx.modWheel * p[P::WheelVcf] * 3.0)
                      + p[P::VelToVcf] * (velocity - 0.6) * 4.0
                      + bendNorm * p[P::BendVcf] * 3.0
                      + 5.0 * D (ModDst::Cutoff)
                      + varCutoff * variation + drift1 * p[P::Drift] * 0.04;
        const double cutHz = clamp (std::exp2 (cutOct), 10.0, std::min (osRate * 0.45, 24000.0));
        lastCutoffHz = cutHz;
        const double cutG = std::tan (pi * cutHz / osRate);
        const double res  = clamp ((double) p[P::VcfResonance] + D (ModDst::Resonance), 0.0, 1.0);
        slope = p.i (P::VcfSlope);
        const double resK = slope == 0 ? 4.3 * res : res;
        const double drive = 1.0 + 3.0 * clamp ((double) p[P::VcfDrive] + D (ModDst::VcfDrive), 0.0, 1.0);

        // ---- VCA (ENV-2 x level, LFO tremolo 0..3, velocity) -------------------------
        const float velGain = 1.0f - p[P::VelToAmp] * (1.0f - velocity);
        const float trem = 1.0f - vcaLfoDepth[clamp (p.i (P::VcaLfoMod), 0, 3)] * (0.5f - 0.5f * lfo1Value);
        const float ampMod = std::max (0.0f, 1.0f + D (ModDst::Amp));
        const float amp = p[P::VcaLevel] * velGain * gain * trem * ampMod * 0.85f;
        const float panPos = clamp (pan + D (ModDst::Pan), -1.0f, 1.0f);
        const float angle = (panPos + 1.0f) * 0.25f * (float) pi;
        const float ampL = amp * std::cos (angle) * 1.41421356f;
        const float ampR = amp * std::sin (angle) * 1.41421356f;

        // ---- Static selections ---------------------------------------------------------
        wave1 = vco1Wave (p.i (P::Vco1Wave));
        wave2 = vco2Wave (p.i (P::Vco2Wave));
        syncOn = p.b (P::Vco2Sync) && ! lowFreq;
        pinkNoise = p.i (P::NoiseColor) == 1;

        // ---- Global (FX) destinations, weighted by loudness ----------------------------
        const float w = (float) env2.getValue() * gain;
        fx.drive  += D (ModDst::FxDrive) * w;
        fx.chorus += D (ModDst::FxChorusMix) * w;
        fx.delay  += D (ModDst::FxDelayMix) * w;
        fx.reverb += D (ModDst::FxReverbMix) * w;
        fx.weight += w;

        // ---- Ramps ---------------------------------------------------------------
        const double xmodDepth = xmod * xmod * 5.0;   // octaves per unit VCO-2 output
        if (firstControl)
        {
            rInc1.snap (inc1); rInc2.snap (inc2); rPw.snap (pw); rG1.snap (g1); rG2.snap (g2);
            rSub.snap (subLvl); rNoise.snap (noiseLvl); rCutG.snap (cutG); rRes.snap (resK); rHpG.snap (hpG);
            rAmpL.snap (ampL); rAmpR.snap (ampR); rDrive.snap (drive); rXmod.snap (xmodDepth);
            firstControl = false;
        }
        else
        {
            rInc1.set (inc1, numOs); rInc2.set (inc2, numOs); rPw.set (pw, numOs); rG1.set (g1, numOs); rG2.set (g2, numOs);
            rSub.set (subLvl, numOs); rNoise.set (noiseLvl, numOs); rCutG.set (cutG, numOs); rRes.set (resK, numOs);
            rHpG.set (hpG, numOs); rAmpL.set (ampL, numOs); rAmpR.set (ampR, numOs); rDrive.set (drive, numOs);
            rXmod.set (xmodDepth, numOs);
        }
    }

    void Voice::render (float* left, float* right, int numOs, const VoiceContext& ctx, FxModAccum& fx)
    {
        if (! active)
            return;

        computeControl (numOs, ctx, fx);

        for (int i = 0; i < numOs; ++i)
        {
            const double xm = rXmod.next();
            double inc1 = rInc1.next();
            if (xm > 0.0)
                inc1 = clamp (inc1 * std::exp2 (xm * vco2Prev), 1.0e-7, 0.45);
            const double inc2 = rInc2.next();
            const double pw   = rPw.next();

            bool w1, w2, ws; double f1, f2, fs;
            const float o1 = vco1.tick (inc1, wave1, pw, -1.0, w1, f1);
            const float o2 = vco2.tick (inc2, wave2, pw, (syncOn && w1) ? f1 : -1.0, w2, f2);
            const float so = sub.tick (inc1 * 0.5, Wave::Square, 0.5, -1.0, ws, fs);
            vco2Prev = o2;

            float nz = rng.bipolar();
            if (pinkNoise) nz = pink.process (nz) * 2.0f;

            const double mix = o1 * rG1.next() + o2 * rG2.next() + so * rSub.next() + nz * rNoise.next();
            const double hp  = hpf.process (mix * 0.35, rHpG.next());

            const double g = rCutG.next();
            const double k = rRes.next();
            const double drv = rDrive.next();
            double y;
            switch (slope)
            {
                case 0:  y = ladder.process (hp, g, k, drv); break;
                case 1:  y = svf.process (hp, g, k, drv, false); break;
                default: y = svf.process (hp, g, k, drv, true); break;
            }

            const float out = (float) (y * env2.next());
            left[i]  += out * (float) rAmpL.next();
            right[i] += out * (float) rAmpR.next();
        }

        if (! env2.isActive())
            active = keyDown = false;
    }
}
