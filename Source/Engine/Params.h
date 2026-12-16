#pragma once

// =============================================================================
//  Single source of truth for every parameter of the instrument.
//
//  The table is plain C++ (no JUCE), so it is shared by:
//    - the DSP engine (reads values from a ParamSnapshot by enum index),
//    - the plugin (builds the APVTS layout from it),
//    - the GUI (labels, choice lists),
//    - presets and the offline demo renderer.
//
//  Panel order and naming follow the original instrument's front panel:
//  LFO | VCO MODULATOR | VCO-1 | VCO-2 | SOURCE MIX | HPF | VCF | VCA | ENV-1 | ENV-2
//  Extensions (ENV-3, LFO-2, sub/noise, mod matrix, FX, MPE) live in their own groups.
//
//  NEVER change an id string once presets exist.
// =============================================================================

#include <array>
#include <cstddef>

namespace zemlja
{
    enum class ParamType { Float, Int, Bool, Choice };

    struct ParamSpec
    {
        const char* id;
        const char* name;
        ParamType   type;
        float       min, max, def;
        float       centre;     // skew centre for Float (== min -> linear)
        const char* unit;
        const char* choices;    // "A|B|C" for Choice
        const char* group;
    };

    #define ZEMLJA_MOD_SOURCES "Off|MPE Pressure|MPE Slide|MPE Pitch|Velocity|Mod Wheel|Aftertouch|LFO 1|LFO 2|ENV-1|ENV-2|ENV-3|Key Track|Random"
    #define ZEMLJA_MOD_DESTS   "Off|Pitch|VCO-1 Pitch|VCO-2 Pitch|Pulse Width|Source Mix|Cross Mod|Sub Level|Noise Level|Cutoff|Resonance|HPF Cutoff|Amp|Pan|LFO 1 Rate|Vibrato Depth|LFO 2 Rate|VCF Env Amount|VCF Drive|FX Drive|FX Chorus Mix|FX Delay Mix|FX Reverb Mix"
    #define ZEMLJA_SYNC_DIVS   "8 Bars|4 Bars|2 Bars|1 Bar|1/2|1/4|1/8|1/16|1/32|1/2 T|1/4 T|1/8 T|1/16 T|1/2 D|1/4 D|1/8 D"
    #define ZEMLJA_MOD_MODES   "Auto|Uni|Bi"

