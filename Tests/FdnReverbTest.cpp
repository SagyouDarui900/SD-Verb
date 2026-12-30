#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <vector>

#include "dsp/FdnReverb.h"

#define CHECK(cond)                                                                         \
    do                                                                                      \
    {                                                                                       \
        if (!(cond))                                                                        \
        {                                                                                   \
            std::cerr << "FAILED: " << #cond << " at line " << __LINE__ << std::endl;       \
            std::exit(1);                                                                   \
        }                                                                                   \
    } while (false)

namespace
{
constexpr double kSampleRate = 44100.0;

const char* algoName(sdverb::FdnReverb::Algorithm algo)
{
    switch (algo)
    {
        case sdverb::FdnReverb::Algorithm::Dense:   return "DENSE";
        case sdverb::FdnReverb::Algorithm::Metal:   return "METAL";
        case sdverb::FdnReverb::Algorithm::Plate:   return "PLATE";
        case sdverb::FdnReverb::Algorithm::Mod:     return "MOD";
        case sdverb::FdnReverb::Algorithm::Shimmer: return "SHIMMER";
        case sdverb::FdnReverb::Algorithm::Spring:  return "SPRING";
        case sdverb::FdnReverb::Algorithm::Conv:    return "CONV";
        case sdverb::FdnReverb::Algorithm::Chamber: return "CHAMBER";
        case sdverb::FdnReverb::Algorithm::Room:    return "ROOM";
        default:                                     return "?";
    }
}

// RT60 from the Schroeder energy-decay curve: backward-integrate the squared
// impulse response, find the -5 dB and -35 dB crossings, extrapolate to -60 dB.
double measureRt60(sdverb::FdnReverb& verb, float decaySec,
                   float modDepthPercent = 0.0f, float shimAmountPercent = 0.0f, float shimRatio = 2.0f,
                   double sampleRate = kSampleRate)
{
    verb.reset();
    verb.updateFilters(20.0f, 20000.0f);

    const int totalSamples = static_cast<int>(4.0 * sampleRate);
    std::vector<float> mono(static_cast<size_t>(totalSamples), 0.0f);

    for (int n = 0; n < totalSamples; ++n)
    {
        const float in = (n == 0) ? 1.0f : 0.0f;
        float outL = 0.0f, outR = 0.0f;
        verb.processSample(in, in, 0.0f, 100.0f, decaySec, 0.0f, false, outL, outR,
                           modDepthPercent, shimAmountPercent, shimRatio);
        mono[static_cast<size_t>(n)] = 0.5f * (outL + outR);
    }

    // Backward-integrated energy decay curve (dB, normalised to 0 dB at n = 0)
    std::vector<double> edc(static_cast<size_t>(totalSamples), 0.0);
    double sum = 0.0;
    for (int n = totalSamples - 1; n >= 0; --n)
    {
        const double x = static_cast<double>(mono[static_cast<size_t>(n)]);
        sum += x * x;
        edc[static_cast<size_t>(n)] = sum;
    }
    const double total = edc[0];
    CHECK(total > 0.0);

    auto findCrossing = [&](double targetDb) -> double
    {
        for (int n = 0; n < totalSamples; ++n)
        {
            const double db = 10.0 * std::log10(edc[static_cast<size_t>(n)] / total);
            if (db <= targetDb)
                return static_cast<double>(n) / sampleRate;
        }
        return -1.0;
    };

    const double t5 = findCrossing(-5.0);
    const double t35 = findCrossing(-35.0);
    CHECK(t5 > 0.0);
    CHECK(t35 > t5);
    return 2.0 * (t35 - t5);
}

void checkRt60(sdverb::FdnReverb::Algorithm algo, float decaySec,
               float modDepthPercent = 0.0f, float shimAmountPercent = 0.0f, float shimRatio = 2.0f,
               double sampleRate = kSampleRate)
{
    sdverb::FdnReverb verb;
    verb.prepare(sampleRate);
    verb.setAlgorithm(algo);

    const double measured = measureRt60(verb, decaySec, modDepthPercent, shimAmountPercent, shimRatio, sampleRate);
    // Measured RT60 runs ~9-13% short of the nominal decay (input filters
    // and the in-loop damping take a little energy each round trip); ±25%
    // leaves room for that while still catching a wrong gain formula
    const double lo = static_cast<double>(decaySec) * 0.75;
    const double hi = static_cast<double>(decaySec) * 1.25;
    std::cout << "  " << algoName(algo)
              << " decay=" << decaySec << "s measured RT60=" << measured << "s\n";
    CHECK(measured >= lo && measured <= hi);
}

// Process an impulse followed by silence and return the peak |output|;
// also fails if any output sample is non-finite.
float runImpulsePeak(sdverb::FdnReverb& verb, float decaySec, float sizePercent,
                     float modDepthPercent = 0.0f, float shimAmountPercent = 0.0f, float shimRatio = 2.0f,
                     double sampleRate = kSampleRate, double seconds = 4.0)
{
    verb.reset();
    verb.updateFilters(20.0f, 20000.0f);
    const int totalSamples = static_cast<int>(seconds * sampleRate);
    float maxAbs = 0.0f;
    for (int n = 0; n < totalSamples; ++n)
    {
        const float in = (n == 0) ? 1.0f : 0.0f;
        float outL = 0.0f, outR = 0.0f;
        verb.processSample(in, in, 0.0f, sizePercent, decaySec, 0.0f, false, outL, outR,
                           modDepthPercent, shimAmountPercent, shimRatio);
        CHECK(std::isfinite(outL) && std::isfinite(outR));
        maxAbs = std::max(maxAbs, std::max(std::abs(outL), std::abs(outR)));
    }
    return maxAbs;
}

void checkFiniteAndBounded()
{
    // Every algorithm must stay finite and bounded for an impulse at the
    // longest decay and the smallest/largest sizes
    for (auto algo : { sdverb::FdnReverb::Algorithm::Dense, sdverb::FdnReverb::Algorithm::Metal,
                       sdverb::FdnReverb::Algorithm::Plate, sdverb::FdnReverb::Algorithm::Mod,
                       sdverb::FdnReverb::Algorithm::Shimmer, sdverb::FdnReverb::Algorithm::Spring })
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSampleRate);
        verb.setAlgorithm(algo);
        for (float size : { 10.0f, 100.0f })
        {
            const float peak = runImpulsePeak(verb, 4.0f, size, 100.0f, 100.0f, 2.0f);
            std::cout << "  " << algoName(algo) << " size=" << size << " peak=" << peak << "\n";
            CHECK(peak < 5.0f);
        }
    }
    // CONV outputs silence from the core (the processor runs the convolver)
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSampleRate);
        verb.setAlgorithm(sdverb::FdnReverb::Algorithm::Conv);
        float outL = 0.0f, outR = 0.0f;
        verb.processSample(1.0f, 1.0f, 0.0f, 100.0f, 1.0f, 0.0f, false, outL, outR);
        CHECK(outL == 0.0f && outR == 0.0f);
    }
}

