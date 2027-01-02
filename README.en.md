# SD-Verb

[日本語](README.md) | [English](README.en.md)

SD-Verb is a 64-bit VST3 reverb plugin with 9 reverb algorithms, a tempo-synced gate, and a 2-stage ducker.

- **Format**: VST3 (64-bit)
- **Supported OS**: Windows 10 / Windows 11 (x64)
- **Framework**: JUCE 8 (C++20)
- **Version**: 1.6.5
- **License**: MIT License (plugin source code). The VST3 binary built with JUCE 8 is distributed under the AGPLv3 terms (see "License")

## Features

- **9 reverb algorithms**
  - `DENSE`: 8-channel FDN reverb using the Fast Walsh-Hadamard Transform (FWHT).
  - `METAL`: Schroeder-type reverb with 4 parallel comb filters and 2 series allpass filters per channel (a +23 sample offset on the right channel at a 44.1 kHz base rate).
  - `PLATE`: 8-channel FDN with shorter, more closely spaced delay lengths than `DENSE`.
  - `MOD`: `DENSE` FDN with an LFO modulating the delay lengths (`Mod Depth`, `Mod Rate: 0.05-10.0 Hz`).
  - `SHIMMER`: 8-channel FDN with a pitch shifter in the feedback path (`+12` / `+7` / `+19` semitones).
  - `SPRING`: Spring-style reverb with 4 parallel comb filters and 4 series dispersive allpass filters, with modulation.
  - `CONV`: Zero-latency partitioned convolution (3 built-in IRs: `Room 0.8 s`, `Plate 1.2 s`, `Hall 2.0 s`, or a user-loaded WAV / AIFF / FLAC file up to `2.0 s`, with reverse support). If the user IR file saved in a project no longer exists when the project loads, the plugin falls back to the built-in Hall IR and shows the missing file name in the UI.
  - `CHAMBER`: 8-channel FDN with a dense build-up and a shorter tail.
  - `ROOM`: 8-channel FDN with short delay lengths for small spaces.
- **Band Decay, Diffusion, Tail Mode, Early Reflections**
  - In the FDN algorithms (`DENSE`, `PLATE`, `MOD`, `SHIMMER`, `CHAMBER`, `ROOM`), the Decay multiplier for each band (low: `200 Hz` and below, mid, high: `2 kHz` and above) can be set to `0.25-4.0x`, and the matrix diffusion (`Diffusion: 0-100 %`) can be set.
  - Tail Mode (`NORMAL`, `SWELL`, `NONLIN`) shapes the envelope with no lookahead and 0 samples of latency.
  - `Early Reflections` (4 taps `5 / 11 / 19 / 29 ms`, with `ER Balance` and `ER Size` adjustment) and `L/R Delay` (delays only the right Wet channel by `0-40 ms`) are included.
- **Input / Wet EQ and tempo sync**
  - 2nd-order Butterworth HPF / LPF on the input, and HPF / LPF plus a peaking EQ (`-24 to +6 dB`, frequency `100-5000 Hz`, default `500 Hz`) on the Wet path.
  - `Pre-Delay` (sync up to `2000 ms`), `Gate Hold`, and `Decay` (`60 / BPM x note value`, capped at `10.0 s`) can sync to the DAW tempo or `Manual BPM` (`20-300 BPM`). The `Decay` note value is one of `1/4`, `1/2`, `1 Bar`, `2 Bars`, `10 Beats`, `4 Bars`. The default `10 Beats` is the same number of seconds as the old `60 / BPM x 10 s` rule.
- **Shared sidechain gate, ducking, Freeze**
  - Gate (`-3.0 dB` hysteresis, 3 states `OPEN / HOLD / SHUT`) and ducker (`Threshold`, `Ratio` as a true dB ratio, `Release`, `Single / 2-Stage` mode). `Ratio 1.0` is no reduction, and `2-Stage` is a two-stage release (closes fast, returns 4x slower). There is no widening while ducking.
  - The detection signal is the dry input by default; setting `Trigger Source` to `External` takes it from the external sidechain input (VST3 channels 3/4). A mono sidechain is detected as L = R. With no sidechain connected, `External` falls back to the dry input, and the trigger display reads `TRIG: EXT (INT)` while falling back.
  - `Freeze` stops new input to the core and holds the reverb already in the core at a `Decay` of 30 s. In `CONV`, `Freeze` is returned to 0 as a host parameter (the IR tail cannot be held by the core).
