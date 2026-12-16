#include "SynthEngine.h"

namespace zemlja
{
    using namespace dsp;

    namespace
    {
        enum AssignMode { Solo = 0, Unison = 1, Poly1 = 2, Poly2 = 3 };
        enum ArpMode { ArpUp = 0, ArpDown = 1, ArpUpDown = 2, ArpRandom = 3, ArpPlayed = 4 };
        constexpr int SoloGroupId = -1000;
        constexpr int ArpGroupBase = 100000;
    }

    SynthEngine::SynthEngine()
    {
        ctx.params = &params;
        instrument.addListener (this);
        for (auto& c : learnedChord) c.store (-25);
        applyMpeConfiguration();
    }

    SynthEngine::~SynthEngine()
    {
        instrument.removeListener (this);
    }

    void SynthEngine::prepare (double sr, int maxBlockSize)
    {
        sampleRate = sr;
        maxBlock = std::max (16, maxBlockSize);
        osFactor = 1 << juce::jlimit (0, 2, params.i (P::Oversampling));

        osBuffer.setSize (2, maxBlock * 4, false, true, true);
        decimator.prepare (maxBlock);
        effects.prepare (sr, maxBlock);

        for (int i = 0; i < config::MaxVoices; ++i)
            voices[(size_t) i].prepare (sr * osFactor, i);

        globalLfo1.seed (0x1234u);
        globalLfo2.seed (0x5678u);

        dcL.setup (sr); dcR.setup (sr);
        masterGain.reset (sr, 0.02);
        masterGain.setCurrentAndTargetValue (dsp::dbToGain (params[P::MasterVolume]));

        ctx.osRate = sr * osFactor;
        ctx.baseRate = sr;
        mpeDirty = true;
        reset();
    }

    void SynthEngine::reset()
    {
        instrument.releaseAllNotes();
        for (auto& k : keys) k = Key();
        for (auto& v : voices) v.kill();
        arpRunning = false;
        soloKey = -1;
        decimator.reset();
        effects.reset();
    }

    void SynthEngine::setParameters (const ParamSnapshot& p) noexcept
    {
        prevParams = params;
        params = p;

        if (p.b (P::MpeEnabled) != prevParams.b (P::MpeEnabled)
            || p.i (P::MpeNoteBend) != prevParams.i (P::MpeNoteBend)
            || p.i (P::MpeMasterBend) != prevParams.i (P::MpeMasterBend)
            || p.i (P::MpeZone) != prevParams.i (P::MpeZone)
            || p.i (P::MpeChannels) != prevParams.i (P::MpeChannels)
            || p.i (P::BendRange) != prevParams.i (P::BendRange))
            mpeDirty = true;
    }

    // =========================================================================
    //  MPE configuration
    // =========================================================================
    void SynthEngine::applyMpeConfiguration()
    {
        if (params.b (P::MpeEnabled))
        {
            juce::MPEZoneLayout layout;
            const int ch = juce::jlimit (1, 15, params.i (P::MpeChannels));
            if (params.i (P::MpeZone) == 0)
                layout.setLowerZone (ch, params.i (P::MpeNoteBend), params.i (P::MpeMasterBend));
            else
                layout.setUpperZone (ch, params.i (P::MpeNoteBend), params.i (P::MpeMasterBend));
            instrument.setZoneLayout (layout);
            ctx.bendRangeForNorm = (float) params.i (P::MpeNoteBend);
        }
        else
        {
            instrument.enableLegacyMode (params.i (P::BendRange), juce::Range<int> (1, 17));
            ctx.bendRangeForNorm = (float) std::max (1, params.i (P::BendRange));
        }
        mpeDirty = false;
    }

    bool SynthEngine::fetchLearnedChord (std::array<int, 5>& out) noexcept
    {
        if (! chordLearnReady.exchange (false))
            return false;
        for (size_t i = 0; i < 5; ++i) out[i] = learnedChord[i].load();
        return true;
    }

