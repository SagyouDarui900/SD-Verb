#pragma once

#include <algorithm>
#include <cmath>

// Shared non-finite guards for the audio thread (allocation-free).
// A single NaN/Inf sample entering a feedback structure (FDN delay
// lines, biquad states, convolution state) otherwise poisons it
// permanently: every later output stays NaN. These helpers are the
// first line of defence; the DSP cores additionally detect
// non-finite values on their read paths and reset the affected
// line/state, so the engine self-recovers even if a non-finite
// value arises internally (e.g. overflow from an extreme but
// finite input such as a 3e38 impulse).
#ifndef SDVERB_FORCE_INLINE
#if defined(_MSC_VER)
#define SDVERB_FORCE_INLINE __forceinline
#elif defined(__GNUC__) || defined(__clang__)
#define SDVERB_FORCE_INLINE __attribute__((always_inline)) inline
#else
#define SDVERB_FORCE_INLINE inline
#endif
#endif

namespace sdverb
{

// Largest magnitude allowed into stateful DSP (delay lines, filter
// states, envelope followers, IR data). 1e6 is 120 dB above full
// scale, so no real signal is affected, while every internal sum
// (8-line Hadamard mix, biquad state updates, FFT convolution
// accumulation) stays far from float overflow.
constexpr float kMaxSafeSample = 1.0e6f;

// Non-finite -> 0, finite values pass through unchanged.
SDVERB_FORCE_INLINE float sanitizeFinite(float x) noexcept
{
    return std::isfinite(x) ? x : 0.0f;
}

// Non-finite -> 0, finite values clamped to +/-kMaxSafeSample.
SDVERB_FORCE_INLINE float sanitizeSample(float x) noexcept
{
    return std::isfinite(x) ? std::clamp(x, -kMaxSafeSample, kMaxSafeSample) : 0.0f;
}

// Parameter guard: std::clamp propagates NaN, so parameters are
// checked for finiteness before clamping.
SDVERB_FORCE_INLINE float finiteOr(float x, float fallback) noexcept
{
    return std::isfinite(x) ? x : fallback;
}

} // namespace sdverb
