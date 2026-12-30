// v1.3.1 performance tests: the optimizations must not change the sound
// (impulse-response fingerprints vs the v1.3.0 baseline), bypasses must
// actually bypass, the tail-silence fast path must engage, and the
// measured timings must show the bypass / fast-path configurations
// running faster than the full-cost ones.
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <random>
#include <vector>

#include "dsp/FdnReverb.h"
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
constexpr double kSampleRate = 48000.0;

void checkNear(float actual, float expected, float tol, const char* what)
{
    if (std::abs(actual - expected) > tol)
    {
        std::cerr << "FAILED: " << what << " actual=" << actual
                  << " expected=" << expected << " tol=" << tol << std::endl;
        std::exit(1);
    }
}

// RMS + peak of a 2 s impulse response (size / decay as given)
void impulseFingerprint(sdverb::FdnReverb::Algorithm algo, float sizePct, float decay,
                        float modDepth, float shimAmt, float& rmsOut, float& peakOut)
{
    sdverb::FdnReverb verb;
    verb.prepare(kSampleRate);
    verb.setAlgorithm(algo);
    double sum = 0.0;
    double peak = 0.0;
    int count = 0;
    const int total = static_cast<int>(2.0 * kSampleRate);
    for (int n = 0; n < total; ++n)
    {
        const float in = (n == 0) ? 1.0f : 0.0f;
        float oL = 0.0f, oR = 0.0f;
        verb.processSample(in, in, 0.0f, sizePct, decay, 40.0f, false, oL, oR,
                           modDepth, shimAmt, 2.0f);
        sum += static_cast<double>(oL) * oL + static_cast<double>(oR) * oR;
        peak = std::fmax(peak, std::fmax(std::abs(oL), std::abs(oR)));
        ++count;
    }
    rmsOut = static_cast<float>(std::sqrt(sum / (2.0 * count)));
    peakOut = static_cast<float>(peak);
}

void checkFingerprint(const char* name, sdverb::FdnReverb::Algorithm algo,
                      float sizePct, float decay, float modDepth, float shimAmt,
                      float refRms, float refPeak)
{
    float rms = 0.0f, peak = 0.0f;
    impulseFingerprint(algo, sizePct, decay, modDepth, shimAmt, rms, peak);
    // 1% tolerance: the measured v1.3.1 differences are <= 6 ppm (feedback
    // skip) and ~1.4 ppm (sine table), so 1% leaves ample room for
    // platform float differences while catching any real sound change.
    const float rmsTol = refRms * 0.01f;
    const float peakTol = refPeak * 0.01f;
    std::cout << "  FP " << name << " rms=" << rms << " (ref " << refRms
              << ") peak=" << peak << " (ref " << refPeak << ")\n";
    checkNear(rms, refRms, rmsTol, name);
    checkNear(peak, refPeak, peakTol, name);
}

