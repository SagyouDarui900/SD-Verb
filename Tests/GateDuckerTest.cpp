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
                                      int holdSamples, float releaseMs, float duckPct)
{
    sdverb::GateDucker::ProcessResult r {};
    for (int i = 0; i < numSamples; ++i)
        r = gd.processSample(level, level, gateEnabled, threshDb, holdSamples, releaseMs, duckPct);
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

    // Ducking amount 100: loud input (env -6 dB, threshold -36 dB) pulls
    // the wet gain toward 1 - 30/36 = 0.167
    r = run(gd, 300 * kMsSamples, 0.5f, false, -24.0f, 0, 30.0f, 100.0f);
    CHECK(r.duckGain < 0.3f);

    // Silence afterwards: the ducking releases back to 1.0
    r = run(gd, 1000 * kMsSamples, 0.0f, false, -24.0f, 0, 30.0f, 100.0f);
    CHECK(r.duckGain > 0.9f);

    std::cout << "  [OK] ducking attenuates on loud input and releases on silence\n";
}
} // namespace

int main()
{
    std::cout << "Running GateDuckerTest...\n";

    testGateOpenHoldShut();
    testGateReopensDuringHold();
    testGateOffSmoothReturn();
    testDucking();

    std::cout << "All GateDuckerTest checks PASSED.\n";
    return 0;
}