void checkModeSwitching()
{
    sdverb::FdnReverb verb;
    verb.prepare(kSampleRate);
    verb.updateFilters(20.0f, 20000.0f);

    // Feed a burst, then switch through every mode: each switch flushes the
    // state, and the output must stay finite and bounded
    for (auto algo : { sdverb::FdnReverb::Algorithm::Dense, sdverb::FdnReverb::Algorithm::Metal,
                       sdverb::FdnReverb::Algorithm::Plate, sdverb::FdnReverb::Algorithm::Mod,
                       sdverb::FdnReverb::Algorithm::Shimmer, sdverb::FdnReverb::Algorithm::Spring,
                       sdverb::FdnReverb::Algorithm::Conv, sdverb::FdnReverb::Algorithm::Dense })
    {
        verb.setAlgorithm(algo);
        float maxAbs = 0.0f;
        for (int n = 0; n < static_cast<int>(0.5 * kSampleRate); ++n)
        {
            const float in = (n < 1000) ? 0.5f : 0.0f;
            float outL = 0.0f, outR = 0.0f;
            verb.processSample(in, in, 0.0f, 100.0f, 2.0f, 0.0f, false, outL, outR,
                               80.0f, 80.0f, 2.0f);
            CHECK(std::isfinite(outL) && std::isfinite(outR));
            maxAbs = std::max(maxAbs, std::max(std::abs(outL), std::abs(outR)));
        }
        std::cout << "  switch to " << algoName(algo) << " peak=" << maxAbs << "\n";
        CHECK(maxAbs < 5.0f);
    }
}