void testFingerprints()
{
    // Baseline values measured on v1.3.0 (48 kHz, size / decay as listed,
    // damping 40%, no Lo-Fi). The feedback-term skip only engages at
    // size 100% with a short decay, so those cases are included too.
    using A = sdverb::FdnReverb::Algorithm;
    checkFingerprint("DENSE 0.8",        A::Dense,   50.0f, 0.8f,  0.0f,   0.0f, 0.0026473814f, 0.1908024f);
    checkFingerprint("DENSE 0.05",       A::Dense,   50.0f, 0.05f, 0.0f,   0.0f, 0.0016385925f, 0.1908024f);
    checkFingerprint("DENSE 100% 0.05",  A::Dense,  100.0f, 0.05f, 0.0f,   0.0f, 0.0016346679f, 0.18928079f);
    checkFingerprint("DENSE 100% 0.10",  A::Dense,  100.0f, 0.10f, 0.0f,   0.0f, 0.0016435378f, 0.18928079f);
    checkFingerprint("PLATE 0.8",        A::Plate,   50.0f, 0.8f,  0.0f,   0.0f, 0.0030766891f, 0.24035235f);
    checkFingerprint("MOD 100",          A::Mod,     50.0f, 0.8f,  100.0f, 0.0f, 0.0027451811f, 0.19115433f);
    checkFingerprint("SHIMMER 50",       A::Shimmer, 50.0f, 0.8f,  0.0f,  50.0f, 0.002647979f,  0.1908024f);
    checkFingerprint("SHIMMER 50 d4",    A::Shimmer, 50.0f, 4.0f,  0.0f,  50.0f, 0.0041509254f, 0.1913539f);
    checkFingerprint("METAL 0.8",        A::Metal,   50.0f, 0.8f,  0.0f,   0.0f, 0.0021060987f, 0.094671458f);
    checkFingerprint("METAL 100% 0.05",  A::Metal,  100.0f, 0.05f, 0.0f,   0.0f, 0.0015005216f, 0.10592614f);
    checkFingerprint("SPRING 0.8",       A::Spring,  50.0f, 0.8f,  0.0f,   0.0f, 0.0021427425f, 0.054956619f);
    checkFingerprint("SPRING 100% 0.05", A::Spring, 100.0f, 0.05f, 0.0f,   0.0f, 0.0013933707f, 0.057892073f);
    std::cout << "  [OK] fingerprints match the v1.3.0 baseline within 1%\n";
}

void testWetEqBypassIdentity()
{
    sdverb::WetEq eq;
    eq.prepare(kSampleRate);
    eq.update(20.0f, 20000.0f, 0.0f);
    CHECK(eq.isBypassed());

    // Bypass is bit-identical to the input (not just "close")
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    for (int n = 0; n < static_cast<int>(kSampleRate); ++n)
    {
        const float x = dist(rng);
        float yL = 0.0f, yR = 0.0f;
        eq.processSample(x, -x, yL, yR);
        CHECK(yL == x && yR == -x);
    }

    // Leaving bypass recomputes: HPF 1000 Hz must actually cut 100 Hz
    eq.update(1000.0f, 20000.0f, 0.0f);
    CHECK(!eq.isBypassed());
    double sumIn = 0.0, sumOut = 0.0;
    for (int n = 0; n < static_cast<int>(kSampleRate); ++n)
    {
        const float x = std::sin(2.0f * 3.14159265358979323846f * 100.0f
                                 * static_cast<float>(n) / static_cast<float>(kSampleRate));
        float yL = 0.0f, yR = 0.0f;
        eq.processSample(x, x, yL, yR);
        if (n >= static_cast<int>(0.5 * kSampleRate))
        {
            sumIn += static_cast<double>(x) * x;
            sumOut += static_cast<double>(yL) * yL;
        }
    }
    CHECK(std::sqrt(sumOut / sumIn) < 0.1f);

    // And back to bypass: the flag follows the current values, not stale ones
    eq.update(20.0f, 20000.0f, 0.0f);
    CHECK(eq.isBypassed());
    std::cout << "  [OK] WetEq bypass is bit-identical, and leaving/returning works\n";
}

void testEarlyReflectionsNoHistory()
{
    sdverb::EarlyReflections er;
    er.prepare(kSampleRate);

    // 0% feeds nothing: constant input for 0.1 s, then switch to 100%.
    // The first 4 ms must stay silent (no pre-history taps); the 5 ms
    // tap must then appear.
    float maxFirst4ms = 0.0f;
    float max6to30ms = 0.0f;
    for (int n = 0; n < static_cast<int>(0.1 * kSampleRate); ++n)
    {
        float oL = 0.0f, oR = 0.0f;
        er.process(1.0f, 1.0f, 0.0f, oL, oR);
        CHECK(oL == 0.0f && oR == 0.0f);
    }
    for (int n = 0; n < static_cast<int>(0.05 * kSampleRate); ++n)
    {
        float oL = 0.0f, oR = 0.0f;
        er.process(1.0f, 1.0f, 100.0f, oL, oR);
        if (n < static_cast<int>(0.004 * kSampleRate))
            maxFirst4ms = std::max(maxFirst4ms, std::abs(oL));
        if (n >= static_cast<int>(0.006 * kSampleRate))
            max6to30ms = std::max(max6to30ms, std::abs(oL));
    }
    CHECK(maxFirst4ms == 0.0f);
    CHECK(max6to30ms > 0.1f);
    std::cout << "  [OK] early reflections: 0% feeds nothing, taps start after switch-on\n";
}