- **Real-time processing and output protection**
  - Zero latency (0 samples PDC), no dynamic memory allocation on the audio thread, `5.0 ms` parameter smoothing, and an output limiter (ceiling `-0.2 dBFS`). The limiter detects sample peaks, not true peaks. No lookahead is used, so the latency stays at 0 samples.
  - Mono output folds the stereo mix to `0.5 * (L + R)`.
  - On host bypass, the reverb tail fades out over about `100 ms` before the internal state is reset. Un-bypassing mid-fade resumes the remaining tail. Bypassing also clears the envelope scope display.
  - Fixed-aspect-ratio resize (base `800 x 524 px`, minimum `680 x 445 px`, maximum `1600 x 1048 px`), a Monitor Deck (reverb envelope diagram `EFFECTIVE SHAPE` plus live `DRY / WET / GR` meters, gate state lamps, and `LIM` indicator), and a clickable signal flow strip (`FLOW`).
- **Display and fonts**
  - The color scheme is a fixed Light / Orange palette with no theme switching.
  - The embedded fonts are Audiowide (display) and Share Tech Mono (numeric).
- **A/B comparison slots and Mix Lock**
  - Two A/B slots store the full current parameter state and switch between them for comparison. Recalling a slot notifies the host only for parameters that changed, through the same path as preset apply (at most 54 for slots saved in v1.6.2; fewer for slots saved by earlier versions, which hold fewer parameters). Recalling A/B during automation playback is overwritten by the next automation point.
  - The A/B slot contents and the active slot are included in the project save and restored on load. Older saves without A/B data load with empty slots.
  - Mix Lock keeps only the Mix value when switching presets.

## Glossary

- **FDN (Feedback Delay Network)**: A reverb method that mixes the outputs of multiple delay lines through a matrix and feeds them back to the inputs to generate reverberation.
- **Schroeder Reverb**: A reverb method that combines parallel comb filters and series allpass filters to generate reverberation.
- **Convolution Reverb**: A reverb method that reproduces the reverberation of a space by convolving the input signal with a recorded or generated impulse response (IR).
- **Reverb Ducking**: A process that lowers the gain of the wet reverb signal while the dry signal is present, reducing overlap between dry and wet.
- **Gated Reverb**: A reverb configuration that holds the wet tail for a set hold time after the input falls below a threshold, then cuts it off over a set release time.
- **Diffusion**: The amount of mixing between delay lines in the FDN feedback matrix. A larger value gives a denser reverb.
- **FWHT (Fast Walsh-Hadamard Transform)**: An orthogonal matrix mixing method for 8 channels computed with additions and subtractions instead of multiplications.
- **PDC (Plugin Delay Compensation)**: Reporting internal processing latency to the DAW so playback stays aligned with other tracks. This plugin introduces 0 samples of latency.
- **Hysteresis**: A gap between the gate open and close thresholds (`-3.0 dB` in this plugin) to prevent rapid toggling near the threshold.
- **Sample Peak / True Peak**: Sample peak is the maximum absolute discrete sample value; true peak is the interpolated continuous-waveform peak measured with oversampling.
- **dB Ratio (Ducker Ratio)**: Gain reduction computed as `excess dB x (1 - 1 / Ratio)`. For example, `+6 dB` above threshold with `Ratio 2.0` reduces the wet signal by `-3 dB`.
- **Equal-Power Fade / Uncorrelated**: An equal-power fade uses `cos` / `sin` curves to avoid the level dip at the midpoint when crossfading two uncorrelated signals.

## Usage

1. Select a reverb method from the 9 modes in the algorithm menu at the top of `1. SPACE CORE`. Mode-specific parameters (`MOD`, `SHIMMER`, `CONV`) are shown only when their mode is selected.
2. Adjust the basic space characteristics with `Size`, `Decay`, `Damping`, and `Pre-Delay`.
3. If needed, set the Wet EQ, early reflections, L/R Delay, Mix Law, or tempo sync in `4. WET EQ, EARLY REFLECTIONS & SYNC` at the bottom.
4. Click a block in the `FLOW` strip to temporarily highlight its corresponding section header.