// The MOD / SHIMMER parameters must actually change the output
void checkModAndShimmerAudible()
{
    auto runEnergy = [](sdverb::FdnReverb::Algorithm algo, float modDepth, float shimAmount, float shimRatio)
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSampleRate);
        verb.setAlgorithm(algo);
        verb.reset();
        verb.updateFilters(20.0f, 20000.0f);
        double energy = 0.0;
        for (int n = 0; n < static_cast<int>(2.0 * kSampleRate); ++n)
        {
            const float in = (n == 0) ? 1.0f : 0.0f;
            float outL = 0.0f, outR = 0.0f;
            verb.processSample(in, in, 0.0f, 100.0f, 1.0f, 0.0f, false, outL, outR,
                               modDepth, shimAmount, shimRatio);
            energy += static_cast<double>(outL) * outL + static_cast<double>(outR) * outR;
        }
        return energy;
    };

    const double mod0 = runEnergy(sdverb::FdnReverb::Algorithm::Mod, 0.0f, 0.0f, 2.0f);
    const double mod80 = runEnergy(sdverb::FdnReverb::Algorithm::Mod, 80.0f, 0.0f, 2.0f);
    std::cout << "  MOD energy: depth 0=" << mod0 << " depth 80=" << mod80 << "\n";
    CHECK(std::abs(mod80 - mod0) > 0.001 * mod0);

    // MOD at depth 0 must equal DENSE (same table, no modulation)
    const double dense = runEnergy(sdverb::FdnReverb::Algorithm::Dense, 0.0f, 0.0f, 2.0f);
    CHECK(std::abs(mod0 - dense) < 1.0e-6 * dense);

    const double shim0 = runEnergy(sdverb::FdnReverb::Algorithm::Shimmer, 0.0f, 0.0f, 2.0f);
    const double shim80 = runEnergy(sdverb::FdnReverb::Algorithm::Shimmer, 0.0f, 80.0f, 2.0f);
    std::cout << "  SHIMMER energy: amount 0=" << shim0 << " amount 80=" << shim80 << "\n";
    CHECK(std::abs(shim80 - shim0) > 0.001 * shim0);
    CHECK(std::abs(shim0 - dense) < 1.0e-6 * dense);
}

// Goertzel magnitude at frequency f over samples [a, b)
double goertzelMag(const std::vector<float>& v, int a, int b, double f, double sr)
{
    const double w = 2.0 * 3.14159265358979323846 * f / sr;
    const double coeff = 2.0 * std::cos(w);
    double s1 = 0.0, s2 = 0.0;
    for (int i = a; i < b; ++i)
    {
        const double s = static_cast<double>(v[static_cast<size_t>(i)]) + coeff * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    const double power = s2 * s2 + s1 * s1 - coeff * s1 * s2;
    return std::sqrt(std::max(0.0, power));
}

// Each shim interval must shift a 440 Hz sine to its own target pitch:
// +7 -> ~659 Hz, +12 -> 880 Hz, +19 -> ~1318 Hz
void checkShimmerIntervals()
{
    const double f0 = 440.0;
    const double targets[3] = { 880.0, 440.0 * 1.498307, 440.0 * 2.996614 };
    const float ratios[3] = { 2.0f, 1.498307f, 2.996614f };

    for (int idx = 0; idx < 3; ++idx)
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSampleRate);
        verb.setAlgorithm(sdverb::FdnReverb::Algorithm::Shimmer);
        verb.reset();
        verb.updateFilters(20.0f, 20000.0f);

        const int totalSamples = static_cast<int>(3.0 * kSampleRate);
        std::vector<float> out(static_cast<size_t>(totalSamples), 0.0f);
        for (int n = 0; n < totalSamples; ++n)
        {
            const float in = (n < static_cast<int>(kSampleRate))
                ? 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * f0 * n / kSampleRate))
                : 0.0f;
            float outL = 0.0f, outR = 0.0f;
            verb.processSample(in, in, 0.0f, 100.0f, 1.0f, 0.0f, false, outL, outR,
                               0.0f, 100.0f, ratios[idx]);
            out[static_cast<size_t>(n)] = outL;
        }

        const int a = static_cast<int>(1.5 * kSampleRate);
        const double own = goertzelMag(out, a, totalSamples, targets[idx], kSampleRate);
        const double at440 = goertzelMag(out, a, totalSamples, f0, kSampleRate);
        std::cout << "  SHIMMER interval " << idx << " target=" << targets[idx]
                  << "Hz mag=" << own << " (440Hz mag=" << at440 << ")\n";
        // The shifted pitch must be clearly present in the tail
        CHECK(own > 0.02 * at440);
        // ... and stronger than the other intervals' targets
        for (int j = 0; j < 3; ++j)
        {
            if (j == idx) continue;
            const double other = goertzelMag(out, a, totalSamples, targets[j], kSampleRate);
            CHECK(own > other);
        }
    }
}

