#include <cmath>
#include <cstdlib>
#include <iostream>

#include "dsp/GateDucker.h"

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
constexpr int kMsSamples = 44; // samples per ms, rounded (44.1)

sdverb::GateDucker::ProcessResult run(sdverb::GateDucker& gd, int numSamples,
                                      float level, bool gateEnabled, float threshDb,
                                      int holdSamples, float releaseMs, float duckPct,
                                      float duckThreshDb = -36.0f, float duckRatio = 1.0f,
                                      float duckReleaseMs = 80.0f, bool duckTwoStage = false)
{
    sdverb::GateDucker::ProcessResult r {};
    for (int i = 0; i < numSamples; ++i)
        r = gd.processSample(level, level, gateEnabled, threshDb, holdSamples, releaseMs, duckPct,
                             duckThreshDb, duckRatio, duckReleaseMs, duckTwoStage);
    return r;
}

void testGateOpenHoldShut()
{
    sdverb::GateDucker gd;
    gd.prepare(kSampleRate);

    constexpr float threshDb = -24.0f;
    constexpr int holdSamples = 80 * kMsSamples; // 80 ms
    constexpr float releaseMs = 30.0f;

    // Loud input opens the gate
    auto r = run(gd, 200 * kMsSamples, 0.5f, true, threshDb, holdSamples, releaseMs, 0.0f);
    CHECK(r.state == sdverb::GateDucker::GateState::Open);
    CHECK(r.gateGain > 0.99f);

    // Silence: the envelope (50 ms release) stays above the close
    // threshold for ~120 ms, then the gate enters Hold (80 ms)
    r = run(gd, 150 * kMsSamples, 0.0f, true, threshDb, holdSamples, releaseMs, 0.0f);
    CHECK(r.state == sdverb::GateDucker::GateState::Hold);
    CHECK(r.gateGain > 0.99f);

    // Silence past the hold time: gate shuts and the gain decays away
    r = run(gd, 150 * kMsSamples, 0.0f, true, threshDb, holdSamples, releaseMs, 0.0f);
    CHECK(r.state == sdverb::GateDucker::GateState::Shut);
    CHECK(r.gateGain < 0.1f);

    std::cout << "  [OK] gate open / hold / shut\n";
}

void testGateReopensDuringHold()
{
    sdverb::GateDucker gd;
    gd.prepare(kSampleRate);

    constexpr float threshDb = -24.0f;
    constexpr int holdSamples = 80 * kMsSamples;
    constexpr float releaseMs = 30.0f;

    run(gd, 200 * kMsSamples, 0.5f, true, threshDb, holdSamples, releaseMs, 0.0f);
    // 150 ms of silence: the envelope fell below the close threshold and
    // the gate is inside the hold window
    auto r = run(gd, 150 * kMsSamples, 0.0f, true, threshDb, holdSamples, releaseMs, 0.0f);
    CHECK(r.state == sdverb::GateDucker::GateState::Hold);

    // Loud input again during the hold: gate re-opens instead of waiting
    r = run(gd, 50 * kMsSamples, 0.5f, true, threshDb, holdSamples, releaseMs, 0.0f);
    CHECK(r.state == sdverb::GateDucker::GateState::Open);
    CHECK(r.gateGain > 0.9f);

    std::cout << "  [OK] gate re-opens during hold\n";
}

void testGateOffSmoothReturn()
{
    sdverb::GateDucker gd;
    gd.prepare(kSampleRate);

    constexpr float threshDb = -24.0f;
    constexpr int holdSamples = 80 * kMsSamples;
    constexpr float releaseMs = 30.0f;

    // Drive the gate shut: loud, then 1 s of silence (gain decays to ~0)
    run(gd, 200 * kMsSamples, 0.5f, true, threshDb, holdSamples, releaseMs, 0.0f);
    auto r = run(gd, 1000 * kMsSamples, 0.0f, true, threshDb, holdSamples, releaseMs, 0.0f);
    CHECK(r.state == sdverb::GateDucker::GateState::Shut);
    CHECK(r.gateGain < 0.05f);

    // Switch the gate off: the gain must rise smoothly (1.5 ms), not jump
    // to 1.0 in a single sample (that click was the reported defect)
    r = run(gd, 1, 0.0f, false, threshDb, holdSamples, releaseMs, 0.0f);
    CHECK(r.state == sdverb::GateDucker::GateState::Bypass);
    CHECK(r.gateGain < 0.1f);

    r = run(gd, 20 * kMsSamples, 0.0f, false, threshDb, holdSamples, releaseMs, 0.0f);
    CHECK(r.gateGain > 0.99f);

    std::cout << "  [OK] gate off returns smoothly to 1.0\n";
}