### Screen operations

| Operation | Action |
| :--- | :--- |
| Drag / mouse wheel | Change the parameter value |
| `Shift` + drag | Fine adjustment (10x the drag distance is needed for a full sweep) |
| Double-click | Reset the knob to its default value |
| `Alt` + click / `Shift` + double-click / click the value field | Direct numeric input from the keyboard (accepts notations such as `12k` and `1/16T`) |
| Right-click (knob) | Show the DAW host parameter menu |
| `A` / `B` buttons | Switch A/B slots. Stores and recalls the state, notifying the host for each parameter on recall |
| `MIX LOCK` button | Keep the Mix value fixed when switching presets |
| Drag the bottom-right corner of the window | Resize while keeping the aspect ratio (`800:524`) |

## Parameters

All 54 parameters support DAW automation and project save.

| Parameter ID | Name | Range / Options | Default | Description |
| :--- | :--- | :--- | :--- | :--- |
| `algo` | Mode | `DENSE`, `METAL`, `PLATE`, `MOD`, `SHIMMER`, `SPRING`, `CONV`, `CHAMBER`, `ROOM` | `DENSE` | Reverb algorithm selection. Switches inside the FDN family (`DENSE` / `PLATE` / `MOD` / `SHIMMER` / `CHAMBER` / `ROOM`) keep the tail and change the delay lengths continuously over a few ms. This tracking also applies when `Size` / `Decay` are moved, not only on algorithm switches, so the read positions follow about 3 ms behind. Switches that change topology (FDN <-> Schroeder <-> `CONV`) fade the wet out with an equal-power fade of about `8 ms` before switching; the dry signal is never muted |
| `size` | Size | `10.0 - 100.0 %` | `35.0 %` | Room size scaling (in `CONV`, the IR length used, `10-100%`) |
| `decay` | Decay | `0.05 - 10.00 s` | `0.80 s` | Reverb decay time (RT60). In `CONV` it is applied to the IR as a `10^(-3t/Decay)` envelope, multiplied with the IR's own decay, so the shorter of the two sets the tail length |
| `pdly_sync` | Pre-Delay Sync | `OFF` / `ON` | `OFF` | Switch pre-delay between milliseconds and tempo sync |
| `predelay` | Pre-Delay | `0.0 - 100.0 ms` | `10.0 ms` | Pre-delay time when sync is off |
| `pdly_rate` | Pre-Delay Rate | `1/64` - `1/4D` | `1/32` | Note value for pre-delay when sync is on (capped at `2000 ms`) |
| `damping` | Damping | `0.0 - 100.0 %` | `40.0 %` | High-frequency damping in the feedback loop |
| `in_hpf` | Low Cut | `20 - 1000 Hz` | `120 Hz` | Input 2nd-order Butterworth HPF |
| `in_lpf` | High Cut | `1000 - 20000 Hz` | `12000 Hz` | Input 2nd-order Butterworth LPF |
| `gate_enabled` | Gate Active | `OFF` / `ON` | `OFF` | Enable the gate |
| `gate_thresh` | Gate Thresh | `-60.0 - 0.0 dB` | `-24.0 dB` | Threshold at which the gate opens |
| `gate_sync` | Hold Sync | `OFF` / `ON` | `OFF` | Switch gate hold time between milliseconds and tempo sync |
| `gate_hold` | Hold Time | `0.0 - 500.0 ms` | `80.0 ms` | Gate hold time when sync is off |
| `gate_rate` | Hold Rate | `1/32` - `1/8D` | `1/16` | Note value for gate hold when sync is on |
| `gate_rel` | Gate Rel | `5.0 - 300.0 ms` | `30.0 ms` | Time for the gate to close |
| `duck_amount` | Ducking | `0.0 - 100.0 %` | `0.0 %` | Wet attenuation while dry input is present |
| `lofi_enabled` | Lo-Fi Feedback | `OFF` / `ON` | `OFF` | Sample-rate reduction and bit quantization in the feedback loop |
| `width` | Width | `0.0 - 200.0 %` | `100.0 %` | Mid/Side stereo width of the wet signal |
| `mix` | Mix | `0.0 - 100.0 %` | `30.0 %` | Dry/wet mix ratio (mix law is `mix_law`) |
| `mod_depth` | Mod Depth | `0.0 - 100.0 %` | `0.0 %` | Modulation depth, `MOD` mode only |
| `shim_amount` | Shimmer Amount | `0.0 - 100.0 %` | `0.0 %` | Pitch-shifted feedback amount, `SHIMMER` mode only (`100 %` is the most the current `Size` / `Decay` allows; the stability cap never lets the effective gain exceed it) |
| `shim_interval` | Shimmer Interval | `+12` / `+7` / `+19` | `+12` | Pitch shift interval in semitones, `SHIMMER` mode only |
| `ir_select` | Impulse Response | `Room`, `Plate`, `Hall`, `User File` | `Hall` | IR selection, `CONV` mode only |
| `ir_reverse` | IR Reverse | `OFF` / `ON` | `OFF` | IR reverse, `CONV` mode only |
| `bpm_manual` | Manual BPM | `20.0 - 300.0 BPM` | `120.0 BPM` | Tempo used when set manually or when the host BPM is unavailable |
| `bpm_host` | Use Host BPM | `OFF` / `ON` | `ON` | Enable use of the DAW host BPM |
| `decay_sync` | Decay Sync | `OFF` / `ON` | `OFF` | Decay tempo sync (`60 / BPM x note value`, capped at `10.0 s`; the note value is `decay_rate`) |
| `wet_hpf` | Wet Low Cut | `20 - 1000 Hz` | `20 Hz` | Wet-only high-pass filter |
| `wet_lpf` | Wet High Cut | `1000 - 20000 Hz` | `20000 Hz` | Wet-only low-pass filter |
| `wet_mid` | Wet Mid | `-24.0 - +6.0 dB` | `0.0 dB` | Wet-only peaking EQ (frequency is `wet_mid_freq`) |
| `wet_mid_freq` | Wet Mid Freq | `100 - 5000 Hz` | `500 Hz` | Wet Mid peaking EQ frequency (the old fixed `500 Hz` is the default) |
| `er_amount` | Early Refl | `0.0 - 100.0 %` | `0.0 %` | Early reflections (4 taps) mix amount |
| `freeze` | Freeze | `OFF` / `ON` | `OFF` | Hold the reverb tail in the core. Returns to 0 in `CONV` (as a host parameter) |
| `duck_mode` | Duck Mode | `Single` / `2-Stage` | `Single` | Ducking stage count. `2-Stage` is a two-stage release (closes fast, returns 4x slower). It does not widen the tail |
| `lr_delay` | L/R Delay | `0.0 - 40.0 ms` | `0.0 ms` | Right-channel Wet signal delay time |
| `duck_thresh` | Duck Thresh | `-60.0 - 0.0 dB` | `-36.0 dB` | Ducker threshold |
| `duck_ratio` | Duck Ratio | `1.0 - 10.0` | `1.0` | Ducker ratio (a true dB ratio: the excess over the threshold is reduced by `(1 - 1 / Ratio)`. `1.0` is no reduction) |
| `duck_release` | Duck Release | `10.0 - 500.0 ms` | `80.0 ms` | Ducker release time (the second stage of `2-Stage` returns 4x slower) |
| `out_gain` | Out Gain | `-24.0 - +12.0 dB` | `0.0 dB` | Output gain after Mix |
| `out_limit` | Out Limiter | `OFF` / `ON` | `ON` | Soft limiter with a `-0.2 dBFS` ceiling (sample-peak detection, not true peak; no lookahead, 0 samples latency) |
| `er_balance` | ER Balance | `0.0 - 100.0 %` | `50.0 %` | Early / Late balance |
| `er_size` | ER Size | `0.5 - 2.0` | `1.0` | Early reflection tap delay multiplier |
| `decay_low` | Low Decay | `0.25 - 4.0` | `1.0` | Low-band (`200 Hz` and below) Decay multiplier (FDN only) |
| `decay_mid` | Mid Decay | `0.25 - 4.0` | `1.0` | Mid-band Decay multiplier (FDN only) |
| `decay_high` | High Decay | `0.25 - 4.0` | `1.0` | High-band (`2 kHz` and above) Decay multiplier (FDN only) |
| `mod_rate` | Mod Rate | `0.05 - 10.0 Hz` | `0.3 Hz` | LFO rate, `MOD` mode only |
| `diffusion` | Diffusion | `0.0 - 100.0 %` | `100.0 %` | FDN matrix diffusion (FDN only) |
| `tail_mode` | Tail Mode | `NORMAL`, `SWELL`, `NONLIN` | `NORMAL` | Wet tail envelope shaping mode (`SWELL` suppresses the wet while dry input is active and swells it up after the dry stops; it does not time-reverse anything) |
| `trig_source` | Trigger Source | `Internal`, `External` | `Internal` | Gate/ducker detection signal (`External` is sidechain input channels 3/4; a mono sidechain is detected as L = R; falls back to dry input when unconnected and shows `TRIG: EXT (INT)` on screen) |
| `nonlin_hold_ms` | Nonlin Hold | `50 - 2000 ms` | `320 ms` | Hold time of the `NONLIN` tail mode (not linked to `Decay`). The editor knob is only shown in FDN modes when `NONLIN` is selected (in `CONV`, edit it from the host / automation only) |
| `er_source` | ER Source | `Dry`, `Filtered` | `Dry` | Early-reflections tap source (`Filtered` is the dry signal through the input Low/High Cut, without pre-delay) |
| `lofi_steps` | Lo-Fi Steps | `256 - 1024` | `384` | Lo-Fi quantization steps (`384` is the old fixed value, about 8.6 bit) |
| `decay_rate` | Decay Rate | `1/4`, `1/2`, `1 Bar`, `2 Bars`, `10 Beats`, `4 Bars` | `10 Beats` | Note value for `Decay Sync` (`60 / BPM x beats`, capped at `10.0 s`). The default `10 Beats` is the same number of seconds as the old `60 / BPM x 10 s` rule. `4 Bars` is 16 beats (8 s at 120 BPM). Selectable from the combo next to the `D-SYNC` button in the editor's bottom strip |
| `mix_law` | Mix Law | `Linear` / `Equal Power` | `Linear` | Mix law. `Linear` is the old `(1-m) * Dry + m * Wet`. `Equal Power` uses `cos` / `sin`, removing the 3 dB level drop at 50% for uncorrelated wet. Selectable via the `LAW: LINEAR` / `LAW: EQ PWR` button on the bottom strip. The bypass-fade tail follows the same law |