void testGateDuckerFastPath()
{
    sdverb::GateDucker gd;
    gd.prepare(kSampleRate);

    // Gate off + Duck 0: gains stay exactly 1.0 on loud input
    sdverb::GateDucker::ProcessResult r {};
    for (int i = 0; i < static_cast<int>(0.3 * kSampleRate); ++i)
        r = gd.processSample(0.5f, 0.5f, false, -24.0f, 0, 30.0f, 0.0f);
    CHECK(r.gateGain == 1.0f);
    CHECK(r.duckGain == 1.0f);
    CHECK(r.state == sdverb::GateDucker::GateState::Bypass);

    // The envelope is still tracked while bypassed: enabling Duck 100
    // on the same loud input must pull the gain down promptly, exactly
    // as it did before the fast path existed.
    // v1.6.2 (F6): ratio is explicit now: under the true-dB law ratio
    // 1.0 means no ducking at all, so the old default would leave the
    // gain at 1.0. Ratio 4.0 on 0.5 (-6 dB, 30 dB over the -36 dB
    // threshold) targets about 0.075, well under 0.3.
    for (int i = 0; i < static_cast<int>(0.3 * kSampleRate); ++i)
        r = gd.processSample(0.5f, 0.5f, false, -24.0f, 0, 30.0f, 100.0f, -36.0f, 4.0f);
    CHECK(r.duckGain < 0.3f);

    // Gate off after being shut still returns smoothly (no click)
    sdverb::GateDucker gd2;
    gd2.prepare(kSampleRate);
    for (int i = 0; i < static_cast<int>(0.2 * kSampleRate); ++i)
        gd2.processSample(0.5f, 0.5f, true, -24.0f, 3528, 30.0f, 0.0f);
    for (int i = 0; i < static_cast<int>(1.0 * kSampleRate); ++i)
        gd2.processSample(0.0f, 0.0f, true, -24.0f, 3528, 30.0f, 0.0f);
    r = gd2.processSample(0.0f, 0.0f, false, -24.0f, 3528, 30.0f, 0.0f);
    CHECK(r.gateGain < 0.1f);
    for (int i = 0; i < static_cast<int>(0.02 * kSampleRate); ++i)
        r = gd2.processSample(0.0f, 0.0f, false, -24.0f, 3528, 30.0f, 0.0f);
    CHECK(r.gateGain > 0.99f);
    std::cout << "  [OK] GateDucker fast path: gains stay 1.0, envelope stays fresh\n";
}

void testDenormalHandling()
{
    // A 1e-40 constant is denormal-sized: it must stay finite and tiny
    // through the FDN core, the wet EQ and the ducker, never blowing up.
    sdverb::FdnReverb verb;
    verb.prepare(kSampleRate);
    verb.setAlgorithm(sdverb::FdnReverb::Algorithm::Dense);
    float maxAbs = 0.0f;
    for (int n = 0; n < static_cast<int>(kSampleRate); ++n)
    {
        float oL = 0.0f, oR = 0.0f;
        verb.processSample(1.0e-40f, 1.0e-40f, 0.0f, 50.0f, 0.8f, 40.0f, false, oL, oR);
        CHECK(std::isfinite(oL) && std::isfinite(oR));
        maxAbs = std::max(maxAbs, std::max(std::abs(oL), std::abs(oR)));
    }
    CHECK(maxAbs < 1.0e-20f);

    // The explicit cleanup zeroes the core state without breaking audio:
    // a fresh impulse afterwards still produces a normal tail.
    verb.flushDenormalState();
    float peak = 0.0f;
    for (int n = 0; n < static_cast<int>(0.5 * kSampleRate); ++n)
    {
        float oL = 0.0f, oR = 0.0f;
        verb.processSample(n == 0 ? 1.0f : 0.0f, n == 0 ? 1.0f : 0.0f,
                           0.0f, 50.0f, 0.8f, 40.0f, false, oL, oR);
        peak = std::max(peak, std::max(std::abs(oL), std::abs(oR)));
    }
    CHECK(peak > 0.05f);
    std::cout << "  [OK] denormal-sized input stays finite and tiny; flush keeps audio intact\n";
}