    // =========================================================================
    //  MPEInstrument listener -> key table
    // =========================================================================
    void SynthEngine::noteAdded (juce::MPENote n)
    {
        int slot = -1;
        for (int i = 0; i < MaxKeys; ++i)
            if (! keys[(size_t) i].active) { slot = i; break; }

        if (slot < 0)   // table full: drop the oldest key
        {
            uint64_t oldest = UINT64_MAX;
            for (int i = 0; i < MaxKeys; ++i)
                if (keys[(size_t) i].order < oldest) { oldest = keys[(size_t) i].order; slot = i; }
            keys[(size_t) slot].active = false;
            keyOff (slot);
        }

        auto& k = keys[(size_t) slot];
        k.active = true; k.down = true; k.latched = false;
        k.note = n;
        k.order = orderCounter++;
        keyOn (slot);
    }

    void SynthEngine::noteReleased (juce::MPENote n)
    {
        for (int i = 0; i < MaxKeys; ++i)
        {
            auto& k = keys[(size_t) i];
            if (k.active && k.down && k.note.noteID == n.noteID)
            {
                k.note = n;
                k.down = false;
                if (params.b (P::Hold))
                {
                    k.latched = true;           // HOLD: keep sounding
                }
                else
                {
                    k.active = false;
                    keyOff (i);
                }
                return;
            }
        }
    }

    void SynthEngine::updateVoicesExpression (const juce::MPENote& n)
    {
        for (auto& k : keys)
            if (k.active && k.note.noteID == n.noteID)
                k.note = n;

        for (auto& v : voices)
            if (v.isActive() && v.getNoteID() == n.noteID)
                v.updateNote (n);
    }

    void SynthEngine::notePressureChanged (juce::MPENote n)  { updateVoicesExpression (n); }
    void SynthEngine::notePitchbendChanged (juce::MPENote n) { updateVoicesExpression (n); }
    void SynthEngine::noteTimbreChanged (juce::MPENote n)    { updateVoicesExpression (n); }

    // =========================================================================
    //  Assigner
    // =========================================================================
    int SynthEngine::chordIntervals (std::array<double, 6>& out) const noexcept
    {
        int count = 0;
        out[(size_t) count++] = 0.0;
        if (params.b (P::ChordOn))
        {
            for (int i = 0; i < 5; ++i)
            {
                const int v = params.i ((P) ((int) P::Chord1 + i));
                if (v > -25 && v != 0) out[(size_t) count++] = v;
            }
        }
        return count;
    }

    float SynthEngine::voicePan (int voiceIndex) const noexcept
    {
        // Alternating left/right, widening outward (stereo voice spreading)
        static constexpr float table[] = { -0.25f, 0.25f, -0.55f, 0.55f, -0.85f, 0.85f, -0.4f, 0.4f,
                                           -0.7f, 0.7f, -0.1f, 0.1f, -1.0f, 1.0f, -0.6f, 0.6f };
        return table[voiceIndex & 15] * params[P::StereoSpread];
    }

    int SynthEngine::allocateVoice (int limit)
    {
        limit = juce::jlimit (1, config::MaxVoices, limit);
        int best = -1;

        // 1) free voice, least recently started (rotating assignment)
        uint64_t bestOrder = UINT64_MAX;
        for (int i = 0; i < limit; ++i)
            if (! voices[(size_t) i].isActive() && voices[(size_t) i].getOrder() < bestOrder)
            { bestOrder = voices[(size_t) i].getOrder(); best = i; }
        if (best >= 0) return best;

        // 2) a voice already in its release phase (oldest release first)
        uint64_t bestRel = UINT64_MAX;
        for (int i = 0; i < limit; ++i)
            if (voices[(size_t) i].isReleasing() && voices[(size_t) i].getReleaseOrder() < bestRel)
            { bestRel = voices[(size_t) i].getReleaseOrder(); best = i; }
        if (best >= 0) return best;

        // 3) steal the oldest note played (first-note priority logic)
        bestOrder = UINT64_MAX;
        for (int i = 0; i < limit; ++i)
            if (voices[(size_t) i].getOrder() < bestOrder) { bestOrder = voices[(size_t) i].getOrder(); best = i; }
        return std::max (0, best);
    }

