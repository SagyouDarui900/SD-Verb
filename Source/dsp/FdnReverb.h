#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "Sanitize.h"

// v1.3.1: the per-sample DSP functions must actually inline. GCC declined
// to inline GateDucker::processSample once the fast path made it larger,
// which cost ~30% on the ducking path (measured with the v1.3.1
// benchmark); forcing it recovered the old speed and more. The same is
// applied to the other hot per-sample functions here.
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

/**
 * 2nd-order Butterworth Biquad filter (allocation-free for audio thread).
 */
struct BiquadFilter
{
    void reset() noexcept
    {
        z1 = 0.0f;
        z2 = 0.0f;
    }

    void setLowPass(double sampleRate, float cutoffHz) noexcept
    {
        const double clampedFreq = std::clamp(static_cast<double>(cutoffHz), 10.0, sampleRate * 0.49);
        const double w0 = 2.0 * 3.14159265358979323846 * clampedFreq / sampleRate;
        const double cosW0 = std::cos(w0);
        const double sinW0 = std::sin(w0);
        constexpr double invSqrt2 = 0.70710678118654752440; // Butterworth Q = 1/sqrt(2)
        const double alpha = sinW0 * 0.5 / invSqrt2;
        const double a0Inv = 1.0 / (1.0 + alpha);

        b0 = static_cast<float>(((1.0 - cosW0) * 0.5) * a0Inv);
        b1 = static_cast<float>((1.0 - cosW0) * a0Inv);
        b2 = b0;
        a1 = static_cast<float>((-2.0 * cosW0) * a0Inv);
        a2 = static_cast<float>((1.0 - alpha) * a0Inv);
    }

    void setHighPass(double sampleRate, float cutoffHz) noexcept
    {
        const double clampedFreq = std::clamp(static_cast<double>(cutoffHz), 10.0, sampleRate * 0.49);
        const double w0 = 2.0 * 3.14159265358979323846 * clampedFreq / sampleRate;
        const double cosW0 = std::cos(w0);
        const double sinW0 = std::sin(w0);
        constexpr double invSqrt2 = 0.70710678118654752440;
        const double alpha = sinW0 * 0.5 / invSqrt2;
        const double a0Inv = 1.0 / (1.0 + alpha);

        b0 = static_cast<float>(((1.0 + cosW0) * 0.5) * a0Inv);
        b1 = static_cast<float>(-(1.0 + cosW0) * a0Inv);
        b2 = b0;
        a1 = static_cast<float>((-2.0 * cosW0) * a0Inv);
        a2 = static_cast<float>((1.0 - alpha) * a0Inv);
    }

    // RBJ peaking EQ (used by WetEq for the 500 Hz mid cut/boost).
    void setPeaking(double sampleRate, float freqHz, float gainDb, float q) noexcept
    {
        const double clampedFreq = std::clamp(static_cast<double>(freqHz), 10.0, sampleRate * 0.49);
        const double safeQ = std::max(0.1, static_cast<double>(q));
        const double w0 = 2.0 * 3.14159265358979323846 * clampedFreq / sampleRate;
        const double cosW0 = std::cos(w0);
        const double sinW0 = std::sin(w0);
        const double alpha = sinW0 / (2.0 * safeQ);
        const double a = std::pow(10.0, static_cast<double>(gainDb) / 40.0);
        const double a0Inv = 1.0 / (1.0 + alpha / a);

        b0 = static_cast<float>((1.0 + alpha * a) * a0Inv);
        b1 = static_cast<float>((-2.0 * cosW0) * a0Inv);
        b2 = static_cast<float>((1.0 - alpha * a) * a0Inv);
        a1 = static_cast<float>((-2.0 * cosW0) * a0Inv);
        a2 = static_cast<float>((1.0 - alpha / a) * a0Inv);
    }

    SDVERB_FORCE_INLINE float process(float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        // Self-recovery: a non-finite input or an overflowed state
        // (extreme finite input) would otherwise keep z1/z2 at NaN
        // forever. Reset the state and emit silence for this sample;
        // the next finite sample starts from a clean filter. The
        // single sum check catches any non-finite term (Inf + -Inf
        // is NaN, NaN propagates); a false positive would need all
        // three terms finite yet summing past FLT_MAX, which the
        // input clamp (kMaxSafeSample) rules out.
        if (!std::isfinite(y + z1 + z2))
        {
            z1 = 0.0f;
            z2 = 0.0f;
            return 0.0f;
        }
        return y;
    }

private:
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
    float a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;
};

/**
 * 1st-order allpass section for the band-Decay crossover split.
 * With ap = process(x), the pair low = 0.5 * (x + ap) /
 * high = 0.5 * (x - ap) is a 1st-order low-pass / high-pass pair
 * whose outputs sum to x exactly (no phase rotation at unity), so
 * enabling Band Decay at unity multipliers is transparent. The
 * coefficient is the bilinear-transform allpass coefficient with
 * frequency pre-warping: a = (tan(pi*fc/sr) - 1) / (tan(pi*fc/sr) + 1),
 * giving H(z) = (a + z^-1) / (1 + a*z^-1) with -90 degrees of phase
 * at fc.
 */
struct OnePoleAllpass
{
    void reset() noexcept { state = 0.0f; }

    void setCutoff(double sampleRate, float cutoffHz) noexcept
    {
        const double clampedFreq = std::clamp(static_cast<double>(cutoffHz), 10.0, sampleRate * 0.49);
        const double t = std::tan(3.14159265358979323846 * clampedFreq / sampleRate);
        coeff = static_cast<float>((t - 1.0) / (t + 1.0));
    }

    SDVERB_FORCE_INLINE float process(float x) noexcept
    {
        const float y = coeff * x + state;
        state = x - coeff * y;
        if (!std::isfinite(y + state))
        {
            state = 0.0f;
            return 0.0f;
        }
        return y;
    }

private:
    float coeff = 0.0f;
    float state = 0.0f;
};

/**
 * Simple 1-pole IIR low-pass damping filter.
 */
struct OnePoleLPF
{
    void reset() noexcept { state = 0.0f; }

    SDVERB_FORCE_INLINE float process(float x, float alpha) noexcept
    {
        state = (1.0f - alpha) * x + alpha * state;
        if (!std::isfinite(state))
            state = 0.0f;
        return state;
    }

private:
    float state = 0.0f;
};

/**
 * Pre-allocated circular delay line with linear interpolation.
 */
class DelayLine
{
public:
    void allocate(int maxSamples)
    {
        // Power-of-two or exact size + guard samples
        buffer.assign(static_cast<size_t>(maxSamples + 4), 0.0f);
        writeIndex = 0;
    }

    void reset() noexcept
    {
        std::fill(buffer.begin(), buffer.end(), 0.0f);
        writeIndex = 0;
    }

    SDVERB_FORCE_INLINE void push(float sample) noexcept
    {
        // No sanitize here on purpose: the cores guard their read
        // paths and reset poisoned lines, which also covers
        // non-finite values arising from overflow inside the
        // feedback sums. A push-side guard alone would leave a
        // poisoned filter state producing NaN forever.
        buffer[static_cast<size_t>(writeIndex)] = sample;
        if (++writeIndex >= static_cast<int>(buffer.size()))
            writeIndex = 0;
    }

    SDVERB_FORCE_INLINE float readLinear(float delaySamples) const noexcept
    {
        const int size = static_cast<int>(buffer.size());
        // A non-finite delay would make the int cast below
        // undefined; an unallocated line reads as silence.
        if (size < 4 || !std::isfinite(delaySamples))
            return 0.0f;
        const float clampedDelay = std::clamp(delaySamples, 1.0f, static_cast<float>(size - 2));
        const int dInt = static_cast<int>(clampedDelay);
        const float frac = clampedDelay - static_cast<float>(dInt);

        int idx0 = writeIndex - dInt;
        if (idx0 < 0) idx0 += size;
        int idx1 = idx0 - 1;
        if (idx1 < 0) idx1 += size;

        const float y0 = buffer[static_cast<size_t>(idx0)];
        const float y1 = buffer[static_cast<size_t>(idx1)];
        return y0 + frac * (y1 - y0);
    }

    SDVERB_FORCE_INLINE float readInt(int delaySamples) const noexcept
    {
        const int size = static_cast<int>(buffer.size());
        if (size < 4)
            return 0.0f;
        const int clampedDelay = std::clamp(delaySamples, 1, size - 2);
        int idx = writeIndex - clampedDelay;
        if (idx < 0) idx += size;
        return buffer[static_cast<size_t>(idx)];
    }

private:
    std::vector<float> buffer;
    int writeIndex = 0;
};

/**
 * Shared helpers for the reverb core and the convolution wet post-processor.
 */
// Feedback-loop quantization (default ~8.6 bit, trunc avoids limit cycles).
// v1.6.2 (F12): the step count is a parameter (lofi_steps, 256-1024,
// default 384 = the old fixed value), so existing presets sound the same.
SDVERB_FORCE_INLINE float quantizeLoFi(float x, float levels = 384.0f) noexcept
{
    x = sanitizeSample(x);
    if (std::abs(x) < 1.0e-4f)
        return 0.0f;
    const float lv = std::clamp(levels, 1.0f, 65536.0f);
    return std::trunc(x * lv) / lv;
}

// One-pole low-pass coefficient for a damping percentage:
// 0% -> 20 kHz, 100% -> 1 kHz (same curve as FdnReverb::getDampingAlpha)
SDVERB_FORCE_INLINE float dampingAlphaFor(float dampingPercent, double sampleRate) noexcept
{
    const float d = std::clamp(dampingPercent * 0.01f, 0.0f, 1.0f);
    const float fDamp = 20000.0f * std::pow(0.05f, d);
    return std::exp(-2.0f * 3.14159265358979323846f * fDamp / static_cast<float>(sampleRate));
}

// v1.3.1: sine lookup table for the slow LFOs (MOD 0.3 Hz, SPRING 0.4 Hz)
// and the SHIMMER raised-cosine crossfade. std::sin/std::cos per line per
// sample was a measurable part of the MOD / SPRING / SHIMMER cost; a
// 2048-entry table with linear interpolation keeps the error below
// ~1e-6 (far below audibility) while removing the trig calls.
SDVERB_FORCE_INLINE float sinLfo(float phase) noexcept
{
    if (!std::isfinite(phase))
        return 0.0f;
    static const std::array<float, 2048> table = [] {
        std::array<float, 2048> t {};
        constexpr double twoPi = 2.0 * 3.14159265358979323846;
        for (int i = 0; i < 2048; ++i)
            t[static_cast<size_t>(i)] = static_cast<float>(std::sin(twoPi * i / 2048.0));
        return t;
    }();
    // Phase is kept in [0, 2*pi); wrap defensively for callers that pass
    // a raw 0..1 phase or a 2*pi-scaled phase.
    float p = phase;
    constexpr float twoPiF = 2.0f * 3.14159265358979323846f;
    if (p < 0.0f || p >= twoPiF)
        p -= twoPiF * std::floor(p / twoPiF);
    const float pos = p * (2048.0f / twoPiF);
    const int idx = static_cast<int>(pos);
    const float frac = pos - static_cast<float>(idx);
    const float a = table[static_cast<size_t>(idx)];
    const float b = table[static_cast<size_t>((idx + 1) & 2047)];
    return a + frac * (b - a);
}

// cos(2*pi*x) via the same table (x in [0, 1)): cos is sin shifted by 1/4 turn.
SDVERB_FORCE_INLINE float cosUnit(float x) noexcept
{
    float p = x - std::floor(x);
    return sinLfo((p + 0.25f) * 2.0f * 3.14159265358979323846f);
}

/**
 * Wet post-processor for the convolution path (no feedback loop there):
 * a one-pole damping low-pass plus the same Lo-Fi sample-rate reduction
 * and quantization used inside the FDN / Schroeder feedback loops.
 * Allocation-free on the audio thread.
 */
struct ConvWetPost
{
    void prepare(double newSampleRate) noexcept
    {
        sampleRate = (newSampleRate > 0.0) ? newSampleRate : 44100.0;
        lofiHoldInterval = std::max(1, static_cast<int>(std::round(sampleRate / 14700.0)));
        // v1.6.2 (F12): anti-alias 1-pole before the Lo-Fi sample &
        // hold, at the hold rate's Nyquist (~7.35 kHz).
        lofiAaAlpha = std::exp(-2.0f * 3.14159265358979323846f * 7350.0f / static_cast<float>(sampleRate));
        reset();
    }

    void reset() noexcept
    {
        dampL.reset();
        dampR.reset();
        aaL.reset();
        aaR.reset();
        lofiCounter = 0;
        lofiHoldL = 0.0f;
        lofiHoldR = 0.0f;
    }