void testFastPathEngages()
{
    sdverb::FdnReverb verb;
    verb.prepare(kSampleRate);
    verb.setAlgorithm(sdverb::FdnReverb::Algorithm::Dense);

    // Impulse, then 1 s of silence at a 0.05 s decay: the tail falls
    // below -100 dBFS quickly and the fast path must take over most of
    // the silent run.
    double tailEnergy = 0.0;
    const uint64_t skipsBefore = verb.getFastPathSkipCount();
    for (int n = 0; n < static_cast<int>(kSampleRate); ++n)
    {
        const float in = (n == 0) ? 1.0f : 0.0f;
        float oL = 0.0f, oR = 0.0f;
        verb.processSample(in, in, 0.0f, 50.0f, 0.05f, 0.0f, false, oL, oR);
        CHECK(std::isfinite(oL) && std::isfinite(oR));
        if (n >= static_cast<int>(0.75 * kSampleRate))
            tailEnergy += static_cast<double>(oL) * oL + static_cast<double>(oR) * oR;
    }
    const uint64_t skips = verb.getFastPathSkipCount() - skipsBefore;
    std::cout << "  fast-path skips in 1 s of silence: " << skips << "\n";
    CHECK(skips > 10000);
    CHECK(tailEnergy < 1.0e-10);

    // Sound resumes after the idle period: a second impulse produces a
    // normal tail (the lines were not left in a broken state).
    float peak = 0.0f;
    for (int n = 0; n < static_cast<int>(0.5 * kSampleRate); ++n)
    {
        float oL = 0.0f, oR = 0.0f;
        verb.processSample(n == 0 ? 1.0f : 0.0f, n == 0 ? 1.0f : 0.0f,
                           0.0f, 50.0f, 0.05f, 0.0f, false, oL, oR);
        peak = std::max(peak, std::max(std::abs(oL), std::abs(oR)));
    }
    CHECK(peak > 0.05f);
    std::cout << "  [OK] tail-silence fast path engages and audio resumes afterwards\n";
}

// --- Timing benchmarks (best of 3 runs, 5 s of audio at 48 kHz) ---
template <typename F>
double benchMs(F&& f, int reps = 3)
{
    double best = 1e18;
    for (int r = 0; r < reps; ++r)
    {
        const auto t0 = std::chrono::steady_clock::now();
        // Volatile sink: the measured loop must not be optimised away.
        volatile float sink = f();
        (void)sink;
        const auto t1 = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        if (ms < best)
            best = ms;
    }
    return best;
}

std::vector<float> noiseSignal(int count)
{
    std::mt19937 rng(42);
    std::uniform_real_distribution<float> dist(-0.5f, 0.5f);
    std::vector<float> x(static_cast<size_t>(count));
    for (auto& v : x)
        v = dist(rng);
    return x;
}