    void SynthEngine::triggerGroup (const juce::MPENote& note, double offset, int groupId, bool allowGlide)
    {
        std::array<double, 6> intervals {};
        const int numIntervals = chordIntervals (intervals);
        const bool unison = params.i (P::AssignMode) == Unison;
        const int stack = unison ? juce::jlimit (2, 8, params.i (P::UnisonVoices)) : 1;
        const int limit = params.i (P::Polyphony);
        const float gain = 1.0f / std::sqrt ((float) stack);

        for (int c = 0; c < numIntervals; ++c)
        {
            for (int u = 0; u < stack; ++u)
            {
                const int vi = allocateVoice (limit);
                const float spreadPos = stack > 1 ? (2.0f * (float) u / (float) (stack - 1) - 1.0f) : 0.0f;

                VoiceStartInfo info;
                info.note        = note;
                info.pitchOffset = offset + intervals[(size_t) c];
                info.detuneCents = spreadPos * params[P::UnisonDetune];
                info.pan         = stack > 1 ? spreadPos * params[P::StereoSpread] : voicePan (vi);
                info.gain        = gain;
                info.retrigger   = true;
                info.glide       = allowGlide;
                info.glideFrom   = lastPlayedPitch >= 0.0 ? lastPlayedPitch + intervals[(size_t) c] : -1.0;
                info.monoGlide   = params.i (P::AssignMode) == Solo;
                info.groupId     = groupId;
                voices[(size_t) vi].start (info, ctx, orderCounter++);
            }
        }
        lastPlayedPitch = note.initialNote + offset;
    }

    void SynthEngine::releaseGroup (int groupId)
    {
        for (auto& v : voices)
            if (v.isActive() && v.isKeyDown() && v.getGroupId() == groupId)
                v.release (releaseCounter++);
    }

    void SynthEngine::releaseAllVoices()
    {
        for (auto& v : voices)
            if (v.isActive() && v.isKeyDown())
                v.release (releaseCounter++);
        soloKey = -1;
    }

    int SynthEngine::soloLowestKey() const noexcept
    {
        int best = -1, bestNote = 1000;
        for (int i = 0; i < MaxKeys; ++i)
            if (keys[(size_t) i].active && keys[(size_t) i].note.initialNote < bestNote)
            { bestNote = keys[(size_t) i].note.initialNote; best = i; }
        return best;
    }

    void SynthEngine::soloUpdate (bool)
    {
        const int k = soloLowestKey();       // SOLO uses low-note priority
        if (k < 0)
        {
            if (soloKey >= 0) releaseGroup (SoloGroupId);
            soloKey = -1;
            return;
        }
        if (k == soloKey) return;

        // Voices currently owned by the solo line
        std::array<int, config::MaxVoices> owned {};
        int numOwned = 0;
        for (int i = 0; i < config::MaxVoices; ++i)
            if (voices[(size_t) i].isActive() && voices[(size_t) i].isKeyDown() && voices[(size_t) i].getGroupId() == SoloGroupId)
                owned[(size_t) numOwned++] = i;

        std::array<double, 6> intervals {};
        const int numIntervals = chordIntervals (intervals);
        const bool wasPlaying = soloKey >= 0 && numOwned > 0;
        const int porta = params.i (P::PortaMode);
        const bool glide = porta == 1 || (porta == 2 && wasPlaying);
        const bool retrigger = ! (wasPlaying && params.b (P::Legato));
        const auto& note = keys[(size_t) k].note;
        soloKey = k;

        if (wasPlaying && numOwned == numIntervals)
        {
            for (int c = 0; c < numIntervals; ++c)
            {
                VoiceStartInfo info;
                info.note = note;
                info.pitchOffset = intervals[(size_t) c];
                info.pan = voicePan (owned[(size_t) c]) * 0.5f;
                info.retrigger = retrigger;
                info.glide = glide;
                info.glideFrom = -1.0;
                info.monoGlide = false;      // same voice: glides from its own pitch
                info.groupId = SoloGroupId;
                voices[(size_t) owned[(size_t) c]].start (info, ctx, orderCounter++);
            }
            lastPlayedPitch = note.initialNote;
            return;
        }

        if (wasPlaying) releaseGroup (SoloGroupId);
        triggerGroup (note, 0.0, SoloGroupId, glide);
    }

