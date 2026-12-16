#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Plugin/ParameterLayout.h"

using namespace zemlja;

ZemljaProcessor::ZemljaProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "ZemljaState", createParameterLayout()),
      presets (apvts)
{
    for (int i = 0; i < NumParams; ++i)
    {
        raw[(size_t) i] = apvts.getRawParameterValue (paramSpecs[i].id);
        paramPtrs[(size_t) i] = apvts.getParameter (paramSpecs[i].id);
        jassert (raw[(size_t) i] != nullptr && paramPtrs[(size_t) i] != nullptr);
    }
    for (auto& c : ccMap) c.store (-1);

    startTimerHz (30);
}

ZemljaProcessor::~ZemljaProcessor()
{
    stopTimer();
}

// =============================================================================
void ZemljaProcessor::fillSnapshot (ParamSnapshot& s) const noexcept
{
    for (size_t i = 0; i < (size_t) NumParams; ++i)
        s.v[i] = raw[i]->load (std::memory_order_relaxed);
}

void ZemljaProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    midiOutBuffer.ensureSize (4096);
    arpOutBuffer.ensureSize (1024);
    fillSnapshot (snapshot);
    engine.setParameters (snapshot);
    engine.prepare (sampleRate, samplesPerBlock);
}

void ZemljaProcessor::releaseResources()
{
    engine.reset();
}

bool ZemljaProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void ZemljaProcessor::handleMidiLearn (const juce::MidiBuffer& midi) noexcept
{
    const bool mpe = snapshot.b (P::MpeEnabled);
    const int masterChannel = snapshot.i (P::MpeZone) == 0 ? 1 : 16;

    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        if (! msg.isController()) continue;

        const int cc = msg.getControllerNumber();
        // In MPE mode only the master channel carries panel CCs (members carry expression)
        if (mpe && msg.getChannel() != masterChannel) continue;
        if (cc >= 120) continue;

        const int learning = learningParam.load();
        if (learning >= 0)
        {
            for (auto& c : ccMap) { int expected = learning; c.compare_exchange_strong (expected, -1); }
            ccMap[(size_t) cc].store (learning);
            learningParam.store (-1);
        }

        const int target = ccMap[(size_t) cc].load();
        if (target >= 0)
        {
            const auto scope = ccFifo.write (1);
            if (scope.blockSize1 > 0)
                ccEvents[(size_t) scope.startIndex1] = { target, msg.getControllerValue() / 127.0f };
        }
    }
}

void ZemljaProcessor::injectPerformance (juce::MidiBuffer& midi, int numSamples) noexcept
{
    const bool mpe = snapshot.b (P::MpeEnabled);
    const int master = snapshot.i (P::MpeZone) == 0 ? 1 : 16;

    // Bender: zone master channel in MPE (bends every note), every channel in legacy mode
    const float bend = guiBend.load();
    if (bend != lastSentBend)
    {
        const int value = juce::jlimit (0, 16383, juce::roundToInt (8192.0f + bend * 8191.0f));
        if (mpe) midi.addEvent (juce::MidiMessage::pitchWheel (master, value), 0);
        else for (int ch = 1; ch <= 16; ++ch) midi.addEvent (juce::MidiMessage::pitchWheel (ch, value), 0);
        lastSentBend = bend;
    }

    // Mod wheel: CC1 (external CC1 still works - the last one wins)
    const float wheel = guiWheel.load();
    if (wheel >= 0.0f && wheel != lastSentWheel)
    {
        midi.addEvent (juce::MidiMessage::controllerEvent (mpe ? master : 1, 1, juce::roundToInt (wheel * 127.0f)), 0);
        lastSentWheel = wheel;
    }
    for (const auto m : midi)
        if (m.getMessage().isControllerOfType (1)) wheelDisplay.store (m.getMessage().getControllerValue() / 127.0f);

    // LFO MOD pad: ramps in over the rise time while held, drops when released
    const double dt = numSamples / std::max (1.0, getSampleRate());
    if (lfoPadDown.load())
    {
        const double rise = snapshot[P::LfoModRise];
        padLevel = rise <= 0.001 ? 1.0f : (float) std::min (1.0, padLevel + dt / rise);
    }
    else
        padLevel = (float) std::max (0.0, padLevel - dt / 0.05);
    engine.setPadMod (padLevel);
}

// =============================================================================
//  MIDI clock in: 24 ppq ticks -> tempo; Start / Stop / Continue / Song Position
// =============================================================================
void ZemljaProcessor::receiveMidiClock (const juce::MidiBuffer& midi) noexcept
{
    const double sr = std::max (1.0, getSampleRate());
    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        const int64_t at = sampleCounter + m.samplePosition;

        if (msg.isMidiClock())
        {
            lastClockMessageAt = at;
            if (lastTickAt >= 0)
            {
                const double interval = (double) (at - lastTickAt);
                if (interval > 0.0)
                {
                    const double inst = 60.0 * sr / (interval * 24.0);
                    if (inst > 20.0 && inst < 400.0) clockBpm += 0.08 * (inst - clockBpm);   // smooth jitter
                }
            }
            lastTickAt = at;
            if (clockRunning) clockPpq += 1.0 / 24.0;
        }
        else if (msg.isMidiStart())    { clockRunning = true;  clockPpq = 0.0; lastClockMessageAt = at; }
        else if (msg.isMidiContinue()) { clockRunning = true;  lastClockMessageAt = at; }
        else if (msg.isMidiStop())     { clockRunning = false; lastClockMessageAt = at; }
        else if (msg.isSongPositionPointer()) { clockPpq = msg.getSongPositionPointerMidiBeat() * 0.25; }
    }
}

