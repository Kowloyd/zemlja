# ZEMLJA — Step 1: Project Audit

Date: 2026-12-15 · Code base: 6,600 lines C++20 · JUCE 8.0.4 · CMake ≥ 3.22
Status at audit: 40/40 engine tests and 21/21 plugin tests pass (Linux x64 build).

---

## 1. Summary

The project is in good structural shape: the DSP engine is cleanly separated from the
plugin and GUI, all parameters come from one table, and the audio thread is lock-free.
The main gaps for a production release are:

1. **Only Linux has actually been built and tested.** macOS (AU, Apple Silicon/Intel) and
   Windows have never been compiled. They are expected to work (pure JUCE, no OS code),
   but are **not verified**.
2. **User presets: 64 slots, not 300**, no rename, no confirmation on delete/overwrite,
   non-atomic file writes, and a **wrong storage folder on macOS** (`~/Library/ZEMLJA`
   instead of `~/Library/Application Support/ZEMLJA`).
3. **Gain staging has no headroom plan**: 8–16 voice chords at default settings can exceed
   0 dBFS at the output, and a default 10 % tape saturation colours every patch.
4. Several small real-time-safety and cleanliness issues (listed in §6).
5. The GUI needs the redesign requested in the brief (zoom range, +2U height, titles,
   buttons, knobs) — not started, per instructions.

---

## 2. Architecture

```
MIDI in ──► ZemljaProcessor ─┬─► MIDI-learn (CC → param, lock-free FIFO → message thread)
                             ├─► tempo/clock resolver (Host / MIDI clock / Internal)
                             └─► SynthEngine
                                  ├─ juce::MPEInstrument (zones, per-note expression, sustain)
                                  ├─ key table + HOLD latch
                                  ├─ assigner: SOLO / UNISON / POLY-1 / POLY-2, chord memory, arpeggio
                                  ├─ 16 pre-allocated Voice objects @ 1×/2×/4× oversampling
                                  │    VCO-1/VCO-2 (polyBLEP, sync, x-mod) → MIX → HPF → VCF → VCA
                                  │    ENV-1/2/3, LFO-1/2, 8-slot mod matrix, drift, variation
                                  ├─ half-band FIR decimation
                                  └─ master FX: Distortion → Chorus → Delay → Reverb → Tape → Width
```

| Layer | Files | Depends on |
|---|---|---|
| Parameter table | `Engine/Params.h` (156 params, X-macro) | nothing (plain C++) |
| DSP engine | `Engine/**` | `juce_audio_basics` only |
| Presets (factory) | `Presets/FactoryPresets.*` | Params.h |
| Plugin | `PluginProcessor.*`, `Plugin/ParameterLayout.*`, `Plugin/PresetManager.*` | juce_audio_processors |
| GUI | `PluginEditor.*`, `UI/**` | juce_gui_basics |
| Tests / tools | `Tests/*`, `Tools/DemoRender.cpp` | engine (+ plugin for plugin tests) |

**Thread model:** audio thread reads `std::atomic<float>*` from APVTS into a
`ParamSnapshot` once per block; no locks, no allocation in the engine after `prepare()`
(exceptions in §6). Presets, MIDI-learn writes and UI state run on the message thread.

---

## 3. Cross-platform status

| Target | Built | Tested | Notes |
|---|---|---|---|
| Linux x64 — VST3 + Standalone | ✅ | ✅ (headless + Xvfb) | Built with optional X11/ALSA features disabled because the build machine lacks those headers; a normal Linux machine with the dev packages needs no flags. |
| macOS Apple Silicon — AU/VST3/Standalone | ❌ | ❌ | CMake already produces universal (arm64 + x86_64) binaries. **Needs first build + `auval` on your Mac mini.** |
| macOS Intel | ❌ | ❌ | Same universal binary. |
| Windows x64 — VST3/Standalone | ❌ | ❌ | No Windows toolchain here. Expected issue: MSVC warning C4996 on `std::getenv` (debug hook, to be removed). |
| AAX | — | — | Not configured (needs Avid SDK + PACE signing). Not recommended now. |

Platform-specific code in the project: **none** (only JUCE abstractions). Platform-specific
build settings: macOS deployment target 11.0 + universal architectures (CMake only).
Proposed: a GitHub Actions matrix (macOS / Windows / Linux) so every platform is compiled
on every change — this is the only honest way to claim Windows/Linux support.

---

## 4. Presets