## Factory Presets

| # | Preset Name | Mode | Description |
| :---: | :--- | :--- | :--- |
| 0 | `Default (Init)` | `DENSE` | Initial state (`Decay 0.80 s`, `Mix 30%`) |
| 1 | `Main Lead - Tight Ducking` | `DENSE` | Main melody setting with `Ducking 55%` and `Low Cut 220 Hz` |
| 2 | `Main Lead - 1/16 Gate` | `DENSE` | 16th-note synced gate setting for rhythmic parts |
| 3 | `Harmony / Backing - Wide` | `DENSE` | Harmony setting with `Width 165%` and a `300 Hz-8.5 kHz` band limit |
| 4 | `Vocal - Short Room + Duck` | `DENSE` | Vocal setting with `Pre-Delay 20 ms` and `Ducking 45%` |
| 5 | `Drum Snare - Gated Metal` | `METAL` | Gated reverb setting with `Hold 120 ms` / `Release 35 ms` |
| 6 | `Drum Kit - Tight Room` | `DENSE` | Short space setting with `Size 22%` and `Decay 0.38 s` |
| 7 | `SE / Synth Hit - Metallic Tail` | `METAL` | Metallic reverb setting with `Size 78%` and `Decay 2.40 s` |
| 8 | `Main Lead - 1/16 Sync Pre-Delay` | `DENSE` | 16th-note synced pre-delay with `Ducking 40%` |
| 9 | `SE / Retro - Lo-Fi Metal` | `METAL` | `Lo-Fi Feedback` with a `1/16T` synced gate |
| 10 | `Vocal - Bright Plate` | `PLATE` | Plate reverb setting with `Pre-Delay 15 ms` and `Ducking 30%` |
| 11 | `Pad - Modulated Hall` | `MOD` | Hall setting with `Mod Depth 60%` and `Decay 2.80 s` |
| 12 | `Pad - Shimmer +12` | `SHIMMER` | `+12 st` shimmer (`70%`) with `Decay 2.20 s` |
| 13 | `SE / Retro - Spring` | `SPRING` | Spring reverb setting with `Lo-Fi Feedback` |
| 14 | `Hall - Convolution` | `CONV` | Built-in Hall IR (`2.0 s`) with `Pre-Delay 15 ms` |
| 15 | `Vocal - BPM Sync + Wet EQ` | `DENSE` | 140 BPM synced Decay, Wet 500 Hz `-6 dB`, early reflections `25%`, 2-stage ducking |
| 16 | `Pad - Wide Early Tail` | `DENSE` | Early reflections `40%` with `L/R Delay 20 ms` |
| 17 | `Room - Vocal Booth` | `ROOM` | Small vocal booth (`Size 18%`, `Decay 0.28 s`), `ER Source: Filtered`, band decay |
| 18 | `Room - Wood Studio` | `ROOM` | Medium studio room (`Size 32%`, `Decay 0.55 s`), warm low decay, `Diffusion 85%`, `Equal Power` |
| 19 | `Room - Dialogue Tight` | `ROOM` | Tight speech space (`Decay 0.22 s`, `Mix 16%`), ducking `Ratio 2.5`, `ER Source: Filtered` |
| 20 | `Room - Drum Overhead Air` | `ROOM` | Stereo drum overhead room (`Width 135%`, high decay `1.1x`) |
| 21 | `Chamber - Classic Vocal` | `CHAMBER` | Vocal chamber (`Decay 1.35 s`), 2-stage ducking (`Ratio 3.5`), `Equal Power` |
| 22 | `Chamber - Dark Vintage` | `CHAMBER` | Dark chamber (`Wet High Cut 6.5 kHz`, low decay `1.35x`) |
| 23 | `Chamber - Strings Lush` | `CHAMBER` | Wide strings chamber (`Size 66%`, `Width 145%`, `L/R Delay 6 ms`) |
| 24 | `Chamber - Snare Depth` | `CHAMBER` | Snare depth (`Decay 0.95 s`, low `0.55x`, high `1.2x`, `ER 40%`) |
| 25 | `Plate - Warm Vocal` | `PLATE` | Vocal plate (`Pre-Delay 28 ms`, ducking `Ratio 3.0`, Wet Mid `420 Hz -4 dB`) |
| 26 | `Plate - Gold Drum` | `PLATE` | Bright drum plate (`Decay 0.85 s`, high decay `1.35x`, `Diffusion 95%`) |
| 27 | `Plate - Dark 140` | `PLATE` | Rolled-off classic plate (`Damping 70%`, `Wet High Cut 7 kHz`) |
| 28 | `Plate - Slap Echo Sparse` | `PLATE` | Low diffusion (`22%`) with `Pre-Delay 45 ms` for a sparse plate echo |
| 29 | `Hall - Concert Balanced` | `DENSE` | Concert hall (`Size 82%`, `Decay 2.80 s`), low `1.3x` / high `0.6x`, `ER Size 1.4x` |
| 30 | `Hall - Cathedral Huge` | `DENSE` | Large long hall (`Size 98%`, `Decay 6.80 s`, `ER Size 1.8x`, `Mix 45%`) |
| 31 | `Lead - 1 Bar Sync Duck` | `DENSE` | `1/16` pre-delay, `1 Bar` decay sync, and 2-stage ducking (`Ratio 4.5`) |
| 32 | `Lead - Ext SC Ducker` | `DENSE` | External sidechain (`Trigger Source: External`) 2-stage ducking (`Ratio 6.0`) |
| 33 | `Pad - Sparse Grainy Tail` | `DENSE` | Low diffusion (`15%`) and `L/R Delay 18 ms` grainy pad tail |
| 34 | `Pad - Swell Bloom` | `DENSE` | `Tail Mode: SWELL` blooming behind dry input (`Decay 3.80 s`) |
| 35 | `Guitar - Swell Ambient` | `MOD` | `Tail Mode: SWELL` with slow modulation (`Mod Rate 0.65 Hz`) |
| 36 | `Snare - 80s Nonlin Gated` | `PLATE` | `Tail Mode: NONLIN` (`Nonlin Hold 280 ms`) 80s-style gated snare |
| 37 | `Drum - Nonlin Short Slam` | `ROOM` | `Tail Mode: NONLIN` (`Nonlin Hold 140 ms`) with `ER 55%` |
| 38 | `Mod - Chorus Lush` | `MOD` | `Mod Rate 2.2 Hz`, `Mod Depth 65%` chorus-like short reverb |
| 39 | `Mod - Tape Warble` | `MOD` | Slow pitch drift (`0.45 Hz`, `85%`) with `Lo-Fi` (`512 steps`) |
| 40 | `Mod - Vibrato Dream` | `MOD` | Fast modulation (`5.2 Hz`, `75%`) with `Width 170%` |
| 41 | `Shimmer - Fifth +7 Warm` | `SHIMMER` | `+7 st` fifth shimmer (`62%`) with `Wet High Cut 9 kHz` |
| 42 | `Shimmer - Airy +19` | `SHIMMER` | `+19 st` shimmer (`50%`) for high-end sparkle |
| 43 | `Shimmer - Swell Pad` | `SHIMMER` | `+12 st` shimmer (`78%`) with `Tail Mode: SWELL` (`Decay 5.50 s`) |
| 44 | `Spring - Surf Clean` | `SPRING` | Clean spring reverb with `Lo-Fi` off and Wet Mid `1.6 kHz +3 dB` |
| 45 | `Metal - Crushed Bit Gate` | `METAL` | Gritty `Lo-Fi` (`256 steps`) with `1/16` synced gate |
| 46 | `Conv - Plate Crisp` | `CONV` | Built-in Plate IR (`Size 85%`, `Decay 1.60 s`) with `Pre-Delay 14 ms` |
| 47 | `Conv - Reverse Hall FX` | `CONV` | Reversed built-in Hall IR (`IR Reverse: On`, `Mix 50%`) |