    void SynthEngine::keyOn (int keyIndex)
    {
        const auto& key = keys[(size_t) keyIndex];

        if (params.b (P::ArpOn))
        {
            if (! arpRunning)
            {
                arpRunning = true;
                arpSamplesToStep = 0.0;       // first step immediately
                arpPosition = 0;
                arpDirection = 1;
            }
            return;
        }

        const int mode = params.i (P::AssignMode);
        if (mode == Solo)
        {
            soloUpdate (true);
            return;
        }

        if (mode == Poly2)   // previous notes release instantly
            for (auto& v : voices)
                if (v.isReleasing()) v.quickRelease();

        int keysDown = 0;
        for (auto& k : keys) if (k.active) ++keysDown;
        const int porta = params.i (P::PortaMode);
        const bool glide = porta == 1 || (porta == 2 && keysDown > 1);

        triggerGroup (key.note, 0.0, key.note.noteID, glide);
    }

    void SynthEngine::keyOff (int keyIndex)
    {
        const auto& key = keys[(size_t) keyIndex];

        if (params.b (P::ArpOn))
        {
            bool any = false;
            for (auto& k : keys) any = any || k.active;
            if (! any)
            {
                arpRunning = false;
                releaseGroup (arpCurrentGroup);
                arpNoteOffOut();
            }
            return;
        }

        if (params.i (P::AssignMode) == Solo)
        {
            soloUpdate (false);
            return;
        }

        releaseGroup (key.note.noteID);
    }