**Factory (65):** INIT + 64 patches numbered 11–88.
- Banks 1–4: the 32 names Roland lists as the original factory bank
  (NEG SYNC … HARMONICA). **The original panel settings are not published**; these are
  voiced by ear on our architecture and must not be described as exact reproductions.
- Banks 5–8: our own bass, keys, pads/FX and MPE patches.
- Compared with that name list, **nothing is missing**. No duplicates.
- Every factory patch renders without errors (automated test). **Not yet verified:** a full
  parameter-by-parameter round-trip (save → load → compare all 156 values) for every patch.

**User presets:**
| Requirement | Current | Gap |
|---|---|---|
| ≥ 300 presets | 64 slots (U11–U88) | **expand** (proposal: 5 banks × 64 = 320, or an unlimited list with 300+ tested) |
| Save / name / load | ✅ | — |
| Overwrite after confirmation | label "overwrite" only | **add confirmation dialog** |
| Delete after confirmation | deletes immediately | **add confirmation** |
| Rename | ❌ | **add** |
| Browse / organise | single menu list | **add browser (bank/folder view, search)** |
| Survive reopen / update | ✅ (outside install dir) | — |
| Correct OS folder | Win/Linux OK; **macOS wrong** (`~/Library/ZEMLJA`) | **move to `~/Library/Application Support/ZEMLJA`, migrate old files** |
| Safe writing | direct `writeTo` | **write temp file, then atomic replace** |
| Factory/user separation | ✅ | — |

---

## 5. Functional checks requested in the brief (measured, not assumed)

| Control | Result | Evidence (automated test) |
|---|---|---|
| LFO **SYNC** | ✅ follows host tempo; phase locks to song position; follows tempo changes; free-runs at tempo when transport stops | 1/4 @ 120 BPM = 2.000 Hz, @ 90 BPM = 1.500 Hz; phase 0.25 at ppq 0.25 |
| LFO **TRIG** | ✅ on: each note restarts its LFO; off: all notes share one free LFO | per-voice LFO value checks |
| VCO-2 **SYNC** | ✅ output repeats at VCO-1's period for +0/+7/+19 st, no instability | period residual −25 … −30 dB |
| VCO-2 **LOW F** | ✅ fixed sub-audio rate (0.6 Hz at range 0), not keyboard-tracked; muted in the mix, used as cross-mod source (as on the original) | same Hz on C2 and C6 |
| ENV-1 **KEY FLW** | ✅ times halve per 2 octaves up (C2 0.67 s, C4 0.34 s, C6 0.17 s) | decay-time test |
| ENV-2 **KEY FLW** | ✅ independent of ENV-1 | decay-time test |
| Sustain pedal | ✅ holds and releases | CC64 test |
| **LEGATO** | **Exists and is in the GUI** (LED switch next to HOLD in ASSIGN MODE). **It only acts in SOLO mode** (no envelope retrigger on overlapping notes). It has no effect in UNISON/POLY. Portamento's "LEG" mode is a separate feature. | code review |

Legato — decision needed: (a) keep SOLO-only and restyle it as a proper backlit button, or
(b) also add a mono-UNISON legato behaviour. I recommend (a) + a tooltip; (b) only if wanted.

---

## 6. DSP & code findings

**Audio quality / gain staging**
- **Headroom:** no voice-count normalisation. Expected peak per voice ≈ −6 dBFS; dense
  8–16 voice chords at master −6 dB can pass 0 dBFS. *Fix:* fixed −6…−9 dB voice bus
  trim + master default re-balanced (no limiter, per the brief). Needs measurement sweep.
- **Default colouring:** `Tape Drive` default 0.1 and `VCF Drive` default 0.2 saturate every
  patch slightly. Intended character, but it is "hidden" saturation → propose default 0 for
  Tape on INIT and keep per-preset values.
- **Voice stealing:** a stolen voice restarts from its current envelope level without a
  fade; pitch jumps can click at high polyphony. *Fix:* 2–3 ms steal fade.
- Oversampling change at runtime resets the decimator → one small click (acceptable,
  document).
- Waveform/range switches change instantly (hardware-like); can click on sustained notes.

**Real-time safety**
- `juce::MPEInstrument` grows its internal note array on first use → **one allocation on the
  audio thread** the first time many notes play. *Fix:* warm-up in `prepare()`.