void testDucking()
{
    sdverb::GateDucker gd;
    gd.prepare(kSampleRate);

    // Ducking amount 0: loud input leaves the wet gain at 1.0
    auto r = run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 0.0f);
    CHECK(r.duckGain > 0.99f);

    // Ducking amount 100, ratio 4 (v1.6.2, F6: the ratio is a true
    // dB ratio now): env -6 dB, threshold -36 dB, excess 30 dB,
    // reduction 30 * (1 - 1/4) = 22.5 dB, gain ~0.075
    r = run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 80.0f);
    CHECK(r.duckGain < 0.3f);

    // Silence afterwards: the ducking releases back to 1.0
    r = run(gd, 1000 * kMsSamples, 0.0f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 80.0f);
    CHECK(r.duckGain > 0.9f);

    std::cout << "  [OK] ducking attenuates on loud input and releases on silence\n";
}

void testDuckParamsV140()
{
    // Threshold: env -6 dB (level 0.5), amount 100%, ratio 4
    // (v1.6.2, F6: the ratio is a true dB ratio now, so the
    // ratio-1 cases below expect no reduction at all).
    // thresh -36: excess 30 dB, reduction 22.5 dB -> gain ~0.075
    {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        auto r = run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 80.0f);
        CHECK(r.duckGain < 0.3f);
        std::cout << "  duck thresh -36 gain=" << r.duckGain << "\n";
    }
    // thresh -12, ratio 4: excess 6 dB, reduction 4.5 dB -> gain ~0.596
    {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        auto r = run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -12.0f, 4.0f, 80.0f);
        CHECK(r.duckGain > 0.5f && r.duckGain < 0.7f);
        std::cout << "  duck thresh -12 gain=" << r.duckGain << "\n";
    }
    // thresh -6: env (-6 dB) is at the threshold -> over 0 -> gain 1.0
    {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        auto r = run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -6.0f, 4.0f, 80.0f);
        CHECK(r.duckGain > 0.99f);
        std::cout << "  duck thresh -6 gain=" << r.duckGain << "\n";
    }
    // Ratio: same envelope, ratio 10 ducks harder than ratio 4
    // (excess 30 dB, reduction 27 dB -> gain ~0.045)
    {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        auto r = run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 10.0f, 80.0f);
        CHECK(r.duckGain < 0.1f);
        std::cout << "  duck ratio 10 gain=" << r.duckGain << "\n";
    }
    // Release: after 200 ms of silence the fast release (10 ms) must
    // have recovered far more than the slow release (500 ms).
    // Ratio 4 here so the duck actually engages (ratio 1 is no
    // reduction in the v1.6.2 law).
    float fastGain = 0.0f, slowGain = 0.0f;
    {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 10.0f);
        auto r = run(gd, 200 * kMsSamples, 0.0f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 10.0f);
        fastGain = r.duckGain;
    }
    {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 500.0f);
        auto r = run(gd, 200 * kMsSamples, 0.0f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 500.0f);
        slowGain = r.duckGain;
    }
    std::cout << "  duck release fast(10ms)=" << fastGain << " slow(500ms)=" << slowGain << "\n";
    CHECK(fastGain > slowGain + 0.2f);

    std::cout << "  [OK] v1.4.0 ducking threshold / ratio / release parameters\n";
}

