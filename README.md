# SD-Verb

[English](README.md) | [日本語](README.ja.md)

SD-Verb is a 64-bit VST3 audio reverb plugin written in C++20 and JUCE 8. It implements nine reverb algorithms — Feedback Delay Network (FDN), Schroeder, plate, modulated, shimmer, spring, convolution, chamber, and room — combined with a synchronized gate and built-in reverb ducker.

## Features

- **Nine Reverb Algorithms**
  - **DENSE**: 8-channel Hadamard Feedback Delay Network using Fast Walsh-Hadamard Transform (FWHT).
  - **METAL**: 4 parallel comb filters followed by 2 series Schroeder allpass filters per channel, with a +23 sample offset on the right channel at 44.1 kHz base rate.
  - **PLATE**: 8-channel Hadamard FDN with shorter, more closely spaced delay lengths than DENSE (fast build-up, bright tail).
  - **MOD**: DENSE FDN with an LFO modulating the delay lengths (depth controlled by Mod Depth, rate by Mod Rate: `0.05 - 10 Hz`, default `0.3 Hz`).
  - **SHIMMER**: DENSE FDN with a pitch shifter in the feedback path (interval +12 / +7 / +19 semitones, amount controlled by Shimmer Amount).
  - **SPRING**: 4 parallel comb filters followed by 4 series dispersive allpass filters per channel, with slow delay modulation for a drippy retro character.
  - **CONV**: Zero-latency partitioned convolution (JUCE `juce::dsp::Convolution`) with built-in generated impulse responses (Room 0.8 s, Plate 1.2 s, Hall 2.0 s) or a user-loaded WAV / AIFF / FLAC file.
  - **CHAMBER**: 8-channel Hadamard FDN with shorter, more closely spaced delay lengths than DENSE (denser build-up, shorter tail).
  - **ROOM**: 8-channel Hadamard FDN with much shorter delay lengths than DENSE (small-room early reflections, short tail).
- **Input Conditioning**
  - Linearly interpolated pre-delay (`0.0 - 100.0 ms`).
  - 2nd-order Butterworth high-pass (`20 - 1000 Hz`, Q = 0.7071) and low-pass (`1000 - 20000 Hz`, Q = 0.7071) input filters.
## v1.3.0: Wet & Sync

- **BPM Sync (expanded)**: Pre-Delay rates extended with `1/4`, `1/2`, `1/8D`, `1/4D` (existing rates are unchanged). **Manual BPM** (`20 - 300 BPM`) is used when **Use Host BPM** is off or the DAW gives no BPM. **Decay Sync** makes the decay time follow the tempo: `60 / BPM x 10 s` (e.g. `140 BPM -> 4.29 s`); since v1.5.0 the cap is `10.0 s`, so `60 BPM` reaches the full `10 s`.
- **Wet EQ**: HPF (`20 - 1000 Hz`), LPF (`1000 - 20000 Hz`), and a `500 Hz` peaking cut/boost (`-24 - +6 dB`) applied to the Wet signal only, so the Dry signal is never coloured. The `500 Hz` cut follows the wiki guideline of cutting the low/mid band out of the reverb tail.
- **Early Reflections**: Four fixed taps (`5 / 11 / 19 / 29 ms`) mixed into the Wet signal (`0 - 100 %`). `0 %` is a true bypass.
- **Freeze**: Holds the tail already in the reverb core by muting the core input and holding the feedback at a `30 s` decay. Engage it after playing a chord or phrase; enabling it on an empty core produces silence. Not applied to `CONV` (the IR tail cannot be held by the core).
- **2-Stage Ducking**: In addition to the existing single-stage ducker, a second stage widens the tail further while ducking is active and applies a second, shallower duck on top.
- **L/R Delay**: Delays only the right Wet channel by `0 - 40 ms` (about `20 ms` is the wiki guideline for a stereo offset / doubling). `0 ms` is a bypass. Applied after Width, so the Dry signal is never delayed.

## v1.3.1: Performance

No new features and no sound change: every item below only skips work that cannot affect the output, verified by fingerprint tests against the v1.3.0 output (identical within 1%; MOD differs by ~1.4e-6 relative from the sine lookup table).

