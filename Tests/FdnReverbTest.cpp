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

// RT60 from the Schroeder energy-decay curve: backward-integrate the squared
// impulse response, find the -5 dB and -35 dB crossings, extrapolate to -60 dB.
double measureRt60(sdverb::FdnReverb& verb, float decaySec)
{
    verb.reset();
    verb.updateFilters(20.0f, 20000.0f);

    const int totalSamples = static_cast<int>(4.0 * kSampleRate);
    std::vector<float> mono(static_cast<size_t>(totalSamples), 0.0f);

    for (int n = 0; n < totalSamples; ++n)
    {
        const float in = (n == 0) ? 1.0f : 0.0f;
        float outL = 0.0f, outR = 0.0f;
        verb.processSample(in, in, 0.0f, 100.0f, decaySec, 0.0f, false, outL, outR);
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

void checkRt60(sdverb::FdnReverb::Algorithm algo, float decaySec)
{
    sdverb::FdnReverb verb;
    verb.prepare(kSampleRate);
    verb.setAlgorithm(algo);

    const double measured = measureRt60(verb, decaySec);
    // Measured RT60 runs ~9-13% short of the nominal decay (input filters
    // and the in-loop damping take a little energy each round trip); ±25%
    // leaves room for that while still catching a wrong gain formula
    const double lo = static_cast<double>(decaySec) * 0.75;
    const double hi = static_cast<double>(decaySec) * 1.25;
    std::cout << "  " << (algo == sdverb::FdnReverb::Algorithm::Dense ? "DENSE" : "METAL")
              << " decay=" << decaySec << "s measured RT60=" << measured << "s\n";
    CHECK(measured >= lo && measured <= hi);
}
} // namespace

int main()
{
    std::cout << "Running FdnReverbTest...\n";

    checkRt60(sdverb::FdnReverb::Algorithm::Dense, 0.8f);
    checkRt60(sdverb::FdnReverb::Algorithm::Dense, 2.0f);
    checkRt60(sdverb::FdnReverb::Algorithm::Metal, 0.8f);
    checkRt60(sdverb::FdnReverb::Algorithm::Metal, 2.0f);

    std::cout << "All FdnReverbTest checks PASSED.\n";
    return 0;
}
