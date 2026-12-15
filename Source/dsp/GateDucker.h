#pragma once

#include <algorithm>
#include <cmath>

#include "Sanitize.h"

// v1.3.1: see the same macro in dsp/FdnReverb.h. The per-sample function
// must actually inline: GCC declined to inline processSample once the
// fast path made it larger, which cost ~30% on the ducking path.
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
 * Shared Peak Envelope Follower, 3-State Gate & Hold, and Asymmetric IIR Ducking Processor.
 */
class GateDucker
{
public:
    enum class GateState : int
    {
        Bypass = 0,
        Open   = 1,
        Hold   = 2,
        Shut   = 3
    };

    void prepare(double newSampleRate) noexcept
    {
        sampleRate = (newSampleRate > 0.0) ? newSampleRate : 44100.0;

        // Envelope Follower: Attack 1.0 ms, Release 50.0 ms
        envAttackAlpha  = std::exp(-1.0f / (0.001f * static_cast<float>(sampleRate)));
        envReleaseAlpha = std::exp(-1.0f / (0.050f * static_cast<float>(sampleRate)));

        // Ducking Smoother: Attack 2.0 ms (fixed), Release 80.0 ms
        // (v1.4.0 default; processSample() recomputes the release alpha
        // when the duck_release parameter changes)
        duckAttackAlpha  = std::exp(-1.0f / (0.002f * static_cast<float>(sampleRate)));
        duckReleaseAlpha = std::exp(-1.0f / (0.080f * static_cast<float>(sampleRate)));
        lastDuckReleaseMs = 80.0f;

        // Gate open smoothing (1.5 ms) to avoid click on re-open
        gateOpenAlpha = std::exp(-1.0f / (0.0015f * static_cast<float>(sampleRate)));

        lastGateThreshDb = -999.0f;
        lastGateReleaseMs = -1.0f;

        reset();
    }

    void reset() noexcept
    {
        envIn = 0.0f;
        gateGain = 1.0f;
        duckGain = 1.0f;
        holdCounter = 0;
        currentGateState = GateState::Shut;
    }

    struct ProcessResult
    {
        float envLinear = 0.0f;
        float gateGain  = 1.0f;
        float duckGain  = 1.0f;
        GateState state = GateState::Bypass;
    };