- **Tail-silence fast path (FDN / METAL / SPRING)**: once the input is silent and the output stays below `-100 dBFS` for longer than the longest delay line, the core is skipped and outputs silence. The first loud input after a silence resumes the core immediately, so no transient is lost. Silence runs ~85% faster.
- **Wet EQ / Early Reflections bypass**: Wet EQ at its default settings and Early Reflections at `0 %` skip their processing entirely (Wet EQ default ~86% faster, Early Reflections `0 %` ~50% faster).
- **Gate & ducker fast path**: with the gate off and Duck at `0`, the gain path is skipped while the envelope keeps being tracked, so enabling Duck later reacts exactly as before (~68% faster when idle).
- **MOD / SHIMMER**: modulation stops when Mod Depth is `0`; the SHIMMER pitch shifter is skipped when its effective gain is below `-60 dB` (MOD ~22% faster).
- **CONV**: user IR files are truncated to `2.0 s` (was `5.0 s`); built-in IRs are cached per sample rate and unselected IRs are never generated.
- **Freeze**: once the frozen tail falls below `-90 dBFS` for `0.5 s`, feedback computation stops until Freeze is switched off.
- **Denormals**: the audio thread runs under JUCE `ScopedNoDenormals` (hardware FTZ/DAZ); delay-line and filter state is zeroed once when the fast path first engages instead of a per-sample flush (a per-sample flush measured 10-25% slower).
- **Coefficient caching**: feedback gains, damping coefficients and filter coefficients are recomputed only when their parameters change; MOD / SPRING LFOs and the SHIMMER crossfade use a 2048-entry sine lookup table.

Measured on Linux (5 s @ 48 kHz, best of 5): DENSE `-15 %`, MOD `-22 %`, SPRING `-17 %`, METAL `-7 %`, silence `-85 %`. One honest regression: GateDucker with Duck at 50% is ~5% slower (the fast-path check on a `log10`-dominated loop).

## v1.3.2: REAPER Compatibility Fixes

Found by a REAPER compatibility check (pluginval all-pass, VST3 validation clean). No new features; no sound change except the two noted ranges.

- **M1 — Manual BPM now applies in the next block**: the Manual BPM value was run through a 5 ms `SmoothedValue` that was only advanced once per block in the FDN path, so a knob turn took ~240 blocks (~2.6 s at 512 samples) to reach Decay Sync / Pre-Delay Sync / Hold Sync. The smoother is removed; the raw parameter value is read directly in `processBlock` (the value only feeds block-constant sync values, so no per-sample smoothing is needed). Host BPM is unaffected.
- **L1 — Synced pre-delay cap raised from 500 ms to 2000 ms**: `120 BPM 1/4` is exactly 500 ms, so `60 BPM 1/4` (1000 ms) and `1/2` (2000 ms) were clipped to 500 ms and did not match the displayed note value. The cap is now 2000 ms, covering every note value down to 60 BPM and 1/4 notes down to 30 BPM. Cost: the pre-delay buffers grow to ~384k samples (~1.5 MB) per channel at 192 kHz, allocated once in `prepareToPlay()`. `20 BPM 1/2` (6000 ms) is still clamped.
- **L4 — State restore no longer notifies the host**: loading a user IR during `setStateInformation` (and the missing-file fallback to Hall) used `setValueNotifyingHost` on `ir_select`, which could record an unintended automation point in REAPER when a project is opened with automation write enabled. Restore now uses plain `setValue`; loading an IR from the editor still notifies the host.
- **L5 — Knob label fixed**: the Pre-Delay Rate knob was labelled `PRE-DLY`, the same as the Pre-Delay (ms) knob. It is now `PD-RATE`. The parameter names were already distinct, so REAPER's parameter list was unaffected.

Not fixed, by design: **L2** (mono-only tracks cannot load the plugin — stereo output is required by design), **L3** (CONV IR rebuilds are timer-driven, so offline bounces faster than real time can lag IR changes — a consequence of building IRs off the audio thread), **L6** (preset changes notify the host for all 41 parameters — standard JUCE behaviour).

## v1.4.0: Light Feature Additions

41 parameters (was 34). The 7 new parameters are appended after the existing 34, so the order and IDs of the existing parameters are unchanged and old saved states load with the new parameters at their defaults. Zero latency is unchanged. No DSP change at the new defaults: existing presets sound identical.

