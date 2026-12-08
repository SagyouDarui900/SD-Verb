// v1.3.0 feature tests: BPM-synced pre-delay rates, Decay Sync formula,
// WetEq (wet-only HPF/LPF/500 Hz mid), Early Reflections, L/R wet delay,
// and the Freeze mechanism (long-decay tail sustain).
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

#include "dsp/FdnReverb.h"
#include "dsp/RateTables.h"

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

void checkNear(float actual, float expected, float tol, const char* what)
{
    if (std::abs(actual - expected) > tol)
    {
        std::cerr << "FAILED: " << what << " actual=" << actual
                  << " expected=" << expected << " tol=" << tol << std::endl;
        std::exit(1);
    }
}

// RMS of a sine at `freq` through `eq` over the last `measureSec` seconds
// (after `settleSec` of settling), relative to the input RMS.
float sineRmsRatio(sdverb::WetEq& eq, float freq, float seconds, float settleSec)
{
    const int total = static_cast<int>(seconds * kSampleRate);
    const int settle = static_cast<int>(settleSec * kSampleRate);
    double sumIn = 0.0, sumOut = 0.0;
    int count = 0;
    for (int n = 0; n < total; ++n)
    {
        const float x = std::sin(2.0f * 3.14159265358979323846f * freq * static_cast<float>(n)
                                 / static_cast<float>(kSampleRate));
        float yL = 0.0f, yR = 0.0f;
        eq.processSample(x, x, yL, yR);
        if (n >= settle)
        {
            sumIn += static_cast<double>(x) * x;
            sumOut += static_cast<double>(yL) * yL;
            ++count;
        }
    }
    return static_cast<float>(std::sqrt(sumOut / std::max(1.0, sumIn)));
}

void testPreDelayRates()
{
    // Existing indices 0-5 are unchanged
    checkNear(sdverb::getPreDelayRateBeats(0), 0.0625f, 1e-6f, "1/64");
    checkNear(sdverb::getPreDelayRateBeats(3), 0.25f, 1e-6f, "1/16");
    checkNear(sdverb::getPreDelayRateBeats(5), 0.5f, 1e-6f, "1/8");
    // v1.3.0 appended rates: 1/4, 1/2, 1/8D, 1/4D
    checkNear(sdverb::getPreDelayRateBeats(6), 1.0f, 1e-6f, "1/4");
    checkNear(sdverb::getPreDelayRateBeats(7), 2.0f, 1e-6f, "1/2");
    checkNear(sdverb::getPreDelayRateBeats(8), 0.75f, 1e-6f, "1/8D");
    checkNear(sdverb::getPreDelayRateBeats(9), 1.5f, 1e-6f, "1/4D");
    // Out of range clamps to the ends
    checkNear(sdverb::getPreDelayRateBeats(-1), 0.0625f, 1e-6f, "clamp low");
    checkNear(sdverb::getPreDelayRateBeats(99), 1.5f, 1e-6f, "clamp high");
    // 1/4 note at 120 BPM = 500 ms (the pre-delay clamp limit)
    const float ms = static_cast<float>(60.0 / 120.0 * sdverb::getPreDelayRateBeats(6) * 1000.0);
    checkNear(ms, 500.0f, 0.01f, "1/4 at 120 BPM = 500 ms");
    std::cout << "  [OK] pre-delay rates 1/4, 1/2, 1/8D, 1/4D appended\n";
}

void testDecaySync()
{
    // 60 / BPM * 10 s: 140 BPM -> 4.28571 s, 120 BPM -> 5.0 s, 240 BPM -> 2.5 s
    checkNear(sdverb::decaySyncSeconds(140.0), 4.28571f, 0.001f, "decay sync 140 BPM");
    checkNear(sdverb::decaySyncSeconds(120.0), 5.0f, 0.001f, "decay sync 120 BPM");
    checkNear(sdverb::decaySyncSeconds(240.0), 2.5f, 0.001f, "decay sync 240 BPM");
    // v1.5.0: the cap is 10.0 s (was 5.0 s), so 60 BPM reaches the
    // full 10 s instead of being halved
    checkNear(sdverb::decaySyncSeconds(60.0), 10.0f, 0.001f, "decay sync 60 BPM capped");
    checkNear(sdverb::decaySyncSeconds(0.0), 5.0f, 0.001f, "decay sync invalid BPM");
    std::cout << "  [OK] decay sync 60/BPM*10 s with 5 s cap\n";
}

void testWetEq()
{
    sdverb::WetEq eq;
    eq.prepare(kSampleRate);

    // Default (20 Hz HPF / 20 kHz LPF / 0 dB mid) passes everything
    eq.update(20.0f, 20000.0f, 0.0f);
    CHECK(sineRmsRatio(eq, 100.0f, 1.0f, 0.5f) > 0.9f);
    CHECK(sineRmsRatio(eq, 5000.0f, 1.0f, 0.5f) > 0.9f);

    // HPF at 1000 Hz removes 100 Hz, keeps 5 kHz
    eq.update(1000.0f, 20000.0f, 0.0f);
    CHECK(sineRmsRatio(eq, 100.0f, 1.0f, 0.5f) < 0.1f);
    CHECK(sineRmsRatio(eq, 5000.0f, 1.0f, 0.5f) > 0.9f);

    // LPF at 1000 Hz removes 5 kHz, keeps 100 Hz
    eq.update(20.0f, 1000.0f, 0.0f);
    CHECK(sineRmsRatio(eq, 5000.0f, 1.0f, 0.5f) < 0.1f);
    CHECK(sineRmsRatio(eq, 100.0f, 1.0f, 0.5f) > 0.9f);

    // 500 Hz mid cut -24 dB removes 500 Hz, keeps 5 kHz
    eq.update(20.0f, 20000.0f, -24.0f);
    CHECK(sineRmsRatio(eq, 500.0f, 1.0f, 0.5f) < 0.1f);
    CHECK(sineRmsRatio(eq, 5000.0f, 1.0f, 0.5f) > 0.9f);

    std::cout << "  [OK] wet EQ: HPF / LPF / 500 Hz mid cut (-24 dB)\n";
}