// Non-finite self-recovery: an extreme finite impulse (3e38)
// overflows the input biquads and the feedback sums to NaN, and
// direct NaN/Inf input poisons the delay lines. Before the
// read-side guards, the output stayed NaN through 6 s of silence
// and through later sine input. Every algorithm must now stay
// finite at all times and produce a normal tail again afterwards.
void checkNonFiniteRecovery()
{
    const float nan = std::nan("");
    const float inf = std::numeric_limits<float>::infinity();
    constexpr float kHuge = 3.0e38f;

    struct Case
    {
        sdverb::FdnReverb::Algorithm algo;
        bool lofi;
        float lowMult, midMult, highMult;
    };
    const Case cases[] = {
        { sdverb::FdnReverb::Algorithm::Dense,   false, 1.0f, 1.0f, 1.0f },
        { sdverb::FdnReverb::Algorithm::Dense,   true,  2.5f, 0.5f, 3.0f }, // Lo-Fi + band Decay on
        { sdverb::FdnReverb::Algorithm::Metal,   false, 1.0f, 1.0f, 1.0f },
        { sdverb::FdnReverb::Algorithm::Plate,   false, 1.0f, 1.0f, 1.0f },
        { sdverb::FdnReverb::Algorithm::Mod,     false, 1.0f, 1.0f, 1.0f },
        { sdverb::FdnReverb::Algorithm::Shimmer, false, 1.0f, 1.0f, 1.0f },
        { sdverb::FdnReverb::Algorithm::Spring,  false, 1.0f, 1.0f, 1.0f },
        { sdverb::FdnReverb::Algorithm::Chamber, false, 1.0f, 1.0f, 1.0f },
        { sdverb::FdnReverb::Algorithm::Room,    false, 1.0f, 1.0f, 1.0f },
    };

    auto sineAt = [](int n)
    {
        return 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * n / kSampleRate));
    };

    for (const auto& c : cases)
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSampleRate);
        verb.setAlgorithm(c.algo);
        verb.updateFilters(120.0f, 12000.0f);

        auto step = [&](float in)
        {
            float outL = 0.0f, outR = 0.0f;
            verb.processSample(in, in, 10.0f, 35.0f, 0.8f, 40.0f, c.lofi, outL, outR,
                               50.0f, 50.0f, 2.0f, 0.3f, 100.0f, c.lowMult, c.midMult, c.highMult);
            CHECK(std::isfinite(outL) && std::isfinite(outR));
            return std::pair<float, float> { outL, outR };
        };

        // Phase A: huge finite impulse, then 0.25 s of silence
        step(kHuge);
        for (int n = 0; n < static_cast<int>(0.25 * kSampleRate); ++n)
            step(0.0f);

        // Phase B: direct NaN / +Inf / -Inf input
        const float bad[] = { nan, inf, -inf, nan, -kHuge, kHuge };
        for (int n = 0; n < 512; ++n)
            step(bad[n % 6]);

        // Phase C: 6 s of sine; the tail must be back to normal.
        // The clamped 1e6 impulse from phase A legitimately
        // leaves a loud tail for the first seconds (it decays at
        // the 0.8 s RT60, or 2.0 s in the low band of the
        // band-Decay case), so only the last 0.5 s is compared
        // against a fresh instance fed the same sine.
        double recoveredEnergy = 0.0;
        float recoveredPeak = 0.0f;
        const int sineSamples = static_cast<int>(6.0 * kSampleRate);
        const int measureFrom = sineSamples - static_cast<int>(0.5 * kSampleRate);
        for (int n = 0; n < sineSamples; ++n)
        {
            const auto out = step(sineAt(n));
            if (n >= measureFrom)
            {
                recoveredEnergy += static_cast<double>(out.first) * out.first
                                 + static_cast<double>(out.second) * out.second;
                recoveredPeak = std::max(recoveredPeak, std::max(std::abs(out.first), std::abs(out.second)));
            }
        }
        double freshEnergy = 0.0;
        {
            sdverb::FdnReverb fresh;
            fresh.prepare(kSampleRate);
            fresh.setAlgorithm(c.algo);
            fresh.updateFilters(120.0f, 12000.0f);
            for (int n = 0; n < sineSamples; ++n)
            {
                float outL = 0.0f, outR = 0.0f;
                fresh.processSample(sineAt(n), sineAt(n), 10.0f, 35.0f, 0.8f, 40.0f, c.lofi, outL, outR,
                                    50.0f, 50.0f, 2.0f, 0.3f, 100.0f, c.lowMult, c.midMult, c.highMult);
                if (n >= measureFrom)
                    freshEnergy += static_cast<double>(outL) * outL + static_cast<double>(outR) * outR;
            }
        }
        std::cout << "  recovery " << algoName(c.algo) << (c.lofi ? " (lofi+band)" : "")
                  << ": energy=" << recoveredEnergy << " fresh=" << freshEnergy
                  << " peak=" << recoveredPeak << "\n";
        CHECK(freshEnergy > 1.0);
        CHECK(recoveredEnergy > 0.25 * freshEnergy && recoveredEnergy < 4.0 * freshEnergy);
        CHECK(recoveredPeak < 20.0f);

        // Phase D: huge impulse again, then 10 s of silence; the
        // last second must be silent (tail decayed, nothing stuck)
        step(-kHuge);
        float lastSecondPeak = 0.0f;
        const int silenceSamples = static_cast<int>(10.0 * kSampleRate);
        for (int n = 0; n < silenceSamples; ++n)
        {
            const auto out = step(0.0f);
            if (n >= silenceSamples - static_cast<int>(kSampleRate))
                lastSecondPeak = std::max(lastSecondPeak, std::max(std::abs(out.first), std::abs(out.second)));
        }
        std::cout << "  recovery " << algoName(c.algo) << ": last-second peak after 10 s silence=" << lastSecondPeak << "\n";
        CHECK(lastSecondPeak < 1.0e-3f);
    }

    // Non-finite parameters must not break the engine either
    // (std::clamp propagates NaN, so the engine finite-guards
    // its parameters before clamping)
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSampleRate);
        verb.setAlgorithm(sdverb::FdnReverb::Algorithm::Dense);
        verb.updateFilters(nan, inf);
        for (int n = 0; n < 4096; ++n)
        {
            float outL = 0.0f, outR = 0.0f;
            verb.processSample(sineAt(n), sineAt(n), nan, nan, nan, nan, false, outL, outR,
                               nan, nan, nan, nan, nan, nan, nan, nan);
            CHECK(std::isfinite(outL) && std::isfinite(outR));
        }
        std::cout << "  recovery: non-finite parameters stay finite\n";
    }
}