- **Ducking Threshold / Ratio / Release**: the ducker threshold (`-60 - 0 dB`, default `-36 dB`), ratio (`1 - 10`, default `1`), and release (`10 - 500 ms`, default `80 ms`) are now adjustable; attack stays fixed at `2.0 ms`. Ratio `1` reproduces the old behaviour exactly. The existing envelope follower is reused; no new DSP stage is added.
- **Output Limiter + Output Gain**: a soft limiter with a `-0.2 dBFS` ceiling (default `ON`) and output gain (`-24 - +12 dB`, default `0 dB`) are added at the output stage. With the limiter on, the `Width 200 %` case (wet RMS up about `+4 dB`) no longer exceeds `0 dBFS`. With the gain at `0 dB` and the limiter inactive, the output is unchanged.
- **Early / Late Balance + ER Size**: Early Reflections now have a balance (`0 - 100 %`, default `50 %`; `0 %` silences the ERs, `100 %` doubles their level) and a size factor (`0.5 - 2.0x`, default `1.0x`) that scales the four tap delays (`5 / 11 / 19 / 29 ms`). The ER Amount `0 %` bypass is unchanged.
- **A/B Slots + Mix Lock**: two A/B slots save and recall the full state (A/B buttons in the visualizer header), and Mix Lock keeps only Mix when switching presets. A/B recall restores state silently (no host notification), like the v1.3.2 L4 restore rule; preset changes still notify the host as before.

## v1.5.0: Band Decay, Diffusion, Chamber / Room, Tail Modes

47 parameters (was 41). The 6 new parameters are appended after the existing 41, so the order and IDs of the existing parameters are unchanged. Zero latency is unchanged. No DSP change at the new defaults: existing presets sound identical (verified bit-identical in ProcessorTest).

- **Decay range extended to 10 s**: Decay is now `0.05 - 10.00 s` (was `0.05 - 5.00 s`); Decay Sync is capped at `10.0 s` as well, so `60 BPM` reaches the full `10 s`. Old saved states need no migration: JUCE's `AudioProcessorValueTreeState` stores plain (denormalised) values, so an old `0.80 s` still loads as `0.80 s` under the new range (verified by `testV150DecayOldStateLoads`).
- **Band Decay**: separate Decay multipliers for the low (`<= 200 Hz`), mid, and high (`>= 2 kHz`) bands (`0.25 - 4.0x`, default `1.0x` each). The FDN feedback loop splits each line's output with 2nd-order Butterworth low-pass / high-pass filters (mid = input − low − high, so the three bands sum to the input exactly) and scales each band's feedback gain. The effective loop gain is clamped to `0.995`, so the bands cannot make the FDN diverge. When all three multipliers are `1.0`, the band path is skipped entirely and the output is bit-identical to before. Applies to the FDN cores only (`DENSE`, `PLATE`, `MOD`, `SHIMMER`, `CHAMBER`, `ROOM`); `METAL`, `SPRING`, and `CONV` ignore it (the knobs are hidden in those modes).
- **Diffusion**: FDN diffusion (`0 - 100 %`, default `100 %`). `100 %` is the full Hadamard mixing used before; `0 %` feeds each line back into itself only. The loop gain never exceeds the nominal gain, so the FDN stays stable. FDN cores only.
- **MOD Rate**: the MOD LFO rate (`0.05 - 10 Hz`, default `0.3 Hz`, the fixed rate used before). MOD mode only.
- **Chamber / Room**: two new algorithms appended after `CONV`, so the existing 7 modes keep their numbers and behaviour. `CHAMBER` reuses the FDN structure with shorter, more closely spaced delays than `DENSE` (denser build-up, shorter tail); `ROOM` uses much shorter delays (small-room early reflections, short tail).
- **Tail Mode**: `NORMAL` / `REVERSE` / `NONLIN` (default `NORMAL`). No lookahead, so latency stays at 0 samples. `REVERSE` suppresses the Wet while dry input is active and swells it up over ~150 ms after the dry stops, using the tail already in the core. `NONLIN` holds the Wet at full level for 40% of the Decay time after the dry stops (clamped to `50 ms - 2 s`), then cuts it in ~40 ms. Both are wet-envelope shapes applied after the Wet EQ, before the gate / width / mix stage, and work with the gate off; `NORMAL` is a pass-through. The dry-activity threshold is about `-34 dBFS` with a 50 ms release on the dry envelope.