    // =========================================================================
    //  Arpeggio
    // =========================================================================
    double SynthEngine::arpStepSamples() const noexcept
    {
        if (params.b (P::ArpSync))
        {
            static constexpr double beats[] = { 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
            const double b = beats[juce::jlimit (0, 4, params.i (P::ArpDivision))];
            return b * 60.0 / std::max (20.0, hostInfo.bpm) * sampleRate;
        }
        return sampleRate / std::max (0.5f, params[P::ArpRate]);
    }

    void SynthEngine::arpBuildSequence()
    {
        // Gather held (or latched) keys
        std::array<int, MaxKeys> idx {};
        int n = 0;
        for (int i = 0; i < MaxKeys; ++i)
            if (keys[(size_t) i].active) idx[(size_t) n++] = i;

        const int mode = params.i (P::ArpMode);
        auto lessNote  = [this] (int a, int b) { return keys[(size_t) a].note.initialNote < keys[(size_t) b].note.initialNote; };
        auto lessOrder = [this] (int a, int b) { return keys[(size_t) a].order < keys[(size_t) b].order; };
        if (mode == ArpPlayed) std::sort (idx.begin(), idx.begin() + n, lessOrder);
        else                   std::sort (idx.begin(), idx.begin() + n, lessNote);

        const int range = juce::jlimit (1, 4, params.i (P::ArpRange));
        std::array<int, 64> tmpNote {}; std::array<uint16_t, 64> tmpId {}; std::array<double, 64> tmpOff {};
        int len = 0;
        for (int o = 0; o < range && len < 64; ++o)
            for (int i = 0; i < n && len < 64; ++i)
            {
                tmpNote[(size_t) len] = keys[(size_t) idx[(size_t) i]].note.initialNote + 12 * o;
                tmpId[(size_t) len]   = keys[(size_t) idx[(size_t) i]].note.noteID;
                tmpOff[(size_t) len]  = 12.0 * o;
                ++len;
            }

        arpSeqLen = 0;
        auto push = [this] (int note, uint16_t id, double off)
        {
            if (arpSeqLen < 64) { arpSeqNote[(size_t) arpSeqLen] = note; arpSeqKeyId[(size_t) arpSeqLen] = id; arpSeqOffset[(size_t) arpSeqLen] = off; ++arpSeqLen; }
        };

        if (mode == ArpDown)
            for (int i = len - 1; i >= 0; --i) push (tmpNote[(size_t) i], tmpId[(size_t) i], tmpOff[(size_t) i]);
        else
        {
            for (int i = 0; i < len; ++i) push (tmpNote[(size_t) i], tmpId[(size_t) i], tmpOff[(size_t) i]);
            if (mode == ArpUpDown)
                for (int i = len - 2; i >= 1; --i) push (tmpNote[(size_t) i], tmpId[(size_t) i], tmpOff[(size_t) i]);
        }
    }

    void SynthEngine::arpNoteOffOut()
    {
        if (arpOut != nullptr && arpOutNote >= 0)
            arpOut->addEvent (juce::MidiMessage::noteOff (1, arpOutNote), samplePos);
        arpOutNote = -1;
    }

    void SynthEngine::arpStep()
    {
        arpBuildSequence();
        releaseGroup (arpCurrentGroup);
        arpNoteOffOut();

        if (arpSeqLen == 0)
        {
            arpRunning = false;
            return;
        }

        int i;
        if (params.i (P::ArpMode) == ArpRandom) i = (int) (arpRng.next() % (uint32_t) arpSeqLen);
        else                                    i = arpPosition % arpSeqLen;
        ++arpPosition;

        // Find the source key for per-note expression
        juce::MPENote note;
        bool found = false;
        for (auto& k : keys)
            if (k.active && k.note.noteID == arpSeqKeyId[(size_t) i]) { note = k.note; found = true; break; }
        if (! found) return;

        if (params.i (P::AssignMode) == Poly2)
            for (auto& v : voices) if (v.isReleasing()) v.quickRelease();

        arpCurrentGroup = ArpGroupBase + (arpGroupCounter++ & 0xFFFF);
        triggerGroup (note, arpSeqOffset[(size_t) i], arpCurrentGroup, params.i (P::PortaMode) == 1);
        arpGateRemaining = arpStepSamples() * params[P::ArpGate];

        if (arpOut != nullptr)
        {
            arpOutNote = juce::jlimit (0, 127, (int) std::lround (note.initialNote + arpSeqOffset[(size_t) i]));
            arpOut->addEvent (juce::MidiMessage::noteOn (1, arpOutNote, (juce::uint8) juce::jmax (1, (int) note.noteOnVelocity.as7BitInt())), samplePos);
        }
    }

    // =========================================================================
    //  MIDI
    // =========================================================================
    void SynthEngine::handleMidi (const juce::MidiMessage& m)
    {
        const bool mpe = params.b (P::MpeEnabled);
        const int masterChannel = params.i (P::MpeZone) == 0 ? 1 : 16;

        if (m.isController())
        {
            const int cc = m.getControllerNumber();
            if (cc == 1)
                modWheel = m.getControllerValue() / 127.0f;
            else if (cc == 120)      // all sound off
            {
                instrument.releaseAllNotes();
                for (auto& k : keys) k = Key();
                for (auto& v : voices) v.quickRelease();
                arpRunning = false;
                soloKey = -1;
                return;
            }
            else if (cc == 123)      // all notes off
            {
                instrument.releaseAllNotes();
                return;
            }
        }
        else if (m.isChannelPressure())
        {
            if (! mpe || m.getChannel() == masterChannel)
                aftertouch = m.getChannelPressureValue() / 127.0f;
        }

        instrument.processNextMidiEvent (m);
    }

    // =========================================================================
    //  Rendering
    // =========================================================================
    void SynthEngine::renderChunk (int startBase, int numBase)
    {
        const double dt = numBase / sampleRate;
        ctx.params = &params;
        ctx.lfo1Global = globalLfo1.advance (ctx.lfo1Hz, dt, (dsp::Lfo::Shape) params.i (P::Lfo1Wave));
        ctx.lfo2Global = globalLfo2.advance (ctx.lfo2Hz, dt, (dsp::Lfo::Shape) params.i (P::Lfo2Wave));
        ctx.modWheel = std::max (modWheel, padMod);
        ctx.aftertouch = aftertouch;

        float* L = osBuffer.getWritePointer (0) + startBase * osFactor;
        float* R = osBuffer.getWritePointer (1) + startBase * osFactor;
        const int numOs = numBase * osFactor;

        for (auto& v : voices)
            if (v.isActive())
                v.render (L, R, numOs, ctx, fxAccum);
    }

    void SynthEngine::process (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, const HostInfo& host,
                               juce::MidiBuffer* midiOut)
    {
        const int numSamples = buffer.getNumSamples();
        hostInfo = host;
        arpOut = midiOut;
        samplePos = 0;

        // ---- LFO rates: free or locked to the tempo; phase follows the song position --
        auto lfoRate = [&] (P rate, P sync, P div, dsp::Lfo& lfo)
        {
            if (! params.b (sync)) return (double) params[rate];
            const double beats = syncDivisionBeats[juce::jlimit (0, 15, params.i (div))];
            if (host.playing && host.hasPpq)
                lfo.setPhase (std::fmod (host.ppq / beats, 1.0));
            return std::max (20.0, host.bpm) / 60.0 / beats;
        };
        ctx.lfo1Hz = lfoRate (P::Lfo1Rate, P::Lfo1Sync, P::Lfo1Division, globalLfo1);
        ctx.lfo2Hz = lfoRate (P::Lfo2Rate, P::Lfo2Sync, P::Lfo2Division, globalLfo2);

        // ---- Parameter transitions ---------------------------------------------------
        if (mpeDirty) applyMpeConfiguration();

        if (params.i (P::AssignMode) != prevParams.i (P::AssignMode))
            releaseAllVoices();

        if (prevParams.b (P::Hold) && ! params.b (P::Hold))
            for (int i = 0; i < MaxKeys; ++i)
                if (keys[(size_t) i].active && keys[(size_t) i].latched)
                {
                    keys[(size_t) i].active = false;
                    keyOff (i);
                }

        if (params.b (P::ArpOn) != prevParams.b (P::ArpOn))
        {
            arpNoteOffOut();
            releaseAllVoices();
            arpRunning = false;
            if (params.b (P::ArpOn))
            {
                for (auto& k : keys) if (k.active) { arpRunning = true; arpSamplesToStep = 0.0; arpPosition = 0; break; }
            }
            else
            {
                for (int i = 0; i < MaxKeys; ++i) if (keys[(size_t) i].active) keyOn (i);
            }
        }
        prevParams = params;

        const int newOs = 1 << juce::jlimit (0, 2, params.i (P::Oversampling));
        if (newOs != osFactor)
        {
            osFactor = newOs;
            ctx.osRate = sampleRate * osFactor;
            for (auto& v : voices) v.setOversampledRate (ctx.osRate);
            decimator.reset();
        }

        // ---- Chord memory learn ------------------------------------------------------
        if (chordLearnRequested.exchange (false))
        {
            std::array<int, MaxKeys> notes {};
            int n = 0;
            for (auto& k : keys) if (k.active) notes[(size_t) n++] = k.note.initialNote;
            std::sort (notes.begin(), notes.begin() + n);
            for (int i = 0; i < 5; ++i)
                learnedChord[(size_t) i].store (i + 1 < n ? juce::jlimit (-24, 24, notes[(size_t) i + 1] - notes[0]) : -25);
            chordLearnReady.store (true);
        }

        // ---- Arp host sync ---------------------------------------------------------
        if (arpRunning && params.b (P::ArpSync) && host.playing && host.hasPpq && arpSamplesToStep > 0.0)
        {
            static constexpr double beats[] = { 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
            const double div = beats[juce::jlimit (0, 4, params.i (P::ArpDivision))];
            const double phase = host.ppq / div;
            const double frac = phase - std::floor (phase);
            arpSamplesToStep = (frac < 1.0e-6 ? 0.0 : (1.0 - frac)) * arpStepSamples();
        }

        masterGain.setTargetValue (dsp::dbToGain (params[P::MasterVolume]));
        fxAccum = {};

        // ---- Render in pieces no larger than maxBlock --------------------------------
        auto midiIt = midi.begin();
        const auto midiEnd = midi.end();

        int blockStart = 0;
        while (blockStart < numSamples)
        {
            const int blockLen = std::min (maxBlock, numSamples - blockStart);
            osBuffer.clear (0, blockLen * osFactor);
            osBuffer.clear (1, blockLen * osFactor);

            int pos = 0;
            while (pos < blockLen)
            {
                samplePos = blockStart + pos;

                // MIDI events due at this position
                while (midiIt != midiEnd && (*midiIt).samplePosition <= blockStart + pos)
                {
                    handleMidi ((*midiIt).getMessage());
                    ++midiIt;
                }

                samplePos = blockStart + pos;

                // Arpeggio clock
                if (arpRunning)
                {
                    if (arpGateRemaining >= 0.0 && arpGateRemaining < 1.0)
                    {
                        releaseGroup (arpCurrentGroup);
                        arpNoteOffOut();
                        arpGateRemaining = -1.0;
                    }
                    if (arpSamplesToStep < 1.0)
                    {
                        arpStep();
                        arpSamplesToStep += arpStepSamples();
                        if (arpSamplesToStep < 1.0) arpSamplesToStep = arpStepSamples();
                    }
                }

                int next = std::min (blockLen, pos + ChunkSize);
                if (midiIt != midiEnd)
                    next = std::min (next, std::max (pos + 1, (*midiIt).samplePosition - blockStart));
                if (arpRunning)
                {
                    next = std::min (next, pos + std::max (1, (int) std::ceil (arpSamplesToStep)));
                    if (arpGateRemaining >= 0.0)
                        next = std::min (next, pos + std::max (1, (int) std::ceil (arpGateRemaining)));
                }

                const int n = next - pos;
                renderChunk (pos, n);

                if (arpRunning)
                {
                    arpSamplesToStep -= n;
                    if (arpGateRemaining >= 0.0) arpGateRemaining -= n;
                }
                pos = next;
            }

            // ---- Decimate to base rate ---------------------------------------------
            for (int ch = 0; ch < 2; ++ch)
                decimator.process (ch, osBuffer.getWritePointer (ch), blockLen, osFactor);

            // ---- Effects --------------------------------------------------------------
            FxModOffsets mods;
            const float wsum = std::max (1.0f, fxAccum.weight);
            mods.drive  = fxAccum.drive / wsum;
            mods.chorus = fxAccum.chorus / wsum;
            mods.delay  = fxAccum.delay / wsum;
            mods.reverb = fxAccum.reverb / wsum;
            fxAccum = {};

            float* L = osBuffer.getWritePointer (0);
            float* R = osBuffer.getWritePointer (1);
            for (int i = 0; i < blockLen; ++i) { L[i] = dcL.process (L[i]); R[i] = dcR.process (R[i]); }
            effects.process (L, R, blockLen, params, mods, HostTempo { host.bpm });

            // ---- Master + output ------------------------------------------------------
            float peak = 0.0f;
            for (int i = 0; i < blockLen; ++i)
            {
                const float g = masterGain.getNextValue();
                L[i] *= g; R[i] *= g;
                peak = std::max (peak, std::max (std::abs (L[i]), std::abs (R[i])));
            }
            outputPeak.store (peak, std::memory_order_relaxed);

            if (buffer.getNumChannels() >= 2)
            {
                buffer.copyFrom (0, blockStart, L, blockLen);
                buffer.copyFrom (1, blockStart, R, blockLen);
                for (int ch = 2; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, blockStart, blockLen);
            }
            else if (buffer.getNumChannels() == 1)
            {
                buffer.copyFrom (0, blockStart, L, blockLen, 0.5f);
                buffer.addFrom  (0, blockStart, R, blockLen, 0.5f);
            }

            blockStart += blockLen;
        }

        // Any MIDI left (positions beyond buffer) is processed so state stays consistent
        for (; midiIt != midiEnd; ++midiIt)
            handleMidi ((*midiIt).getMessage());
    }

    int SynthEngine::getNumActiveVoices() const noexcept
    {
        int c = 0;
        for (auto& v : voices) if (v.isActive()) ++c;
        return c;
    }
}