- MIDI out: `midi.swapWith (midiOutBuffer)` hands our pre-sized buffer to the host and takes
  the host's; the next block may allocate. *Fix:* copy instead of swap.
- `getStateInformation` reads the ValueTree while the GUI may write UI properties
  (zoom/palette) → theoretical race in some hosts. *Fix:* keep UI props in atomics.

**Code cleanliness**
- Debug hook `ZEMLJA_PAGE` env var in the editor (remove; also triggers MSVC warning).
- `Voice::releaseOrderCounterHint` public field (refactor into `release (order)`).
- Legacy internal names (`g8`, `G8_*` options, folder "Ganymede8", theme variable `petrol`)
  — harmless, rename for clarity.
- README out of date in places (macOS preset path, palette names).
- Delete/overwrite of user presets without confirmation (see §4).

**Verified OK:** oscillator anti-aliasing (polyBLEP incl. sync; worst alias −37 dB for a 2.6 kHz saw at 1×),
filter self-oscillation bounded, all 65 presets stable with MPE gestures, 44.1–192 kHz ×
1/2/4× oversampling, DC blocking, denormal protection, reverb RT60 accuracy, delay modes,
MIDI clock in/out, MIDI thru/arp out, MIDI learn persistence, state save/restore.
CPU: 16 voices + all FX ≈ 12 % of one core (cloud x64 core).

---

## 7. GUI — current state vs. brief

| Brief | Current | Change |
|---|---|---|
| Height +2U | 5U ratio (1302 × 600) | 7U ratio → **1302 × 839** |
| Zoom 50–150 % | 75–200 % | change range |
| Upper modules in 3 rows | 1 row (2 sub-rows) | redesign |
| Titles without boxes | filled strips | **proposal → your approval** |
| Knobs like reference photo | modern knurled | redesign (black fluted, pointer dot, engraved scale) |
| Pale-yellow backlit buttons & dropdowns | pearl/cashmere | redesign |
| Header: logo = ZEMLJA height, thin subtitle | logo larger than wordmark | redesign |

---

## 8. Proposed order (from the brief)

1. ✅ Audit (this document)
2. Architecture clean-up: remove debug hooks, RT-safety fixes, CI build matrix, rename internals
3. Preset system: 300+ user presets, rename/delete/overwrite confirmation, browser, macOS path migration, atomic writes, full round-trip test
4. **GUI design proposal for titles → wait for approval**
5. GUI implementation
6. Functional verification (extended)
7. DSP validation: gain-staging sweep, steal fade, distortion audit
8. Cross-platform builds (your Mac for AU/Apple Silicon; CI for Windows/Linux)
9. Final delivery

---

## 9. Work log

### Step 2 — Architecture (done, 2026-12-15)
- Internal names unified: namespace `zemlja`, CMake options `ZEMLJA_*`, test target `ZemljaEngineTests`, project folder `Zemlja`.
- Debug hook `ZEMLJA_PAGE` compiled only with `ZEMLJA_DEV_TOOLS` (never in release).
- `Voice::release (order)` replaces the public counter field.
- MIDI out: copied into the host buffer instead of swapped (our pre-sized buffer stays ours).
- UI zoom/palette/preset name kept in atomics / a lock and written to the state only when the host asks → no
  ValueTree writes from the GUI while a host thread serialises.
- Zoom range now 50–150 % (brief). Layout redesign itself is Step 5.
- CI matrix added (`.github/workflows/build.yml`: macOS universal + auval, Windows x64, Linux x64). **Not yet run** —
  needs the repository on GitHub.