- **UI**: the visualizer header no longer collides with MIX LOCK / A / B / preset (the `ENVELOPE SCOPE` badge is 120 px and the `(1.28s)` window length moved inside the scope, top right; every header element keeps at least a 6 px gap). The three columns are four equal-height rows (knobs are slightly smaller); the bottom strip has a `4. WET & SYNC` section header, a 12 px bottom margin, and a 10 px right margin. Auxiliary lines (scope dB grid, dividers, OFF button and combo outlines, knob track arcs and unreached dots) use a calm neutral grey (`borderLine`); the accent orange is reserved for current values, waveforms, and active buttons, in all four themes. The shape guide keeps ~14 px between the graph area and the L/R bar, and the sidebar honeycomb / 45-degree lines moved away from the `SD-Verb` logo.

- **Shared Sidechain Gate & Ducking**
  - Peak envelope follower (Attack: `1.0 ms`, Release: `50.0 ms`) shared by both the gate and the ducker.
  - 3-state gate (`OPEN`, `HOLD`, `SHUT`) with `-3.0 dB` hysteresis and `1.5 ms` re-open smoothing.
  - Tempo-synced hold duration (`1/32`, `1/16`, `1/8`, `1/4`, `1/16T`, `1/8D`) via DAW `AudioPlayHead` (falls back to `120.0 BPM` when unavailable) or free time in milliseconds.
  - Reverb ducker with adjustable threshold (`-60 - 0 dB`, default `-36.0 dB`), ratio (`1 - 10`, default `1`), and release (`10 - 500 ms`, default `80.0 ms`); Attack is fixed at `2.0 ms`.
- **Real-Time Audio Safety**
  - Delay buffers are pre-allocated up to `192 kHz` during `prepareToPlay()`. No dynamic memory allocation occurs on the audio thread.
  - Continuous parameters use `5.0 ms` smoothing and fractional delay lines use linear interpolation.
- **User Interface**
  - Aspect-ratio-locked resizable window (`720 x 560` default, scalable from `540 x 420` to `1440 x 1120`).
  - 4 color themes (`LIGHT` / `DARK` × `ORG` / `CYN`), saved with plugin state.
  - 160-point envelope scope (`8 ms` interval, `1.28 s` window), parameter-linked shape guide, and stereo width indicator.
  - Mode-specific controls appear only in their mode (Mod Depth in `MOD`, Shimmer Amount / Interval in `SHIMMER`, IR selector / file load / reverse in `CONV`).

## Convolution (CONV mode)

- **Built-in impulse responses**: `Room` (0.8 s), `Plate` (1.2 s), `Hall` (2.0 s) — exponentially decaying stereo noise generated in code, so CONV works with no file loaded.
- **User IR file**: click `LOAD IR` and select a WAV / AIFF / FLAC file (truncated to 2 seconds). The file path is stored in the plugin state; if the file is missing when a session is reloaded, the built-in Hall IR is used instead.
- **Size** trims the IR length (uses the first `10 - 100 %` of the IR). **Decay** applies an exponential fade (RT60 = Decay) to the IR. **Damping** is a low-pass filter applied to the wet output after convolution. **Lo-Fi** applies sample-rate reduction and quantization to the wet output. Pre-delay, input filters, gate, ducker, width, and mix work the same as in the other modes.
- **IR Reverse** reverses the IR before loading (reversed reverb swell). The Decay fade is applied before the reverse so the swell keeps its level.
- The convolution reports zero latency. IR rebuilds happen off the audio thread (a 15 Hz timer checks for parameter changes), so changing Size / Decay / IR selection never blocks audio.

---

## Terminology

- **FDN (Feedback Delay Network)**: A reverb topology that feeds delay-line outputs back into the inputs through a mixing matrix to generate high-density reverberation.
- **Schroeder Reverb**: A topology combining parallel comb filters and series allpass filters. In `METAL` mode, this produces audible metallic resonances on short decays.
- **Plate Reverb**: An FDN variant with shorter, more closely spaced delay lengths, giving a fast build-up and a bright, dense tail (the `PLATE` mode).
- **Shimmer Reverb**: A reverb whose feedback path contains a pitch shifter, so the tail rises in pitch on each pass (the `SHIMMER` mode; the shift amount is capped at long decays to keep the feedback loop stable).
- **Spring Reverb**: A topology of parallel combs followed by a series of dispersive allpass filters, emulating the drippy character of a physical spring tank (the `SPRING` mode).
- **Convolution Reverb**: A reverb produced by convolving the input with a recorded impulse response (IR). In `CONV` mode the IR is either one of the three built-in generated IRs or a user-loaded WAV / AIFF / FLAC file.
- **Reverb Ducking**: Automatic attenuation of the wet reverb signal while the dry input signal is present, reducing masking of the dry transient.
- **Gated Reverb**: A reverb configuration that holds the wet tail for a set duration and then rapidly attenuates it using a threshold-triggered gate.

