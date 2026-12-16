#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Engine/SynthEngine.h"
#include "Plugin/PresetManager.h"
#include <array>
#include <atomic>

class ZemljaProcessor final : public juce::AudioProcessor,
                              private juce::Timer
{
public:
    ZemljaProcessor();
    ~ZemljaProcessor() override;

    // Audio
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    // Editor
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    // Info
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    // Programs = factory presets
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    // State
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    zemlja::PresetManager& getPresets() noexcept { return presets; }
    zemlja::SynthEngine& getEngine() noexcept { return engine; }

    // Voice activity for the UI (bit per voice)
    uint32_t getVoiceMask() const noexcept { return voiceMask.load (std::memory_order_relaxed); }

    // ---- MIDI learn -------------------------------------------------------------------
    void startMidiLearn (zemlja::P p) noexcept { learningParam.store ((int) p); }
    void cancelMidiLearn() noexcept       { learningParam.store (-1); }
    bool isLearning (zemlja::P p) const noexcept { return learningParam.load() == (int) p; }
    int  getMidiLearnCC (zemlja::P p) const noexcept;
    void clearMidiLearn (zemlja::P p) noexcept;

    // ---- Performance controls from the GUI (bender, mod wheel, LFO MOD pad) ----------
    void setGuiBend (float v) noexcept      { guiBend.store (juce::jlimit (-1.0f, 1.0f, v)); }
    void setGuiModWheel (float v) noexcept  { guiWheel.store (juce::jlimit (0.0f, 1.0f, v)); }
    void setLfoPad (bool down) noexcept     { lfoPadDown.store (down); }
    float getGuiBend() const noexcept       { return guiBend.load(); }
    float getModWheelDisplay() const noexcept { return wheelDisplay.load(); }
    float getPadLevel() const noexcept      { return padLevel; }

    // ---- Tempo / clock status for the UI -----------------------------------------------
    enum class ClockKind { Host = 0, MidiClock = 1, Internal = 2 };
    double getCurrentBpm() const noexcept   { return currentBpm.load(); }
    ClockKind getClockKind() const noexcept { return (ClockKind) clockKind.load(); }
    bool isTransportRunning() const noexcept { return transportRunning.load(); }

    // ---- UI settings (stored with the state) ---------------------------------------
    static constexpr float minZoom = 0.5f, maxZoom = 1.5f;   // brief: 50 % .. 150 %
    float getUiZoom() const;
    void  setUiZoom (float zoom);
    int   getUiPalette() const;
    void  setUiPalette (int index);

private:
    void timerCallback() override;
    void fillSnapshot (zemlja::ParamSnapshot& s) const noexcept;
    void handleMidiLearn (const juce::MidiBuffer& midi) noexcept;

    juce::AudioProcessorValueTreeState apvts;
    zemlja::SynthEngine engine;
    zemlja::PresetManager presets;
    zemlja::ParamSnapshot snapshot;

    std::array<std::atomic<float>*, zemlja::NumParams> raw {};
    std::array<juce::RangedAudioParameter*, zemlja::NumParams> paramPtrs {};

    // MIDI learn: cc -> param index (-1 = none). Audio thread writes values into a FIFO;
    // the message thread applies them with setValueNotifyingHost.
    std::array<std::atomic<int>, 128> ccMap;
    std::atomic<int> learningParam { -1 };
    struct CcEvent { int param; float value01; };
    juce::AbstractFifo ccFifo { 256 };
    std::array<CcEvent, 256> ccEvents {};

    std::atomic<uint32_t> voiceMask { 0 };

    std::atomic<float> uiZoom { 1.0f };
    std::atomic<int>   uiPalette { 0 };

    std::atomic<float> guiBend { 0.0f }, guiWheel { -1.0f }, wheelDisplay { 0.0f };
    std::atomic<bool> lfoPadDown { false };
    float lastSentBend = 0.0f, lastSentWheel = -1.0f, padLevel = 0.0f;
    void injectPerformance (juce::MidiBuffer& midi, int numSamples) noexcept;

    // ---- Sync / clock -------------------------------------------------------------------
    zemlja::HostInfo resolveTempo (const juce::MidiBuffer& midi, int numSamples) noexcept;
    void receiveMidiClock (const juce::MidiBuffer& midi) noexcept;
    void sendMidiClock (juce::MidiBuffer& out, const zemlja::HostInfo& h, int numSamples) noexcept;

    int64_t sampleCounter = 0;
    // MIDI clock receiver
    bool    clockRunning = false;
    double  clockPpq = 0.0, clockBpm = 120.0;
    int64_t lastTickAt = -1, lastClockMessageAt = -1000000;
    // Internal transport
    double  internalPpq = 0.0;
    // Clock sender
    bool    wasPlaying = false;
    // Status for UI
    std::atomic<double> currentBpm { 120.0 };
    std::atomic<int>    clockKind { 2 };
    std::atomic<bool>   transportRunning { false };

    juce::MidiBuffer midiOutBuffer, arpOutBuffer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZemljaProcessor)
};