- Known and accepted for now: `juce::MPEInstrument` (JUCE's own MPE tracker) may grow its note array the first
  time many notes are held. Removing it means writing our own MPE tracker; proposed only if Logic/AU testing
  shows any issue.

### Step 3 — Presets (done, 2026-12-15)
- User memory 320 slots (A11–E88), rename, move, delete with confirmation, overwrite with confirmation,
  atomic writes, readable error messages, unreadable files skipped (never deleted).
- macOS folder corrected + one-time migration (copy only).
- INIT has no tape saturation; every factory patch keeps the old 10 % explicitly.
  **Audio check:** all 64 factory patches render bit-identical to the previous build; only INIT changed.
- Tests: all 65 factory presets restore all 156 parameters; randomised user round-trip; 320-slot fill
  (rescan 17 ms, load 0.3 ms); persistence across instances; overwrite protection; migration safety.
- Browsing today: preset menu by factory bank and user bank A–E with counts. A dedicated browser panel is part of
  the GUI redesign (Step 5).

### Step 4 — Title design (approved: option A, engraved lettering) — 2026-12-15

### Step 5 — GUI implementation (done, 2026-12-15)
- 7U proportion (1302 × 839 base, +2U), zoom 50–150 % via one transform (proportions identical at every size;
  corner-resize limited to the same range).
- Header: logo + ZEMLJA (Montserrat ExtraBold, ink height scaled to exactly the logo height), thin
  POLYPHONIC MPE SYNTHESIZER (Montserrat Light), "by fiftONE³".
- Upper section in three rows: LFO · VCO MODULATOR · VCO-1 · VCO-2 / MIX · HPF · VCF · VCA / ENV-1 · ENV-2,
  engraved titles with rules (no boxes), captions printed above knobs.
- Knobs: black fluted skirt, cap, white dot, engraved tick scale lit up to the value.
- Pale-yellow backlit buttons, switches and dropdowns (lit = active, dim = inactive, black lettering);
  all switches one size; arpeggio and assign rows on a fixed 6/4-slot grid.
- Lower section: PERFORMANCE narrower with smaller mod wheel; ARPEGGIO + ASSIGN MODE stacked;
  MASTER EFFECTS enlarged (Delay / Distortion + Tape / Chorus + Reverb); MOD MATRIX · MPE/MIDI · EXTEND narrower.
- LEGATO shown as a backlit button next to HOLD (SOLO-mode function, as reported in the audit).
- Fonts embedded: Montserrat ExtraBold / SemiBold / Light (OFL licence included).
- Test: every one of the 156 parameters is bound to exactly one control (no hidden parameters, no dummy controls);
  snapshots at 50 / 100 / 150 % verified.

## Step 7 – DSP validation (measured, `ZemljaDspReport` + `ZemljaEngineTests`)

| Measurement | Result | Verdict |
|---|---|---|
| 8-note chord, all 65 presets | worst −1.9 dBFS (INIT), 0 above 0 dBFS | OK |
| 16-note chord, all 65 presets | worst +0.4 dBFS (INIT), 1 above 0 dBFS | proposal A |
| THD VCO‑1 sine, drive 0 / 0.2 | −40.1 / −32.3 dB | character |
| THD VCO‑1+VCO‑2, drive 0.2 | −22.0 dB | proposal B |
| Voice steal transient | 1.6× steady state | inaudible, no change |
| DC at output | −75.8 dBFS | OK |
| 20 s tail render | 96 ms | no denormals |
| Allocations in audio path after warm-up | 0 | OK (new test) |
| Block sizes 1/7/64/512/2048 | same level < 0.2 dB | OK (new test) |
| Sample-rate change 44.1 → 96 kHz live | stable | OK (new test) |
| CPU 16 voices + all FX | 11 % of one core | OK |

Prototype (not kept): VCF input 0.35 → 0.20 with make-up gain lowers THD by ~9 dB
(dual osc −22 → −30 dB) but raises the 16-voice INIT peak to +1.3 dBFS. Reverted;
awaiting approval because it changes the sound of every preset.
No DSP code was changed in Step 7.

**Approved and applied (proposal A):** INIT master default −6 → −7 dB. Factory patches
11–88 keep −6 dB explicitly; demo and 10-preset tour renders are byte-identical to before.
16-note INIT peak now −0.6 dBFS, 0/65 presets above 0 dBFS. Proposal B rejected: the
filter saturation stays as part of ZEMLJA's character.


## Step 8 – Cross-platform builds (GitHub Actions, repo Kowloyd/zemlja)

- Linux (ubuntu-22.04, Ninja): build OK, ZemljaEngineTests + ZemljaPluginTests pass.
- Windows (windows-2022, Visual Studio 17 2022): build OK, both test suites pass.
- macOS (macos-15-intel, Xcode, universal arm64 + x86_64): build OK, both test suites
  pass (x86_64), `auval -v aumu Zmlj Ff13` → AU VALIDATION SUCCEEDED.
- macOS arm64 runner (macos-15): repeatedly not assigned by GitHub (capacity); the
  Intel job was added so macOS is covered. arm64 slice compiled but not executed yet.
- macos-14 runner is retired; workflow moved to macos-15.
- Open: run on Apple Silicon (Mac mini, Logic/auval), DAW host tests, 84 compiler
  warnings (unused fields, float ==) to clean in Step 9.