    SDVERB_FORCE_INLINE void processSample(float inL, float inR, float dampAlpha, bool lofiEnabled,
                              float& outL, float& outR, float lofiSteps = 384.0f) noexcept
    {
        float dL = dampL.process(inL, dampAlpha);
        float dR = dampR.process(inR, dampAlpha);

        if (lofiEnabled)
        {
            // v1.6.2 (F12): low-pass at the hold rate's Nyquist
            // before the hold, so the hold does not fold ultrasonic
            // content down into the audible band. Runs only while
            // Lo-Fi is on, so the dry wet path is untouched.
            dL = aaL.process(dL, lofiAaAlpha);
            dR = aaR.process(dR, lofiAaAlpha);
            if (lofiCounter == 0)
            {
                lofiHoldL = quantizeLoFi(dL, lofiSteps);
                lofiHoldR = quantizeLoFi(dR, lofiSteps);
            }
            if (++lofiCounter >= lofiHoldInterval)
                lofiCounter = 0;
            dL = lofiHoldL;
            dR = lofiHoldR;
        }

        outL = sanitizeFinite(dL);
        outR = sanitizeFinite(dR);
    }

private:
    double sampleRate = 44100.0;
    OnePoleLPF dampL, dampR;
    OnePoleLPF aaL, aaR;
    float lofiAaAlpha = 0.5f;
    int lofiHoldInterval = 3;
    int lofiCounter = 0;
    float lofiHoldL = 0.0f, lofiHoldR = 0.0f;
};

/**
 * v1.3.0 wet-path processors (all allocation-free on the audio thread).
 *
 * WetEq: HPF / LPF / peaking EQ applied to the Wet signal only, so the
 * Dry signal is never coloured. The mid cut follows the wiki
 * guideline of cutting the low/mid band (~500 Hz) out of the reverb tail.
 * The mid frequency is a parameter (wet_mid_freq, default 500 Hz);
 * the old fixed 500 Hz is the default, so existing presets sound the same.
 *
 * EarlyReflections: four fixed taps (5 / 11 / 19 / 29 ms) mixed into the Wet
 * signal. Amount 0% is a true bypass (no taps, no level change).
 * v1.4.0: ER/Late balance (0-100%, 50% = unchanged) and ER size
 * (tap-delay scale 0.5-2.0x, 1.0 = unchanged).
 *
 * WetDelayLR: delays only the right Wet channel by 0-40 ms (L/R delay
 * offset / doubling; ~20 ms is the wiki guideline). Delay 0 ms is a bypass.
 */
struct WetEq
{
    void prepare(double newSampleRate) noexcept
    {
        sampleRate = (newSampleRate > 0.0) ? newSampleRate : 44100.0;
        lastHpfHz = -1.0f;
        lastLpfHz = -1.0f;
        lastMidDb = -999.0f;
        lastMidFreqHz = -1.0f;
        reset();
    }

    void reset() noexcept
    {
        hpfL.reset(); hpfR.reset();
        lpfL.reset(); lpfR.reset();
        midL.reset(); midR.reset();
    }

    // midFreqHz defaults to 500 Hz (the old fixed frequency), so
    // existing callers keep the old sound. The peaking coefficients
    // are recomputed when either the gain or the frequency changes:
    // a frequency move while the gain is 0 dB (bypassed) must still
    // take effect when the gain later moves away from 0 dB.
    void update(float hpfHz, float lpfHz, float midDb, float midFreqHz = 500.0f) noexcept
    {
        hpfHz = finiteOr(hpfHz, 20.0f);
        lpfHz = finiteOr(lpfHz, 20000.0f);
        midDb = finiteOr(midDb, 0.0f);
        midFreqHz = std::clamp(finiteOr(midFreqHz, 500.0f), 20.0f, 20000.0f);
        if (std::abs(hpfHz - lastHpfHz) > 0.01f)
        {
            lastHpfHz = hpfHz;
            hpfL.setHighPass(sampleRate, hpfHz);
            hpfR.setHighPass(sampleRate, hpfHz);
        }
        if (std::abs(lpfHz - lastLpfHz) > 0.01f)
        {
            lastLpfHz = lpfHz;
            lpfL.setLowPass(sampleRate, lpfHz);
            lpfR.setLowPass(sampleRate, lpfHz);
        }
        if (std::abs(midDb - lastMidDb) > 0.01f || std::abs(midFreqHz - lastMidFreqHz) > 0.01f)
        {
            lastMidDb = midDb;
            lastMidFreqHz = midFreqHz;
            midL.setPeaking(sampleRate, midFreqHz, midDb, 1.0f);
            midR.setPeaking(sampleRate, midFreqHz, midDb, 1.0f);
        }
        // v1.3.1: at the default (20 Hz HPF / 20 kHz LPF / 0 dB mid) the
        // three filters are a pass-through, so the six biquads per sample
        // are skipped entirely. The bypass flag only depends on the
        // requested values, never on stale coefficients: leaving bypass
        // always goes through update() first, which recomputes any
        // coefficient whose value changed while bypassed.
        const bool wantBypass = (hpfHz <= 20.5f && lpfHz >= 19999.5f && std::abs(midDb) <= 0.01f);
        // Reset stale filter states when leaving bypass so re-enabling
        // WetEq never replays pre-bypass transients.
        if (bypass && !wantBypass)
            reset();
        bypass = wantBypass;
    }

    bool isBypassed() const noexcept { return bypass; }

    SDVERB_FORCE_INLINE void processSample(float inL, float inR, float& outL, float& outR) noexcept
    {
        if (bypass)
        {
            outL = sanitizeFinite(inL);
            outR = sanitizeFinite(inR);
            return;
        }
        outL = midL.process(lpfL.process(hpfL.process(inL)));
        outR = midR.process(lpfR.process(hpfR.process(inR)));
    }

private:
    double sampleRate = 44100.0;
    BiquadFilter hpfL, hpfR, lpfL, lpfR, midL, midR;
    float lastHpfHz = -1.0f, lastLpfHz = -1.0f, lastMidDb = -999.0f, lastMidFreqHz = -1.0f;
    bool bypass = true;
};

struct EarlyReflections
{
    static constexpr std::array<float, 4> kTapMs = { 5.0f, 11.0f, 19.0f, 29.0f };
    static constexpr std::array<float, 4> kTapGain = { 0.50f, 0.35f, 0.25f, 0.18f };

    void prepare(double newSampleRate) noexcept
    {
        sampleRate = (newSampleRate > 0.0) ? newSampleRate : 44100.0;
        const int maxSamples = static_cast<int>(std::ceil(0.064 * std::max(sampleRate, 192000.0))) + 16;
        tapL.allocate(maxSamples);
        tapR.allocate(maxSamples);
        reset();
    }

    void reset() noexcept
    {
        tapL.reset();
        tapR.reset();
        erHpfL.reset();
        erHpfR.reset();
        erLpfL.reset();
        erLpfR.reset();
        wasActive = false;
        wasFiltered = false;
    }

    // v1.6.2 (F3): coefficients for the Filtered ER source (a
    // parallel HPF -> LPF at the input Low/High Cut values, no
    // pre-delay). Only the coefficients move here; the filtering
    // itself runs in processWithSource(). Mirrors WetEq::update():
    // leaving the both-at-defaults bypass resets the states so a
    // re-enable never replays stale transients.
    void updateErFilters(float hpfHz, float lpfHz) noexcept
    {
        hpfHz = finiteOr(hpfHz, 20.0f);
        lpfHz = finiteOr(lpfHz, 20000.0f);
        const bool wantBypass = (hpfHz <= 20.5f && lpfHz >= 19999.5f);
        if (bypassErFilters && !wantBypass)
        {
            erHpfL.reset();
            erHpfR.reset();
            erLpfL.reset();
            erLpfR.reset();
        }
        bypassErFilters = wantBypass;
        if (std::abs(hpfHz - lastErHpfHz) > 0.01f)
        {
            lastErHpfHz = hpfHz;
            erHpfL.setHighPass(sampleRate, hpfHz);
            erHpfR.setHighPass(sampleRate, hpfHz);
        }
        if (std::abs(lpfHz - lastErLpfHz) > 0.01f)
        {
            lastErLpfHz = lpfHz;
            erLpfL.setLowPass(sampleRate, lpfHz);
            erLpfR.setLowPass(sampleRate, lpfHz);
        }
    }

    // v1.6.2 (F3): ER source select. Dry (false) feeds the taps
    // from the raw dry signal, exactly as before. Filtered (true)
    // runs the dry through the parallel HPF -> LPF first, so the
    // reflections follow the input band while the distance stays on
    // Pre-Delay. Switching back to Filtered after Dry resets the
    // filter states, so no stale pre-history leaks into the taps.
    SDVERB_FORCE_INLINE void processWithSource(float inL, float inR, bool filtered,
                                               float amountPercent, float balancePercent,
                                               float sizeFactor,
                                               float& outL, float& outR) noexcept
    {
        if (filtered != wasFiltered)
        {
            if (filtered)
            {
                erHpfL.reset();
                erHpfR.reset();
                erLpfL.reset();
                erLpfR.reset();
            }
            wasFiltered = filtered;
        }
        if (filtered && !bypassErFilters)
        {
            inL = erLpfL.process(erHpfL.process(inL));
            inR = erLpfR.process(erHpfR.process(inR));
        }
        process(inL, inR, amountPercent, balancePercent, sizeFactor, outL, outR);
    }

    // v1.4.0: balance (ER/Late balance) and size (tap-delay scale).
    // balance scales the ER level relative to the late tail: 50% is a
    // factor of 1.0 (unchanged sound), 0% silences the ERs, 100%
    // doubles them. size multiplies the four tap delays (5/11/19/29 ms
    // x 0.5-2.0, i.e. up to 58 ms); the delay lines are sized for
    // 64 ms at the maximum sample rate, so the longest tap still fits.
    SDVERB_FORCE_INLINE void process(float inL, float inR, float amountPercent,
                                     float balancePercent, float sizeFactor,
                                     float& outL, float& outR) noexcept
    {
        const float amt = std::clamp(finiteOr(amountPercent, 0.0f) * 0.01f, 0.0f, 1.0f);
        if (amt <= 0.0f)
        {
            // v1.3.1: at 0% the taps are not fed at all, so the two delay
            // writes and the four tap reads per sample are skipped. Clear
            // the taps once on deactivation so turning the amount back up
            // truly starts from empty taps (no stale pre-history).
            if (wasActive)
            {
                tapL.reset();
                tapR.reset();
                wasActive = false;
            }
            outL = 0.0f;
            outR = 0.0f;
            return;
        }
        wasActive = true;
        // The taps are fed the raw dry signal, which can be an
        // extreme finite value; clamp before it enters the lines
        // so the tap sum cannot overflow to Inf.
        tapL.push(sanitizeSample(inL));
        tapR.push(sanitizeSample(inR));
        const float size = std::clamp(finiteOr(sizeFactor, 1.0f), 0.5f, 2.0f);
        float sumL = 0.0f, sumR = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            const float d = kTapMs[static_cast<size_t>(i)] * size * 0.001f * static_cast<float>(sampleRate);
            sumL += kTapGain[static_cast<size_t>(i)] * tapL.readLinear(d);
            sumR += kTapGain[static_cast<size_t>(i)] * tapR.readLinear(d);
        }
        // Overall 0.5 keeps the summed taps below the direct wet level;
        // balance/50 is 1.0 at the 50% default, so the sound is unchanged.
        const float bal = std::clamp(finiteOr(balancePercent, 50.0f) * 0.01f, 0.0f, 1.0f) * 2.0f;
        outL = 0.5f * amt * bal * sumL;
        outR = 0.5f * amt * bal * sumR;
    }

    // Backwards-compatible overload: balance 50%, size 1.0 (v1.3.x sound).
    SDVERB_FORCE_INLINE void process(float inL, float inR, float amountPercent, float& outL, float& outR) noexcept
    {
        process(inL, inR, amountPercent, 50.0f, 1.0f, outL, outR);
    }

private:
    double sampleRate = 44100.0;
    DelayLine tapL, tapR;
    bool wasActive = false;
    // v1.6.2 (F3): parallel HPF -> LPF for the Filtered ER source
    BiquadFilter erHpfL, erHpfR, erLpfL, erLpfR;
    float lastErHpfHz = -1.0f, lastErLpfHz = -1.0f;
    bool bypassErFilters = true;
    bool wasFiltered = false;
};

struct WetDelayLR
{
    void prepare(double newSampleRate) noexcept
    {
        sampleRate = (newSampleRate > 0.0) ? newSampleRate : 44100.0;
        const int maxSamples = static_cast<int>(std::ceil(0.048 * std::max(sampleRate, 192000.0))) + 16;
        delayR.allocate(maxSamples);
        reset();
    }

    void reset() noexcept { delayR.reset(); }

    SDVERB_FORCE_INLINE void process(float inL, float inR, float delayMs, float& outL, float& outR) noexcept
    {
        outL = inL;
        const float delaySamples = std::clamp(finiteOr(delayMs, 0.0f), 0.0f, 40.0f) * 0.001f * static_cast<float>(sampleRate);
        if (delaySamples >= 1.0f)
            outR = delayR.readLinear(delaySamples);
        else
            outR = inR;
        delayR.push(sanitizeSample(inR));
    }

private:
    double sampleRate = 44100.0;
    DelayLine delayR;
};