## Installation and Build

### Installation

#### Installer (automatic placement and uninstaller)

1. Download `SD-Verb-<version>-win64-setup.exe` from the GitHub Releases page and run it. `SD-Verb.vst3` is placed in the following directory.
   ```text
   C:\Program Files\Common Files\VST3\SD-Audio\SD-Verb.vst3
   ```
   If Windows SmartScreen shows a warning, select "More info" and then "Run anyway".
2. Start the DAW and rescan VST3 plugins.

#### ZIP (manual placement)

1. Download `SD-Verb-Windows-x64.zip` from the GitHub Releases page and extract it.
2. Copy the `SD-Verb.vst3` folder to the following directory. Placing it in the `SD-Audio` subfolder is also supported.
   ```text
   C:\Program Files\Common Files\VST3\SD-Verb.vst3
   ```
3. Start the DAW and rescan VST3 plugins.

### Build (Windows x64)

Requirements: Windows 10 / 11 (x64), CMake 3.22 or later, Visual Studio 2022 (Desktop development with C++ workload)

```powershell
# 1. Place JUCE 8 at the repository root (if not present)
git clone --depth 1 --branch 8.0.9 https://github.com/juce-framework/JUCE.git JUCE

# 2. Configure with CMake
cmake -S . -B build -G "Visual Studio 17 2022" -A x64

# 3. Build Release
cmake --build build --config Release -- /nr:false /m:1
```

