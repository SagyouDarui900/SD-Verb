#pragma once

#include <algorithm>
#include <array>

namespace sdverb
{

// Note-value tables shared by the DSP (PluginProcessor) and the GUI
// (PluginEditor shape guide). Values are beats per note value.
// Previously duplicated in PluginProcessor.cpp (getRateBeats /
// getPreDelayRateBeats) and PluginEditor.cpp (beatsTable / pdlyBeatsTable).

// Gate hold rates: 1/32, 1/16, 1/8, 1/4, 1/16T, 1/8D
inline constexpr std::array<float, 6> kGateRateBeats = {
    0.125f, 0.25f, 0.5f, 1.0f, 1.0f / 6.0f, 0.75f
};

// Pre-delay rates: 1/64, 1/32, 1/16T, 1/16, 1/8T, 1/8, 1/4, 1/2, 1/8D, 1/4D
// (v1.3.0: 1/4, 1/2, 1/8D, 1/4D appended; indices 0-5 are unchanged)
inline constexpr std::array<float, 10> kPreDelayRateBeats = {
    0.0625f, 0.125f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.5f,
    1.0f, 2.0f, 0.75f, 1.5f
};

inline float getRateBeats(int rateIndex) noexcept
{
    const int idx = rateIndex < 0 ? 0 : (rateIndex > 5 ? 5 : rateIndex);
    return kGateRateBeats[static_cast<size_t>(idx)];
}

inline float getPreDelayRateBeats(int rateIndex) noexcept
{
    const int idx = rateIndex < 0 ? 0 : (rateIndex > 9 ? 9 : rateIndex);
    return kPreDelayRateBeats[static_cast<size_t>(idx)];
}

// v1.3.0 Decay Sync: reverb time follows the tempo, 60 / BPM * 10 seconds
// (e.g. 140 BPM -> 4.28571 s). The 5.0 s cap halves the value at slow tempos
// (60 BPM would be 10 s -> 5.0 s), matching the wiki guideline.
inline float decaySyncSeconds(double bpm) noexcept
{
    const double safeBpm = (bpm > 0.0) ? bpm : 120.0;
    const double seconds = 60.0 / safeBpm * 10.0;
    return static_cast<float>(std::clamp(seconds, 0.05, 5.0));
}

} // namespace sdverb
