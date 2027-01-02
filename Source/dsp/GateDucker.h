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
        // when the duck_release parameter changes). The second stage
        // (v1.6.2, F6: 2-Stage mode) returns 4x slower, so its
        // release alpha is recomputed from the same parameter.
        duckAttackAlpha  = std::exp(-1.0f / (0.002f * static_cast<float>(sampleRate)));
        duckReleaseAlpha = std::exp(-1.0f / (0.080f * static_cast<float>(sampleRate)));
        duckReleaseSlowAlpha = std::exp(-1.0f / (0.320f * static_cast<float>(sampleRate)));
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
        // Start gateGain at 1.0f even though the state resets to Shut so
        // enabling the gate on silence ramps smoothly instead of clicking.
        gateGain = 1.0f;
        duckGain = 1.0f;
        duckGain2 = 1.0f;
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
     * duckTwoStage (v1.6.2, F6): the second ducking stage follows the
     * first stage's gain, closing just as fast (2 ms attack) but
     * returning 4x slower, so the duck closes fast and comes back
     * slowly. Single mode reports the first stage directly.
     */
    SDVERB_FORCE_INLINE ProcessResult processSample(float dryL, float dryR,
                                       bool gateEnabled, float gateThreshDb,
                                       int holdSamples, float gateReleaseMs,
                                       float duckAmountPercent,
                                       float duckThreshDb = -36.0f,
                                       float duckRatio = 1.0f,
                                       float duckReleaseMs = 80.0f,
                                       bool duckTwoStage = false) noexcept
    {
        duckAmountPercent = finiteOr(duckAmountPercent, 0.0f);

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

        // v1.3.1 fast path: with the gate off and no ducking, both gains
        // are 1.0 (ramping back there with the same time constants if they
        // were not). The envelope above is still tracked, so enabling the
        // gate or the ducker later starts from a fresh envelope instead of
        // a stale one. This skips the gate state machine and the log10
        // below, which was computed on every sample even at Ducking 0%.
        // v1.6.2 (F6): the second stage ramps back with its own (4x
        // slower) release here too, so re-enabling 2-Stage never
        // resumes from a stale low value. The fast path itself is
        // unchanged: no second envelope follower is added, and the
        // gate state machine and the log10 stay skipped.
        const float duckAmountEarly = std::clamp(duckAmountPercent * 0.01f, 0.0f, 1.0f);
        if (!gateEnabled && duckAmountEarly <= 0.0f)
        {
            if (gateGain < 1.0f || !std::isfinite(gateGain))
                gateGain = std::isfinite(gateGain) ? (gateOpenAlpha * gateGain + (1.0f - gateOpenAlpha) * 1.0f) : 1.0f;
            else
                gateGain = 1.0f;

            const bool duckNeedsRamp = (duckGain < 1.0f) || (duckGain2 < 1.0f)
                                    || !std::isfinite(duckGain) || !std::isfinite(duckGain2);
            if (duckNeedsRamp)
            {
                duckReleaseMs = finiteOr(duckReleaseMs, 80.0f);
                if (std::abs(duckReleaseMs - lastDuckReleaseMs) > 1.0e-4f)
                {
                    lastDuckReleaseMs = duckReleaseMs;
                    const float relSec = std::max(0.001f, duckReleaseMs * 0.001f);
                    duckReleaseAlpha = std::exp(-1.0f / (relSec * static_cast<float>(sampleRate)));
                    const float slowSec = std::max(0.001f, duckReleaseMs * 0.004f);
                    duckReleaseSlowAlpha = std::exp(-1.0f / (slowSec * static_cast<float>(sampleRate)));
                }
                if (!std::isfinite(duckGain))
                    duckGain = 1.0f;
                else if (duckGain < 1.0f)
                    duckGain = duckReleaseAlpha * duckGain + (1.0f - duckReleaseAlpha) * 1.0f;
                if (!std::isfinite(duckGain2))
                    duckGain2 = 1.0f;
                else if (duckGain2 < 1.0f)
                    duckGain2 = duckReleaseSlowAlpha * duckGain2 + (1.0f - duckReleaseSlowAlpha) * 1.0f;
            }
            currentGateState = GateState::Bypass;
            holdCounter = 0;
            return { envIn, gateGain, duckTwoStage ? duckGain2 : duckGain, currentGateState };
        }

        gateThreshDb = finiteOr(gateThreshDb, -24.0f);
        gateReleaseMs = finiteOr(gateReleaseMs, 30.0f);
        duckThreshDb = finiteOr(duckThreshDb, -36.0f);
        duckRatio = finiteOr(duckRatio, 1.0f);
        duckReleaseMs = finiteOr(duckReleaseMs, 80.0f);
        holdSamples = std::max(0, holdSamples);

        // v1.4.0: ducking release is a parameter now (attack stays fixed
        // at 2 ms). Recompute the release alpha only when it changes
        // (same caching pattern as the gate release alpha below).
        // v1.6.2 (F6): the second stage's release is 4x the first
        // stage's, so its alpha is recomputed from the same value.
        if (std::abs(duckReleaseMs - lastDuckReleaseMs) > 1.0e-4f)
        {
            lastDuckReleaseMs = duckReleaseMs;
            const float relSec = std::max(0.001f, duckReleaseMs * 0.001f);
            duckReleaseAlpha = std::exp(-1.0f / (relSec * static_cast<float>(sampleRate)));
            const float slowSec = std::max(0.001f, duckReleaseMs * 0.004f);
            duckReleaseSlowAlpha = std::exp(-1.0f / (slowSec * static_cast<float>(sampleRate)));
        }
        if (!std::isfinite(gateGain))
            gateGain = 1.0f;
        if (!std::isfinite(duckGain))
            duckGain = 1.0f;
        if (!std::isfinite(duckGain2))
            duckGain2 = 1.0f;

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

        // 3. Built-in Reverb Ducking (v1.6.2, F6: the ratio is now a
        // true compressor dB ratio). The excess over the threshold
        // is reduced by (1 - 1/ratio) and converted back to a
        // linear gain: gTarget = 1 - amount * (1 - gain). Ratio 1.0
        // gives 0 dB of reduction, so the gain is 1.0: a preset at
        // the default ratio 1.0 ducks exactly as much as with the
        // ducker off (bit-identical to Ducking 0%). The old law
        // (over ^ (1/ratio), with over the excess normalised to
        // 0..1) ducked harder the higher the ratio went, and no dB
        // value could be read off it.
        const float duckAmount = duckAmountEarly;
        if (duckAmount > 0.0f)
        {
            const float thresh = std::clamp(duckThreshDb, -60.0f, -0.1f);
            if (std::abs(thresh - lastDuckThreshDb) > 1.0e-4f)
            {
                lastDuckThreshDb = thresh;
                cachedDuckThreshLin = std::exp(thresh * 0.11512925464970229f); // ln(10)/20
            }
            const float ratio = std::clamp(duckRatio, 1.0f, 10.0f);
            if (std::abs(ratio - lastDuckRatio) > 1.0e-5f)
            {
                lastDuckRatio = ratio;
                cachedDuckSlope = 1.0f - 1.0f / ratio;
            }

            float compGain = 1.0f;
            if (cachedDuckSlope > 0.0f && envIn > cachedDuckThreshLin)
            {
                // (threshLin / envIn)^(1 - 1/ratio) == 10^(-(envDb - thresh)*(1 - 1/ratio)/20)
                compGain = std::exp(cachedDuckSlope * std::log(cachedDuckThreshLin / envIn));
            }
            const float gTarget = 1.0f - duckAmount * (1.0f - compGain);

            if (gTarget < duckGain)
                duckGain = duckAttackAlpha * duckGain + (1.0f - duckAttackAlpha) * gTarget;
            else if (gTarget > duckGain)
                duckGain = duckReleaseAlpha * duckGain + (1.0f - duckReleaseAlpha) * gTarget;
            // else: gTarget == duckGain, so the one-pole update is a
            // no-op; skip it so float rounding cannot drift the gain
            // by 1 ulp (that drift would break the ratio-1
            // bit-identity: at ratio 1.0 the gain must stay exactly 1.0).
        }
        else if (duckGain < 1.0f)
        {
            duckGain = duckReleaseAlpha * duckGain + (1.0f - duckReleaseAlpha) * 1.0f;
        }

        // 4. Second ducking stage (v1.6.2, F6: 2-Stage mode only).
        // The second stage follows the first stage's gain: it
        // closes just as fast (the same 2 ms attack) but returns
        // 4x slower, so the duck closes fast and comes back slowly.
        // It is a follower of the first stage, not a second
        // envelope follower: detection is still shared (one peak
        // follower for gate and ducker). Single mode lets the
        // second stage drift back to 1.0, so switching to 2-Stage
        // never resumes from a stale low value.
        if (duckTwoStage)
        {
            if (duckGain < duckGain2)
                duckGain2 = duckAttackAlpha * duckGain2 + (1.0f - duckAttackAlpha) * duckGain;
            else if (duckGain > duckGain2)
                duckGain2 = duckReleaseSlowAlpha * duckGain2 + (1.0f - duckReleaseSlowAlpha) * duckGain;
            // else: equal, skip (same 1-ulp drift guard as the
            // first stage: at ratio 1.0 both stages sit exactly at
            // 1.0, so the 2-Stage output stays bit-identical to the
            // ducker-off output too).
        }
        else if (duckGain2 < 1.0f)
        {
            duckGain2 = duckReleaseSlowAlpha * duckGain2 + (1.0f - duckReleaseSlowAlpha) * 1.0f;
        }

        return { envIn, gateGain, duckTwoStage ? duckGain2 : duckGain, currentGateState };
    }

private:
    double sampleRate = 44100.0;

    float envAttackAlpha  = 0.99f;
    float envReleaseAlpha = 0.999f;
    float duckAttackAlpha  = 0.99f;
    float duckReleaseAlpha = 0.999f;
    float duckReleaseSlowAlpha = 0.999f;
    float gateOpenAlpha = 0.95f;

    float envIn = 0.0f;
    float gateGain = 1.0f;
    float duckGain = 1.0f;
    float duckGain2 = 1.0f;
    int holdCounter = 0;
    GateState currentGateState = GateState::Shut;

    float lastGateThreshDb = -999.0f;
    float cachedOpenThreshLin = 0.0630957f;
    float cachedCloseThreshLin = 0.0446684f;
    float lastGateReleaseMs = -1.0f;
    float cachedRelAlpha = 0.999f;
    float lastDuckReleaseMs = 80.0f;
    float lastDuckThreshDb = -999.0f;
    float cachedDuckThreshLin = 0.015848932f; // -36 dB
    float lastDuckRatio = -1.0f;
    float cachedDuckSlope = 0.0f;
};

} // namespace sdverb