/**
 * SD-Verb Reverb Engine:
 *   Mode 0 (DENSE):   8ch Hadamard FDN (Ambience-inspired)
 *   Mode 1 (METAL):   4-parallel Comb + 2-series Allpass per channel (SH-1/Solidverb-inspired)
 *   Mode 2 (PLATE):   8ch Hadamard FDN with shorter, denser delay table (fast build-up, bright)
 *   Mode 3 (MOD):     DENSE FDN with slow LFO modulation of the delay lengths
 *   Mode 4 (SHIMMER): DENSE FDN with a pitch shifter in the feedback path
 *   Mode 5 (SPRING):  4-parallel Comb + 4-series dispersive Allpass per channel (modulated)
 *   Mode 6 (CONV):    marker only — the FDN core is bypassed, the processor runs
 *                      juce::dsp::Convolution instead
 *   Mode 7 (CHAMBER): 8ch Hadamard FDN with a shorter, more closely spaced
 *                      delay table than DENSE (denser, shorter chamber tail)
 *   Mode 8 (ROOM):    8ch Hadamard FDN with a much shorter delay table
 *                      (small-room early reflections, short tail)
 * v1.5.0: the FDN cores (DENSE / PLATE / MOD / SHIMMER / CHAMBER / ROOM)
 * share one processFdn with three new controls: MOD rate (was a fixed
 * 0.3 Hz), Diffusion (Hadamard mixing amount, 100% = the old behaviour)
 * and per-band Decay multipliers (low <= 200 Hz, mid, high >= 2 kHz).
 * METAL / SPRING / CONV do not use Diffusion or band Decay (documented
 * in the README): their feedback structures have no FDN mixing stage.
 * Includes Pre-Delay and 2nd-order Butterworth Input HPF/LPF.
 */
class FdnReverb
{
public:
    enum class Algorithm
    {
        Dense = 0,
        Metal = 1,
        Plate = 2,
        Mod = 3,
        Shimmer = 4,
        Spring = 5,
        Conv = 6,
        Chamber = 7,
        Room = 8
    };

    static constexpr double kMaxSupportedSampleRate = 192000.0;
    static constexpr double kBaseSampleRate = 44100.0;
    // v1.3.2 (L1 fix): was 500 ms, which clipped slow-BPM sync pre-delays
    // (120 BPM 1/4 = 500 ms exactly; 60 BPM 1/4 = 1000 ms, 1/2 = 2000 ms).
    // 2000 ms covers every note value down to 60 BPM and 1/4 notes down to
    // 30 BPM. The cost is the pre-delay buffers: 2000 ms at 192 kHz is
    // ~384k samples (~1.5 MB) per channel, allocated once in prepare().
    // 20 BPM 1/2 notes (6000 ms) are still clamped; that is an extreme
    // corner and the clamp is documented in the README.
    static constexpr float kMaxPreDelayMs = 2000.0f;

    // 44.1 kHz base prime delay lengths for DENSE / MOD / SHIMMER (8ch FDN)
    static constexpr std::array<int, 8> kDenseBaseDelays = {
        1117, 1277, 1451, 1627, 1811, 2017, 2237, 2473
    };

    // 44.1 kHz base prime delay lengths for PLATE (8ch FDN):
    // shorter and more closely spaced than DENSE -> faster build-up, brighter tail
    static constexpr std::array<int, 8> kPlateBaseDelays = {
        613, 719, 839, 977, 1103, 1277, 1451, 1627
    };

    // 44.1 kHz base delay lengths for CHAMBER (8ch FDN): shorter and
    // more closely spaced than DENSE -> denser build-up, shorter tail.
    static constexpr std::array<int, 8> kChamberBaseDelays = {
        911, 1031, 1163, 1301, 1451, 1607, 1783, 1949
    };

    // 44.1 kHz base delay lengths for ROOM (8ch FDN): much shorter than
    // DENSE -> small-room early reflections, short tail. The longest
    // line (1031) is still above the shortest DENSE line, so the room
    // keeps some body instead of collapsing to a slapback.
    static constexpr std::array<int, 8> kRoomBaseDelays = {
        389, 449, 521, 613, 701, 809, 919, 1031
    };

    // 44.1 kHz base delay lengths for METAL (4 Comb + 2 Allpass)
    static constexpr std::array<int, 4> kMetalCombBaseDelays = {
        1117, 1277, 1451, 1627
    };
    static constexpr std::array<int, 2> kMetalAllpassBaseDelays = {
        225, 556
    };
    static constexpr int kMetalRightOffsetSamples = 23;
    static constexpr float kAllpassGain = 0.5f;

    // 44.1 kHz base delay lengths for SPRING (4 Comb + 4 dispersive Allpass)
    static constexpr std::array<int, 4> kSpringCombBaseDelays = {
        811, 977, 1153, 1327
    };
    static constexpr std::array<int, 4> kSpringAllpassBaseDelays = {
        89, 179, 281, 401
    };
    // Right-channel offset (fixed time, 23 samples at 44.1 kHz) decorrelates L/R
    static constexpr int kSpringRightOffsetSamples = 23;
    // SPRING allpass delay modulation: +/-3 samples at 0.4 Hz (the "drip")
    static constexpr float kSpringModDepthSamples = 3.0f;
    static constexpr float kSpringModRateHz = 0.4f;

    // MOD: delay modulation rate, now a parameter (v1.5.0 `mod_rate`,
    // 0.05-10 Hz). kModRateHz is the default, i.e. the fixed rate used
    // before v1.5.0. Depth comes from the parameter.
    static constexpr float kModRateHz = 0.3f;
    static constexpr float kModMaxDepthSamples = 8.0f;

    // v1.5.0 band Decay: crossover frequencies for the per-line band
    // split in the FDN feedback loop. Low is <= 200 Hz, high is
    // >= 2 kHz, mid is between them.
    //
    // The split is two cascaded 1st-order allpass sections
    // (subtractive crossover): with apLow / apHigh the allpass
    // outputs, low = 0.5 * (x + apLow), rest = 0.5 * (x - apLow),
    // mid = 0.5 * (rest + apHigh), high = 0.5 * (rest - apHigh).
    // low + mid + high = x exactly at every frequency, so at unity
    // multipliers the split is transparent (no phase rotation; a
    // Linkwitz-Riley cascade was measured to change the tail energy
    // several-fold at unity through its allpass phase lag in the
    // feedback loop, which would make merely enabling Band Decay
    // audible). The previous parallel Butterworth split with
    // mid = x - low - high also summed to x, but |mid| reached 1.23
    // near the crossovers, so a boosted mid band was emphasised
    // beyond its set gain (weighted-sum peak 5.06 for gains
    // 0.25/4/0.25, measured) and the opposite combination notched
    // to 0.05. The allpass split's weighted sum never exceeds the
    // largest band gain (peak 3.66 for the same gains) and its
    // deepest notch is 0.29. The trade-off is the gentler
    // 6 dB/oct slope: band separation is softer than the old
    // 12 dB/oct pair. At the defaults (all multipliers 1.0) the
    // band path is skipped entirely either way.
    static constexpr float kBandLowCutoffHz = 200.0f;
    static constexpr float kBandHighCutoffHz = 2000.0f;
    // v1.5.0 band Decay: the per-band feedback gain is clamped so the
    // effective loop gain of any line never exceeds this (the nominal
    // feedback gain is already below 1; without the clamp a 4x low
    // multiplier at a 10 s decay would push the loop gain above 1 and
    // the FDN would run away). At a 0.8 s decay the clamp only bites
    // above ~3.9x, so the full 0.25-4.0x range is usable at short decays.
    static constexpr float kBandMaxLoopGain = 0.995f;

    // SHIMMER: modulated-delay pitch shifter in the feedback path.
    // The parameter maps 0-100% to a gain of 0..kShimMaxFeedbackGain, but the
    // effective gain is capped inside processFdn (see below): the FDN's
    // resonant peaks grow as the line feedback gains approach 1, so the
    // shifter gain must shrink with the decay or the outer loop runs away.
    static constexpr float kShimBaseDelaySamples = 2048.0f;
    static constexpr float kShimMaxFeedbackGain = 0.5f;
    // Stability factor for the shimmer outer loop (see processFdn):
    // effectiveShimGain = (shimGain / kShimMaxFeedbackGain) * cap, where
    // cap = kShimStabilityFactor * (1 - maxLineGain) (v1.6.2, F2: the knob
    // is normalized to the cap, so 100% is the cap itself).
    // Measured with an impulse sweep (decay 0.3-4 s, size 100%, +12 semitones):
    // the loop goes unstable at shimGain 0.25-0.5 (decay 0.3 s), 0.10-0.15
    // (decay 1 s), 0.05-0.10 (decay 2 s and 4 s). A factor of 0.2 keeps the
    // effective gain about 2.8-11.7x below those thresholds at every decay
    // (recomputed 2026-12-30 against the shortest effective line; the
    // earlier "1.4-2.7x" was wrong).
    // v1.6.2 (F2): the knob is normalized to the cap: 100% means "the
    // most this Size / Decay allows", so the scale no longer lies.
    // safe = (amount / 100) * cap, where cap = 0.2 * (1 - maxLineGain).
    static constexpr float kShimStabilityFactor = 0.2f;

    void prepare(double newSampleRate)
    {
        sampleRate = (newSampleRate > 0.0) ? newSampleRate : 44100.0;

        // v1.3.1: build the sine lookup table here (not on the audio thread)
        (void)sinLfo(0.0f);

        // Pre-allocate buffers to accommodate up to 192 kHz & Size = 100% & Pre-Delay = kMaxPreDelayMs
        const double maxRatio = std::max(sampleRate, kMaxSupportedSampleRate) / kBaseSampleRate;
        const int maxPreDelaySamples = static_cast<int>(std::ceil(kMaxPreDelayMs * 0.001 * std::max(sampleRate, kMaxSupportedSampleRate))) + 16;

        preDelayL.allocate(maxPreDelaySamples);
        preDelayR.allocate(maxPreDelaySamples);

        for (int i = 0; i < 8; ++i)
        {
            // FDN lines must hold the longest base table (DENSE) at full size
            const int maxLen = static_cast<int>(std::ceil(kDenseBaseDelays[static_cast<size_t>(i)] * maxRatio)) + 16;
            fdnDelays[static_cast<size_t>(i)].allocate(maxLen);
        }

        {
            const int maxLen = static_cast<int>(std::ceil(kShimBaseDelaySamples * maxRatio)) + 16;
            shimDelayL.allocate(maxLen);
            shimDelayR.allocate(maxLen);
        }

        for (int i = 0; i < 4; ++i)
        {
            const int maxLen = static_cast<int>(std::ceil((kSpringCombBaseDelays[static_cast<size_t>(i)] + kSpringRightOffsetSamples) * maxRatio)) + 16;
            springCombL[static_cast<size_t>(i)].allocate(maxLen);
            springCombR[static_cast<size_t>(i)].allocate(maxLen);
        }

        for (int i = 0; i < 4; ++i)
        {
            const int maxLen = static_cast<int>(std::ceil((kSpringAllpassBaseDelays[static_cast<size_t>(i)] + kSpringRightOffsetSamples) * maxRatio)) + 16;
            springAllpassL[static_cast<size_t>(i)].allocate(maxLen);
            springAllpassR[static_cast<size_t>(i)].allocate(maxLen);
        }

        for (int i = 0; i < 4; ++i)
        {
            const int maxLen = static_cast<int>(std::ceil((kMetalCombBaseDelays[static_cast<size_t>(i)] + kMetalRightOffsetSamples) * maxRatio)) + 16;
            metalCombL[static_cast<size_t>(i)].allocate(maxLen);
            metalCombR[static_cast<size_t>(i)].allocate(maxLen);
        }

        for (int i = 0; i < 2; ++i)
        {
            const int maxLen = static_cast<int>(std::ceil((kMetalAllpassBaseDelays[static_cast<size_t>(i)] + kMetalRightOffsetSamples) * maxRatio)) + 16;
            metalAllpassL[static_cast<size_t>(i)].allocate(maxLen);
            metalAllpassR[static_cast<size_t>(i)].allocate(maxLen);
        }

        lastHpfHz = -1.0f;
        lastLpfHz = -1.0f;
        lastDampingPercent = -1.0f;
        lastFdnSizeFactor = -1.0f;
        lastFdnDecaySec = -1.0f;
        cachedFdnTable = nullptr;
        lastMetalSizeFactor = -1.0f;
        lastMetalDecaySec = -1.0f;
        lastSpringSizeFactor = -1.0f;
        lastSpringDecaySec = -1.0f;

        // v1.5.0 band Decay: per-line allpass crossover sections
        // (see kBandLowCutoffHz). Coefficients depend only on the
        // sample rate (fixed 200 Hz / 2 kHz), so they are set once
        // here, never on the audio thread.
        for (int i = 0; i < 8; ++i)
        {
            bandApLow[static_cast<size_t>(i)].setCutoff(sampleRate, kBandLowCutoffHz);
            bandApHigh[static_cast<size_t>(i)].setCutoff(sampleRate, kBandHighCutoffHz);
        }
        lastBandLowMult = 1.0f;
        lastBandMidMult = 1.0f;
        lastBandHighMult = 1.0f;
        bandActive = false;

        lofiHoldInterval = std::max(1, static_cast<int>(std::round(sampleRate / 14700.0)));
        // v1.6.2 (F12): anti-alias 1-pole before the Lo-Fi sample &
        // hold, at the hold rate's Nyquist (~7.35 kHz).
        lofiAaAlpha = std::exp(-2.0f * 3.14159265358979323846f * 7350.0f / static_cast<float>(sampleRate));
        feedbackGainPowCount = 0;

        // v1.6.2 (F4): the FDN read positions glide toward a new
        // delay table with a ~3 ms one-pole, so a same-core switch
        // never jumps the read position.
        fdnLenGlideAlpha = 1.0f - std::exp(-1.0f / (0.003f * static_cast<float>(sampleRate)));

        reset();
        updateFilters(120.0f, 12000.0f);
    }