// F6: the ratio is a true compressor dB ratio.
// Ratio 1.0 is no reduction: the duck gain stays at 1.0 on loud
// input, bit-identical to Ducking 0% (same input, same history).
// Ratio 4 and ratio 2 give the dB-ratio gains.
void testDuckRatioTrueLaw()
{
    // Ratio 1 vs Ducking 0: sample-by-sample bit identity on a
    // loud input above the threshold.
    {
        sdverb::GateDucker gdRatio1, gdOff;
        gdRatio1.prepare(kSampleRate);
        gdOff.prepare(kSampleRate);
        for (int i = 0; i < 300 * kMsSamples; ++i)
        {
            auto r1 = gdRatio1.processSample(0.5f, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 1.0f, 80.0f);
            auto r0 = gdOff.processSample(0.5f, 0.5f, false, -24.0f, 0, 30.0f, 0.0f, -36.0f, 1.0f, 80.0f);
            CHECK(r1.duckGain == r0.duckGain);
            CHECK(r1.duckGain == 1.0f);
        }
        std::cout << "  duck ratio 1 == duck off (bit-identical, gain 1.0)\n";
    }
    // Ratio 4: excess 30 dB, reduction 22.5 dB -> gain 0.0751
    {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        auto r = run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 80.0f);
        const float expected = std::pow(10.0f, -22.5f / 20.0f);
        std::cout << "  duck ratio 4 gain=" << r.duckGain << " expected=" << expected << "\n";
        CHECK(std::abs(r.duckGain - expected) < 0.003f);
    }
    // Ratio 2: excess 30 dB, reduction 15 dB -> gain 0.1778
    {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        auto r = run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 2.0f, 80.0f);
        const float expected = std::pow(10.0f, -15.0f / 20.0f);
        std::cout << "  duck ratio 2 gain=" << r.duckGain << " expected=" << expected << "\n";
        CHECK(std::abs(r.duckGain - expected) < 0.003f);
    }

    std::cout << "  [OK] F6 duck ratio is a true dB ratio (1 = no reduction)\n";
}

// F6: 2-Stage is a second release stage, not a widening. Both
// modes close equally fast (2 ms attack), but 2-Stage returns
// much more slowly (the second stage follows the first with a
// 4x slower release).
void testDuckTwoStageRelease()
{
    // Close: 10 ms of loud input from silence. Both modes must
    // already be most of the way down (fast close).
    float singleClose = 0.0f, twoClose = 0.0f;
    {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        auto r = run(gd, 10 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 80.0f, false);
        singleClose = r.duckGain;
    }
    {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        auto r = run(gd, 10 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 80.0f, true);
        twoClose = r.duckGain;
    }
    std::cout << "  duck 2-stage close: single=" << singleClose << " two-stage=" << twoClose << "\n";
    CHECK(singleClose < 0.15f);
    CHECK(twoClose < 0.15f);
    CHECK(std::abs(twoClose - singleClose) < 0.05f);

    // Return: 300 ms loud, then 200 ms of silence. The single
    // stage is most of the way back; the second stage is still
    // holding the duck down.
    float singleReturn = 0.0f, twoReturn = 0.0f;
    {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 80.0f, false);
        auto r = run(gd, 200 * kMsSamples, 0.0f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 80.0f, false);
        singleReturn = r.duckGain;
    }
    {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 80.0f, true);
        auto r = run(gd, 200 * kMsSamples, 0.0f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 80.0f, true);
        twoReturn = r.duckGain;
    }
    std::cout << "  duck 2-stage return: single=" << singleReturn << " two-stage=" << twoReturn << "\n";
    CHECK(twoReturn < singleReturn - 0.15f);
    CHECK(twoReturn < 0.7f);

    // Switching back to Single lets the second stage drift to 1.0,
    // so re-enabling 2-Stage later never resumes from a stale value.
    {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 80.0f, true);
        auto r = run(gd, 2000 * kMsSamples, 0.0f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 80.0f, false);
        CHECK(r.duckGain > 0.99f);
        r = run(gd, 10 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f, 80.0f, true);
        CHECK(r.duckGain < 0.15f);
    }

    std::cout << "  [OK] F6 2-Stage ducking: fast close, slow return\n";
}
} // namespace

int main()
{
    std::cout << "Running GateDuckerTest...\n";

    testGateOpenHoldShut();
    testGateReopensDuringHold();
    testGateOffSmoothReturn();
    testDucking();
    testDuckParamsV140();
    testDuckRatioTrueLaw();
    testDuckTwoStageRelease();

    std::cout << "All GateDuckerTest checks PASSED.\n";
    return 0;
}