    /**
     * Process 1 stereo sample of sidechain detection and compute Gate & Ducking gains.
     */
    SDVERB_FORCE_INLINE ProcessResult processSample(float dryL, float dryR,
                                       bool gateEnabled, float gateThreshDb,
                                       int holdSamples, float gateReleaseMs,
                                       float duckAmountPercent,
                                       float duckThreshDb = -36.0f,
                                       float duckRatio = 1.0f,
                                       float duckReleaseMs = 80.0f) noexcept
    {
        gateThreshDb = finiteOr(gateThreshDb, -24.0f);
        gateReleaseMs = finiteOr(gateReleaseMs, 30.0f);
        duckAmountPercent = finiteOr(duckAmountPercent, 0.0f);
        duckThreshDb = finiteOr(duckThreshDb, -36.0f);
        duckRatio = finiteOr(duckRatio, 1.0f);
        duckReleaseMs = finiteOr(duckReleaseMs, 80.0f);
        holdSamples = std::max(0, holdSamples);

        // v1.4.0: ducking release is a parameter now (attack stays fixed
        // at 2 ms). Recompute the release alpha only when it changes
        // (same caching pattern as the gate release alpha below).
        if (std::abs(duckReleaseMs - lastDuckReleaseMs) > 1.0e-4f)
        {
            lastDuckReleaseMs = duckReleaseMs;
            const float relSec = std::max(0.001f, duckReleaseMs * 0.001f);
            duckReleaseAlpha = std::exp(-1.0f / (relSec * static_cast<float>(sampleRate)));
        }
        // 1. Shared Peak Envelope Follower. The peak is sanitized
        // so a NaN/Inf dry sample cannot poison envIn (and with
        // it every later gate/duck decision), and clamped so an
        // extreme finite peak cannot hold the envelope open for
        // seconds while it decays back.
        const float xPeak = sanitizeSample(std::max(std::abs(dryL), std::abs(dryR)));
        if (xPeak > envIn)
            envIn = envAttackAlpha * envIn + (1.0f - envAttackAlpha) * xPeak;
        else
            envIn = envReleaseAlpha * envIn + (1.0f - envReleaseAlpha) * xPeak;
        if (!std::isfinite(envIn))
            envIn = 0.0f;
        if (!std::isfinite(gateGain))
            gateGain = 1.0f;
        if (!std::isfinite(duckGain))
            duckGain = 1.0f;

        // v1.3.1 fast path: with the gate off and no ducking, both gains
        // are 1.0 (ramping back there with the same time constants if they
        // were not). The envelope above is still tracked, so enabling the
        // gate or the ducker later starts from a fresh envelope instead of
        // a stale one. This skips the gate state machine and the log10
        // below, which was computed on every sample even at Ducking 0%.
        const float duckAmountEarly = std::clamp(duckAmountPercent * 0.01f, 0.0f, 1.0f);
        if (!gateEnabled && duckAmountEarly <= 0.0f)
        {
            if (gateGain < 1.0f)
                gateGain = gateOpenAlpha * gateGain + (1.0f - gateOpenAlpha) * 1.0f;
            else
                gateGain = 1.0f;
            if (duckGain < 1.0f)
                duckGain = duckReleaseAlpha * duckGain + (1.0f - duckReleaseAlpha) * 1.0f;
            else
                duckGain = 1.0f;
            currentGateState = GateState::Bypass;
            holdCounter = 0;
            return { envIn, gateGain, duckGain, currentGateState };
        }

        // 2. 3-State Gate & Hold (with -3.0 dB hysteresis)
        if (!gateEnabled)
        {
            currentGateState = GateState::Bypass;
            // Smooth back to 1.0 with the same 1.5 ms time constant as
            // re-opening, so switching the gate off while shut does not click
            gateGain = gateOpenAlpha * gateGain + (1.0f - gateOpenAlpha) * 1.0f;
            holdCounter = 0;
        }
        else
        {
            if (std::abs(gateThreshDb - lastGateThreshDb) > 1.0e-4f)
            {
                lastGateThreshDb = gateThreshDb;
                cachedOpenThreshLin  = std::pow(10.0f, gateThreshDb / 20.0f);
                cachedCloseThreshLin = std::pow(10.0f, (gateThreshDb - 3.0f) / 20.0f);
            }

            const bool shouldStayOpen = (currentGateState == GateState::Open)
                                            ? (envIn >= cachedCloseThreshLin)
                                            : (envIn >= cachedOpenThreshLin);

            if (shouldStayOpen)
            {
                currentGateState = GateState::Open;
                holdCounter = 0;
                gateGain = gateOpenAlpha * gateGain + (1.0f - gateOpenAlpha) * 1.0f;
            }
            else if (holdCounter < holdSamples)
            {
                currentGateState = GateState::Hold;
                ++holdCounter;
                gateGain = gateOpenAlpha * gateGain + (1.0f - gateOpenAlpha) * 1.0f;
            }
            else
            {
                currentGateState = GateState::Shut;
                if (std::abs(gateReleaseMs - lastGateReleaseMs) > 1.0e-4f)
                {
                    lastGateReleaseMs = gateReleaseMs;
                    const float relSec = std::max(0.001f, gateReleaseMs * 0.001f);
                    cachedRelAlpha = std::exp(-1.0f / (relSec * static_cast<float>(sampleRate)));
                }
                gateGain = cachedRelAlpha * gateGain;
            }
        }

        // 3. Built-in Reverb Ducking (v1.4.0: threshold / ratio /
        // release are parameters; attack stays fixed at 2 ms. The
        // defaults -36 dB, ratio 1.0, 80 ms reproduce the old fixed
        // behaviour exactly:
        // over = (envDb - thresh) / (-thresh) and ratio 1 keeps
        // gTarget = 1 - amount * over. Ratio > 1 raises over to the
        // power 1/ratio, so the same envelope ducks harder.
        const float duckAmount = duckAmountEarly;
        if (duckAmount > 0.0f)
        {
            const float envDb = 20.0f * std::log10(std::max(envIn, 1.0e-5f));
            const float thresh = std::clamp(duckThreshDb, -60.0f, -0.1f);
            const float over = std::clamp((envDb - thresh) / (-thresh), 0.0f, 1.0f);
            const float ratio = std::clamp(duckRatio, 1.0f, 10.0f);
            // Ratio 1.0 is the default (and the old fixed behaviour):
            // skip the std::pow call, it costs a per-sample powf while
            // ducking is active.
            const float shaped = (ratio <= 1.0f) ? over : std::pow(over, 1.0f / ratio);
            const float gTarget = 1.0f - duckAmount * shaped;

            if (gTarget < duckGain)
                duckGain = duckAttackAlpha * duckGain + (1.0f - duckAttackAlpha) * gTarget;
            else
                duckGain = duckReleaseAlpha * duckGain + (1.0f - duckReleaseAlpha) * gTarget;
        }
        else if (duckGain < 1.0f)
        {
            duckGain = duckReleaseAlpha * duckGain + (1.0f - duckReleaseAlpha) * 1.0f;
        }

        return { envIn, gateGain, duckGain, currentGateState };
    }

private:
    double sampleRate = 44100.0;

    float envAttackAlpha  = 0.99f;
    float envReleaseAlpha = 0.999f;
    float duckAttackAlpha  = 0.99f;
    float duckReleaseAlpha = 0.999f;
    float gateOpenAlpha = 0.95f;

    float envIn = 0.0f;
    float gateGain = 1.0f;
    float duckGain = 1.0f;
    int holdCounter = 0;
    GateState currentGateState = GateState::Shut;

    float lastGateThreshDb = -999.0f;
    float cachedOpenThreshLin = 0.0630957f;
    float cachedCloseThreshLin = 0.0446684f;
    float lastGateReleaseMs = -1.0f;
    float cachedRelAlpha = 0.999f;
    float lastDuckReleaseMs = 80.0f;
};

} // namespace sdverb