    void reset() noexcept
    {
        preDelayL.reset();
        preDelayR.reset();
        hpfL.reset();
        hpfR.reset();
        lpfL.reset();
        lpfR.reset();
        resetReverbState();
    }

    void resetReverbState() noexcept
    {
        for (auto& d : fdnDelays) d.reset();
        for (auto& f : fdnDamp) f.reset();

        shimDelayL.reset();
        shimDelayR.reset();
        shimPhase = 0.0f;
        shimFbL = 0.0f;
        shimFbR = 0.0f;
        for (int i = 0; i < 8; ++i)
            modPhase[static_cast<size_t>(i)] = static_cast<float>(i) * 2.39996322972865332f;

        for (auto& d : springCombL) d.reset();
        for (auto& d : springCombR) d.reset();
        for (auto& f : springDampL) f.reset();
        for (auto& f : springDampR) f.reset();
        for (auto& ap : springAllpassL) ap.reset();
        for (auto& ap : springAllpassR) ap.reset();
        for (int i = 0; i < 4; ++i)
            springModPhase[static_cast<size_t>(i)] = static_cast<float>(i) * 2.39996322972865332f;

        for (auto& d : metalCombL) d.reset();
        for (auto& d : metalCombR) d.reset();
        for (auto& f : metalDampL) f.reset();
        for (auto& f : metalDampR) f.reset();
        for (auto& ap : metalAllpassL) ap.reset();
        for (auto& ap : metalAllpassR) ap.reset();

        lofiCounterFdn = 0;
        lofiHoldFdn.fill(0.0f);
        for (auto& f : lofiAaFdn) f.reset();
        lofiCounterMetal = 0;
        lofiHoldMetalL.fill(0.0f);
        lofiHoldMetalR.fill(0.0f);
        for (auto& f : lofiAaMetalL) f.reset();
        for (auto& f : lofiAaMetalR) f.reset();
        lofiCounterSpring = 0;
        lofiHoldSpringL.fill(0.0f);
        lofiHoldSpringR.fill(0.0f);
        for (auto& f : lofiAaSpringL) f.reset();
        for (auto& f : lofiAaSpringR) f.reset();

        // v1.6.2 (F2): shimmer effective-gain / skip state
        lastEffectiveShimGain = 0.0f;
        shimSkipped = false;

        // v1.6.2 (F4): after a reset the reads snap to the cached
        // lengths (the lines are empty then anyway).
        fdnReadLenInit = false;

        // v1.5.0 band Decay state
        for (int i = 0; i < 8; ++i)
        {
            bandApLow[static_cast<size_t>(i)].reset();
            bandApHigh[static_cast<size_t>(i)].reset();
        }
        lastBandLowMult = 1.0f;
        lastBandMidMult = 1.0f;
        lastBandHighMult = 1.0f;
        bandActive = false;

        // v1.3.1 fast-path state
        lastFdnOutPeak = 0.0f;
        lastMetalOutPeak = 0.0f;
        lastSpringOutPeak = 0.0f;
        fdnSilentRun = 0;
        metalSilentRun = 0;
        springSilentRun = 0;
        fdnFastPathSkips = 0;
        metalFastPathSkips = 0;
        springFastPathSkips = 0;
    }

    // v1.6.2 (F2): the last effective shimmer gain after the
    // stability cap, and whether the shifter read is currently
    // skipped because the cap squeezed it below audibility
    // (< 0.001, about -60 dB). The processor mirrors these into
    // atomics for the editor; both are 0 / false while SHIMMER
    // is off or its amount is 0.
    float getEffectiveShimGain() const noexcept { return lastEffectiveShimGain; }
    bool isShimmerSkipped() const noexcept { return shimSkipped; }

    // v1.3.1: how many samples took the tail-silence fast path (all cores).
    // Used by the v1.3.1 performance test to prove the path actually engages.
    uint64_t getFastPathSkipCount() const noexcept
    {
        return fdnFastPathSkips + metalFastPathSkips + springFastPathSkips;
    }

    // How many std::pow calls computeFeedbackGain has made. Used
    // by the pow-reduction regression test to prove the gain
    // recompute stays within its per-sample budget while Size /
    // Decay are smoothing.
    uint64_t getFeedbackGainPowCount() const noexcept
    {
        return feedbackGainPowCount;
    }

    // v1.3.1 denormal cleanup: zero every delay line and filter state in
    // all cores. Called once when a core's tail-silence fast path first
    // engages (its contents are below -100 dBFS, so zeroing them is
    // inaudible). This removes any denormal values lingering in the lines
    // instead of paying for a per-sample flush on the hot path: a
    // per-sample flush was measured at 10-25% slower on the FDN / SHIMMER
    // / METAL cores. The plugin audio thread additionally runs under
    // JUCE ScopedNoDenormals (hardware FTZ/DAZ), which is the primary
    // denormal defence while audio is playing.
    void flushDenormalState() noexcept
    {
        for (auto& d : fdnDelays) d.reset();
        for (auto& f : fdnDamp) f.reset();
        for (auto& f : bandApLow) f.reset();
        for (auto& f : bandApHigh) f.reset();
        for (auto& f : lofiAaFdn) f.reset();
        for (auto& f : lofiAaMetalL) f.reset();
        for (auto& f : lofiAaMetalR) f.reset();
        for (auto& f : lofiAaSpringL) f.reset();
        for (auto& f : lofiAaSpringR) f.reset();
        shimDelayL.reset();
        shimDelayR.reset();
        shimFbL = 0.0f;
        shimFbR = 0.0f;
        for (auto& d : springCombL) d.reset();
        for (auto& d : springCombR) d.reset();
        for (auto& f : springDampL) f.reset();
        for (auto& f : springDampR) f.reset();
        for (auto& ap : springAllpassL) ap.reset();
        for (auto& ap : springAllpassR) ap.reset();
        for (auto& d : metalCombL) d.reset();
        for (auto& d : metalCombR) d.reset();
        for (auto& f : metalDampL) f.reset();
        for (auto& f : metalDampR) f.reset();
        for (auto& ap : metalAllpassL) ap.reset();
        for (auto& ap : metalAllpassR) ap.reset();
        hpfL.reset();
        hpfR.reset();
        lpfL.reset();
        lpfR.reset();
    }

    // v1.6.2 (F4): the six algorithms sharing the 8-channel FWHT
    // FDN core (DENSE / PLATE / MOD / SHIMMER / CHAMBER / ROOM)
    // differ only in the delay table and the modulation / shimmer
    // added on top, so switching between them keeps the tail.
    static bool isFdnAlgorithm(Algorithm algo) noexcept
    {
        return algo == Algorithm::Dense || algo == Algorithm::Plate
            || algo == Algorithm::Mod || algo == Algorithm::Shimmer
            || algo == Algorithm::Chamber || algo == Algorithm::Room;
    }

    void setAlgorithm(Algorithm newAlgo) noexcept
    {
        if (currentAlgo != newAlgo)
        {
            // v1.6.2 (F4): a switch inside the FDN family does not
            // reset the core: the delay lines keep their tails and
            // only the read positions glide to the new table (see
            // processFdn). A topology change (FDN <-> Schroeder <->
            // CONV) still resets; the processor fades the wet out
            // and back in around the switch.
            const bool keepTail = isFdnAlgorithm(currentAlgo) && isFdnAlgorithm(newAlgo);
            currentAlgo = newAlgo;
            if (!keepTail)
                resetReverbState();
        }
    }

    void updateFilters(float hpfHz, float lpfHz) noexcept
    {
        hpfHz = finiteOr(hpfHz, 120.0f);
        lpfHz = finiteOr(lpfHz, 12000.0f);
        if (std::abs(hpfHz - lastHpfHz) > 0.01f)
        {
            lastHpfHz = hpfHz;
            hpfL.setHighPass(sampleRate, hpfHz);
            hpfR.setHighPass(sampleRate, hpfHz);
        }
        if (std::abs(lpfHz - lastLpfHz) > 0.01f)
        {
            lastLpfHz = lpfHz;
            lpfL.setLowPass(sampleRate, lpfHz);
            lpfR.setLowPass(sampleRate, lpfHz);
        }
    }

    SDVERB_FORCE_INLINE float getDampingAlpha(float dampingPercent) noexcept
    {
        dampingPercent = finiteOr(dampingPercent, 0.0f);
        if (std::abs(dampingPercent - lastDampingPercent) > 1.0e-4f)
        {
            lastDampingPercent = dampingPercent;
            cachedDampAlpha = dampingAlphaFor(dampingPercent, sampleRate);
        }
        return cachedDampAlpha;
    }

    /**
     * Input stage only (Pre-Delay -> Input HPF/LPF). The convolution path in the
     * processor runs this per sample and feeds the result into the convolver;
     * processSample() runs it and then dispatches to the FDN / Schroeder core.
     */
    SDVERB_FORCE_INLINE void processInputStage(float inL, float inR, float preDelayMs,
                                  float& outL, float& outR) noexcept
    {
        // Non-finite input becomes silence and extreme finite
        // input is clamped before it can overflow the pre-delay
        // line or the input biquads (see Sanitize.h). The cores
        // additionally guard their read paths, so a non-finite
        // value arising internally also self-recovers.
        inL = sanitizeSample(inL);
        inR = sanitizeSample(inR);

        // 1. Pre-Delay (read-before-write with continuous linear interpolation down to 0 ms)
        const float clampedPreDelayMs = std::clamp(finiteOr(preDelayMs, 0.0f), 0.0f, kMaxPreDelayMs);
        const float preDelaySamples = std::max(0.0f, clampedPreDelayMs * 0.001f * static_cast<float>(sampleRate));
        float pdL = inL;
        float pdR = inR;
        if (preDelaySamples >= 1.0f)
        {
            pdL = preDelayL.readLinear(preDelaySamples);
            pdR = preDelayR.readLinear(preDelaySamples);
        }
        else if (preDelaySamples > 0.0f)
        {
            const float prev1L = preDelayL.readInt(1);
            const float prev1R = preDelayR.readInt(1);
            pdL = inL + preDelaySamples * (prev1L - inL);
            pdR = inR + preDelaySamples * (prev1R - inR);
        }
        if (!std::isfinite(pdL + pdR))
        {
            if (!std::isfinite(pdL))
            {
                preDelayL.reset();
                pdL = 0.0f;
            }
            if (!std::isfinite(pdR))
            {
                preDelayR.reset();
                pdR = 0.0f;
            }
        }
        preDelayL.push(inL);
        preDelayR.push(inR);

        // 2. Input HPF -> LPF (the biquads reset their own state
        // and emit silence if a state ever becomes non-finite)
        outL = sanitizeFinite(lpfL.process(hpfL.process(pdL)));
        outR = sanitizeFinite(lpfR.process(hpfR.process(pdR)));
    }