---

## Parameters

| Parameter ID | Name | Range | Default | Description |
| :--- | :--- | :--- | :--- | :--- |
| `algo` | Mode | `DENSE`, `METAL`, `PLATE`, `MOD`, `SHIMMER`, `SPRING`, `CONV`, `CHAMBER`, `ROOM` | `DENSE` | Reverb algorithm selection (flushes delay buffers on switch) |
| `size` | Size | `10.0 - 100.0 %` | `35.0 %` | Room size scaling factor applied to internal delay lengths; in `CONV` mode it trims the IR length (first `10 - 100 %` of the IR) |
| `decay` | Decay | `0.05 - 10.00 s` | `0.80 s` | RT60 decay time; in `CONV` mode it applies an exponential fade (RT60 = Decay) to the IR |
| `pdly_sync` | Pre-Delay Sync | `OFF`, `ON` | `OFF` | Switches pre-delay between milliseconds and DAW tempo |
| `predelay` | Pre-Delay | `0.0 - 100.0 ms` | `10.0 ms` | Delay before input reaches the reverb core (`Pre-Delay Sync` OFF) |
| `pdly_rate` | Pre-Delay Rate | `1/64` .. `1/4D` | `1/32` | Note value for pre-delay when `Pre-Delay Sync` is `ON` (clamped to `2000 ms` since v1.3.2) |
| `damping` | Damping | `0.0 - 100.0 %` | `40.0 %` | Feedback loop high-frequency damping (`20 kHz` to `1 kHz`) |
| `in_hpf` | Low Cut | `20 - 1000 Hz` | `120 Hz` | Input 2nd-order Butterworth high-pass filter cutoff |
| `in_lpf` | High Cut | `1000 - 20000 Hz` | `12000 Hz` | Input 2nd-order Butterworth low-pass filter cutoff |
| `gate_enabled` | Gate Active | `OFF`, `ON` | `OFF` | Enables or bypasses the reverb gate |
| `gate_thresh` | Gate Thresh | `-60.0 - 0.0 dB` | `-24.0 dB` | Gate open threshold (close threshold is `-3.0 dB` below) |
| `gate_sync` | Hold Sync | `OFF`, `ON` | `OFF` | Switches gate hold time between milliseconds and DAW tempo |
| `gate_hold` | Hold Time | `0.0 - 500.0 ms` | `80.0 ms` | Gate hold duration when `Hold Sync` is `OFF` |
| `gate_rate` | Hold Rate | `1/32` .. `1/8D` | `1/16` | Note value for gate hold when `Hold Sync` is `ON` |
| `gate_rel` | Gate Rel | `5.0 - 300.0 ms` | `30.0 ms` | Gate release time after hold expires |
| `duck_amount` | Ducking | `0.0 - 100.0 %` | `0.0 %` | Attenuation depth applied to wet signal during dry input |
| `lofi_enabled` | Lo-Fi Feedback | `OFF`, `ON` | `OFF` | Applies sample-rate reduction and bit quantization inside the feedback loop |
| `width` | Width | `0.0 - 200.0 %` | `100.0 %` | Mid/Side stereo width of the wet signal. At `200 %` with uncorrelated L/R the wet RMS rises by about `+4 dB`; the output limiter (default `ON`, ceiling `-0.2 dBFS`) keeps it below `0 dBFS` |
| `mix` | Mix | `0.0 - 100.0 %` | `30.0 %` | Dry/Wet balance |
| `mod_depth` | Mod Depth | `0.0 - 100.0 %` | `0.0 %` | `MOD` mode only: depth of the delay-length modulation (0 to ~8 samples), at the Mod Rate |
| `shim_amount` | Shimmer Amount | `0.0 - 100.0 %` | `0.0 %` | `SHIMMER` mode only: amount of pitch-shifted signal fed back into the FDN. The effective gain is capped at long decays to keep the feedback loop stable, so the effect is subtler at long Decay values |
| `shim_interval` | Shimmer Interval | `+12`, `+7`, `+19` | `+12` | `SHIMMER` mode only: pitch shift interval in the feedback path |
| `ir_select` | Impulse Response | `Room`, `Plate`, `Hall`, `User File` | `Hall` | `CONV` mode only: which impulse response to use. `User File` uses the file loaded with `LOAD IR`; if no file is loaded it falls back to `Hall` |
| `ir_reverse` | IR Reverse | `OFF`, `ON` | `OFF` | `CONV` mode only: reverses the IR before loading (reversed reverb swell) |
| `bpm_manual` | Manual BPM | `20.0 - 300.0 BPM` | `120.0 BPM` | BPM used for tempo sync when `Use Host BPM` is off or the DAW gives no BPM |
| `bpm_host` | Use Host BPM | `OFF`, `ON` | `ON` | Use the DAW playhead BPM when available, otherwise fall back to Manual BPM |
| `decay_sync` | Decay Sync | `OFF`, `ON` | `OFF` | Decay follows the tempo: `60 / BPM x 10 s` (capped at `10.0 s`) |
| `wet_hpf` | Wet Low Cut | `20 - 1000 Hz` | `20 Hz` | Wet-only high-pass filter cutoff |
| `wet_lpf` | Wet High Cut | `1000 - 20000 Hz` | `20000 Hz` | Wet-only low-pass filter cutoff |
| `wet_mid` | Wet Mid 500Hz | `-24.0 - +6.0 dB` | `0.0 dB` | Wet-only peaking EQ at `500 Hz` |
| `er_amount` | Early Refl | `0.0 - 100.0 %` | `0.0 %` | Early reflections (`5 / 11 / 19 / 29 ms` taps) mixed into the Wet signal |
| `freeze` | Freeze | `OFF`, `ON` | `OFF` | Hold the tail already in the core (FDN / Schroeder cores; ignored in `CONV`) |
| `duck_mode` | Duck Mode | `Single`, `2-Stage` | `Single` | `2-Stage` adds a second duck and extra widening while ducking is active |
| `lr_delay` | L/R Delay | `0.0 - 40.0 ms` | `0.0 ms` | Right Wet channel delay offset (stereo offset / doubling) |
| `duck_thresh` | Duck Thresh | `-60.0 - 0.0 dB` | `-36.0 dB` | Ducker threshold (v1.4.0) |
| `duck_ratio` | Duck Ratio | `1.0 - 10.0` | `1.0` | Ducker ratio; `1` reproduces the old behaviour (v1.4.0) |
| `duck_release` | Duck Release | `10.0 - 500.0 ms` | `80.0 ms` | Ducker release time (v1.4.0) |
| `out_gain` | Out Gain | `-24.0 - +12.0 dB` | `0.0 dB` | Output gain, applied after Mix (v1.4.0) |
| `out_limit` | Out Limiter | `OFF`, `ON` | `ON` | Soft limiter at `-0.2 dBFS` ceiling on the output (v1.4.0) |
| `er_balance` | ER Balance | `0.0 - 100.0 %` | `50.0 %` | Early / Late balance; `0 %` silences the ERs, `100 %` doubles their level (v1.4.0) |
| `er_size` | ER Size | `0.5 - 2.0x` | `1.0x` | Scales the four ER tap delays (`5 / 11 / 19 / 29 ms`) (v1.4.0) |
| `decay_low` | Low Decay | `0.25 - 4.0x` | `1.0x` | Low-band (`<= 200 Hz`) Decay multiplier, FDN cores only (v1.5.0) |
| `decay_mid` | Mid Decay | `0.25 - 4.0x` | `1.0x` | Mid-band Decay multiplier, FDN cores only (v1.5.0) |
| `decay_high` | High Decay | `0.25 - 4.0x` | `1.0x` | High-band (`>= 2 kHz`) Decay multiplier, FDN cores only (v1.5.0) |
| `mod_rate` | Mod Rate | `0.05 - 10.0 Hz` | `0.3 Hz` | `MOD` mode only: LFO rate of the delay-length modulation (v1.5.0) |
| `diffusion` | Diffusion | `0.0 - 100.0 %` | `100.0 %` | FDN diffusion; `100 %` is the full Hadamard mixing, `0 %` is self-feedback only, FDN cores only (v1.5.0) |
| `tail_mode` | Tail Mode | `NORMAL`, `REVERSE`, `NONLIN` | `NORMAL` | Wet-envelope tail shape; no lookahead, latency stays 0 (v1.5.0) |