// Pow reduction regression: while Size/Decay sweep every sample
// (parameter smoothing), the FDN gain recompute must cost 8 pows
// per sample with band Decay off (was 32), 16 with only the low
// band off unity, 32 with all bands off unity; METAL/SPRING must
// cost 5 (was 8). With constant parameters the recompute must
// not run at all. The sound must match the pre-change
// fingerprint (captured from the code before this change).
void checkPowReduction()
{
    struct SweepResult
    {
        double energy = 0.0;
        double peak = 0.0;
        double checksum = 0.0;
        uint64_t powCount = 0;
    };

    auto runSweep = [](sdverb::FdnReverb::Algorithm algo, float lo, float mid, float hi, bool continuousInput)
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSampleRate);
        verb.setAlgorithm(algo);
        verb.reset();
        verb.updateFilters(20.0f, 20000.0f);
        SweepResult r;
        const int total = 88200; // 2 s
        const uint64_t powBefore = verb.getFeedbackGainPowCount();
        for (int n = 0; n < total; ++n)
        {
            const float frac = static_cast<float>(n) / static_cast<float>(total);
            const float size = 10.0f + 90.0f * frac;
            const float decay = 0.2f + 3.8f * frac;
            const float in = continuousInput
                ? 0.1f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * n / kSampleRate))
                : ((n == 0 || n == 22050) ? 0.8f : 0.0f);
            float outL = 0.0f, outR = 0.0f;
            verb.processSample(in, in, 0.0f, size, decay, 20.0f, false, outL, outR,
                               50.0f, 50.0f, 2.0f, 0.3f, 100.0f, lo, mid, hi);
            CHECK(std::isfinite(outL) && std::isfinite(outR));
            r.energy += static_cast<double>(outL) * outL + static_cast<double>(outR) * outR;
            r.peak = std::max(r.peak, static_cast<double>(std::max(std::abs(outL), std::abs(outR))));
            // Weighted sum of absolute values, not a signed sum:
            // the signed version is phase-sensitive and swung by
            // 3.7% between -O0 and -O3 / across machines (feedback
            // decorrelates the tail waveform) while the energy
            // moved only 3.2e-5 relative. The absolute sum keeps
            // the per-sample timing weights but drifts like the
            // energy, so it works as a cross-environment
            // fingerprint.
            r.checksum += std::abs(static_cast<double>(outL)) * (1 + (n % 97))
                        + std::abs(static_cast<double>(outR)) * (1 + (n % 89));
        }
        r.powCount = verb.getFeedbackGainPowCount() - powBefore;
        return r;
    };

    // Pow counts (continuous input: the tail-silence fast path
    // never engages, so the gain recompute runs every sample)
    const int total = 88200;
    const auto denseOff = runSweep(sdverb::FdnReverb::Algorithm::Dense, 1.0f, 1.0f, 1.0f, true);
    const auto denseLow = runSweep(sdverb::FdnReverb::Algorithm::Dense, 2.5f, 1.0f, 1.0f, true);
    const auto denseOn  = runSweep(sdverb::FdnReverb::Algorithm::Dense, 2.0f, 0.5f, 3.0f, true);
    const auto metal    = runSweep(sdverb::FdnReverb::Algorithm::Metal, 1.0f, 1.0f, 1.0f, true);
    const auto spring   = runSweep(sdverb::FdnReverb::Algorithm::Spring, 1.0f, 1.0f, 1.0f, true);
    std::cout << "  pow/sample: DENSE band-off=" << denseOff.powCount / total
              << " band-low=" << denseLow.powCount / total
              << " band-on=" << denseOn.powCount / total
              << " METAL=" << metal.powCount / total
              << " SPRING=" << spring.powCount / total << "\n";
    CHECK(denseOff.powCount == static_cast<uint64_t>(8 * total));
    CHECK(denseLow.powCount == static_cast<uint64_t>(16 * total));
    CHECK(denseOn.powCount == static_cast<uint64_t>(32 * total));
    CHECK(metal.powCount == static_cast<uint64_t>(5 * total));
    CHECK(spring.powCount == static_cast<uint64_t>(5 * total));

    // Constant parameters: no recompute after the first sample
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSampleRate);
        verb.setAlgorithm(sdverb::FdnReverb::Algorithm::Dense);
        verb.updateFilters(20.0f, 20000.0f);
        float outL = 0.0f, outR = 0.0f;
        verb.processSample(0.5f, 0.5f, 0.0f, 50.0f, 1.0f, 20.0f, false, outL, outR);
        const uint64_t before = verb.getFeedbackGainPowCount();
        for (int n = 0; n < 1000; ++n)
            verb.processSample(0.1f, 0.1f, 0.0f, 50.0f, 1.0f, 20.0f, false, outL, outR);
        CHECK(verb.getFeedbackGainPowCount() == before);
    }

    // Sound fingerprint vs the pre-change code (impulse sweep).
    // Energy/peak references are from the pre-change code; the
    // checksum references were re-captured on 2026-12-22 when the
    // checksum switched to a weighted absolute sum. The four FDN
    // entries were re-captured on 2026-12-30 for v1.6.2 (F4): the
    // read-position glide lags the swept delay lengths by ~1.5-3.4
    // samples, which shifts the tail (energy +0.36% at most,
    // checksum +0.74% at most, peak -4.4% at most). Verified by
    // forcing the glide to snap (alpha 1.0): the old values return
    // exactly, so the drift is the glide lag alone. METAL/SPRING
    // do not use the FDN read positions and are unchanged.
    // DENSE/SHIMMER must be bit-identical in exact arithmetic;
    // METAL/SPRING use gR = gL * c, which differs from the direct
    // pow by a few float ulps. The 1e-3 relative tolerance also
    // covers cross-environment floating-point drift: the sweep
    // runs std::pow every sample inside a feedback loop, so libm,
    // CPU and compiler differences between machines accumulate
    // over the 2 s sweep (first seen on the GitHub Linux runner,
    // 2026-12-22: energy drift 3.2e-5 relative). The checksum is
    // a weighted absolute sum for the same reason (see runSweep).
    // A real DSP change shifts these values by far more than
    // 1e-3 (cf. V131PerfTest, which uses 1%).
    struct Fingerprint
    {
        const char* name;
        sdverb::FdnReverb::Algorithm algo;
        float lo, mid, hi;
        double energy, peak, checksum;
    };
    const Fingerprint fingerprints[] = {
        { "DENSE band-off", sdverb::FdnReverb::Algorithm::Dense,   1.0f, 1.0f, 1.0f, 5.0142675913210928, 0.25158542394638062, 14329.153827124843 },
        { "DENSE band-on",  sdverb::FdnReverb::Algorithm::Dense,   2.0f, 0.5f, 3.0f, 4.7873576170245231, 0.25158542394638062, 12712.987550828113 },
        { "DENSE band-low", sdverb::FdnReverb::Algorithm::Dense,   2.5f, 1.0f, 1.0f, 5.3429741095879031, 0.25158542394638062, 17483.615106312573 },
        { "METAL",          sdverb::FdnReverb::Algorithm::Metal,   1.0f, 1.0f, 1.0f, 2.4007173597243381, 0.13476055860519409, 9398.0756787139362 },
        { "SPRING",         sdverb::FdnReverb::Algorithm::Spring,  1.0f, 1.0f, 1.0f, 2.5049744023315643, 0.09311956912279129, 11252.232631318673 },
        { "SHIMMER",        sdverb::FdnReverb::Algorithm::Shimmer, 1.0f, 1.0f, 1.0f, 5.0125190741884458, 0.25158542394638062, 14317.589174436136 },
    };
    for (const auto& fp : fingerprints)
    {
        const auto r = runSweep(fp.algo, fp.lo, fp.mid, fp.hi, false);
        std::cout << std::setprecision(17)
                  << "  fingerprint " << fp.name << ": energy=" << r.energy
                  << " (expected " << fp.energy << ") checksum=" << r.checksum
                  << " (expected " << fp.checksum << ")\n";
        CHECK(std::abs(r.energy - fp.energy) <= 1.0e-3 * fp.energy);
        CHECK(std::abs(r.peak - fp.peak) <= 1.0e-3 * fp.peak);
        CHECK(std::abs(r.checksum - fp.checksum) <= 1.0e-3 * (1.0 + std::abs(fp.checksum)));
    }
}