    /**
     * Process a single stereo sample through Pre-Delay -> Input HPF/LPF -> Reverb Core.
     * Outputs pure Wet stereo signal in (outL, outR).
     * modDepthPercent / shimAmountPercent / shimRatio are only used by MOD and
     * SHIMMER; the defaults (0) make MOD and SHIMMER behave like DENSE.
     * v1.5.0: modRateHz (MOD LFO rate, default 0.3 Hz = the old fixed rate),
     * diffusionPercent (FDN mixing amount, default 100% = the old behaviour)
     * and decayLow/Mid/HighMult (per-band Decay multipliers, default 1.0 =
     * the old behaviour) are only used by the FDN cores; METAL / SPRING /
     * CONV ignore them. All five default to the pre-v1.5.0 behaviour, so
     * existing callers and tests keep compiling and sounding the same.
     * CONV outputs silence here: the processor handles convolution separately.
     */
    SDVERB_FORCE_INLINE void processSample(float inL, float inR,
                              float preDelayMs, float sizePercent,
                              float decaySec, float dampingPercent,
                              bool lofiEnabled,
                              float& outL, float& outR,
                              float modDepthPercent = 0.0f,
                              float shimAmountPercent = 0.0f,
                              float shimRatio = 2.0f,
                              float modRateHz = kModRateHz,
                              float diffusionPercent = 100.0f,
                              float decayLowMult = 1.0f,
                              float decayMidMult = 1.0f,
                              float decayHighMult = 1.0f,
                              float lofiSteps = 384.0f) noexcept
    {
        shimRatio = finiteOr(shimRatio, 2.0f);
        lofiSteps = finiteOr(lofiSteps, 384.0f);

        float filtL = 0.0f, filtR = 0.0f;
        processInputStage(inL, inR, preDelayMs, filtL, filtR);

        // 3. Common damping coefficient & size/decay parameters
        // (finiteOr first: std::clamp propagates NaN, which would
        // otherwise reach the delay-length casts)
        const float dampAlpha = getDampingAlpha(dampingPercent);
        const float sizeFactor = std::clamp(finiteOr(sizePercent, 35.0f) * 0.01f, 0.10f, 1.00f);
        const float safeDecay = std::max(0.05f, finiteOr(decaySec, 0.8f));
        const float srRatio = static_cast<float>(sampleRate / kBaseSampleRate);

        switch (currentAlgo)
        {
            case Algorithm::Dense:
                processFdn(filtL, filtR, kDenseBaseDelays, sizeFactor, safeDecay,
                           dampAlpha, srRatio, lofiEnabled, 0.0f, 0.0f, 2.0f, outL, outR,
                           modRateHz, diffusionPercent, decayLowMult, decayMidMult, decayHighMult, lofiSteps);
                break;
            case Algorithm::Plate:
                processFdn(filtL, filtR, kPlateBaseDelays, sizeFactor, safeDecay,
                           dampAlpha, srRatio, lofiEnabled, 0.0f, 0.0f, 2.0f, outL, outR,
                           modRateHz, diffusionPercent, decayLowMult, decayMidMult, decayHighMult, lofiSteps);
                break;
            case Algorithm::Mod:
                processFdn(filtL, filtR, kDenseBaseDelays, sizeFactor, safeDecay,
                           dampAlpha, srRatio, lofiEnabled,
                           std::clamp(finiteOr(modDepthPercent, 0.0f) * 0.01f, 0.0f, 1.0f) * kModMaxDepthSamples,
                           0.0f, 2.0f, outL, outR,
                           modRateHz, diffusionPercent, decayLowMult, decayMidMult, decayHighMult, lofiSteps);
                break;
            case Algorithm::Shimmer:
                processFdn(filtL, filtR, kDenseBaseDelays, sizeFactor, safeDecay,
                           dampAlpha, srRatio, lofiEnabled, 0.0f,
                           std::clamp(finiteOr(shimAmountPercent, 0.0f) * 0.01f, 0.0f, 1.0f) * kShimMaxFeedbackGain,
                           shimRatio, outL, outR,
                           modRateHz, diffusionPercent, decayLowMult, decayMidMult, decayHighMult, lofiSteps);
                break;
            case Algorithm::Chamber:
                processFdn(filtL, filtR, kChamberBaseDelays, sizeFactor, safeDecay,
                           dampAlpha, srRatio, lofiEnabled, 0.0f, 0.0f, 2.0f, outL, outR,
                           modRateHz, diffusionPercent, decayLowMult, decayMidMult, decayHighMult, lofiSteps);
                break;
            case Algorithm::Room:
                processFdn(filtL, filtR, kRoomBaseDelays, sizeFactor, safeDecay,
                           dampAlpha, srRatio, lofiEnabled, 0.0f, 0.0f, 2.0f, outL, outR,
                           modRateHz, diffusionPercent, decayLowMult, decayMidMult, decayHighMult, lofiSteps);
                break;
            case Algorithm::Metal:
                processMetal(filtL, filtR, sizeFactor, safeDecay, dampAlpha, srRatio, lofiEnabled, outL, outR, lofiSteps);
                break;
            case Algorithm::Spring:
                processSpring(filtL, filtR, sizeFactor, safeDecay, dampAlpha, srRatio, lofiEnabled, outL, outR, lofiSteps);
                break;
            case Algorithm::Conv:
            default:
                outL = 0.0f;
                outR = 0.0f;
                break;
        }

        // Last line of defence: the cores guard their read paths
        // per line, so this should never trigger. If a non-finite
        // value ever reaches the output, reset the whole engine
        // (input stage included) and emit silence for this sample
        // instead of staying poisoned.
        if (!std::isfinite(outL + outR))
        {
            reset();
            outL = 0.0f;
            outR = 0.0f;
        }
    }

private:
    SDVERB_FORCE_INLINE float computeFeedbackGain(float delaySamples, float decaySec) const noexcept
    {
        ++feedbackGainPowCount;
        constexpr float kNeg3Ln10 = -6.907755278982137f; // -3 * ln(10)
        const float tau = delaySamples / static_cast<float>(sampleRate);
        return std::exp(kNeg3Ln10 * tau / decaySec);
    }

    // Per-band feedback-gain ratio to the nominal gain. At a
    // multiplier of exactly 1.0 the band gain equals the nominal
    // gain (same pow arguments), so the ratio is exactly 1 and
    // the pow is skipped; the clamp to kBandMaxLoopGain still
    // applies, exactly as in the direct computation.
    SDVERB_FORCE_INLINE float bandGainRatio(float len, float decaySec, float mult,
                                            float nominalGain, float clampRatio) const noexcept
    {
        // Exact-unity test without == (mult is finiteOr-guarded
        // by the caller, so <= && >= is an exact equality test)
        const float ratio = (mult <= 1.0f && mult >= 1.0f)
            ? 1.0f
            : computeFeedbackGain(len, decaySec * mult) / nominalGain;
        return std::min(ratio, clampRatio);
    }

    // 8-point Fast Walsh-Hadamard Transform, in place (shared by the
    // output mix and the v1.5.0 band-weighted feedback mix).
    static SDVERB_FORCE_INLINE void fwht8(std::array<float, 8>& h) noexcept
    {
        // Stage 1 (stride 1)
        for (int i = 0; i < 8; i += 2)
        {
            const float a = h[static_cast<size_t>(i)];
            const float b = h[static_cast<size_t>(i + 1)];
            h[static_cast<size_t>(i)] = a + b;
            h[static_cast<size_t>(i + 1)] = a - b;
        }
        // Stage 2 (stride 2)
        for (int i = 0; i < 8; i += 4)
        {
            for (int j = 0; j < 2; ++j)
            {
                const float a = h[static_cast<size_t>(i + j)];
                const float b = h[static_cast<size_t>(i + j + 2)];
                h[static_cast<size_t>(i + j)] = a + b;
                h[static_cast<size_t>(i + j + 2)] = a - b;
            }
        }
        // Stage 3 (stride 4)
        for (int j = 0; j < 4; ++j)
        {
            const float a = h[static_cast<size_t>(j)];
            const float b = h[static_cast<size_t>(j + 4)];
            h[static_cast<size_t>(j)] = a + b;
            h[static_cast<size_t>(j + 4)] = a - b;
        }
    }