HostInfo ZemljaProcessor::resolveTempo (const juce::MidiBuffer& midi, int numSamples) noexcept
{
    const double sr = std::max (1.0, getSampleRate());
    const double clockPpqAtStart = clockPpq;
    receiveMidiClock (midi);

    HostInfo hostTempo;
    bool hostHasTempo = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm())
            {
                hostTempo.bpm = *bpm;
                hostHasTempo = true;
                if (auto ppq = pos->getPpqPosition()) { hostTempo.ppq = *ppq; hostTempo.hasPpq = true; }
                hostTempo.playing = pos->getIsPlaying();
            }

    const bool clockAlive = (sampleCounter - lastClockMessageAt) < (int64_t) (sr * 0.5);
    int source = snapshot.i (P::ClockSource);     // 0 Auto, 1 Host, 2 MIDI Clock, 3 Internal
    if (source == 0) source = clockAlive ? 2 : (hostHasTempo ? 1 : 3);
    if (source == 1 && ! hostHasTempo) source = 3;

    HostInfo h;
    if (source == 1)
    {
        h = hostTempo;
        clockKind.store ((int) ClockKind::Host);
    }
    else if (source == 2)
    {
        h.bpm = clockBpm;
        h.playing = clockRunning;
        h.hasPpq = true;
        h.ppq = clockPpqAtStart;
        clockKind.store ((int) ClockKind::MidiClock);
    }
    else
    {
        h.bpm = snapshot[P::Tempo];
        h.playing = true;            // internal clock is always running
        h.hasPpq = true;
        h.ppq = internalPpq;
        internalPpq += numSamples * h.bpm / (60.0 * sr);
        clockKind.store ((int) ClockKind::Internal);
    }

    currentBpm.store (h.bpm);
    transportRunning.store (h.playing);
    return h;
}

// =============================================================================
//  MIDI clock out: 24 ppq aligned to the song position, Start/Continue/Stop
// =============================================================================
void ZemljaProcessor::sendMidiClock (juce::MidiBuffer& out, const HostInfo& h, int numSamples) noexcept
{
    const bool send = snapshot.b (P::SendClock);
    if (! send) { wasPlaying = h.playing; return; }

    const double sr = std::max (1.0, getSampleRate());
    if (h.playing && ! wasPlaying)
    {
        if (h.ppq < 0.01) out.addEvent (juce::MidiMessage::midiStart(), 0);
        else
        {
            out.addEvent (juce::MidiMessage::songPositionPointer (juce::jmax (0, (int) std::floor (h.ppq * 4.0))), 0);
            out.addEvent (juce::MidiMessage::midiContinue(), 0);
        }
    }
    else if (! h.playing && wasPlaying)
        out.addEvent (juce::MidiMessage::midiStop(), 0);
    wasPlaying = h.playing;

    if (! h.playing || h.bpm <= 0.0) return;

    const double samplesPerBeat = 60.0 * sr / h.bpm;
    const double ppqEnd = h.ppq + numSamples / samplesPerBeat;
    for (double tick = std::ceil (h.ppq * 24.0 - 1.0e-9); tick < ppqEnd * 24.0; tick += 1.0)
    {
        const int pos = juce::jlimit (0, numSamples - 1, (int) std::lround ((tick / 24.0 - h.ppq) * samplesPerBeat));
        out.addEvent (juce::MidiMessage::midiClock(), pos);
    }
}

void ZemljaProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    fillSnapshot (snapshot);
    handleMidiLearn (midi);

    const HostInfo host = resolveTempo (midi, numSamples);

    // Keep a copy of the incoming MIDI for THRU (before GUI controls are injected)
    const int outMode = snapshot.i (P::MidiOut);    // 0 Off, 1 Thru, 2 Arp, 3 Thru + Arp
    midiOutBuffer.clear();
    if (outMode == 1 || outMode == 3)
        for (const auto m : midi)
            if (! m.getMessage().isMidiClock() && ! m.getMessage().isMidiStart()
                && ! m.getMessage().isMidiStop() && ! m.getMessage().isMidiContinue())
                midiOutBuffer.addEvent (m.getMessage(), m.samplePosition);

    injectPerformance (midi, numSamples);

    arpOutBuffer.clear();
    engine.setParameters (snapshot);
    engine.process (buffer, midi, host, (outMode >= 2) ? &arpOutBuffer : nullptr);

    if (outMode >= 2) midiOutBuffer.addEvents (arpOutBuffer, 0, numSamples, 0);
    sendMidiClock (midiOutBuffer, host, numSamples);

    // What the host receives as MIDI out. Copy (not swap) so our pre-sized buffer stays ours.
    midi.clear();
    midi.addEvents (midiOutBuffer, 0, numSamples, 0);
    sampleCounter += numSamples;

    uint32_t mask = 0;
    for (int i = 0; i < engine.getNumVoices(); ++i)
        if (engine.getVoice (i).isActive()) mask |= (1u << i);
    voiceMask.store (mask, std::memory_order_relaxed);
}