// 192 kHz: RT60 accuracy, finite/bounded output for every
// algorithm, long-decay stability, and non-finite recovery.
void check192k()
{
    constexpr double kSr192 = 192000.0;

    checkRt60(sdverb::FdnReverb::Algorithm::Dense, 0.8f, 0.0f, 0.0f, 2.0f, kSr192);
    checkRt60(sdverb::FdnReverb::Algorithm::Dense, 2.0f, 0.0f, 0.0f, 2.0f, kSr192);
    checkRt60(sdverb::FdnReverb::Algorithm::Metal, 0.8f, 0.0f, 0.0f, 2.0f, kSr192);
    checkRt60(sdverb::FdnReverb::Algorithm::Spring, 2.0f, 0.0f, 0.0f, 2.0f, kSr192);

    for (auto algo : { sdverb::FdnReverb::Algorithm::Dense, sdverb::FdnReverb::Algorithm::Metal,
                       sdverb::FdnReverb::Algorithm::Plate, sdverb::FdnReverb::Algorithm::Mod,
                       sdverb::FdnReverb::Algorithm::Shimmer, sdverb::FdnReverb::Algorithm::Spring,
                       sdverb::FdnReverb::Algorithm::Chamber, sdverb::FdnReverb::Algorithm::Room })
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSr192);
        verb.setAlgorithm(algo);
        for (float size : { 10.0f, 100.0f })
        {
            const float peak = runImpulsePeak(verb, 2.0f, size, 100.0f, 100.0f, 2.0f, kSr192, 2.0);
            std::cout << "  192k " << algoName(algo) << " size=" << size << " peak=" << peak << "\n";
            CHECK(peak < 5.0f);
            CHECK(peak > 0.0f);
        }
    }

    // Long-decay stability at 192 kHz: a 10 s decay must still
    // decay (no runaway, no stuck tail)
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSr192);
        verb.setAlgorithm(sdverb::FdnReverb::Algorithm::Dense);
        verb.updateFilters(20.0f, 20000.0f);
        const int burstSamples = static_cast<int>(0.25 * kSr192);
        const int totalSamples = static_cast<int>(3.25 * kSr192);
        double earlyEnergy = 0.0, lateEnergy = 0.0;
        float peak = 0.0f;
        for (int n = 0; n < totalSamples; ++n)
        {
            const float in = (n < burstSamples)
                ? 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * n / kSr192))
                : 0.0f;
            float outL = 0.0f, outR = 0.0f;
            verb.processSample(in, in, 0.0f, 100.0f, 10.0f, 0.0f, false, outL, outR);
            CHECK(std::isfinite(outL) && std::isfinite(outR));
            peak = std::max(peak, std::max(std::abs(outL), std::abs(outR)));
            const double e = static_cast<double>(outL) * outL + static_cast<double>(outR) * outR;
            if (n >= burstSamples && n < burstSamples + static_cast<int>(0.5 * kSr192))
                earlyEnergy += e;
            if (n >= totalSamples - static_cast<int>(0.5 * kSr192))
                lateEnergy += e;
        }
        std::cout << "  192k decay=10s: peak=" << peak << " early=" << earlyEnergy << " late=" << lateEnergy << "\n";
        CHECK(peak < 5.0f);
        CHECK(earlyEnergy > 0.0);
        CHECK(lateEnergy < 0.5 * earlyEnergy);
    }

    // Non-finite recovery at 192 kHz
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSr192);
        verb.setAlgorithm(sdverb::FdnReverb::Algorithm::Dense);
        verb.updateFilters(120.0f, 12000.0f);
        double energy = 0.0;
        const int totalSamples = static_cast<int>(1.0 * kSr192);
        for (int n = 0; n < totalSamples; ++n)
        {
            float in = 0.0f;
            if (n == 0)
                in = 3.0e38f;
            else if (n >= static_cast<int>(0.1 * kSr192))
                in = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * n / kSr192));
            float outL = 0.0f, outR = 0.0f;
            verb.processSample(in, in, 10.0f, 35.0f, 0.8f, 40.0f, false, outL, outR);
            CHECK(std::isfinite(outL) && std::isfinite(outR));
            if (n >= totalSamples / 2)
                energy += static_cast<double>(outL) * outL + static_cast<double>(outR) * outR;
        }
        std::cout << "  192k recovery: energy=" << energy << "\n";
        CHECK(energy > 1.0);
    }
}
} // namespace