    /**
     * 8ch Hadamard FDN shared by DENSE / PLATE / MOD / SHIMMER / CHAMBER / ROOM.
     * baseDelays selects the delay table (DENSE, PLATE, CHAMBER or ROOM).
     * modDepthSamples > 0 modulates each line's read position with an LFO
     * (MOD; phases are spread by the golden angle, rate is modRateHz).
     * shimGain > 0 feeds the pitch-shifted wet output back into the network
     * (SHIMMER; shimRatio is the pitch ratio, e.g. 2.0 for +12 semitones).
     * v1.5.0: diffusionPercent blends the Hadamard-mixed feedback with
     * each line's own output (100% = the old full mixing, 0% = self
     * feedback only, less diffuse). decayLow/Mid/HighMult scale the
     * feedback gain per band (low <= 200 Hz, mid, high >= 2 kHz): the
     * line output is split into three bands, each band's feedback gain
     * is recomputed from decaySec * mult, and the ratio to the nominal
     * gain is clamped so the effective loop gain never exceeds
     * kBandMaxLoopGain. The split applies to the feedback only, never
     * to the output: at the defaults (all mults 1.0) the band path is
     * skipped entirely and the output is bit-identical to before.
     */
    SDVERB_FORCE_INLINE void processFdn(float inL, float inR,
                           const std::array<int, 8>& baseDelays,
                           float sizeFactor, float decaySec, float dampAlpha, float srRatio,
                           bool lofiEnabled,
                           float modDepthSamples, float shimGain, float shimRatio,
                           float& outL, float& outR,
                           float modRateHz = kModRateHz,
                           float diffusionPercent = 100.0f,
                           float decayLowMult = 1.0f,
                           float decayMidMult = 1.0f,
                           float decayHighMult = 1.0f,
                           float lofiSteps = 384.0f) noexcept
    {
        // v1.3.1 tail-silence fast path: the core is skipped only after
        // the input has been silent AND the observed output stayed below
        // -100 dBFS for longer than the longest delay line. That guarantees
        // every injected sample has already emerged through the taps (so
        // no unheard tail is hiding inside the lines) and the remaining
        // line contents are below the threshold. The lines keep their
        // (inaudible) contents, so resuming input picks the tail up
        // exactly where it was. Short decays save time here: the tail
        // falls below the threshold quickly and the core then idles.
        // The current input must be silent too: the counter alone is
        // stale state, and a loud input arriving while skipped would
        // otherwise be swallowed (the counter is only reset in the
        // processing branch below, which the early return never reaches).
        if (fdnSilentRun > fdnMaxLenSamples
            && std::abs(inL) < 1.0e-6f && std::abs(inR) < 1.0e-6f)
        {
            // First skipped sample: zero the lines (see flushDenormalState)
            if (fdnSilentRun == fdnMaxLenSamples + 1)
                flushDenormalState();
            if (fdnSilentRun < (1 << 20))
                ++fdnSilentRun;
            // v1.6.2 (S-1): this early return skips the shimmer gain
            // computation below, so update the display values here
            // too instead of leaving the last computed values frozen
            // while the tail is silent. The gain depends only on the
            // knob and the cached line gains, not on the signal, so it
            // stays meaningful here; the cached gains are only
            // refreshed in the processing branch, so a Size / Decay
            // change made while the tail is silent shows the previous
            // cap until sound resumes (display only). Mirrors the
            // shimGain > 0 / == 0 branches below.
            if (shimGain > 0.0f)
            {
                float maxLineGain = 0.0f;
                for (int i = 0; i < 8; ++i)
                    maxLineGain = std::max(maxLineGain, cachedFdnG[static_cast<size_t>(i)]);
                const float cap = kShimStabilityFactor * (1.0f - maxLineGain);
                lastEffectiveShimGain = std::min(1.0f, shimGain / kShimMaxFeedbackGain) * cap;
                shimSkipped = (lastEffectiveShimGain < 0.001f);
            }
            else
            {
                lastEffectiveShimGain = 0.0f;
                shimSkipped = false;
            }
            ++fdnFastPathSkips;
            outL = 0.0f;
            outR = 0.0f;
            return;
        }

        const float safeModRateHz = std::clamp(finiteOr(modRateHz, kModRateHz), 0.05f, 10.0f);
        const float safeDiffusion = std::clamp(finiteOr(diffusionPercent, 100.0f) * 0.01f, 0.0f, 1.0f);
        const float safeLowMult  = std::clamp(finiteOr(decayLowMult, 1.0f), 0.25f, 4.0f);
        const float safeMidMult  = std::clamp(finiteOr(decayMidMult, 1.0f), 0.25f, 4.0f);
        const float safeHighMult = std::clamp(finiteOr(decayHighMult, 1.0f), 0.25f, 4.0f);
        const bool wantBandActive = (std::abs(safeLowMult - 1.0f) > 1.0e-4f
                                     || std::abs(safeMidMult - 1.0f) > 1.0e-4f
                                     || std::abs(safeHighMult - 1.0f) > 1.0e-4f);

        if (std::abs(sizeFactor - lastFdnSizeFactor) > 1.0e-5f
            || std::abs(decaySec - lastFdnDecaySec) > 1.0e-5f
            || cachedFdnTable != &baseDelays
            || std::abs(safeLowMult - lastBandLowMult) > 1.0e-4f
            || std::abs(safeMidMult - lastBandMidMult) > 1.0e-4f
            || std::abs(safeHighMult - lastBandHighMult) > 1.0e-4f)
        {
            lastFdnSizeFactor = sizeFactor;
            lastFdnDecaySec = decaySec;
            cachedFdnTable = &baseDelays;
            lastBandLowMult = safeLowMult;
            lastBandMidMult = safeMidMult;
            lastBandHighMult = safeHighMult;
            // Turning the band path on after it was off: the crossover
            // filters were not fed while off, so their state is stale.
            // Reset them once so the first fed samples start clean.
            if (wantBandActive && !bandActive)
            {
                for (int i = 0; i < 8; ++i)
                {
                    bandApLow[static_cast<size_t>(i)].reset();
                    bandApHigh[static_cast<size_t>(i)].reset();
                }
            }
            bandActive = wantBandActive;
            for (int i = 0; i < 8; ++i)
            {
                const float len = std::max(1.0f, static_cast<float>(baseDelays[static_cast<size_t>(i)]) * srRatio * sizeFactor);
                cachedFdnLen[static_cast<size_t>(i)] = len;
                const float g = computeFeedbackGain(len, decaySec);
                cachedFdnG[static_cast<size_t>(i)] = g;
                // Per-band feedback-gain ratio to the nominal gain. The
                // ratio is the multiplier that turns the nominal RT60
                // into decaySec * mult for that band; it is clamped so
                // the effective loop gain (g * ratio) never exceeds
                // kBandMaxLoopGain. At mult 1.0 the ratio is exactly 1.
                // While the band path is off (the default) the ratios
                // are never read, so their 24 pows per recompute are
                // skipped entirely: a Size/Decay smoothing sweep then
                // costs 8 pows per sample instead of 32, with
                // bit-identical output. With the band path on, bands
                // at mult 1.0 still skip their pow (see bandGainRatio).
                if (bandActive)
                {
                    const float clampRatio = kBandMaxLoopGain / std::max(g, 1.0e-6f);
                    cachedBandSLow[static_cast<size_t>(i)]  = bandGainRatio(len, decaySec, safeLowMult, g, clampRatio);
                    cachedBandSMid[static_cast<size_t>(i)]  = bandGainRatio(len, decaySec, safeMidMult, g, clampRatio);
                    cachedBandSHigh[static_cast<size_t>(i)] = bandGainRatio(len, decaySec, safeHighMult, g, clampRatio);
                }
                else
                {
                    cachedBandSLow[static_cast<size_t>(i)]  = 1.0f;
                    cachedBandSMid[static_cast<size_t>(i)]  = 1.0f;
                    cachedBandSHigh[static_cast<size_t>(i)] = 1.0f;
                }
            }
            // Longest line (plus guard) for the v1.3.1 fast path: the
            // silent run must outlast it before the core may be skipped.
            float maxLen = 0.0f;
            for (int i = 0; i < 8; ++i)
                maxLen = std::max(maxLen, cachedFdnLen[static_cast<size_t>(i)]);
            fdnMaxLenSamples = static_cast<int>(std::ceil(maxLen)) + 16;
        }

        // v1.6.2 (F4): glide the read positions toward the cached
        // (target) lengths instead of jumping, so a same-core
        // algorithm switch (a different delay table) keeps the tail
        // instead of clicking. The lines are never zeroed; only the
        // read position moves, a few ms at a time. After a reset the
        // reads snap to the targets (the lines are empty then).
        if (!fdnReadLenInit)
        {
            fdnReadLen = cachedFdnLen;
            fdnReadLenInit = true;
        }
        else
        {
            for (int i = 0; i < 8; ++i)
            {
                const float target = cachedFdnLen[static_cast<size_t>(i)];
                float cur = fdnReadLen[static_cast<size_t>(i)];
                const float diff = target - cur;
                // Exact-zero test without == (see bandGainRatio):
                // diff is finiteOr-guarded by the caller, so
                // < 0 || > 0 is an exact non-zero test.
                if (diff < 0.0f || diff > 0.0f)
                {
                    cur += diff * fdnLenGlideAlpha;
                    if (std::abs(target - cur) < 0.001f)
                        cur = target;
                    fdnReadLen[static_cast<size_t>(i)] = cur;
                }
            }
        }

        if (modDepthSamples > 0.0f)
        {
            const float phaseStep = 2.0f * 3.14159265358979323846f * safeModRateHz / static_cast<float>(sampleRate);
            for (int i = 0; i < 8; ++i)
            {
                modPhase[static_cast<size_t>(i)] += phaseStep;
                if (modPhase[static_cast<size_t>(i)] >= 2.0f * 3.14159265358979323846f)
                    modPhase[static_cast<size_t>(i)] -= 2.0f * 3.14159265358979323846f;
            }
        }

        std::array<float, 8> dOut {};
        for (int i = 0; i < 8; ++i)
        {
            // v1.6.2 (F4): the gliding read position, not the cached
            // target length (see the glide above).
            float readPos = fdnReadLen[static_cast<size_t>(i)];
            if (modDepthSamples > 0.0f)
                readPos += modDepthSamples * sinLfo(modPhase[static_cast<size_t>(i)]);
            const float raw = fdnDelays[static_cast<size_t>(i)].readLinear(readPos);
            // Read-side self-recovery: guarding only the push side
            // is not enough, because a poisoned damping state (or
            // a line poisoned before the guard existed) keeps
            // producing NaN from finite pushes. A non-finite read
            // zeroes that line and its damping state; the other
            // lines keep their tails.
            if (!std::isfinite(raw))
            {
                fdnDelays[static_cast<size_t>(i)].reset();
                fdnDamp[static_cast<size_t>(i)].reset();
                dOut[static_cast<size_t>(i)] = 0.0f;
                continue;
            }
            // The one-pole damping resets its own state on a
            // non-finite result, so dOut is finite here.
            dOut[static_cast<size_t>(i)] = fdnDamp[static_cast<size_t>(i)].process(raw, dampAlpha);
        }

        if (lofiEnabled)
        {
            // v1.6.2 (F12): low-pass at the hold rate's Nyquist
            // before the hold, so the hold does not fold ultrasonic
            // content down into the audible band. The filter runs
            // every sample (not just on hold updates), and only
            // while Lo-Fi is on, so the non-Lo-Fi path is untouched.
            for (int i = 0; i < 8; ++i)
                dOut[static_cast<size_t>(i)] = lofiAaFdn[static_cast<size_t>(i)].process(dOut[static_cast<size_t>(i)], lofiAaAlpha);
            if (lofiCounterFdn == 0)
            {
                for (int i = 0; i < 8; ++i)
                    lofiHoldFdn[static_cast<size_t>(i)] = quantizeLoFi(dOut[static_cast<size_t>(i)], lofiSteps);
            }
            if (++lofiCounterFdn >= lofiHoldInterval)
                lofiCounterFdn = 0;
            dOut = lofiHoldFdn;
        }

        // Tail level for the v1.3.1 fast path above. The 8-tap peak scan
        // only runs while the input is silent: with a loud input the
        // silent run is zero anyway, so the scan would be wasted work in
        // the hot path. The counter only passes the longest delay line
        // after a full round trip of quiet taps, so the fast path above
        // can engage.
        if (std::abs(inL) < 1.0e-6f && std::abs(inR) < 1.0e-6f)
        {
            float peak = 0.0f;
            for (int i = 0; i < 8; ++i)
                peak = std::max(peak, std::abs(dOut[static_cast<size_t>(i)]));
            lastFdnOutPeak = peak;
            if (peak < 1.0e-5f)
            {
                if (fdnSilentRun < (1 << 20))
                    ++fdnSilentRun;
            }
            else
            {
                fdnSilentRun = 0;
            }
        }
        else
        {
            fdnSilentRun = 0;
        }

        // 8-point Fast Walsh-Hadamard Transform (FWHT)
        std::array<float, 8> h = dOut;
        fwht8(h);

        // v1.5.0: band-weighted feedback vector. The output above uses
        // h (from the unweighted line outputs); the feedback below uses
        // hFb, which is h itself when the band path is off and Diffusion
        // is 100% — in that case the push loop is bit-identical to the
        // old code. When the band path is on, the line outputs are split
        // into low / mid / high and weighted by the per-band ratios
        // before mixing, so each band decays with its own RT60.
        std::array<float, 8> hFb = h;
        std::array<float, 8> dOutBand = dOut;
        if (bandActive)
        {
            for (int i = 0; i < 8; ++i)
            {
                // Cascaded 1st-order allpass split (see
                // kBandLowCutoffHz): low + mid + high = x exactly,
                // and the weighted sum has no crossover overshoot.
                const float x = dOut[static_cast<size_t>(i)];
                const float apLow = bandApLow[static_cast<size_t>(i)].process(x);
                const float low = 0.5f * (x + apLow);
                const float rest = 0.5f * (x - apLow);
                const float apHigh = bandApHigh[static_cast<size_t>(i)].process(rest);
                const float mid = 0.5f * (rest + apHigh);
                const float high = 0.5f * (rest - apHigh);
                dOutBand[static_cast<size_t>(i)] = cachedBandSLow[static_cast<size_t>(i)] * low
                                                  + cachedBandSMid[static_cast<size_t>(i)] * mid
                                                  + cachedBandSHigh[static_cast<size_t>(i)] * high;
            }
            hFb = dOutBand;
            fwht8(hFb);
        }

        constexpr float invSqrt8 = 0.35355339059327376220f; // 1 / sqrt(8)
        for (int i = 0; i < 8; ++i)
        {
            const float g = cachedFdnG[static_cast<size_t>(i)];
            // Even lines take the left input, odd lines the right input;
            // SHIMMER adds the pitch-shifted feedback of the same channel
            const float inj = (i % 2 == 0) ? (inL + shimFbL) : (inR + shimFbR);
            // v1.3.1: a line whose feedback gain is below -40 dB (0.01)
            // contributes under 1% per round trip to the loop, so its
            // feedback term is skipped (the input injection is still
            // pushed). Short decays make most lines fall below the
            // threshold, which is the channel reduction for short decays.
            // The v1.3.1 fingerprint test bounds the audible difference.
            // With Band Decay active the effective loop gain of the
            // strongest band is g * max(band ratios), not g alone:
            // judging by g only dropped the whole feedback term at
            // short base decays (g ~ 0.0004 at 0.05 s on the longest
            // DENSE line) even when a 4x band multiplier raised that
            // band's effective gain to ~0.14, silently disabling the
            // boost. The cached ratios are stale while the band path
            // is off, hence the bandActive gate.
            // v1.5.0 Diffusion: the mixed feedback is blended with the
            // line's own (band-weighted) output. At 100% this is the
            // old term exactly; at 0% each line feeds back only itself.
            float fbMix = invSqrt8 * hFb[static_cast<size_t>(i)];
            if (safeDiffusion < 0.999f)
                fbMix = safeDiffusion * fbMix + (1.0f - safeDiffusion) * dOutBand[static_cast<size_t>(i)];
            const float bandMaxRatio = bandActive
                ? std::max({ cachedBandSLow[static_cast<size_t>(i)],
                             cachedBandSMid[static_cast<size_t>(i)],
                             cachedBandSHigh[static_cast<size_t>(i)] })
                : 1.0f;
            const float fb = (g * bandMaxRatio < 0.01f) ? 0.0f : g * fbMix;
            const float dIn = inj + fb;
            if (!std::isfinite(dIn))
            {
                // A non-finite feedback sum (e.g. overflow in the
                // band-weighted mix) resets this line instead of
                // entering it.
                fdnDelays[static_cast<size_t>(i)].reset();
                fdnDamp[static_cast<size_t>(i)].reset();
                fdnDelays[static_cast<size_t>(i)].push(0.0f);
            }
            else
            {
                fdnDelays[static_cast<size_t>(i)].push(dIn);
            }
        }

        // L = 0.5 * sum(even), R = 0.5 * sum(odd)
        outL = 0.5f * (dOut[0] + dOut[2] + dOut[4] + dOut[6]);
        outR = 0.5f * (dOut[1] + dOut[3] + dOut[5] + dOut[7]);

        if (shimGain > 0.0f)
        {
            // Stability cap for the shimmer outer loop: the FDN's resonant peaks
            // grow with the line feedback gains, so the shifter gain is scaled
            // down as the largest line gain approaches 1. Without this the loop
            // runs away at long decays (see kShimStabilityFactor).
            // v1.6.2 (F2): the knob is normalized to the cap: 100% means
            // "the most this Size / Decay allows", so 100% is the cap
            // itself instead of a request the cap then cuts to ~3% of.
            float maxLineGain = 0.0f;
            for (int i = 0; i < 8; ++i)
                maxLineGain = std::max(maxLineGain, cachedFdnG[static_cast<size_t>(i)]);
            const float cap = kShimStabilityFactor * (1.0f - maxLineGain);
            const float safeShimGain = std::min(1.0f, shimGain / kShimMaxFeedbackGain) * cap;
            lastEffectiveShimGain = safeShimGain;
            shimSkipped = (safeShimGain < 0.001f);

            // Two alternating taps with a raised-cosine crossfade: as the phase
            // advances, each tap's delay sweeps from L down to 0, so the output
            // plays the input faster -> pitch rises by shimRatio.
            const float shimLen = kShimBaseDelaySamples * srRatio;
            shimDelayL.push(outL);
            shimDelayR.push(outR);

            // v1.3.1: when the stability cap squeezes the effective gain
            // below -60 dB (0.001) the shifter is inaudible, so the four
            // delay reads and the crossfade are skipped (the delay lines
            // are still fed above, so resuming costs no history). The
            // raised-cosine weights use the sine table instead of std::cos.
            if (safeShimGain >= 0.001f)
            {
                if (!std::isfinite(shimPhase))
                    shimPhase = 0.0f;
                const float phase = shimPhase;
                const float phaseB = phase + 0.5f;
                const float fracB = phaseB - std::floor(phaseB);
                const float wA = 0.5f - 0.5f * cosUnit(phase);
                const float wB = 0.5f - 0.5f * cosUnit(fracB);
                const float dA = shimLen * (1.0f - phase);
                const float dB = shimLen * (1.0f - fracB);

                const float shiftedL = wA * shimDelayL.readLinear(dA) + wB * shimDelayL.readLinear(dB);
                const float shiftedR = wA * shimDelayR.readLinear(dA) + wB * shimDelayR.readLinear(dB);
                shimFbL = safeShimGain * shiftedL;
                shimFbR = safeShimGain * shiftedR;
                if (!std::isfinite(shimFbL) || !std::isfinite(shimFbR))
                {
                    shimDelayL.reset();
                    shimDelayR.reset();
                    shimFbL = 0.0f;
                    shimFbR = 0.0f;
                }

                shimPhase += (shimRatio - 1.0f) / shimLen;
                if (shimPhase >= 1.0f)
                    shimPhase -= 1.0f;
            }
            else
            {
                shimFbL = 0.0f;
                shimFbR = 0.0f;
            }
        }
        else
        {
            shimFbL = 0.0f;
            shimFbR = 0.0f;
            lastEffectiveShimGain = 0.0f;
            shimSkipped = false;
        }
    }