    // X(enum, id, name, type, min, max, def, centre, unit, choices, group)
    #define ZEMLJA_MOD_SLOT(X, n, src, dst, amt, mode) \
        X(Mod##n##Src,  "mod" #n "Src",  "Mod " #n " Source", Choice, 0, 0, src, 0, "", ZEMLJA_MOD_SOURCES, "Matrix") \
        X(Mod##n##Dst,  "mod" #n "Dst",  "Mod " #n " Dest",   Choice, 0, 0, dst, 0, "", ZEMLJA_MOD_DESTS,   "Matrix") \
        X(Mod##n##Amt,  "mod" #n "Amt",  "Mod " #n " Amount", Float, -1, 1, amt, -1, "", "", "Matrix") \
        X(Mod##n##Mode, "mod" #n "Mode", "Mod " #n " Mode",   Choice, 0, 0, mode, 0, "", ZEMLJA_MOD_MODES,  "Matrix")

    #define ZEMLJA_PARAM_LIST(X) \
        /* ---- Master ---------------------------------------------------------------------------------- */ \
        X(MasterVolume,   "masterVolume",   "Volume",          Float, -60, 6, -7, -12, "dB", "", "Master") \
        X(MasterTune,     "masterTune",     "Master Tune",     Float, -50, 50, 0, -50, "ct", "", "Master") \
        X(Oversampling,   "oversampling",   "Oversampling",    Choice, 0, 0, 1, 0, "", "1x|2x|4x", "Master") \
        /* ---- Assign / performance -------------------------------------------------------------------- */ \
        X(AssignMode,     "assignMode",     "Assign Mode",     Choice, 0, 0, 2, 0, "", "Solo|Unison|Poly 1|Poly 2", "Assign") \
        X(Polyphony,      "polyphony",      "Voices",          Int, 1, 16, 8, 1, "", "", "Assign") \
        X(UnisonVoices,   "unisonVoices",   "Unison Voices",   Int, 2, 8, 4, 2, "", "", "Assign") \
        X(UnisonDetune,   "unisonDetune",   "Unison Detune",   Float, 0, 50, 10, 0, "ct", "", "Assign") \
        X(StereoSpread,   "stereoSpread",   "Voice Spread",    Float, 0, 1, 0.5f, 0, "", "", "Assign") \
        X(Legato,         "legato",         "Legato",          Bool, 0, 1, 0, 0, "", "", "Assign") \
        X(Hold,           "hold",           "Hold",            Bool, 0, 1, 0, 0, "", "", "Assign") \
        X(PortaMode,      "portaMode",      "Portamento",      Choice, 0, 0, 0, 0, "", "Off|On|Legato", "Assign") \
        X(PortaTime,      "portaTime",      "Porta Time",      Float, 0, 5, 0.15f, 0.5f, "s", "", "Assign") \
        X(VelToAmp,       "velToAmp",       "Velocity > VCA",  Float, 0, 1, 0.5f, 0, "", "", "Assign") \
        X(VelToVcf,       "velToVcf",       "Velocity > VCF",  Float, 0, 1, 0.2f, 0, "", "", "Assign") \
        X(Drift,          "drift",          "Vintage Drift",   Float, 0, 1, 0.3f, 0, "", "", "Assign") \
        X(VoiceVariation, "voiceVariation", "Voice Variation", Float, 0, 1, 0.3f, 0, "", "", "Assign") \
        /* ---- Bender / LFO modulation (performance section) ------------------------------------------ */ \
        X(BendTarget,     "bendTarget",     "Bend VCO",        Choice, 0, 0, 2, 0, "", "VCO-1|VCO-2|Both", "Perform") \
        X(BendVcf,        "bendVcf",        "Bend VCF",        Float, -1, 1, 0, -1, "", "", "Perform") \
        X(BendRange,      "bendRange",      "Bend Range",      Int, 0, 24, 2, 0, "st", "", "Perform") \
        X(WheelVco,       "wheelVco",       "Wheel LFO VCO",   Float, 0, 1, 0.25f, 0, "", "", "Perform") \
        X(WheelVcf,       "wheelVcf",       "Wheel LFO VCF",   Float, 0, 1, 0, 0, "", "", "Perform") \
        X(LfoModRise,     "lfoModRise",     "LFO Mod Rise",    Float, 0, 5, 0.3f, 1, "s", "", "Perform") \
        /* ---- MPE --------------------------------------------------------------------------------------- */ \
        X(MpeEnabled,     "mpeEnabled",     "MPE",             Bool, 0, 1, 1, 0, "", "", "MPE") \
        X(MpeNoteBend,    "mpeNoteBend",    "MPE Note Bend",   Int, 1, 96, 48, 1, "st", "", "MPE") \
        X(MpeMasterBend,  "mpeMasterBend",  "MPE Master Bend", Int, 0, 96, 2, 0, "st", "", "MPE") \
        X(MpeZone,        "mpeZone",        "MPE Zone",        Choice, 0, 0, 0, 0, "", "Lower|Upper", "MPE") \
        X(MpeChannels,    "mpeChannels",    "MPE Channels",    Int, 1, 15, 15, 1, "", "", "MPE") \
        /* ---- MIDI / sync ------------------------------------------------------------------------------ */ \
        X(ClockSource,    "clockSource",    "Clock Source",    Choice, 0, 0, 0, 0, "", "Auto|Host|MIDI Clock|Internal", "MIDI") \
        X(Tempo,          "tempo",          "Tempo",           Float, 40, 240, 120, 120, "BPM", "", "MIDI") \
        X(SendClock,      "sendClock",      "Send MIDI Clock", Bool, 0, 1, 0, 0, "", "", "MIDI") \
        X(MidiOut,        "midiOut",        "MIDI Out",        Choice, 0, 0, 0, 0, "", "Off|Thru|Arp|Thru + Arp", "MIDI") \
        /* ---- LFO (front panel) + LFO-2 ---------------------------------------------------------------- */ \
        X(Lfo1Rate,       "lfo1Rate",       "LFO Rate",        Float, 0.05f, 40, 4, 4, "Hz", "", "LFO") \
        X(Lfo1Delay,      "lfo1Delay",      "LFO Delay",       Float, 0, 4, 0, 1, "s", "", "LFO") \
        X(Lfo1Wave,       "lfo1Wave",       "LFO Wave",        Choice, 0, 0, 0, 0, "", "Sine|Saw Down|Square|Random|Triangle|Saw Up|Smooth", "LFO") \
        X(Lfo1KeyTrig,    "lfo1KeyTrig",    "LFO Key Trig",    Bool, 0, 1, 0, 0, "", "", "LFO") \
        X(Lfo1Sync,       "lfo1Sync",       "LFO Sync",        Bool, 0, 1, 0, 0, "", "", "LFO") \
        X(Lfo1Division,   "lfo1Division",   "LFO Beat",        Choice, 0, 0, 5, 0, "", ZEMLJA_SYNC_DIVS, "LFO") \
        X(Lfo2Rate,       "lfo2Rate",       "LFO-2 Rate",      Float, 0.05f, 40, 0.5f, 4, "Hz", "", "LFO2") \
        X(Lfo2Delay,      "lfo2Delay",      "LFO-2 Delay",     Float, 0, 4, 0, 1, "s", "", "LFO2") \
        X(Lfo2Wave,       "lfo2Wave",       "LFO-2 Wave",      Choice, 0, 0, 4, 0, "", "Sine|Saw Down|Square|Random|Triangle|Saw Up|Smooth", "LFO2") \
        X(Lfo2KeyTrig,    "lfo2KeyTrig",    "LFO-2 Key Trig",  Bool, 0, 1, 1, 0, "", "", "LFO2") \
        X(Lfo2Sync,       "lfo2Sync",       "LFO-2 Sync",      Bool, 0, 1, 0, 0, "", "", "LFO2") \
        X(Lfo2Division,   "lfo2Division",   "LFO-2 Beat",      Choice, 0, 0, 3, 0, "", ZEMLJA_SYNC_DIVS, "LFO2") \
        /* ---- VCO MODULATOR ---------------------------------------------------------------------------- */ \
        X(VcoModLfo,      "vcoModLfo",      "VCO LFO Mod",     Float, 0, 1, 0, 0, "", "", "VCOMod") \
        X(VcoModEnv,      "vcoModEnv",      "VCO ENV Mod",     Float, 0, 1, 0, 0, "", "", "VCOMod") \
        X(VcoModDest,     "vcoModDest",     "Freq Mod Dest",   Choice, 0, 0, 1, 0, "", "VCO-1|Both|VCO-2", "VCOMod") \
        X(PwmAmount,      "pwmAmount",      "Pulse Width",     Float, 0, 1, 0, 0, "", "", "VCOMod") \
        X(PwmSource,      "pwmSource",      "PWM Source",      Choice, 0, 0, 1, 0, "", "LFO|Manual|ENV-1", "VCOMod") \
        /* ---- VCO-1 ------------------------------------------------------------------------------------- */ \
        X(Vco1CrossMod,   "vco1CrossMod",   "Cross Mod",       Float, 0, 1, 0, 0, "", "", "VCO1") \
        X(Vco1Range,      "vco1Range",      "VCO-1 Range",     Choice, 0, 0, 1, 0, "", "16'|8'|4'|2'", "VCO1") \
        X(Vco1Wave,       "vco1Wave",       "VCO-1 Wave",      Choice, 0, 0, 1, 0, "", "Triangle|Sawtooth|Pulse|Square|Sine", "VCO1") \
        /* ---- VCO-2 ------------------------------------------------------------------------------------- */ \
        X(Vco2Sync,       "vco2Sync",       "Sync",            Bool, 0, 1, 0, 0, "", "", "VCO2") \
        X(Vco2Range,      "vco2Range",      "VCO-2 Range",     Int, -12, 24, 0, -12, "st", "", "VCO2") \
        X(Vco2LowFreq,    "vco2LowFreq",    "Low Freq",        Bool, 0, 1, 0, 0, "", "", "VCO2") \
        X(Vco2Fine,       "vco2Fine",       "Fine Tune",       Float, -50, 50, 0, -50, "ct", "", "VCO2") \
        X(Vco2Wave,       "vco2Wave",       "VCO-2 Wave",      Choice, 0, 0, 1, 0, "", "Sine|Sawtooth|Pulse|Noise|Triangle|Square", "VCO2") \
        /* ---- SOURCE MIX + extensions ------------------------------------------------------------------ */ \
        X(SourceMix,      "sourceMix",      "Source Mix",      Float, 0, 1, 0.5f, 0, "", "", "Mixer") \
        X(SubLevel,       "subLevel",       "Sub Osc",         Float, 0, 1, 0, 0, "", "", "Mixer") \
        X(NoiseLevel,     "noiseLevel",     "Noise",           Float, 0, 1, 0, 0, "", "", "Mixer") \
        X(NoiseColor,     "noiseColor",     "Noise Color",     Choice, 0, 0, 0, 0, "", "White|Pink", "Mixer") \
        /* ---- HPF --------------------------------------------------------------------------------------- */ \
        X(HpfCutoff,      "hpfCutoff",      "HPF Cutoff",      Float, 0, 1, 0, 0, "", "", "HPF") \
        /* ---- VCF --------------------------------------------------------------------------------------- */ \
        X(VcfCutoff,      "vcfCutoff",      "Cutoff",          Float, 0, 1, 0.75f, 0, "", "", "VCF") \
        X(VcfResonance,   "vcfResonance",   "Resonance",       Float, 0, 1, 0, 0, "", "", "VCF") \
        X(VcfSlope,       "vcfSlope",       "Slope",           Choice, 0, 0, 0, 0, "", "-24 dB LP|-12 dB LP|-12 dB HP", "VCF") \
        X(VcfEnvMod,      "vcfEnvMod",      "Env Mod",         Float, 0, 1, 0.3f, 0, "", "", "VCF") \
        X(VcfEnvSelect,   "vcfEnvSelect",   "Env Select",      Choice, 0, 0, 0, 0, "", "ENV-1|ENV-2", "VCF") \
        X(VcfLfoMod,      "vcfLfoMod",      "VCF LFO Mod",     Float, 0, 1, 0, 0, "", "", "VCF") \
        X(VcfKeyFollow,   "vcfKeyFollow",   "Key Follow",      Float, 0, 1.2f, 0.5f, 0, "", "", "VCF") \
        X(VcfDrive,       "vcfDrive",       "VCF Drive",       Float, 0, 1, 0.2f, 0, "", "", "VCF") \
        /* ---- VCA --------------------------------------------------------------------------------------- */ \
        X(VcaLevel,       "vcaLevel",       "VCA Level",       Float, 0, 1, 0.8f, 0, "", "", "VCA") \
        X(VcaLfoMod,      "vcaLfoMod",      "VCA LFO Mod",     Choice, 0, 0, 0, 0, "", "0|1|2|3", "VCA") \
        /* ---- ENV-1 ------------------------------------------------------------------------------------- */ \
        X(Env1Attack,     "env1Attack",     "ENV-1 A",         Float, 0.001f, 5, 0.005f, 0.5f, "s", "", "ENV1") \
        X(Env1Decay,      "env1Decay",      "ENV-1 D",         Float, 0.001f, 10, 0.6f, 1, "s", "", "ENV1") \
        X(Env1Sustain,    "env1Sustain",    "ENV-1 S",         Float, 0, 1, 0.4f, 0, "", "", "ENV1") \
        X(Env1Release,    "env1Release",    "ENV-1 R",         Float, 0.001f, 10, 0.4f, 1, "s", "", "ENV1") \
        X(Env1KeyFollow,  "env1KeyFollow",  "ENV-1 Key Follow",Bool, 0, 1, 0, 0, "", "", "ENV1") \
        X(Env1Polarity,   "env1Polarity",   "ENV-1 Polarity",  Choice, 0, 0, 0, 0, "", "Normal|Inverse", "ENV1") \
        /* ---- ENV-2 ------------------------------------------------------------------------------------- */ \
        X(Env2Attack,     "env2Attack",     "ENV-2 A",         Float, 0.001f, 5, 0.004f, 0.5f, "s", "", "ENV2") \
        X(Env2Decay,      "env2Decay",      "ENV-2 D",         Float, 0.001f, 10, 0.5f, 1, "s", "", "ENV2") \
        X(Env2Sustain,    "env2Sustain",    "ENV-2 S",         Float, 0, 1, 0.85f, 0, "", "", "ENV2") \
        X(Env2Release,    "env2Release",    "ENV-2 R",         Float, 0.001f, 10, 0.35f, 1, "s", "", "ENV2") \
        X(Env2KeyFollow,  "env2KeyFollow",  "ENV-2 Key Follow",Bool, 0, 1, 0, 0, "", "", "ENV2") \
        /* ---- ENV-3 (assignable) ------------------------------------------------------------------------ */ \
        X(Env3Attack,     "env3Attack",     "ENV-3 A",         Float, 0.001f, 5, 0.2f, 0.5f, "s", "", "ENV3") \
        X(Env3Decay,      "env3Decay",      "ENV-3 D",         Float, 0.001f, 10, 1, 1, "s", "", "ENV3") \
        X(Env3Sustain,    "env3Sustain",    "ENV-3 S",         Float, 0, 1, 0, 0, "", "", "ENV3") \
        X(Env3Release,    "env3Release",    "ENV-3 R",         Float, 0.001f, 10, 0.5f, 1, "s", "", "ENV3") \
        /* ---- ARPEGGIO + chord memory ------------------------------------------------------------------- */ \
        X(ArpOn,          "arpOn",          "Arpeggio",        Bool, 0, 1, 0, 0, "", "", "Arp") \
        X(ArpMode,        "arpMode",        "Arp Mode",        Choice, 0, 0, 0, 0, "", "Up|Down|U&D|Random|As Played", "Arp") \
        X(ArpRange,       "arpRange",       "Arp Range",       Int, 1, 4, 1, 1, "oct", "", "Arp") \
        X(ArpRate,        "arpRate",        "Arp Rate",        Float, 1, 20, 6, 6, "Hz", "", "Arp") \
        X(ArpSync,        "arpSync",        "Arp Sync",        Bool, 0, 1, 0, 0, "", "", "Arp") \
        X(ArpDivision,    "arpDivision",    "Arp Beat",        Choice, 0, 0, 2, 0, "", "1/8|1/8 T|1/16|1/16 T|1/32", "Arp") \
        X(ArpGate,        "arpGate",        "Arp Gate",        Float, 0.05f, 1, 0.6f, 0.05f, "", "", "Arp") \
        X(ChordOn,        "chordOn",        "Chord Memory",    Bool, 0, 1, 0, 0, "", "", "Chord") \
        X(Chord1,         "chord1",         "Chord Note 1",    Int, -25, 24, -25, -25, "st", "", "Chord") \
        X(Chord2,         "chord2",         "Chord Note 2",    Int, -25, 24, -25, -25, "st", "", "Chord") \
        X(Chord3,         "chord3",         "Chord Note 3",    Int, -25, 24, -25, -25, "st", "", "Chord") \
        X(Chord4,         "chord4",         "Chord Note 4",    Int, -25, 24, -25, -25, "st", "", "Chord") \
        X(Chord5,         "chord5",         "Chord Note 5",    Int, -25, 24, -25, -25, "st", "", "Chord") \
        /* ---- Modulation matrix (8 slots) -------------------------------------------------------------- */ \
        ZEMLJA_MOD_SLOT(X, 1, 2, 9, 0.35f, 2)   /* MPE Slide (bipolar) -> Cutoff */ \
        ZEMLJA_MOD_SLOT(X, 2, 1, 9, 0.25f, 0)   /* MPE Pressure        -> Cutoff */ \
        ZEMLJA_MOD_SLOT(X, 3, 1, 12, 0.3f, 0)   /* MPE Pressure        -> Amp    */ \
        ZEMLJA_MOD_SLOT(X, 4, 0, 0, 0, 0) \
        ZEMLJA_MOD_SLOT(X, 5, 0, 0, 0, 0) \
        ZEMLJA_MOD_SLOT(X, 6, 0, 0, 0, 0) \
        ZEMLJA_MOD_SLOT(X, 7, 0, 0, 0, 0) \
        ZEMLJA_MOD_SLOT(X, 8, 0, 0, 0, 0) \
        /* ---- Master effects ---------------------------------------------------------------------------- */ \
        X(ChorusMode,     "chorusMode",     "Chorus",          Choice, 0, 0, 0, 0, "", "Off|I|II|I+II", "FX") \
        X(ChorusMix,      "chorusMix",      "Chorus Mix",      Float, 0, 1, 0.5f, 0, "", "", "FX") \
        X(DelayMode,      "delayMode",      "Delay Mode",      Choice, 0, 0, 1, 0, "", "Tape|Digital|LoFi", "FX") \
        X(DelayMix,       "delayMix",       "Delay Mix",       Float, 0, 1, 0, 0, "", "", "FX") \
        X(DelayTime,      "delayTime",      "Delay Time",      Float, 0.01f, 2, 0.375f, 0.4f, "s", "", "FX") \
        X(DelaySync,      "delaySync",      "Delay Sync",      Bool, 0, 1, 0, 0, "", "", "FX") \
        X(DelayDivision,  "delayDivision",  "Delay Beat",      Choice, 0, 0, 2, 0, "", "1/4|1/8|1/8 D|1/8 T|1/16|1/4 D|1/2", "FX") \
        X(DelayFeedback,  "delayFeedback",  "Feedback",        Float, 0, 0.95f, 0.35f, 0, "", "", "FX") \
        X(DelayTone,      "delayTone",      "Delay Tone",      Float, 0, 1, 0.6f, 0, "", "", "FX") \
        X(DelayChar,      "delayChar",      "Delay Character", Float, 0, 1, 0.4f, 0, "", "", "FX") \
        X(DelayPingPong,  "delayPingPong",  "Ping Pong",       Bool, 0, 1, 1, 0, "", "", "FX") \
        X(OdDrive,        "odDrive",        "Distortion",      Float, 0, 1, 0, 0, "", "", "FX") \
        X(DistMix,        "distMix",        "Dist Mix",        Float, 0, 1, 1, 0, "", "", "FX") \
        X(DistLow,        "distLow",        "Dist Low",        Float, -12, 12, 0, -12, "dB", "", "FX") \
        X(DistMid,        "distMid",        "Dist Mid",        Float, -12, 12, 0, -12, "dB", "", "FX") \
        X(DistHigh,       "distHigh",       "Dist High",       Float, -12, 12, 0, -12, "dB", "", "FX") \
        X(Saturation,     "saturation",     "Tape Drive",      Float, 0, 1, 0, 0, "", "", "FX") \
        X(TapeTone,       "tapeTone",       "Tape Tone",       Float, 0, 1, 0.3f, 0, "", "", "FX") \
        X(TapeWow,        "tapeWow",        "Tape Wow",        Float, 0, 1, 0, 0, "", "", "FX") \
        X(ReverbMix,      "reverbMix",      "Reverb Mix",      Float, 0, 1, 0, 0, "", "", "FX") \
        X(ReverbTime,     "reverbTime",     "Reverb Time",     Float, 0.3f, 15, 2.5f, 2.5f, "s", "", "FX") \
        X(ReverbSize,     "reverbSize",     "Reverb Size",     Float, 0, 1, 0.6f, 0, "", "", "FX") \
        X(ReverbLowCut,   "reverbLowCut",   "Reverb Low Cut",  Float, 20, 1000, 120, 150, "Hz", "", "FX") \
        X(ReverbHighCut,  "reverbHighCut",  "Reverb High Cut", Float, 1000, 20000, 7000, 5000, "Hz", "", "FX") \
        X(StereoWidth,    "stereoWidth",    "Width",           Float, 0, 2, 1, 0, "", "", "FX")

    enum class P : int
    {
        #define ZEMLJA_ENUM(e, ...) e,
        ZEMLJA_PARAM_LIST (ZEMLJA_ENUM)
        #undef ZEMLJA_ENUM
        Count
    };

    inline constexpr int NumParams = static_cast<int> (P::Count);

    inline constexpr ParamSpec paramSpecs[NumParams] =
    {
        #define ZEMLJA_SPEC(e, id, name, type, mn, mx, def, ctr, unit, choices, group) \
            ParamSpec { id, name, ParamType::type, (float) (mn), (float) (mx), (float) (def), (float) (ctr), unit, choices, group },
        ZEMLJA_PARAM_LIST (ZEMLJA_SPEC)
        #undef ZEMLJA_SPEC
    };

    constexpr const ParamSpec& spec (P p) noexcept { return paramSpecs[static_cast<int> (p)]; }

    constexpr int countChoices (const char* s) noexcept
    {
        if (s == nullptr || *s == 0) return 0;
        int n = 1;
        for (; *s != 0; ++s) if (*s == '|') ++n;
        return n;
    }

    // Plain value snapshot of every parameter (real units / indices).
    struct ParamSnapshot
    {
        std::array<float, NumParams> v {};

        ParamSnapshot() noexcept { for (int i = 0; i < NumParams; ++i) v[(size_t) i] = paramSpecs[i].def; }

        float operator[] (P p) const noexcept { return v[(size_t) p]; }
        float& operator[] (P p) noexcept      { return v[(size_t) p]; }
        int   i (P p) const noexcept          { return (int) (v[(size_t) p] + (v[(size_t) p] >= 0 ? 0.5f : -0.5f)); }
        bool  b (P p) const noexcept          { return v[(size_t) p] >= 0.5f; }
    };

    // Mod matrix enums (must match ZEMLJA_MOD_SOURCES / ZEMLJA_MOD_DESTS order)
    enum class ModSrc : int { Off, Pressure, Slide, MpePitch, Velocity, ModWheel, Aftertouch,
                              Lfo1, Lfo2, Env1, Env2, Env3, KeyTrack, Random, Count };

    enum class ModDst : int { Off, Pitch, Vco1Pitch, Vco2Pitch, PulseWidth, SourceMix, CrossMod, SubLevel, NoiseLevel,
                              Cutoff, Resonance, HpfCutoff, Amp, Pan, Lfo1Rate, VibratoDepth, Lfo2Rate, VcfEnvAmount,
                              VcfDrive, FxDrive, FxChorusMix, FxDelayMix, FxReverbMix, Count };

    inline constexpr int NumModSlots = 8;
    static_assert (countChoices (ZEMLJA_MOD_SOURCES) == (int) ModSrc::Count);
    static_assert (countChoices (ZEMLJA_MOD_DESTS)   == (int) ModDst::Count);

    // Length in beats (quarter notes) of each ZEMLJA_SYNC_DIVS entry
    inline constexpr double syncDivisionBeats[] = { 32, 16, 8, 4, 2, 1, 0.5, 0.25, 0.125,
                                                    4.0 / 3.0, 2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0, 3, 1.5, 0.75 };

    inline constexpr P modSlotParam (int slot, int field) noexcept   // field: 0 src, 1 dst, 2 amt, 3 mode
    {
        return static_cast<P> (static_cast<int> (P::Mod1Src) + slot * 4 + field);
    }
}