// =============================================================================
void ZemljaProcessor::timerCallback()
{
    // Apply MIDI-learned CC moves on the message thread
    const auto scope = ccFifo.read (ccFifo.getNumReady());
    auto apply = [this] (int start, int size)
    {
        for (int i = 0; i < size; ++i)
        {
            const auto& e = ccEvents[(size_t) (start + i)];
            if (juce::isPositiveAndBelow (e.param, NumParams))
                paramPtrs[(size_t) e.param]->setValueNotifyingHost (e.value01);
        }
    };
    apply (scope.startIndex1, scope.blockSize1);
    apply (scope.startIndex2, scope.blockSize2);

    // Chord memory learn result
    std::array<int, 5> chord {};
    if (engine.fetchLearnedChord (chord))
    {
        for (int i = 0; i < 5; ++i)
        {
            auto* p = paramPtrs[(size_t) ((int) P::Chord1 + i)];
            p->setValueNotifyingHost (p->convertTo0to1 ((float) chord[(size_t) i]));
        }
        auto* on = paramPtrs[(size_t) P::ChordOn];
        on->setValueNotifyingHost (1.0f);
    }
}

int ZemljaProcessor::getMidiLearnCC (P p) const noexcept
{
    for (int cc = 0; cc < 128; ++cc)
        if (ccMap[(size_t) cc].load() == (int) p) return cc;
    return -1;
}

void ZemljaProcessor::clearMidiLearn (P p) noexcept
{
    for (auto& c : ccMap) { int expected = (int) p; c.compare_exchange_strong (expected, -1); }
}

// =============================================================================
int ZemljaProcessor::getNumPrograms()            { return (int) getFactoryPresets().size(); }
int ZemljaProcessor::getCurrentProgram()         { return juce::jmax (0, presets.getCurrentIndex()); }
const juce::String ZemljaProcessor::getProgramName (int i)
{
    return juce::isPositiveAndBelow (i, getNumPrograms()) ? juce::String (getFactoryPresets()[(size_t) i].name) : juce::String();
}
void ZemljaProcessor::setCurrentProgram (int i)
{
    if (juce::isPositiveAndBelow (i, getNumPrograms())) presets.load (i);
}

void ZemljaProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("stateVersion", 1, nullptr);
    state.setProperty ("uiZoom", uiZoom.load(), nullptr);
    state.setProperty ("uiPalette", uiPalette.load(), nullptr);
    state.setProperty ("presetName", presets.getCurrentName(), nullptr);

    juce::ValueTree learn ("MidiLearn");
    for (int cc = 0; cc < 128; ++cc)
        if (const int p = ccMap[(size_t) cc].load(); p >= 0)
        {
            juce::ValueTree m ("Map");
            m.setProperty ("cc", cc, nullptr);
            m.setProperty ("param", paramSpecs[p].id, nullptr);
            learn.appendChild (m, nullptr);
        }
    state.removeChild (state.getChildWithName ("MidiLearn"), nullptr);
    state.appendChild (learn, nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void ZemljaProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;

    auto tree = juce::ValueTree::fromXml (*xml);
    for (auto& c : ccMap) c.store (-1);
    const auto learn = tree.getChildWithName ("MidiLearn");
    for (int i = 0; i < learn.getNumChildren(); ++i)
    {
        const auto m = learn.getChild (i);
        const int cc = m["cc"];
        const auto id = m["param"].toString();
        for (int p = 0; p < NumParams; ++p)
            if (id == paramSpecs[p].id && juce::isPositiveAndBelow (cc, 128))
                ccMap[(size_t) cc].store (p);
    }
    uiZoom.store (juce::jlimit (minZoom, maxZoom, (float) tree.getProperty ("uiZoom", 1.0f)));
    uiPalette.store ((int) tree.getProperty ("uiPalette", 0));
    presets.setCurrentName (tree.getProperty ("presetName", "INIT").toString());
    apvts.replaceState (tree);
}

// UI settings live in atomics; they are copied into the state only when the host asks for it,
// so the GUI never writes to the ValueTree while a host thread may be serialising it.
float ZemljaProcessor::getUiZoom() const   { return uiZoom.load(); }
void  ZemljaProcessor::setUiZoom (float z) { uiZoom.store (juce::jlimit (minZoom, maxZoom, z)); }
int   ZemljaProcessor::getUiPalette() const { return uiPalette.load(); }
void  ZemljaProcessor::setUiPalette (int i) { uiPalette.store (i); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ZemljaProcessor();
}