    SDVERB_FORCE_INLINE void processMetal(float inL, float inR,
                             float sizeFactor, float decaySec, float dampAlpha, float srRatio,
                             bool lofiEnabled,
                             float& outL, float& outR,
                             float lofiSteps = 384.0f) noexcept
    {
        // v1.3.1 tail-silence fast path (same rule as the FDN core:
        // silent input and quiet output for longer than the longest line).
        // The current input must be silent too: the counter alone is
        // stale state, and a loud input arriving while skipped would
        // otherwise be swallowed (see the FDN core above).
        if (metalSilentRun > metalMaxLenSamples
            && std::abs(inL) < 1.0e-6f && std::abs(inR) < 1.0e-6f)
        {
            if (metalSilentRun == metalMaxLenSamples + 1)
                flushDenormalState();
            if (metalSilentRun < (1 << 20))
                ++metalSilentRun;
            ++metalFastPathSkips;
            outL = 0.0f;
            outR = 0.0f;
            return;
        }

        if (std::abs(sizeFactor - lastMetalSizeFactor) > 1.0e-5f
            || std::abs(decaySec - lastMetalDecaySec) > 1.0e-5f)
        {
            lastMetalSizeFactor = sizeFactor;
            lastMetalDecaySec = decaySec;
            // The right combs are longer than the left by a fixed
            // time (23 samples at 44.1 kHz), so gR = gL * c with a
            // single shared c: 8 pows per recompute become 5. The
            // result differs from the direct pow by at most a few
            // float ulps (lenR is formed by addition), far below
            // audibility; the fingerprint test bounds the change.
            const float offsetGain = computeFeedbackGain(
                static_cast<float>(kMetalRightOffsetSamples) * srRatio, decaySec);
            for (int i = 0; i < 4; ++i)
            {
                const float baseL = static_cast<float>(kMetalCombBaseDelays[static_cast<size_t>(i)]);
                // Right-channel offset is a fixed time (23 samples at 44.1 kHz),
                // independent of Size: only the base length scales with sizeFactor
                const float lenL = std::max(1.0f, baseL * srRatio * sizeFactor);
                const float lenR = std::max(1.0f, baseL * srRatio * sizeFactor
                                                    + static_cast<float>(kMetalRightOffsetSamples) * srRatio);
                cachedMetalCombLenL[static_cast<size_t>(i)] = lenL;
                cachedMetalCombLenR[static_cast<size_t>(i)] = lenR;
                cachedMetalCombGL[static_cast<size_t>(i)] = computeFeedbackGain(lenL, decaySec);
                cachedMetalCombGR[static_cast<size_t>(i)] = (lenL > 1.0f)
                    ? cachedMetalCombGL[static_cast<size_t>(i)] * offsetGain
                    : computeFeedbackGain(lenR, decaySec);
            }
            for (int i = 0; i < 2; ++i)
            {
                const float baseL = static_cast<float>(kMetalAllpassBaseDelays[static_cast<size_t>(i)]);
                cachedMetalApLenL[static_cast<size_t>(i)] = std::max(1.0f, baseL * srRatio * sizeFactor);
                cachedMetalApLenR[static_cast<size_t>(i)] = std::max(1.0f, baseL * srRatio * sizeFactor
                                                                            + static_cast<float>(kMetalRightOffsetSamples) * srRatio);
            }
            // Longest comb + allpass path (plus guard) for the fast path
            float maxLen = 0.0f;
            for (int i = 0; i < 4; ++i)
                maxLen = std::max(maxLen, cachedMetalCombLenR[static_cast<size_t>(i)]);
            for (int i = 0; i < 2; ++i)
                maxLen += cachedMetalApLenR[static_cast<size_t>(i)];
            metalMaxLenSamples = static_cast<int>(std::ceil(maxLen)) + 16;
        }

        float sumL = 0.0f;
        float sumR = 0.0f;

        // 4 parallel feedback comb filters per channel (linear interpolation to avoid zipper noise)
        const bool updateLofiMetal = (lofiEnabled && lofiCounterMetal == 0);
        for (int i = 0; i < 4; ++i)
        {
            const float lenL = cachedMetalCombLenL[static_cast<size_t>(i)];
            const float lenR = cachedMetalCombLenR[static_cast<size_t>(i)];

            float cOutL = metalCombL[static_cast<size_t>(i)].readLinear(lenL);
            float cOutR = metalCombR[static_cast<size_t>(i)].readLinear(lenR);
            // Read-side self-recovery (see processFdn). One combined
            // check on the hot path; the per-channel reset runs
            // only when a non-finite value actually appears.
            if (!std::isfinite(cOutL + cOutR))
            {
                if (!std::isfinite(cOutL))
                {
                    metalCombL[static_cast<size_t>(i)].reset();
                    metalDampL[static_cast<size_t>(i)].reset();
                    cOutL = 0.0f;
                }
                if (!std::isfinite(cOutR))
                {
                    metalCombR[static_cast<size_t>(i)].reset();
                    metalDampR[static_cast<size_t>(i)].reset();
                    cOutR = 0.0f;
                }
            }

            float dampL = metalDampL[static_cast<size_t>(i)].process(cOutL, dampAlpha);
            float dampR = metalDampR[static_cast<size_t>(i)].process(cOutR, dampAlpha);

            if (lofiEnabled)
            {
                // v1.6.2 (F12): anti-alias before the hold (see processFdn)
                dampL = lofiAaMetalL[static_cast<size_t>(i)].process(dampL, lofiAaAlpha);
                dampR = lofiAaMetalR[static_cast<size_t>(i)].process(dampR, lofiAaAlpha);
                if (updateLofiMetal)
                {
                    lofiHoldMetalL[static_cast<size_t>(i)] = quantizeLoFi(dampL, lofiSteps);
                    lofiHoldMetalR[static_cast<size_t>(i)] = quantizeLoFi(dampR, lofiSteps);
                }
                dampL = lofiHoldMetalL[static_cast<size_t>(i)];
                dampR = lofiHoldMetalR[static_cast<size_t>(i)];
                cOutL = dampL;
                cOutR = dampR;
            }

            // v1.3.1: skip the feedback term of lines whose gain is
            // below -40 dB (see processFdn); the input is still pushed.
            const float fbL = (cachedMetalCombGL[static_cast<size_t>(i)] < 0.01f)
                ? 0.0f : cachedMetalCombGL[static_cast<size_t>(i)] * dampL;
            const float fbR = (cachedMetalCombGR[static_cast<size_t>(i)] < 0.01f)
                ? 0.0f : cachedMetalCombGR[static_cast<size_t>(i)] * dampR;
            // inL/inR are the clamped input-stage outputs and the
            // damped feedback is finite, so dIn cannot overflow;
            // the read-side guard above covers any residual case.
            metalCombL[static_cast<size_t>(i)].push(inL + fbL);
            metalCombR[static_cast<size_t>(i)].push(inR + fbR);

            sumL += cOutL;
            sumR += cOutR;
        }
        if (lofiEnabled && ++lofiCounterMetal >= lofiHoldInterval)
            lofiCounterMetal = 0;

        // Gain-matched normalization for 4 parallel combs (closer to DENSE RMS)
        float sigL = sumL * 0.38f;
        float sigR = sumR * 0.38f;

        // 2 series Schroeder allpass filters per channel
        for (int i = 0; i < 2; ++i)
        {
            const float lenL = cachedMetalApLenL[static_cast<size_t>(i)];
            const float lenR = cachedMetalApLenR[static_cast<size_t>(i)];

            // One combined check per section: a non-finite bufOut
            // makes its sig non-finite, and the reset below also
            // clears the v just pushed.
            const float bufOutL = metalAllpassL[static_cast<size_t>(i)].readLinear(lenL);
            const float vL = sigL + kAllpassGain * bufOutL;
            metalAllpassL[static_cast<size_t>(i)].push(vL);
            sigL = bufOutL - kAllpassGain * vL;

            const float bufOutR = metalAllpassR[static_cast<size_t>(i)].readLinear(lenR);
            const float vR = sigR + kAllpassGain * bufOutR;
            metalAllpassR[static_cast<size_t>(i)].push(vR);
            sigR = bufOutR - kAllpassGain * vR;

            if (!std::isfinite(sigL + sigR))
            {
                if (!std::isfinite(sigL))
                {
                    metalAllpassL[static_cast<size_t>(i)].reset();
                    sigL = 0.0f;
                }
                if (!std::isfinite(sigR))
                {
                    metalAllpassR[static_cast<size_t>(i)].reset();
                    sigR = 0.0f;
                }
            }
        }

        outL = sigL;
        outR = sigR;
        lastMetalOutPeak = std::max(std::abs(outL), std::abs(outR));
        if (std::abs(inL) < 1.0e-6f && std::abs(inR) < 1.0e-6f && lastMetalOutPeak < 1.0e-5f)
        {
            if (metalSilentRun < (1 << 20))
                ++metalSilentRun;
        }
        else
        {
            metalSilentRun = 0;
        }
    }