---

## Installation (Pre-built Binary for Windows x64)

1. Download `SD-Verb-Windows-x64.zip` from the GitHub Releases page and extract it.
2. Copy the `SD-Verb.vst3` folder to `C:\Program Files\Common Files\VST3\`.
3. In REAPER, open **Options -> Preferences -> Plug-ins -> VST** and click **Re-scan** (or restart REAPER).

---

## Factory Presets

Select presets from the top-right dropdown menu in the plugin window or from the DAW's VST3 preset list.

| # | Preset Name | Mode | Target / Behavior |
| :---: | :--- | :---: | :--- |
| 0 | `Default (Init)` | `DENSE` | Initial state (`Decay: 0.80 s`, `Mix: 30 %`) |
| 1 | `Main Lead - Tight Ducking` | `DENSE` | Main melodies; applies `55 %` ducking and `220 Hz` low-cut |
| 2 | `Main Lead - 1/16 Gate` | `DENSE` | Staccato / rhythmic melodies; `1/16` synced gate cuts tail per step |
| 3 | `Harmony / Backing - Wide` | `DENSE` | Harmonies and backing layers; `165 %` width and `300 Hz - 8.5 kHz` band-limited tail |
| 4 | `Vocal - Short Room + Duck` | `DENSE` | Vocals; `20 ms` pre-delay preserves consonant onset with `45 %` ducking |
| 5 | `Drum Snare - Gated Metal` | `METAL` | Snare and claps; metallic tail cut by a `120 ms` hold / `35 ms` release gate |
| 6 | `Drum Kit - Tight Room` | `DENSE` | Drum bus and percussion; `22 %` size and `0.38 s` decay |
| 7 | `SE / Synth Hit - Metallic Tail` | `METAL` | One-shot hits and sound effects; `78 %` size and `2.40 s` decay |
| 8 | `Main Lead - 1/16 Sync Pre-Delay` | `DENSE` | Rhythmic lead; `1/16` tempo-synced pre-delay with `40 %` ducking |
| 9 | `SE / Retro - Lo-Fi Metal` | `METAL` | Retro game / low-bitrate texture; `LO-FI` feedback with `1/16T` gated tail |
| 10 | `Vocal - Bright Plate` | `PLATE` | Vocals; bright plate tail with `15 ms` pre-delay and `30 %` ducking |
| 11 | `Pad - Modulated Hall` | `MOD` | Pads and sustained chords; `60 %` modulation depth over a `2.80 s` hall |
| 12 | `Pad - Shimmer +12` | `SHIMMER` | Pads and ambient layers; octave-up shimmer (`70 %` amount) over a `2.20 s` tail |
| 13 | `SE / Retro - Spring` | `SPRING` | Retro spring-tank character with `LO-FI` feedback |
| 14 | `Hall - Convolution` | `CONV` | Built-in Hall IR (2.0 s) with `15 ms` pre-delay |
| 15 | `Vocal - BPM Sync + Wet EQ` | `DENSE` | BPM-synced decay (`140 BPM`) and pre-delay (`1/16`), `500 Hz -6 dB` wet cut, `25 %` early reflections, 2-stage ducking, `20 ms` L/R delay |
| 16 | `Pad - Wide Early Tail` | `DENSE` | Wide pad tail with `40 %` early reflections and `20 ms` L/R delay (engage Freeze live to hold it) |

---

## Usage Examples

- **Tight Ambience with Ducking (Vocals / Rhythmic Cuts)**
  - `Mode`: `DENSE`, `Size`: `35 %`, `Decay`: `0.60 s`, `Ducking`: `60 %`, `Mix`: `30 %`
  - Preserves dry transient clarity during rapid phrases while filling gaps between notes.
## Usage Examples (v1.3.0)

- **BPM-Synced Reverb (Vocals / Leads)**
  - `Mode`: `DENSE`, `Decay Sync`: `ON`, `Manual BPM`: `140` (or Use Host BPM), `Pre-Delay Sync`: `ON`, `Pre-Delay Rate`: `1/16`, `Wet Mid 500Hz`: `-6 dB`, `Early Refl`: `25 %`, `Duck Mode`: `2-Stage`
  - Decay (`4.29 s` at `140 BPM`) and pre-delay follow the song tempo, the `500 Hz` cut keeps the tail out of the vocal midrange, and the second ducking stage keeps the tail clear of the lead.
- **Frozen Tail (Pads / Transitions)**
  - Play a chord, then switch `Freeze`: `ON`. The tail already in the core is held at a `30 s` decay while new input is muted. Switch it off to release the tail.

- **Tempo-Synced Gated Reverb (Percussion / Snare / Short Hits)**
  - `Mode`: `METAL`, `Size`: `50 %`, `Decay`: `1.50 s`, `Gate Active`: `ON`, `Gate Thresh`: `-24 dB`, `Hold Sync`: `ON`, `Hold Rate`: `1/16`, `Gate Rel`: `30 ms`
  - Cuts off the metallic tail precisely on the next sixteenth-note grid division.

## UI Controls

- **Double-click knob**: Resets the parameter to its default value.
- **`Shift + Double-click` / `Alt + Click` / Click value text**: Opens inline numeric input (accepts units such as `12k` or note values such as `1/16T`).
- **Right-click knob**: Opens the DAW host parameter context menu.
  - Bottom strip (v1.3.0): Manual BPM, Wet Low / High Cut, Wet 500 Hz, Early Refl, L/R Delay knobs, plus Freeze, Decay Sync, BPM Host/Manual toggles and the Duck Mode selector.
- **Top-right preset selector**: Switches between the 17 built-in presets and synchronizes with the host program list.
- **Mode selector (column 1)**: Switches between the 7 reverb algorithms. The controls below it change with the mode: `MOD` shows Mod Depth, `SHIMMER` shows Shimmer Amount and Interval, `CONV` shows the IR selector, `LOAD IR` file button, and `REVERSE` toggle.

---

## Building from Source (Windows x64)

### Requirements

- Windows 10/11 (x64)
- CMake 3.22 or later
- Visual Studio 2022 (or Build Tools for Visual Studio 2022) with C++20 toolset
- JUCE 8 placed in the `JUCE/` directory at the repository root

### Build Steps

```powershell
# Clone JUCE 8 if not already present
git clone --depth 1 --branch 8.0.9 https://github.com/juce-framework/JUCE.git JUCE

