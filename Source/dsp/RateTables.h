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

// Decay sync note values (v1.6.2, F7): 1/4, 1/2, 1 bar, 2 bars,
// 4 bars, plus the legacy 10-beat value. The old fixed rule was
// 60 / BPM * 10 s; the 10-beat entry (index 4, the default) keeps
// old projects at exactly their old Decay seconds. 4 bars is 16
// beats (8 s at 120 BPM), not 10 beats: the memo's "4 bars =
// 10 beats" reading is wrong (see VERIFICATION-2026-12-30.md),
// so the legacy value is its own entry instead of being folded
// into the 4-bar one.
inline constexpr std::array<float, 6> kDecayRateBeats = {
    1.0f, 2.0f, 4.0f, 8.0f, 10.0f, 16.0f
};

inline float getDecayRateBeats(int rateIndex) noexcept
{
    const int idx = rateIndex < 0 ? 0 : (rateIndex > 5 ? 5 : rateIndex);
    return kDecayRateBeats[static_cast<size_t>(idx)];
}

// v1.3.0 Decay Sync: reverb time follows the tempo, 60 / BPM * 10 seconds
// (e.g. 140 BPM -> 4.28571 s). v1.5.0: the 10.0 s cap matches the extended
// Decay range (60 BPM is exactly 10 s now, no longer halved).
// v1.6.2 (F7): the beat count is the decay_rate parameter (default
// index 4 = 10 beats = the old fixed rule, so old projects keep
// their seconds); the 10.0 s cap still applies to every note value.
inline float decaySyncSeconds(double bpm, int rateIndex = 4) noexcept
{
    const double safeBpm = (bpm > 0.0) ? bpm : 120.0;
    const double seconds = 60.0 / safeBpm * static_cast<double>(getDecayRateBeats(rateIndex));
    return static_cast<float>(std::clamp(seconds, 0.05, 10.0));
}

} // namespace sdverb