    /**
     * SPRING: 4 parallel feedback combs per channel + 4 series dispersive
     * allpasses per channel. The allpass delay lengths are modulated by a slow
     * 0.4 Hz LFO (+/-3 samples) for the drippy spring character. The comb
     * feedback gains use the same RT60 formula as the other cores, so the
     * tail decay tracks Decay; the allpass chain adds only delay, not gain.
     */
    SDVERB_FORCE_INLINE void processSpring(float inL, float inR,
                              float sizeFactor, float decaySec, float dampAlpha, float srRatio,
                              bool lofiEnabled,
                              float& outL, float& outR,
                              float lofiSteps = 384.0f) noexcept
    {
        // v1.3.1 tail-silence fast path (same rule as the FDN core:
        // silent input and quiet output for longer than the longest line).
        // The current input must be silent too: the counter alone is
        // stale state, and a loud input arriving while skipped would
        // otherwise be swallowed (see the FDN core above).
        if (springSilentRun > springMaxLenSamples
            && std::abs(inL) < 1.0e-6f && std::abs(inR) < 1.0e-6f)
        {
            if (springSilentRun == springMaxLenSamples + 1)
                flushDenormalState();
            if (springSilentRun < (1 << 20))
                ++springSilentRun;
            ++springFastPathSkips;
            outL = 0.0f;
            outR = 0.0f;
            return;
        }

        if (std::abs(sizeFactor - lastSpringSizeFactor) > 1.0e-5f
            || std::abs(decaySec - lastSpringDecaySec) > 1.0e-5f)
        {
            lastSpringSizeFactor = sizeFactor;
            lastSpringDecaySec = decaySec;
            // gR = gL * c with one shared c, as in processMetal:
            // 8 pows per recompute become 5.
            const float offsetGain = computeFeedbackGain(
                static_cast<float>(kSpringRightOffsetSamples) * srRatio, decaySec);
            for (int i = 0; i < 4; ++i)
            {
                const float baseL = static_cast<float>(kSpringCombBaseDelays[static_cast<size_t>(i)]);
                const float lenL = std::max(1.0f, baseL * srRatio * sizeFactor);
                const float lenR = std::max(1.0f, baseL * srRatio * sizeFactor
                                                    + static_cast<float>(kSpringRightOffsetSamples) * srRatio);
                cachedSpringCombLenL[static_cast<size_t>(i)] = lenL;
                cachedSpringCombLenR[static_cast<size_t>(i)] = lenR;
                cachedSpringCombGL[static_cast<size_t>(i)] = computeFeedbackGain(lenL, decaySec);
                cachedSpringCombGR[static_cast<size_t>(i)] = (lenL > 1.0f)
                    ? cachedSpringCombGL[static_cast<size_t>(i)] * offsetGain
                    : computeFeedbackGain(lenR, decaySec);
            }
            for (int i = 0; i < 4; ++i)
            {
                const float baseL = static_cast<float>(kSpringAllpassBaseDelays[static_cast<size_t>(i)]);
                cachedSpringApLenL[static_cast<size_t>(i)] = std::max(1.0f, baseL * srRatio * sizeFactor);
                cachedSpringApLenR[static_cast<size_t>(i)] = std::max(1.0f, baseL * srRatio * sizeFactor
                                                                             + static_cast<float>(kSpringRightOffsetSamples) * srRatio);
            }
            // Longest comb + allpass path (plus guard) for the fast path
            float maxLen = 0.0f;
            for (int i = 0; i < 4; ++i)
                maxLen = std::max(maxLen, cachedSpringCombLenR[static_cast<size_t>(i)]);
            for (int i = 0; i < 4; ++i)
                maxLen += cachedSpringApLenR[static_cast<size_t>(i)];
            springMaxLenSamples = static_cast<int>(std::ceil(maxLen)) + 16;
        }

        // Advance the allpass modulation phases (0.4 Hz, golden-angle spread)
        const float phaseStep = 2.0f * 3.14159265358979323846f * kSpringModRateHz / static_cast<float>(sampleRate);
        for (int i = 0; i < 4; ++i)
        {
            springModPhase[static_cast<size_t>(i)] += phaseStep;
            if (springModPhase[static_cast<size_t>(i)] >= 2.0f * 3.14159265358979323846f)
                springModPhase[static_cast<size_t>(i)] -= 2.0f * 3.14159265358979323846f;
        }

        float sumL = 0.0f;
        float sumR = 0.0f;

        // 4 parallel feedback comb filters per channel
        const bool updateLofiSpring = (lofiEnabled && lofiCounterSpring == 0);
        for (int i = 0; i < 4; ++i)
        {
            const float lenL = cachedSpringCombLenL[static_cast<size_t>(i)];
            const float lenR = cachedSpringCombLenR[static_cast<size_t>(i)];

            float cOutL = springCombL[static_cast<size_t>(i)].readLinear(lenL);
            float cOutR = springCombR[static_cast<size_t>(i)].readLinear(lenR);
            // Read-side self-recovery (see processFdn). One combined
            // check on the hot path; the per-channel reset runs
            // only when a non-finite value actually appears.
            if (!std::isfinite(cOutL + cOutR))
            {
                if (!std::isfinite(cOutL))
                {
                    springCombL[static_cast<size_t>(i)].reset();
                    springDampL[static_cast<size_t>(i)].reset();
                    cOutL = 0.0f;
                }
                if (!std::isfinite(cOutR))
                {
                    springCombR[static_cast<size_t>(i)].reset();
                    springDampR[static_cast<size_t>(i)].reset();
                    cOutR = 0.0f;
                }
            }

            float dampL = springDampL[static_cast<size_t>(i)].process(cOutL, dampAlpha);
            float dampR = springDampR[static_cast<size_t>(i)].process(cOutR, dampAlpha);

            if (lofiEnabled)
            {
                // v1.6.2 (F12): anti-alias before the hold (see processFdn)
                dampL = lofiAaSpringL[static_cast<size_t>(i)].process(dampL, lofiAaAlpha);
                dampR = lofiAaSpringR[static_cast<size_t>(i)].process(dampR, lofiAaAlpha);
                if (updateLofiSpring)
                {
                    lofiHoldSpringL[static_cast<size_t>(i)] = quantizeLoFi(dampL, lofiSteps);
                    lofiHoldSpringR[static_cast<size_t>(i)] = quantizeLoFi(dampR, lofiSteps);
                }
                dampL = lofiHoldSpringL[static_cast<size_t>(i)];
                dampR = lofiHoldSpringR[static_cast<size_t>(i)];
                cOutL = dampL;
                cOutR = dampR;
            }

            // v1.3.1: skip the feedback term of lines whose gain is
            // below -40 dB (see processFdn); the input is still pushed.
            const float fbL = (cachedSpringCombGL[static_cast<size_t>(i)] < 0.01f)
                ? 0.0f : cachedSpringCombGL[static_cast<size_t>(i)] * dampL;
            const float fbR = (cachedSpringCombGR[static_cast<size_t>(i)] < 0.01f)
                ? 0.0f : cachedSpringCombGR[static_cast<size_t>(i)] * dampR;
            // inL/inR are the clamped input-stage outputs and the
            // damped feedback is finite, so dIn cannot overflow;
            // the read-side guard above covers any residual case.
            springCombL[static_cast<size_t>(i)].push(inL + fbL);
            springCombR[static_cast<size_t>(i)].push(inR + fbR);

            sumL += cOutL;
            sumR += cOutR;
        }
        if (lofiEnabled && ++lofiCounterSpring >= lofiHoldInterval)
            lofiCounterSpring = 0;

        // Gain-matched normalization for 4 parallel combs (same as METAL)
        float sigL = sumL * 0.38f;
        float sigR = sumR * 0.38f;

        // 4 series dispersive allpass filters per channel (delay modulated)
        for (int i = 0; i < 4; ++i)
        {
            // v1.3.1: sine table instead of std::sin (see sinLfo)
            const float mod = kSpringModDepthSamples * sinLfo(springModPhase[static_cast<size_t>(i)]);
            const float lenL = cachedSpringApLenL[static_cast<size_t>(i)] + mod;
            const float lenR = cachedSpringApLenR[static_cast<size_t>(i)] + mod;

            // One combined check per section (see processMetal)
            const float bufOutL = springAllpassL[static_cast<size_t>(i)].readLinear(lenL);
            const float vL = sigL + kAllpassGain * bufOutL;
            springAllpassL[static_cast<size_t>(i)].push(vL);
            sigL = bufOutL - kAllpassGain * vL;

            const float bufOutR = springAllpassR[static_cast<size_t>(i)].readLinear(lenR);
            const float vR = sigR + kAllpassGain * bufOutR;
            springAllpassR[static_cast<size_t>(i)].push(vR);
            sigR = bufOutR - kAllpassGain * vR;

            if (!std::isfinite(sigL + sigR))
            {
                if (!std::isfinite(sigL))
                {
                    springAllpassL[static_cast<size_t>(i)].reset();
                    sigL = 0.0f;
                }
                if (!std::isfinite(sigR))
                {
                    springAllpassR[static_cast<size_t>(i)].reset();
                    sigR = 0.0f;
                }
            }
        }

        outL = sigL;
        outR = sigR;
        lastSpringOutPeak = std::max(std::abs(outL), std::abs(outR));
        if (std::abs(inL) < 1.0e-6f && std::abs(inR) < 1.0e-6f && lastSpringOutPeak < 1.0e-5f)
        {
            if (springSilentRun < (1 << 20))
                ++springSilentRun;
        }
        else
        {
            springSilentRun = 0;
        }
    }

    double sampleRate = 44100.0;
    Algorithm currentAlgo = Algorithm::Dense;

    DelayLine preDelayL;
    DelayLine preDelayR;
    BiquadFilter hpfL, hpfR;
    BiquadFilter lpfL, lpfR;
    float lastHpfHz = -1.0f;
    float lastLpfHz = -1.0f;

    float lastDampingPercent = -1.0f;
    float cachedDampAlpha = 0.5f;

    // v1.3.1 tail-silence fast path: last output peak per core, how many
    // consecutive samples had a silent input and a quiet tail, the
    // longest delay path (the silent run must outlast it), and how many
    // samples skipped the core because input and tail were silent.
    float lastFdnOutPeak = 0.0f;
    float lastMetalOutPeak = 0.0f;
    float lastSpringOutPeak = 0.0f;
    int fdnSilentRun = 0;
    int metalSilentRun = 0;
    int springSilentRun = 0;
    int fdnMaxLenSamples = 2500;
    int metalMaxLenSamples = 1800;
    int springMaxLenSamples = 1500;
    uint64_t fdnFastPathSkips = 0;
    uint64_t metalFastPathSkips = 0;
    uint64_t springFastPathSkips = 0;
    // computeFeedbackGain pow counter (mutable: the gain helpers
    // are const; the audio thread is the only writer)
    mutable uint64_t feedbackGainPowCount = 0;

    // FDN state & coefficient cache (shared by DENSE / PLATE / MOD / SHIMMER / CHAMBER / ROOM)
    std::array<DelayLine, 8> fdnDelays;
    std::array<OnePoleLPF, 8> fdnDamp;
    float lastFdnSizeFactor = -1.0f;
    float lastFdnDecaySec = -1.0f;
    const std::array<int, 8>* cachedFdnTable = nullptr;
    std::array<float, 8> cachedFdnLen {};
    std::array<float, 8> cachedFdnG {};

    // v1.6.2 (F4): the read positions actually in use. They glide
    // toward cachedFdnLen (the targets) with a ~3 ms one-pole
    // instead of jumping when the delay table changes, so a
    // same-core algorithm switch keeps the tail. After a reset the
    // reads snap to the targets (the lines are empty then anyway).
    // fdnReadLenInit is false until the first processFdn call after
    // a reset (or prepare).
    std::array<float, 8> fdnReadLen {};
    bool fdnReadLenInit = false;
    float fdnLenGlideAlpha = 0.0075f;

    // v1.5.0 band Decay: per-line allpass crossover sections
    // (200 Hz section feeding a 2 kHz section, see
    // kBandLowCutoffHz) and per-line per-band feedback-gain ratios
    // to the nominal gain. bandActive is false at the defaults (all
    // multipliers 1.0), so the split is skipped and the output is
    // bit-identical to pre-v1.5.0.
    std::array<OnePoleAllpass, 8> bandApLow {};
    std::array<OnePoleAllpass, 8> bandApHigh {};
    std::array<float, 8> cachedBandSLow {};
    std::array<float, 8> cachedBandSMid {};
    std::array<float, 8> cachedBandSHigh {};
    float lastBandLowMult = 1.0f;
    float lastBandMidMult = 1.0f;
    float lastBandHighMult = 1.0f;
    bool bandActive = false;

    // MOD state: per-line LFO phase (golden-angle spread)
    std::array<float, 8> modPhase {};

    // SHIMMER state: modulated-delay pitch shifter in the feedback path
    DelayLine shimDelayL;
    DelayLine shimDelayR;
    float shimPhase = 0.0f;
    float shimFbL = 0.0f;
    float shimFbR = 0.0f;

    // SPRING state & coefficient cache
    std::array<DelayLine, 4> springCombL;
    std::array<DelayLine, 4> springCombR;
    std::array<OnePoleLPF, 4> springDampL;
    std::array<OnePoleLPF, 4> springDampR;
    std::array<DelayLine, 4> springAllpassL;
    std::array<DelayLine, 4> springAllpassR;
    std::array<float, 4> springModPhase {};
    float lastSpringSizeFactor = -1.0f;
    float lastSpringDecaySec = -1.0f;
    std::array<float, 4> cachedSpringCombLenL {};
    std::array<float, 4> cachedSpringCombLenR {};
    std::array<float, 4> cachedSpringCombGL {};
    std::array<float, 4> cachedSpringCombGR {};
    std::array<float, 4> cachedSpringApLenL {};
    std::array<float, 4> cachedSpringApLenR {};

    // METAL state & coefficient cache
    std::array<DelayLine, 4> metalCombL;
    std::array<DelayLine, 4> metalCombR;
    std::array<OnePoleLPF, 4> metalDampL;
    std::array<OnePoleLPF, 4> metalDampR;
    std::array<DelayLine, 2> metalAllpassL;
    std::array<DelayLine, 2> metalAllpassR;
    float lastMetalSizeFactor = -1.0f;
    float lastMetalDecaySec = -1.0f;
    std::array<float, 4> cachedMetalCombLenL {};
    std::array<float, 4> cachedMetalCombLenR {};
    std::array<float, 4> cachedMetalCombGL {};
    std::array<float, 4> cachedMetalCombGR {};
    std::array<float, 2> cachedMetalApLenL {};
    std::array<float, 2> cachedMetalApLenR {};

    // Feedback Lo-Fi state
    int lofiHoldInterval = 3;
    float lofiAaAlpha = 0.5f; // v1.6.2 (F12): 1-pole at the hold rate's Nyquist (~7.35 kHz)
    int lofiCounterFdn = 0;
    std::array<float, 8> lofiHoldFdn {};
    std::array<OnePoleLPF, 8> lofiAaFdn {}; // v1.6.2 (F12): anti-alias before the hold
    int lofiCounterMetal = 0;
    std::array<float, 4> lofiHoldMetalL {};
    std::array<float, 4> lofiHoldMetalR {};
    std::array<OnePoleLPF, 4> lofiAaMetalL {}; // v1.6.2 (F12)
    std::array<OnePoleLPF, 4> lofiAaMetalR {}; // v1.6.2 (F12)
    int lofiCounterSpring = 0;
    std::array<float, 4> lofiHoldSpringL {};
    std::array<float, 4> lofiHoldSpringR {};
    std::array<OnePoleLPF, 4> lofiAaSpringL {}; // v1.6.2 (F12)
    std::array<OnePoleLPF, 4> lofiAaSpringR {}; // v1.6.2 (F12)

    // v1.6.2 (F2): last effective shimmer gain after the stability
    // cap, and whether the shifter read is currently skipped
    // (effective gain below 0.001). Written by processFdn on the
    // audio thread only; the processor mirrors them into atomics.
    float lastEffectiveShimGain = 0.0f;
    bool shimSkipped = false;
};

} // namespace sdverb