# Configure and build Release target (VST3)
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -- /nr:false /m:1
```

> Note: Passing `/nr:false /m:1` to MSBuild disables multi-node reuse, which avoids build hangs observed in some Visual Studio 2022 Build Tools environments.

### Output Artifacts

- **VST3**: `build/SDVerb_artefacts/Release/VST3/SD-Verb.vst3`

Copy `SD-Verb.vst3` to `C:\Program Files\Common Files\VST3\` to load it in a VST3-compatible DAW (such as REAPER).

---

## Project Structure

```text
.
├── .github/
│   └── workflows/
│       └── build.yml
├── .gitignore
├── CMakeLists.txt
├── LICENSE
├── README.md
├── README.ja.md
├── Resources/
│   └── Fonts/
│       ├── ChakraPetch-OFL.txt
│       ├── ChakraPetch-SemiBold.ttf
│       ├── EncodeSansExpanded-Black.ttf
│       └── OFL.txt
└── Source/
    ├── PluginEditor.cpp
    ├── PluginEditor.h
    ├── PluginProcessor.cpp
    ├── PluginProcessor.h
    ├── dsp/
    │   ├── FactoryPresets.h
    │   ├── FdnReverb.h
    │   ├── GateDucker.h
    │   └── RateTables.h
    └── ui/
        ├── RetroLookAndFeel.h
        └── VerbVisualizer.h
```

## License

- Plugin source code: [MIT License](LICENSE)
- Embedded fonts (`Encode Sans Expanded`, `Chakra Petch`): [SIL Open Font License 1.1](Resources/Fonts/OFL.txt) / [ChakraPetch-OFL.txt](Resources/Fonts/ChakraPetch-OFL.txt)
- Built with [JUCE](https://juce.com/) (refer to `JUCE/LICENSE.md` for JUCE licensing terms when redistributing binaries).