int main()
{
    std::cout << "Running FdnReverbTest...\n";

    checkRt60(sdverb::FdnReverb::Algorithm::Dense, 0.8f);
    checkRt60(sdverb::FdnReverb::Algorithm::Dense, 2.0f);
    checkRt60(sdverb::FdnReverb::Algorithm::Metal, 0.8f);
    checkRt60(sdverb::FdnReverb::Algorithm::Metal, 2.0f);
    checkRt60(sdverb::FdnReverb::Algorithm::Plate, 0.8f);
    checkRt60(sdverb::FdnReverb::Algorithm::Plate, 2.0f);
    checkRt60(sdverb::FdnReverb::Algorithm::Mod, 0.8f, 50.0f);
    checkRt60(sdverb::FdnReverb::Algorithm::Mod, 2.0f, 50.0f);
    checkRt60(sdverb::FdnReverb::Algorithm::Shimmer, 0.8f, 0.0f, 30.0f);
    checkRt60(sdverb::FdnReverb::Algorithm::Shimmer, 2.0f, 0.0f, 30.0f);
    checkRt60(sdverb::FdnReverb::Algorithm::Spring, 0.8f);
    checkRt60(sdverb::FdnReverb::Algorithm::Spring, 2.0f);

    checkFiniteAndBounded();
    checkModeSwitching();
    checkModAndShimmerAudible();
    checkShimmerIntervals();
    checkNonFiniteRecovery();
    checkPowReduction();
    check192k();

    std::cout << "All FdnReverbTest checks PASSED.\n";
    return 0;
}
