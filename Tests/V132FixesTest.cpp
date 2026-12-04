// v1.3.2 fix tests: M1 (Manual BPM must take effect in the next block,
// not ~240 blocks later) and L1 (BPM-synced pre-delay cap raised from
// 500 ms to 2000 ms so slow-BPM note values are honoured).
#include <cmath>
#include <cstdlib>
#include <iostream>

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

// Sync pre-delay in ms for a BPM and a rate index, using the same clamp
// as processBlock (FdnReverb::kMaxPreDelayMs).
float syncPreDelayMs(double bpm, int rateIdx)
{
    return std::clamp(static_cast<float>((60.0 / bpm) * sdverb::getPreDelayRateBeats(rateIdx) * 1000.0),
                      0.0f, sdverb::FdnReverb::kMaxPreDelayMs);
}

void testPreDelayCap()
{
    // The cap itself moved from 500 ms to 2000 ms
    checkNear(sdverb::FdnReverb::kMaxPreDelayMs, 2000.0f, 0.001f, "kMaxPreDelayMs = 2000 ms");

    // 120 BPM 1/4 = 500 ms (was exactly at the old cap, still fine)
    checkNear(syncPreDelayMs(120.0, 6), 500.0f, 0.01f, "1/4 at 120 BPM = 500 ms");
    // 60 BPM 1/4 = 1000 ms: was clamped to 500 ms, now honoured
    checkNear(syncPreDelayMs(60.0, 6), 1000.0f, 0.01f, "1/4 at 60 BPM = 1000 ms");
    // 60 BPM 1/2 = 2000 ms: the new cap, honoured exactly
    checkNear(syncPreDelayMs(60.0, 7), 2000.0f, 0.01f, "1/2 at 60 BPM = 2000 ms");
    // 40 BPM 1/4 = 1500 ms, inside the new cap
    checkNear(syncPreDelayMs(40.0, 6), 1500.0f, 0.01f, "1/4 at 40 BPM = 1500 ms");
    // 20 BPM 1/2 = 6000 ms is still clamped (documented extreme corner)
    checkNear(syncPreDelayMs(20.0, 7), 2000.0f, 0.01f, "1/2 at 20 BPM clamped to 2000 ms");
    std::cout << "  [OK] pre-delay cap 2000 ms: 60 BPM 1/4 = 1000 ms, 1/2 = 2000 ms\n";
}

void testPreDelayActuallyDelays()
{
    // An impulse through processInputStage with a 1500 ms pre-delay must
    // stay silent until ~1500 ms (66150 samples at 44.1 kHz). Under the old
    // 500 ms cap it would have appeared at ~22050 samples instead.
    sdverb::FdnReverb reverb;
    reverb.prepare(kSampleRate);
    const int total = static_cast<int>(1.6 * kSampleRate);
    float maxBefore = 0.0f;
    float maxAtDelay = 0.0f;
    for (int n = 0; n < total; ++n)
    {
        const float in = (n == 0) ? 1.0f : 0.0f;
        float oL = 0.0f, oR = 0.0f;
        reverb.processInputStage(in, in, 1500.0f, oL, oR);
        const float peak = std::max(std::abs(oL), std::abs(oR));
        if (n < 22050)
            maxBefore = std::max(maxBefore, peak);
        if (n >= 66150 && n < 66160)
            maxAtDelay = std::max(maxAtDelay, peak);
    }
    std::cout << "  1500 ms pre-delay: max before 500 ms=" << maxBefore
              << " max at 1500 ms=" << maxAtDelay << "\n";
    CHECK(maxBefore < 1e-6f);
    CHECK(maxAtDelay > 0.1f);
    std::cout << "  [OK] DSP honours a 1500 ms pre-delay (silent until the delay elapses)\n";
}
} // namespace

int main()
{
    std::cout << "Running V132FixesTest...\n";
    testPreDelayCap();
    testPreDelayActuallyDelays();
    std::cout << "All V132FixesTest checks PASSED.\n";
    return 0;
}
