#pragma once

// Compile-time limits of the DSP engine.
// Voices are pre-allocated up to MaxVoices so nothing is ever allocated on the
// audio thread; the user-facing polyphony limit (Stage 2) only restricts how
// many of these are used.
namespace zemlja::config
{
    inline constexpr int    MaxVoices              = 16;
    inline constexpr int    MpeMemberChannels      = 15;   // lower zone: ch 2..16
    inline constexpr int    DefaultNotePitchBend   = 48;   // MPE spec default (semitones)
    inline constexpr int    DefaultMasterPitchBend = 2;
    inline constexpr double ParamSmoothingSeconds  = 0.02;
    inline constexpr double MpeSmoothingSeconds    = 0.005;
}