void testTimings()
{
    const int n = static_cast<int>(5.0 * kSampleRate);
    const auto sig = noiseSignal(n);

    const double wetEqBypass = benchMs([&] {
        sdverb::WetEq eq;
        eq.prepare(kSampleRate);
        eq.update(20.0f, 20000.0f, 0.0f);
        float acc = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float oL = 0.0f, oR = 0.0f;
            eq.processSample(sig[static_cast<size_t>(i)], sig[static_cast<size_t>(i)], oL, oR);
            acc += oL + oR;
        }
        return acc;
    });
    const double wetEqActive = benchMs([&] {
        sdverb::WetEq eq;
        eq.prepare(kSampleRate);
        eq.update(1000.0f, 5000.0f, -12.0f);
        float acc = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float oL = 0.0f, oR = 0.0f;
            eq.processSample(sig[static_cast<size_t>(i)], sig[static_cast<size_t>(i)], oL, oR);
            acc += oL + oR;
        }
        return acc;
    });
    std::cout << "  time WetEq bypass=" << wetEqBypass << " ms active=" << wetEqActive << " ms\n";
    CHECK(wetEqBypass < 0.5 * wetEqActive);

    const double erOff = benchMs([&] {
        sdverb::EarlyReflections er;
        er.prepare(kSampleRate);
        float acc = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float oL = 0.0f, oR = 0.0f;
            er.process(sig[static_cast<size_t>(i)], sig[static_cast<size_t>(i)], 0.0f, oL, oR);
            acc += oL + oR;
        }
        return acc;
    });
    const double erOn = benchMs([&] {
        sdverb::EarlyReflections er;
        er.prepare(kSampleRate);
        float acc = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float oL = 0.0f, oR = 0.0f;
            er.process(sig[static_cast<size_t>(i)], sig[static_cast<size_t>(i)], 50.0f, oL, oR);
            acc += oL + oR;
        }
        return acc;
    });
    std::cout << "  time EarlyRefl 0%=" << erOff << " ms 50%=" << erOn << " ms\n";
    CHECK(erOff < 0.5 * erOn);

    const double gdOff = benchMs([&] {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        float acc = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const auto r = gd.processSample(sig[static_cast<size_t>(i)], sig[static_cast<size_t>(i)],
                                            false, -24.0f, 3528, 30.0f, 0.0f);
            acc += r.gateGain + r.duckGain;
        }
        return acc;
    });
    const double gdOn = benchMs([&] {
        sdverb::GateDucker gd;
        gd.prepare(kSampleRate);
        float acc = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const auto r = gd.processSample(sig[static_cast<size_t>(i)], sig[static_cast<size_t>(i)],
                                            true, -24.0f, 3528, 30.0f, 50.0f, -36.0f, 4.0f);
            acc += r.gateGain + r.duckGain;
        }
        return acc;
    });
    std::cout << "  time GateDucker off/duck0=" << gdOff << " ms on/duck50=" << gdOn << " ms\n";
    CHECK(gdOff < 0.6 * gdOn);

    const double fdnNoise = benchMs([&] {
        sdverb::FdnReverb verb;
        verb.prepare(kSampleRate);
        verb.setAlgorithm(sdverb::FdnReverb::Algorithm::Dense);
        float acc = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float oL = 0.0f, oR = 0.0f;
            verb.processSample(sig[static_cast<size_t>(i)], sig[static_cast<size_t>(i)],
                               0.0f, 50.0f, 0.05f, 0.0f, false, oL, oR);
            acc += oL + oR;
        }
        return acc;
    });
    const double fdnSilence = benchMs([&] {
        sdverb::FdnReverb verb;
        verb.prepare(kSampleRate);
        verb.setAlgorithm(sdverb::FdnReverb::Algorithm::Dense);
        float acc = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float oL = 0.0f, oR = 0.0f;
            verb.processSample(0.0f, 0.0f, 0.0f, 50.0f, 0.05f, 0.0f, false, oL, oR);
            acc += oL + oR;
        }
        return acc;
    });
    std::cout << "  time FDN DENSE noise=" << fdnNoise << " ms silence=" << fdnSilence << " ms\n";
    CHECK(fdnSilence < 0.5 * fdnNoise);

    std::cout << "  [OK] timings: bypass / fast-path configurations are faster\n";
}
} // namespace

int main()
{
    std::cout << "Running V131PerfTest...\n";
    testFingerprints();
    testWetEqBypassIdentity();
    testEarlyReflectionsNoHistory();
    testGateDuckerFastPath();
    testDenormalHandling();
    testFastPathEngages();
    testTimings();
    std::cout << "All V131PerfTest checks PASSED.\n";
    return 0;
}
