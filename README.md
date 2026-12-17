# ZEMLJA — Polyphonic MPE Synthesizer
m by fiftONE³

Virtual-analog polyphonic synthesizer modelled on the architecture and panel of a classic
early-80s 8-voice flagship, with full MPE and modern extensions. JUCE 8 / C++20.
Formats: VST3, AU (macOS), Standalone.

## Build

CMake ≥ 3.22, C++20 compiler (Xcode 14+, Visual Studio 2022, GCC 11+). JUCE 8.0.4 is fetched automatically.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
ctest --test-dir build -C Release --output-on-failure
```
macOS / Xcode: `cmake -S . -B build-xcode -G Xcode` → open the project. Universal binary (arm64 + x86_64).
Local JUCE: `-DZEMLJA_JUCE_PATH=/path/to/JUCE`.

Results: `build/Zemlja_artefacts/Release/{VST3,AU,Standalone}`.
Demo: `build/ZemljaDemoRender_artefacts/Release/ZemljaDemoRender demo.wav`.

Linux deps: `libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libfreetype-dev libfontconfig1-dev`.

## Architecture (follows the original signal flow)

| Section | Controls |
|---|---|
| LFO | Rate 0.05–40 Hz, Delay 0–4 s, Sine / Saw-down / Square / Random (+Tri, Saw-up, Smooth), key trig |
| VCO MODULATOR | LFO mod, ENV-1 mod → VCO-1 / Both / VCO-2; PWM amount, source LFO / Manual / ENV-1 |
| VCO-1 | Cross mod (from VCO-2), Range 16'/8'/4'/2', Tri / Saw / Pulse / Square (+Sine) |
| VCO-2 | Sync to VCO-1, Range 16'–2' in semitones, Low Freq mode, Fine ±50 ct, Sine / Saw / Pulse / Noise (+Tri, Square) |
| MIX / HPF | Source mix VCO-1↔VCO-2; HPF 6 dB/oct |
| VCF | OTA 4-stage cascade −24 dB (zero-delay feedback, tanh, self-oscillation) or SVF −12 dB LP/HP; Env mod with ENV-1/ENV-2 select, LFO mod, Key follow 0–120 %, Drive |
| VCA | Level (ENV-2), LFO mod 0/1/2/3 |
| ENV-1 / ENV-2 | Analog RC ADSR, key follow; ENV-1 polarity normal/inverse |
| Assign | Solo (low-note priority), Unison, Poly 1, Poly 2 (previous releases cut), 1–16 voices |
| Arpeggio | Up / Down / U&D / Random / As played, range 1–4 oct, rate 1–20 Hz or host sync, gate, Hold |
| Performance | Volume, Master tune ±50 ct, polyphonic portamento (Off/On/Legato), Bender VCO/VCF, mod wheel LFO VCO/VCF |

Extensions: ENV-3, LFO-2, sub-oscillator, white/pink noise, chord memory (with learn), 8-slot mod matrix
(MPE Pressure / Slide / Pitch, Velocity, Wheel, Aftertouch, LFOs, ENVs, Key track, Random → 22 destinations,
amount ± and Auto/Uni/Bi polarity), vintage drift and per-voice variation, 1×/2×/4× oversampling,
master effects (distortion with 3-band EQ, BBD chorus I/II/I+II, delay with Tape/Digital/LoFi modes,
FDN reverb with decay time and low/high cut, tape saturation with tone and wow/flutter, stereo width).

MPE: lower or upper zone, 1–15 member channels, per-note bend / pressure / slide, configurable note & master
bend ranges, MCM zone messages, legacy (non-MPE) mode with channel & poly aftertouch.

Presets: 64-patch factory memory numbered 11–88 (8 banks × 8) like the original. Banks 1–4 recreate the classic
factory sounds by name (NEG SYNC … HARMONICA), voiced by ear since the original panel settings are not published;
banks 5–8 add bass, keys, pads/FX and MPE patches. Factory presets are read-only.

User memory: 320 presets = 5 banks (A–E) × 64 slots (11–88). WRITE saves (name + bank + slot; replacing an
occupied slot asks first); the preset menu also offers Rename, Move and Delete (with confirmation).
Each preset is one `*.zpreset` XML file, written atomically, in
- macOS: `~/Library/Application Support/ZEMLJA/Presets` (files from the 1.0 location `~/Library/ZEMLJA/Presets`
  are copied over automatically, originals are kept)
- Windows: `%APPDATA%\ZEMLJA\Presets`
- Linux: `~/.config/ZEMLJA/Presets`

They survive updates and can be copied between computers.

Plugin: MIDI learn (right-click any control), full state recall, zoom 50–150 %, two palettes.

## Platform status
Only platforms whose CI job (`.github/workflows/build.yml`) is green count as supported.
| Platform | Status |
|---|---|
| Linux x64 VST3/Standalone | CI (ubuntu-22.04): built, engine + plugin tests pass |
| Windows x64 VST3/Standalone | CI (windows-2022, VS 2022): built, engine + plugin tests pass |
| macOS universal AU/VST3/Standalone | CI (macos-15-intel, Xcode): built for arm64 + x86_64, tests pass on x86_64, `auval` passes |
| macOS on Apple Silicon (arm64 at run time) | built, not yet run — needs the Apple Silicon CI job or a test in Logic on the Mac mini |
| Host tests (Logic, Ableton, Bitwig, Reaper, FL) | not yet done |

Developer option: `-DZEMLJA_DEV_TOOLS=1` (compile definition) enables test hooks; never in release builds.

## Code layout
```
Source/Engine/        DSP, no GUI dependency (juce_audio_basics only)
  Params.h            single parameter table (ids, ranges, defaults, groups)
  DSP/                Oscillator (polyBLEP + sync), Filters, Envelope, Lfo, Oversampler
  FX/Effects.*        effect chain
  Voice.*             one voice: VCO-1/2 → mix → HPF → VCF → VCA, mod matrix
  SynthEngine.*       MPE instrument, key table, assigner, arpeggio, chord, render, FX
Source/Presets/       factory presets
Source/Plugin/        APVTS layout, preset manager
Source/UI/            theme, look & feel, controls
Source/PluginProcessor.*, PluginEditor.*
Tests/                engine tests (40) + plugin tests (29)
docs/AUDIT.md         technical audit and work log
Tools/DemoRender.cpp  offline MPE demo renderer
Resources/            logo, Montserrat Bold (OFL)
```

Real-time rules: all voices and buffers allocated in `prepare`; the audio thread reads parameters from
atomics into a snapshot, never locks or allocates; MIDI-learn values are handed to the message thread through
a lock-free FIFO.

"Jupiter-8" is a trademark of Roland Corporation; this product is not affiliated with or endorsed by Roland.
