#pragma once

namespace sdverb
{

struct FactoryPreset
{
    const char* name;
    int algo;           // 0 = DENSE, 1 = METAL
    float size;         // 10..100 %
    float decay;        // 0.05..5.0 s
    bool pdlySync;
    float predelay;     // 0..100 ms
    int pdlyRate;       // 0..5 (1/64, 1/32, 1/16T, 1/16, 1/8T, 1/8)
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
};

inline constexpr FactoryPreset kFactoryPresets[] = {
    { "Default (Init)",                 0, 35.0f, 0.80f, false, 10.0f, 1, 40.0f, 120.0f, 12000.0f, false, -24.0f, false,  80.0f, 1,  30.0f,  0.0f, false, 100.0f, 30.0f },
    { "Main Lead - Tight Ducking",      0, 38.0f, 0.75f, false, 12.0f, 1, 35.0f, 220.0f, 11000.0f, false, -24.0f, false,  80.0f, 1,  30.0f, 55.0f, false, 115.0f, 28.0f },
    { "Main Lead - 1/16 Gate",          0, 42.0f, 1.10f, false,  0.0f, 1, 30.0f, 250.0f, 12000.0f, true,  -28.0f, true,   80.0f, 1,  25.0f, 20.0f, false, 120.0f, 32.0f },
    { "Harmony / Backing - Wide",       0, 55.0f, 1.15f, false, 18.0f, 1, 55.0f, 300.0f,  8500.0f, false, -24.0f, false,  80.0f, 1,  30.0f, 30.0f, false, 165.0f, 35.0f },
    { "Vocal - Short Room + Duck",      0, 40.0f, 0.90f, false, 20.0f, 1, 45.0f, 180.0f,  9500.0f, false, -24.0f, false,  80.0f, 1,  30.0f, 45.0f, false, 110.0f, 26.0f },
    { "Drum Snare - Gated Metal",       1, 52.0f, 1.60f, false,  5.0f, 1, 20.0f, 200.0f, 14000.0f, true,  -26.0f, false, 120.0f, 1,  35.0f,  0.0f, false, 135.0f, 38.0f },
    { "Drum Kit - Tight Room",          0, 22.0f, 0.38f, false,  4.0f, 1, 50.0f, 160.0f,  9000.0f, false, -24.0f, false,  80.0f, 1,  30.0f, 15.0f, false,  90.0f, 20.0f },
    { "SE / Synth Hit - Metallic Tail", 1, 78.0f, 2.40f, false, 15.0f, 1, 15.0f, 140.0f, 16000.0f, false, -24.0f, false,  80.0f, 1,  30.0f,  0.0f, false, 150.0f, 40.0f },
    { "Main Lead - 1/16 Sync Pre-Delay",0, 36.0f, 0.65f, true,  10.0f, 3, 35.0f, 220.0f, 12000.0f, false, -24.0f, false,  80.0f, 1,  30.0f, 40.0f, false, 120.0f, 32.0f },
    { "SE / Retro - Lo-Fi Metal",       1, 65.0f, 1.80f, false,  8.0f, 1, 30.0f, 240.0f, 10000.0f, true,  -28.0f, true,   80.0f, 4,  35.0f,  0.0f, true,  140.0f, 38.0f }
};

inline constexpr int kNumFactoryPresets = static_cast<int>(sizeof(kFactoryPresets) / sizeof(kFactoryPresets[0]));

} // namespace sdverb
