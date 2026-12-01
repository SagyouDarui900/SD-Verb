#pragma once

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

// Pre-delay rates: 1/64, 1/32, 1/16T, 1/16, 1/8T, 1/8
inline constexpr std::array<float, 6> kPreDelayRateBeats = {
    0.0625f, 0.125f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.5f
};

inline float getRateBeats(int rateIndex) noexcept
{
    const int idx = rateIndex < 0 ? 0 : (rateIndex > 5 ? 5 : rateIndex);
    return kGateRateBeats[static_cast<size_t>(idx)];
}

inline float getPreDelayRateBeats(int rateIndex) noexcept
{
    const int idx = rateIndex < 0 ? 0 : (rateIndex > 5 ? 5 : rateIndex);
    return kPreDelayRateBeats[static_cast<size_t>(idx)];
}

} // namespace sdverb
