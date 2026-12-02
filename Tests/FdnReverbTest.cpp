#include <cmath>
#include <cstdlib>
#include <iostream>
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
        default:                                     return "?";
    }
}

// RT60 from the Schroeder energy-decay curve: backward-integrate the squared
// impulse response, find the -5 dB and -35 dB crossings, extrapolate to -60 dB.
double measureRt60(sdverb::FdnReverb& verb, float decaySec,
                   float modDepthPercent = 0.0f, float shimAmountPercent = 0.0f, float shimRatio = 2.0f)
{
    verb.reset();
    verb.updateFilters(20.0f, 20000.0f);

    const int totalSamples = static_cast<int>(4.0 * kSampleRate);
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
                return static_cast<double>(n) / kSampleRate;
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
               float modDepthPercent = 0.0f, float shimAmountPercent = 0.0f, float shimRatio = 2.0f)
{
    sdverb::FdnReverb verb;
    verb.prepare(kSampleRate);
    verb.setAlgorithm(algo);

    const double measured = measureRt60(verb, decaySec, modDepthPercent, shimAmountPercent, shimRatio);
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
                     float modDepthPercent = 0.0f, float shimAmountPercent = 0.0f, float shimRatio = 2.0f)
{
    verb.reset();
    verb.updateFilters(20.0f, 20000.0f);
    const int totalSamples = static_cast<int>(4.0 * kSampleRate);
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

    std::cout << "All FdnReverbTest checks PASSED.\n";
    return 0;
}
