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
    { "Pad - Wide Early Tail",          0, 60.0f, 2.00f, false,  5.0f, 1, 30.0f, 120.0f, 12000.0f, false, -24.0f, false,  80.0f, 1,  30.0f,  0.0f, false, 140.0f, 45.0f,   0.0f,   0.0f, 0, 2, false, 120.0f, true, false, 20.0f, 20000.0f, 0.0f, 40.0f, false, 0, 20.0f },
    // --- v1.6.5: 31 additional presets covering ROOM, CHAMBER, Band Decay,
    //     Diffusion, SWELL/NONLIN, Mod Rate, Shimmer +7/+19, ER controls,
    //     working true-dB ducking (Single / 2-Stage / Ext SC), Lo-Fi steps,
    //     Decay Sync rates, Equal Power mix law, and CONV Plate / Reverse ---
    // ROOM (17..20)
    { .name = "Room - Vocal Booth",
      .algo = 8, .size = 18.0f, .decay = 0.28f, .pdlySync = false, .predelay = 6.0f, .pdlyRate = 1,
      .damping = 62.0f, .inHpf = 180.0f, .inLpf = 9500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 95.0f, .mix = 22.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 0, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 140.0f, .wetLpf = 8500.0f, .wetMid = -3.0f, .erAmount = 55.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .erBalance = 65.0f, .erSize = 0.7f,
      .decayLow = 0.6f, .decayMid = 1.0f, .decayHigh = 0.5f,
      .wetMidFreq = 450.0f, .erSource = 1, .mixLaw = 1 },
    { .name = "Room - Wood Studio",
      .algo = 8, .size = 32.0f, .decay = 0.55f, .pdlySync = false, .predelay = 10.0f, .pdlyRate = 1,
      .damping = 48.0f, .inHpf = 100.0f, .inLpf = 11500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 115.0f, .mix = 26.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 0, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 80.0f, .wetLpf = 10500.0f, .wetMid = 0.0f, .erAmount = 45.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .erBalance = 55.0f, .erSize = 0.9f,
      .decayLow = 1.15f, .decayMid = 1.0f, .decayHigh = 0.65f, .diffusion = 85.0f, .mixLaw = 1 },
    { .name = "Room - Dialogue Tight",
      .algo = 8, .size = 15.0f, .decay = 0.22f, .pdlySync = false, .predelay = 4.0f, .pdlyRate = 1,
      .damping = 68.0f, .inHpf = 220.0f, .inLpf = 7500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 35.0f, .lofiEnabled = false, .width = 85.0f, .mix = 16.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 0, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 180.0f, .wetLpf = 7000.0f, .wetMid = -4.0f, .erAmount = 50.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .duckThresh = -30.0f, .duckRatio = 2.5f, .duckRelease = 70.0f,
      .erBalance = 70.0f, .erSize = 0.65f,
      .decayLow = 0.55f, .decayMid = 1.0f, .decayHigh = 0.5f,
      .wetMidFreq = 350.0f, .erSource = 1 },
    { .name = "Room - Drum Overhead Air",
      .algo = 8, .size = 44.0f, .decay = 0.72f, .pdlySync = false, .predelay = 8.0f, .pdlyRate = 1,
      .damping = 34.0f, .inHpf = 150.0f, .inLpf = 14500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 135.0f, .mix = 24.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 0, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 140.0f, .wetLpf = 15000.0f, .wetMid = -1.5f, .erAmount = 35.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .erBalance = 50.0f, .erSize = 1.1f,
      .decayLow = 0.7f, .decayMid = 1.0f, .decayHigh = 1.1f,
      .wetMidFreq = 400.0f, .mixLaw = 1 },
    // CHAMBER (21..24)
    { .name = "Chamber - Classic Vocal",
      .algo = 7, .size = 48.0f, .decay = 1.35f, .pdlySync = false, .predelay = 22.0f, .pdlyRate = 1,
      .damping = 42.0f, .inHpf = 180.0f, .inLpf = 11000.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 50.0f, .lofiEnabled = false, .width = 125.0f, .mix = 30.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 160.0f, .wetLpf = 10500.0f, .wetMid = -3.0f, .erAmount = 25.0f, .freeze = false, .duckMode = 1, .lrDelay = 0.0f,
      .duckThresh = -26.0f, .duckRatio = 3.5f, .duckRelease = 110.0f,
      .erBalance = 45.0f, .erSize = 1.0f,
      .decayLow = 0.85f, .decayMid = 1.0f, .decayHigh = 0.75f,
      .wetMidFreq = 380.0f, .mixLaw = 1 },
    { .name = "Chamber - Dark Vintage",
      .algo = 7, .size = 55.0f, .decay = 1.75f, .pdlySync = false, .predelay = 16.0f, .pdlyRate = 1,
      .damping = 68.0f, .inHpf = 110.0f, .inLpf = 7000.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 115.0f, .mix = 32.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 90.0f, .wetLpf = 6500.0f, .wetMid = 0.0f, .erAmount = 30.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .erBalance = 42.0f, .erSize = 1.15f,
      .decayLow = 1.35f, .decayMid = 1.0f, .decayHigh = 0.45f, .diffusion = 90.0f, .erSource = 1 },
    { .name = "Chamber - Strings Lush",
      .algo = 7, .size = 66.0f, .decay = 2.10f, .pdlySync = false, .predelay = 18.0f, .pdlyRate = 1,
      .damping = 44.0f, .inHpf = 130.0f, .inLpf = 12000.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 145.0f, .mix = 38.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 120.0f, .wetLpf = 11000.0f, .wetMid = -1.5f, .erAmount = 28.0f, .freeze = false, .duckMode = 0, .lrDelay = 6.0f,
      .erBalance = 40.0f, .erSize = 1.25f,
      .decayLow = 0.85f, .decayMid = 1.0f, .decayHigh = 0.75f,
      .wetMidFreq = 480.0f, .mixLaw = 1 },
    { .name = "Chamber - Snare Depth",
      .algo = 7, .size = 40.0f, .decay = 0.95f, .pdlySync = false, .predelay = 12.0f, .pdlyRate = 1,
      .damping = 30.0f, .inHpf = 160.0f, .inLpf = 13500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 125.0f, .mix = 28.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 150.0f, .wetLpf = 13000.0f, .wetMid = 0.0f, .erAmount = 40.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .erBalance = 58.0f, .erSize = 0.95f,
      .decayLow = 0.55f, .decayMid = 1.0f, .decayHigh = 1.2f, .diffusion = 88.0f },
    // PLATE (25..28)
    { .name = "Plate - Warm Vocal",
      .algo = 2, .size = 50.0f, .decay = 1.50f, .pdlySync = false, .predelay = 28.0f, .pdlyRate = 1,
      .damping = 48.0f, .inHpf = 200.0f, .inLpf = 11500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 45.0f, .lofiEnabled = false, .width = 130.0f, .mix = 30.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 1, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 160.0f, .wetLpf = 10000.0f, .wetMid = -4.0f, .erAmount = 15.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .duckThresh = -28.0f, .duckRatio = 3.0f, .duckRelease = 90.0f,
      .decayLow = 0.7f, .decayMid = 1.0f, .decayHigh = 0.8f,
      .wetMidFreq = 420.0f, .mixLaw = 1 },
    { .name = "Plate - Gold Drum",
      .algo = 2, .size = 36.0f, .decay = 0.85f, .pdlySync = false, .predelay = 6.0f, .pdlyRate = 1,
      .damping = 22.0f, .inHpf = 180.0f, .inLpf = 15500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 130.0f, .mix = 28.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 1, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 150.0f, .wetLpf = 16000.0f, .wetMid = 1.5f, .erAmount = 0.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .decayLow = 0.5f, .decayMid = 1.0f, .decayHigh = 1.35f, .diffusion = 95.0f,
      .wetMidFreq = 2200.0f },
    { .name = "Plate - Dark 140",
      .algo = 2, .size = 62.0f, .decay = 2.40f, .pdlySync = false, .predelay = 24.0f, .pdlyRate = 1,
      .damping = 70.0f, .inHpf = 180.0f, .inLpf = 8500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 135.0f, .mix = 34.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 1, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 140.0f, .wetLpf = 7000.0f, .wetMid = 0.0f, .erAmount = 0.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .decayLow = 0.75f, .decayMid = 1.0f, .decayHigh = 0.45f, .mixLaw = 1 },
    { .name = "Plate - Slap Echo Sparse",
      .algo = 2, .size = 28.0f, .decay = 0.65f, .pdlySync = false, .predelay = 45.0f, .pdlyRate = 1,
      .damping = 35.0f, .inHpf = 220.0f, .inLpf = 11000.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 140.0f, .mix = 30.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 1, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 180.0f, .wetLpf = 10000.0f, .wetMid = 0.0f, .erAmount = 30.0f, .freeze = false, .duckMode = 0, .lrDelay = 12.0f,
      .diffusion = 22.0f },
    // DENSE / HALL / SYNC / DUCKING (29..33)
    { .name = "Hall - Concert Balanced",
      .algo = 0, .size = 82.0f, .decay = 2.80f, .pdlySync = false, .predelay = 32.0f, .pdlyRate = 1,
      .damping = 38.0f, .inHpf = 110.0f, .inLpf = 13000.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 125.0f, .mix = 34.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 90.0f, .wetLpf = 11500.0f, .wetMid = -2.0f, .erAmount = 35.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .erBalance = 40.0f, .erSize = 1.4f,
      .decayLow = 1.3f, .decayMid = 1.0f, .decayHigh = 0.6f,
      .wetMidFreq = 320.0f, .mixLaw = 1 },
    { .name = "Hall - Cathedral Huge",
      .algo = 0, .size = 98.0f, .decay = 6.80f, .pdlySync = false, .predelay = 42.0f, .pdlyRate = 1,
      .damping = 45.0f, .inHpf = 90.0f, .inLpf = 11000.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 150.0f, .mix = 45.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 80.0f, .wetLpf = 10000.0f, .wetMid = -2.5f, .erAmount = 30.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .erBalance = 35.0f, .erSize = 1.8f,
      .decayLow = 1.45f, .decayMid = 1.0f, .decayHigh = 0.55f,
      .wetMidFreq = 360.0f, .mixLaw = 1 },
    { .name = "Lead - 1 Bar Sync Duck",
      .algo = 0, .size = 54.0f, .decay = 2.00f, .pdlySync = true, .predelay = 10.0f, .pdlyRate = 3,
      .damping = 38.0f, .inHpf = 200.0f, .inLpf = 12500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 65.0f, .lofiEnabled = false, .width = 135.0f, .mix = 36.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = true,
      .wetHpf = 180.0f, .wetLpf = 11500.0f, .wetMid = -5.0f, .erAmount = 15.0f, .freeze = false, .duckMode = 1, .lrDelay = 0.0f,
      .duckThresh = -24.0f, .duckRatio = 4.5f, .duckRelease = 100.0f,
      .wetMidFreq = 450.0f, .decayRate = 2, .mixLaw = 1 },
    { .name = "Lead - Ext SC Ducker",
      .algo = 0, .size = 58.0f, .decay = 2.20f, .pdlySync = true, .predelay = 10.0f, .pdlyRate = 3,
      .damping = 40.0f, .inHpf = 180.0f, .inLpf = 12000.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 75.0f, .lofiEnabled = false, .width = 140.0f, .mix = 42.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 160.0f, .wetLpf = 11000.0f, .wetMid = -3.0f, .erAmount = 0.0f, .freeze = false, .duckMode = 1, .lrDelay = 0.0f,
      .duckThresh = -28.0f, .duckRatio = 6.0f, .duckRelease = 120.0f,
      .wetMidFreq = 500.0f, .trigSource = 1, .mixLaw = 1 },
    { .name = "Pad - Sparse Grainy Tail",
      .algo = 0, .size = 74.0f, .decay = 3.60f, .pdlySync = false, .predelay = 18.0f, .pdlyRate = 1,
      .damping = 34.0f, .inHpf = 140.0f, .inLpf = 12500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 160.0f, .mix = 48.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 120.0f, .wetLpf = 11500.0f, .wetMid = 0.0f, .erAmount = 20.0f, .freeze = false, .duckMode = 0, .lrDelay = 18.0f,
      .decayLow = 0.8f, .decayMid = 1.0f, .decayHigh = 1.15f, .diffusion = 15.0f, .mixLaw = 1 },
    // TAIL MODES: SWELL & NONLIN (34..37)
    { .name = "Pad - Swell Bloom",
      .algo = 0, .size = 72.0f, .decay = 3.80f, .pdlySync = false, .predelay = 15.0f, .pdlyRate = 1,
      .damping = 42.0f, .inHpf = 120.0f, .inLpf = 11000.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 155.0f, .mix = 52.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 110.0f, .wetLpf = 10000.0f, .wetMid = 0.0f, .erAmount = 0.0f, .freeze = false, .duckMode = 0, .lrDelay = 10.0f,
      .decayLow = 1.1f, .decayMid = 1.0f, .decayHigh = 0.7f, .tailMode = 1, .mixLaw = 1 },
    { .name = "Guitar - Swell Ambient",
      .algo = 3, .size = 76.0f, .decay = 4.20f, .pdlySync = false, .predelay = 12.0f, .pdlyRate = 1,
      .damping = 46.0f, .inHpf = 140.0f, .inLpf = 10000.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 160.0f, .mix = 55.0f,
      .modDepth = 48.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 130.0f, .wetLpf = 9500.0f, .wetMid = 0.0f, .erAmount = 0.0f, .freeze = false, .duckMode = 0, .lrDelay = 8.0f,
      .decayLow = 0.9f, .decayMid = 1.0f, .decayHigh = 0.75f, .modRate = 0.65f, .tailMode = 1, .mixLaw = 1 },
    { .name = "Snare - 80s Nonlin Gated",
      .algo = 2, .size = 48.0f, .decay = 2.00f, .pdlySync = false, .predelay = 4.0f, .pdlyRate = 1,
      .damping = 28.0f, .inHpf = 160.0f, .inLpf = 14000.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 140.0f, .mix = 42.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 1, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 140.0f, .wetLpf = 13500.0f, .wetMid = 0.0f, .erAmount = 25.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .decayLow = 0.6f, .decayMid = 1.0f, .decayHigh = 1.25f, .tailMode = 2, .nonlinHoldMs = 280.0f, .mixLaw = 1 },
    { .name = "Drum - Nonlin Short Slam",
      .algo = 8, .size = 55.0f, .decay = 1.60f, .pdlySync = false, .predelay = 2.0f, .pdlyRate = 1,
      .damping = 20.0f, .inHpf = 120.0f, .inLpf = 14500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 135.0f, .mix = 40.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 0, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 100.0f, .wetLpf = 14000.0f, .wetMid = 0.0f, .erAmount = 55.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .erBalance = 60.0f, .erSize = 1.0f, .tailMode = 2, .nonlinHoldMs = 140.0f, .mixLaw = 1 },
    // MOD (38..40)
    { .name = "Mod - Chorus Lush",
      .algo = 3, .size = 42.0f, .decay = 1.20f, .pdlySync = false, .predelay = 12.0f, .pdlyRate = 1,
      .damping = 40.0f, .inHpf = 160.0f, .inLpf = 13000.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 155.0f, .mix = 38.0f,
      .modDepth = 65.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 140.0f, .wetLpf = 12000.0f, .wetMid = 0.0f, .erAmount = 0.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .modRate = 2.2f, .mixLaw = 1 },
    { .name = "Mod - Tape Warble",
      .algo = 3, .size = 64.0f, .decay = 3.20f, .pdlySync = false, .predelay = 18.0f, .pdlyRate = 1,
      .damping = 60.0f, .inHpf = 180.0f, .inLpf = 7800.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = true, .width = 145.0f, .mix = 45.0f,
      .modDepth = 85.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 150.0f, .wetLpf = 6800.0f, .wetMid = 0.0f, .erAmount = 0.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .modRate = 0.45f, .lofiSteps = 512.0f },
    { .name = "Mod - Vibrato Dream",
      .algo = 3, .size = 68.0f, .decay = 3.40f, .pdlySync = false, .predelay = 20.0f, .pdlyRate = 1,
      .damping = 38.0f, .inHpf = 130.0f, .inLpf = 12500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 170.0f, .mix = 48.0f,
      .modDepth = 75.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 110.0f, .wetLpf = 11500.0f, .wetMid = 0.0f, .erAmount = 0.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .decayLow = 0.75f, .decayMid = 1.0f, .decayHigh = 0.9f, .modRate = 5.2f, .mixLaw = 1 },
    // SHIMMER (41..43)
    { .name = "Shimmer - Fifth +7 Warm",
      .algo = 4, .size = 72.0f, .decay = 4.20f, .pdlySync = false, .predelay = 16.0f, .pdlyRate = 1,
      .damping = 48.0f, .inHpf = 160.0f, .inLpf = 10500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 165.0f, .mix = 48.0f,
      .modDepth = 0.0f, .shimAmount = 62.0f, .shimInterval = 1, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 140.0f, .wetLpf = 9000.0f, .wetMid = 0.0f, .erAmount = 0.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .decayLow = 0.85f, .decayMid = 1.0f, .decayHigh = 0.85f, .mixLaw = 1 },
    { .name = "Shimmer - Airy +19",
      .algo = 4, .size = 78.0f, .decay = 4.80f, .pdlySync = false, .predelay = 22.0f, .pdlyRate = 1,
      .damping = 35.0f, .inHpf = 200.0f, .inLpf = 14000.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 175.0f, .mix = 42.0f,
      .modDepth = 0.0f, .shimAmount = 50.0f, .shimInterval = 2, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 240.0f, .wetLpf = 14000.0f, .wetMid = 0.0f, .erAmount = 0.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .mixLaw = 1 },
    { .name = "Shimmer - Swell Pad",
      .algo = 4, .size = 85.0f, .decay = 5.50f, .pdlySync = false, .predelay = 24.0f, .pdlyRate = 1,
      .damping = 42.0f, .inHpf = 150.0f, .inLpf = 11500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 180.0f, .mix = 58.0f,
      .modDepth = 0.0f, .shimAmount = 78.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 140.0f, .wetLpf = 10500.0f, .wetMid = 0.0f, .erAmount = 0.0f, .freeze = false, .duckMode = 0, .lrDelay = 12.0f,
      .decayLow = 0.9f, .decayMid = 1.0f, .decayHigh = 0.8f, .tailMode = 1, .mixLaw = 1 },
    // SPRING & METAL LO-FI (44..45)
    { .name = "Spring - Surf Clean",
      .algo = 5, .size = 46.0f, .decay = 1.55f, .pdlySync = false, .predelay = 6.0f, .pdlyRate = 1,
      .damping = 26.0f, .inHpf = 240.0f, .inLpf = 9500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 105.0f, .mix = 34.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 220.0f, .wetLpf = 8500.0f, .wetMid = 3.0f, .erAmount = 0.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .wetMidFreq = 1600.0f },
    { .name = "Metal - Crushed Bit Gate",
      .algo = 1, .size = 68.0f, .decay = 2.20f, .pdlySync = false, .predelay = 4.0f, .pdlyRate = 1,
      .damping = 28.0f, .inHpf = 220.0f, .inLpf = 9000.0f,
      .gateEnabled = true, .gateThresh = -26.0f, .gateSync = true, .gateHold = 80.0f, .gateRate = 1, .gateRel = 22.0f,
      .duckAmount = 0.0f, .lofiEnabled = true, .width = 150.0f, .mix = 44.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 200.0f, .wetLpf = 8500.0f, .wetMid = 0.0f, .erAmount = 0.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .lofiSteps = 256.0f },
    // CONV (46..47)
    { .name = "Conv - Plate Crisp",
      .algo = 6, .size = 85.0f, .decay = 1.60f, .pdlySync = false, .predelay = 14.0f, .pdlyRate = 1,
      .damping = 30.0f, .inHpf = 160.0f, .inLpf = 13500.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 125.0f, .mix = 32.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 1, .irReverse = false,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 150.0f, .wetLpf = 13000.0f, .wetMid = -2.5f, .erAmount = 20.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .wetMidFreq = 550.0f, .mixLaw = 1 },
    { .name = "Conv - Reverse Hall FX",
      .algo = 6, .size = 100.0f, .decay = 2.40f, .pdlySync = false, .predelay = 0.0f, .pdlyRate = 1,
      .damping = 30.0f, .inHpf = 180.0f, .inLpf = 12000.0f,
      .gateEnabled = false, .gateThresh = -24.0f, .gateSync = false, .gateHold = 80.0f, .gateRate = 1, .gateRel = 30.0f,
      .duckAmount = 0.0f, .lofiEnabled = false, .width = 150.0f, .mix = 50.0f,
      .modDepth = 0.0f, .shimAmount = 0.0f, .shimInterval = 0, .irSelect = 2, .irReverse = true,
      .bpmManual = 120.0f, .bpmHost = true, .decaySync = false,
      .wetHpf = 180.0f, .wetLpf = 11000.0f, .wetMid = 0.0f, .erAmount = 0.0f, .freeze = false, .duckMode = 0, .lrDelay = 0.0f,
      .mixLaw = 1 }
};

inline constexpr int kNumFactoryPresets = static_cast<int>(sizeof(kFactoryPresets) / sizeof(kFactoryPresets[0]));

} // namespace sdverb