The build output is `build/SDVerb_artefacts/Release/VST3/SD-Verb.vst3`.

### Tests

```powershell
ctest --test-dir build -C Release --output-on-failure
```

- `FdnReverbTest`, `GateDuckerTest`, `ErBalReproTest`, `ProcessorTest`, `V130FeaturesTest`, `V131PerfTest`, `V132FixesTest`, `V140Light4Test`, `V150FeaturesTest`, `V160AuditFixesTest`, `V162FeaturesTest`

## Notes on Specifications

### Directory Structure

```text
SD-Verb/
├── .github/
│   └── workflows/
│       └── build.yml
├── CMakeLists.txt
├── LICENSE                  # Plugin source code (MIT)
├── LICENSE-AGPLv3.txt       # Full AGPLv3 text for the binary built with JUCE 8
├── README.md
├── README.en.md
├── Resources/
│   └── Fonts/               # Audiowide, Share Tech Mono (SIL OFL 1.1)
├── Source/
│   ├── PluginEditor.*       # GUI editor
│   ├── PluginProcessor.*    # Audio processor, APVTS
│   ├── StrictParse.h        # Strict locale-independent numeric parsing
│   ├── dsp/
│   │   ├── FactoryPresets.h
│   │   ├── FdnReverb.h
│   │   ├── GateDucker.h
│   │   ├── RateTables.h
│   │   └── Sanitize.h
│   └── ui/
│       ├── RetroLookAndFeel.h
│       ├── SDCommonUI.h
│       └── VerbVisualizer.h
└── Tests/                   # Unit and integration tests
```