void testEarlyReflections()
{
    sdverb::EarlyReflections er;
    er.prepare(kSampleRate);

    // Amount 0% is a true bypass
    {
        float outL = 1.0f, outR = 1.0f;
        er.process(1.0f, 1.0f, 0.0f, outL, outR);
        CHECK(outL == 0.0f && outR == 0.0f);
    }

    // Impulse: nothing before the first tap (5 ms = 220 samples), then taps
    er.reset();
    std::vector<float> out;
    for (int n = 0; n < static_cast<int>(0.05 * kSampleRate); ++n)
    {
        float oL = 0.0f, oR = 0.0f;
        er.process(n == 0 ? 1.0f : 0.0f, n == 0 ? 1.0f : 0.0f, 100.0f, oL, oR);
        out.push_back(oL);
    }
    CHECK(std::abs(out[10]) < 1e-6f);
    // Tap peaks land on the integer sample below the fractional delay
    // (linear interpolation smears the fractional part across neighbours)
    CHECK(std::abs(out[220]) > 0.05f);   // 5 ms tap (220.5 samples)
    CHECK(std::abs(out[485]) > 0.01f);   // 11 ms tap (485.1 samples)
    CHECK(std::abs(out[837]) > 0.05f);   // 19 ms tap (837.9 samples)
    CHECK(std::abs(out[1278]) > 0.03f);  // 29 ms tap (1278.9 samples)
    std::cout << "  [OK] early reflections: 5/11/19/29 ms taps, 0% bypass\n";
}

void testWetDelayLR()
{
    sdverb::WetDelayLR d;
    d.prepare(kSampleRate);

    // Delay 0 ms is a bypass (both channels pass through)
    {
        float oL = 0.0f, oR = 0.0f;
        d.process(0.7f, 0.9f, 0.0f, oL, oR);
        checkNear(oL, 0.7f, 1e-6f, "LR delay 0 L");
        checkNear(oR, 0.9f, 1e-6f, "LR delay 0 R");
    }

    // 10 ms delay on R only: R impulse appears at sample 441, L is immediate
    d.reset();
    float rAt0 = 0.0f, rAt441 = 0.0f, lAt0 = 0.0f;
    for (int n = 0; n < 1000; ++n)
    {
        float oL = 0.0f, oR = 0.0f;
        d.process(n == 0 ? 1.0f : 0.0f, n == 0 ? 1.0f : 0.0f, 10.0f, oL, oR);
        if (n == 0) { lAt0 = oL; rAt0 = oR; }
        if (n == 441) rAt441 = oR;
    }
    checkNear(lAt0, 1.0f, 1e-6f, "LR delay L immediate");
    CHECK(std::abs(rAt0) < 1e-6f);
    CHECK(std::abs(rAt441) > 0.9f);
    std::cout << "  [OK] L/R delay: R delayed 10 ms, L immediate, 0 ms bypass\n";
}

void testFreezeMechanism()
{
    // Freeze in the processor feeds the core silence at a 30 s decay.
    // The same FDN core with a 30 s decay must sustain far more tail energy
    // than with a 0.8 s decay after 2 s of silence following an impulse.
    auto tailRms = [](float decaySec)
    {
        sdverb::FdnReverb reverb;
        reverb.prepare(kSampleRate);
        reverb.setAlgorithm(sdverb::FdnReverb::Algorithm::Dense);
        const int total = static_cast<int>(2.0 * kSampleRate);
        double sum = 0.0;
        int count = 0;
        for (int n = 0; n < total; ++n)
        {
            const float in = (n == 0) ? 1.0f : 0.0f;
            float oL = 0.0f, oR = 0.0f;
            reverb.processSample(in, in, 0.0f, 50.0f, decaySec, 0.0f, false, oL, oR);
            if (n >= static_cast<int>(1.75 * kSampleRate))
            {
                sum += static_cast<double>(oL) * oL + static_cast<double>(oR) * oR;
                ++count;
            }
        }
        return std::sqrt(sum / std::max(1, count));
    };

    const float frozen = tailRms(30.0f);
    const float normal = tailRms(0.8f);
    std::cout << "  freeze tail RMS: 30 s decay=" << frozen << " 0.8 s decay=" << normal << "\n";
    CHECK(frozen > 10.0f * normal);
    CHECK(frozen > 1e-4f);
    std::cout << "  [OK] freeze mechanism: 30 s decay sustains the tail\n";
}
} // namespace

int main()
{
    std::cout << "Running V130FeaturesTest...\n";
    testPreDelayRates();
    testDecaySync();
    testWetEq();
    testEarlyReflections();
    testWetDelayLR();
    testFreezeMechanism();
    std::cout << "All V130FeaturesTest checks PASSED.\n";
    return 0;
}
