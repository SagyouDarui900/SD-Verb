#pragma once

namespace sdverb
{

struct FactoryPreset
{
    const char* name;
    int algo;           // 0 = DENSE, 1 = METAL, 2 = PLATE, 3 = MOD, 4 = SHIMMER, 5 = SPRING, 6 = CONV, 7 = CHAMBER, 8 = ROOM
    float size;         // 10..100 %
    float decay;        // 0.05..10.0 s
    bool pdlySync;
    float predelay;     // 0..100 ms
    int pdlyRate;       // 0..9 (1/64, 1/32, 1/16T, 1/16, 1/8T, 1/8, 1/4, 1/2, 1/8D, 1/4D)
    float damping;      // 0..100 %
    float inHpf;        // 20..1000 Hz
    float inLpf;        // 1000..20000 Hz
    bool gateEnabled;
    float gateThresh;   // -60..0 dB
    bool gateSync;
    float gateHold;     // 0..500 ms
    int gateRate;       // 0..5 (1/32, 1/16, 1/8, 1/4, 1/16T, 1/8D)
    float gateRel;      // 5..300 ms
    float duckAmount;   // 0..100 %
    bool lofiEnabled;
    float width;        // 0..200 %
    float mix;          // 0..100 %
    float modDepth;     // 0..100 % (MOD only)
    float shimAmount;   // 0..100 % (SHIMMER only)
    int shimInterval;   // 0..2 (+12, +7, +19) (SHIMMER only)
    int irSelect;       // 0..3 (Room, Plate, Hall, User File) (CONV only)
    bool irReverse;     // reverse the IR before loading (CONV only)
    // v1.3.0 (appended; existing field order is unchanged)
    float bpmManual;    // 20..300 BPM (manual BPM when Use Host BPM is off)
    bool bpmHost;       // use the DAW playhead BPM when available
    bool decaySync;     // Decay follows 60 / BPM * beats (decayRate note value, capped at 10.0 s)
    float wetHpf;       // 20..1000 Hz (wet-only low cut)
    float wetLpf;       // 1000..20000 Hz (wet-only high cut)
    float wetMid;       // -24..+6 dB at wetMidFreq (wet-only mid cut/boost)
    float erAmount;     // 0..100 % early reflections
    bool freeze;        // hold the tail (FDN / Schroeder cores; CONV ignores it)
    int duckMode;       // 0 = Single, 1 = 2-Stage
    float lrDelay;      // 0..40 ms right-channel wet delay offset
    // v1.4.0 (appended with defaults; the 17 initializers below omit
    // them, so every existing preset keeps the old behaviour)
    float duckThresh = -36.0f;  // -60..0 dB ducking threshold
    float duckRatio = 1.0f;     // 1..10 ducking ratio
    float duckRelease = 80.0f;  // 10..500 ms ducking release
    float outGain = 0.0f;       // -24..+12 dB output gain
    bool outLimit = true;       // output limiter on/off (ceiling -0.2 dBFS)
    float erBalance = 50.0f;    // 0..100 % ER/Late balance
    float erSize = 1.0f;        // 0.5..2.0x ER tap-delay scale
    // v1.5.0 (appended with defaults; the 17 initializers below omit
    // them, so every existing preset keeps the old behaviour)
    // Band Decay is one control set: decayLow is the low band of it
    // (<= 200 Hz), not a separate "low decay" feature. Diffusion and
    // band Decay only affect the FDN cores (DENSE / PLATE / MOD /
    // SHIMMER / CHAMBER / ROOM); METAL / SPRING / CONV ignore them.
    float decayLow = 1.0f;      // 0.25..4.0x low-band (<= 200 Hz) Decay multiplier
    float decayMid = 1.0f;      // 0.25..4.0x mid-band Decay multiplier
    float decayHigh = 1.0f;     // 0.25..4.0x high-band (>= 2 kHz) Decay multiplier
    float modRate = 0.3f;       // 0.05..10 Hz MOD LFO rate (0.3 = the old fixed rate)
    float diffusion = 100.0f;   // 0..100 % FDN mixing (100% = the old full Hadamard mixing)
    int tailMode = 0;           // 0 = Normal, 1 = Swell, 2 = Nonlin
    // Audit fix (P1, appended with defaults; the 17 initializers
    // below omit them, so every existing preset keeps the old
    // behaviour: Wet Mid at 500 Hz, gate/ducker on the dry input)
    float wetMidFreq = 500.0f;  // 100..5000 Hz Wet Mid peaking frequency (500 = the old fixed value)
    int trigSource = 0;         // 0 = Internal (dry input), 1 = External (sidechain bus 3/4)
    // v1.6.2 (appended with defaults; the 17 initializers below omit
    // them, so every existing preset keeps the old behaviour)
    float nonlinHoldMs = 320.0f; // 50..2000 ms NONLIN tail-mode hold (320 = 40% of the 0.8 s default Decay)
    int erSource = 0;            // 0 = Dry (early reflections from the raw dry signal), 1 = Filtered
    float lofiSteps = 384.0f;    // 256..1024 Lo-Fi quantization steps (384 = the old fixed value)
    // v1.6.2, phase C (appended with defaults; the 17 initializers
    // below omit them, so every existing preset keeps the old
    // behaviour: Decay Sync at 10 beats, Linear mix)
    int decayRate = 4;           // 0..5 Decay Sync note value (0 = 1/4, 1 = 1/2, 2 = 1 Bar, 3 = 2 Bars, 4 = 10 Beats, 5 = 4 Bars; 4 = the old 60 / BPM * 10 s rule)
    int mixLaw = 0;              // 0 = Linear (the old mix), 1 = Equal Power
};

inline constexpr FactoryPreset kFactoryPresets[] = {
    { "Default (Init)",                 0, 35.0f, 0.80f, false, 10.0f, 1, 40.0f, 120.0f, 12000.0f, false, -24.0f, false,  80.0f, 1,  30.0f,  0.0f, false, 100.0f, 30.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "Main Lead - Tight Ducking",      0, 38.0f, 0.75f, false, 12.0f, 1, 35.0f, 220.0f, 11000.0f, false, -24.0f, false,  80.0f, 1,  30.0f, 55.0f, false, 115.0f, 28.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "Main Lead - 1/16 Gate",          0, 42.0f, 1.10f, false,  0.0f, 1, 30.0f, 250.0f, 12000.0f, true,  -28.0f, true,   80.0f, 1,  25.0f, 20.0f, false, 120.0f, 32.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "Harmony / Backing - Wide",       0, 55.0f, 1.15f, false, 18.0f, 1, 55.0f, 300.0f,  8500.0f, false, -24.0f, false,  80.0f, 1,  30.0f, 30.0f, false, 165.0f, 35.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "Vocal - Short Room + Duck",      0, 40.0f, 0.90f, false, 20.0f, 1, 45.0f, 180.0f,  9500.0f, false, -24.0f, false,  80.0f, 1,  30.0f, 45.0f, false, 110.0f, 26.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "Drum Snare - Gated Metal",       1, 52.0f, 1.60f, false,  5.0f, 1, 20.0f, 200.0f, 14000.0f, true,  -26.0f, false, 120.0f, 1,  35.0f,  0.0f, false, 135.0f, 38.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "Drum Kit - Tight Room",          0, 22.0f, 0.38f, false,  4.0f, 1, 50.0f, 160.0f,  9000.0f, false, -24.0f, false,  80.0f, 1,  30.0f, 15.0f, false,  90.0f, 20.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "SE / Synth Hit - Metallic Tail", 1, 78.0f, 2.40f, false, 15.0f, 1, 15.0f, 140.0f, 16000.0f, false, -24.0f, false,  80.0f, 1,  30.0f,  0.0f, false, 150.0f, 40.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "Main Lead - 1/16 Sync Pre-Delay",0, 36.0f, 0.65f, true,  10.0f, 3, 35.0f, 220.0f, 12000.0f, false, -24.0f, false,  80.0f, 1,  30.0f, 40.0f, false, 120.0f, 32.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "SE / Retro - Lo-Fi Metal",       1, 65.0f, 1.80f, false,  8.0f, 1, 30.0f, 240.0f, 10000.0f, true,  -28.0f, true,   80.0f, 4,  35.0f,  0.0f, true,  140.0f, 38.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "Vocal - Bright Plate",           2, 45.0f, 1.20f, false, 15.0f, 1, 25.0f, 200.0f, 14000.0f, false, -24.0f, false,  80.0f, 1,  30.0f, 30.0f, false, 120.0f, 30.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "Pad - Modulated Hall",           3, 70.0f, 2.80f, false, 20.0f, 1, 45.0f, 120.0f,  9000.0f, false, -24.0f, false,  80.0f, 1,  30.0f,  0.0f, false, 150.0f, 40.0f,  60.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "Pad - Shimmer +12",              4, 65.0f, 2.20f, false, 10.0f, 1, 35.0f, 150.0f, 12000.0f, false, -24.0f, false,  80.0f, 1,  30.0f,  0.0f, false, 140.0f, 45.0f,   0.0f,  70.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "SE / Retro - Spring",            5, 55.0f, 1.40f, false,  5.0f, 1, 20.0f, 200.0f, 12000.0f, false, -24.0f, false,  80.0f, 1,  30.0f,  0.0f, true,  130.0f, 38.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "Hall - Convolution",             6, 100.0f, 2.00f, false, 15.0f, 1, 30.0f, 120.0f, 12000.0f, false, -24.0f, false,  80.0f, 1,  30.0f,  0.0f, false, 120.0f, 35.0f,   0.0f,   0.0f, 0, 2, false , 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 0.0f, false, 0, 0.0f },
    { "Vocal - BPM Sync + Wet EQ",      0, 40.0f, 0.90f, true,  10.0f, 3, 40.0f, 180.0f, 12000.0f, false, -24.0f, false,  80.0f, 1,  30.0f, 45.0f, false, 120.0f, 30.0f,   0.0f,   0.0f, 0, 2, false, 140.0f, true, true, 100.0f, 14000.0f, -6.0f, 25.0f, false, 1, 20.0f },
    { "Pad - Wide Early Tail",          0, 60.0f, 2.00f, false,  5.0f, 1, 30.0f, 120.0f, 12000.0f, false, -24.0f, false,  80.0f, 1,  30.0f,  0.0f, false, 140.0f, 45.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 40.0f, false, 0, 20.0f }
};

inline constexpr int kNumFactoryPresets = static_cast<int>(sizeof(kFactoryPresets) / sizeof(kFactoryPresets[0]));

} // namespace sdverb