## Notes

- In v1.6.0 the manufacturer code was unified from `Sdau` to `SgDr`, so the VST3 UID changes. Existing projects will not recognise the new build as the old plugin and need it re-inserted. The plugin code `Sdvb` and the vendor `SD-Audio` are unchanged.
- In v1.6.2 the hold time of the `NONLIN` tail mode changed from 40% of `Decay` to the fixed `Nonlin Hold` value (default `320 ms`). Existing projects with a `Decay` other than `0.8 s` will sound different in `NONLIN`. Factory presets are all `NORMAL` and are unaffected.
- In v1.6.2 the algorithm-switch behaviour changed. Switches inside the FDN family now keep the tail, and switches that change topology fade the wet briefly. The wet level change right after a switch is smaller than before.
- In v1.6.2 `Freeze` in `CONV` returns to 0. Existing projects with `Freeze` on in `CONV` will load with `Freeze` off.
- In v1.6.2 mono output is supported. The stereo mix is folded to `0.5 * (L + R)`. Existing projects with mono output used to pass the dry signal only, without reverb; they now get reverb.
- In v1.6.2 the ducker `Ratio` became a true dB ratio. The excess over the threshold is reduced by `(1 - 1 / Ratio)`, so `Ratio 1.0` is no reduction. It used to duck even at `Ratio 1.0`, so existing projects that used ducking (8 factory presets: `Main Lead - Tight Ducking`, `Main Lead - 1/16 Gate`, `Harmony / Backing - Wide`, `Vocal - Short Room + Duck`, `Drum Kit - Tight Room`, `Main Lead - 1/16 Sync Pre-Delay`, `Vocal - Bright Plate`, `Vocal - BPM Sync + Wet EQ`) need a higher `Ratio` for the same amount of ducking.
- In v1.6.2 ducking `2-Stage` became a two-stage release (closes fast, returns 4x slower). The old widening while ducking is gone, so it no longer doubles the `Width` knob.
- In v1.6.2 `Decay Sync` follows a note value. The default note value is `10 Beats`, the same number of seconds as the old `60 / BPM x 10 s` rule, so the `Decay` seconds of existing projects do not change. `4 Bars` is 16 beats (8 s at 120 BPM).
- In v1.6.2 A/B recall notifies the host. Recalling A/B during automation playback is overwritten by the next automation point.
- The external sidechain is disabled by default (`Trigger Source` defaults to `Internal`), so existing projects behave as before.
- This plugin was created with the support of generative AI. Support for environment-specific issues and feature requests may not be available. Pull requests for bug fixes are welcome.
- The author is not responsible for any damage or problems arising from the use of this software.

## License

- **Plugin source code**: [MIT License](LICENSE) (Copyright (c) 2026 🈂️行)
- **Embedded fonts** (`Audiowide`, `Share Tech Mono`): SIL Open Font License 1.1 (`Resources/Fonts/Audiowide-OFL.txt`, `Resources/Fonts/ShareTechMono-OFL.txt`)
- **VST3 binary built with JUCE 8**: distributed under the [GNU Affero General Public License v3.0](LICENSE-AGPLv3.txt). JUCE 8 is available under AGPLv3 or a commercial license; this plugin is distributed under AGPLv3. See also the [JUCE license terms](https://juce.com/juce-8-licence/).
- Note that the license notes above summarize the license terms and are not legal advice. Consult a specialist when a license decision is needed.
