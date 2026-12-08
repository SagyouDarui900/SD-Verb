// v1.5.0 DSP tests: Chamber / Room algorithms, Diffusion, band Decay,
// MOD Rate. The processor-level checks (defaults, legacy state, Decay
// 10 s, Tail modes, CPU) are in ProcessorTest.
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <random>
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
constexpr double kSampleRate = 48000.0;
using Algo = sdverb::FdnReverb::Algorithm;

// Energy of the wet output in the window [t0Sec, t1Sec) after a unit
// impulse at sample 0.
double impulseWindowEnergy(Algo algo, float decaySec, float sizePct,
                           double t0Sec, double t1Sec,
                           float modRateHz = 0.3f, float diffusion = 100.0f,
                           float lowMult = 1.0f, float midMult = 1.0f, float highMult = 1.0f)
{
    sdverb::FdnReverb verb;
    verb.prepare(kSampleRate);
    verb.setAlgorithm(algo);
    verb.updateFilters(20.0f, 20000.0f);

    double energy = 0.0;
    const int total = static_cast<int>(2.0 * kSampleRate);
    for (int n = 0; n < total; ++n)
    {
        const float in = (n == 0) ? 1.0f : 0.0f;
        float outL = 0.0f, outR = 0.0f;
        verb.processSample(in, in, 0.0f, sizePct, decaySec, 0.0f, false, outL, outR,
                           0.0f, 0.0f, 2.0f, modRateHz, diffusion, lowMult, midMult, highMult);
        const double t = static_cast<double>(n) / kSampleRate;
        if (t >= t0Sec && t < t1Sec)
            energy += static_cast<double>(outL) * outL + static_cast<double>(outR) * outR;
        CHECK(std::isfinite(outL) && std::isfinite(outR));
    }
    return energy;
}

// Energy of the wet output in [t0Sec, t1Sec) after a sine burst at
// freqHz lasting burstSec, then silence.
double sineTailEnergy(float freqHz, float burstSec, double t0Sec, double t1Sec,
                      float decaySec, float lowMult, float midMult, float highMult,
                      Algo algo = Algo::Dense)
{
    sdverb::FdnReverb verb;
    verb.prepare(kSampleRate);
    verb.setAlgorithm(algo);
    verb.updateFilters(20.0f, 20000.0f);

    double energy = 0.0;
    const int total = static_cast<int>(2.0 * kSampleRate);
    const double phaseStep = 2.0 * 3.14159265358979323846 * static_cast<double>(freqHz) / kSampleRate;
    for (int n = 0; n < total; ++n)
    {
        const double t = static_cast<double>(n) / kSampleRate;
        const float in = (t < burstSec) ? static_cast<float>(0.5 * std::sin(phaseStep * n)) : 0.0f;
        float outL = 0.0f, outR = 0.0f;
        verb.processSample(in, in, 0.0f, 100.0f, decaySec, 0.0f, false, outL, outR,
                           0.0f, 0.0f, 2.0f, 0.3f, 100.0f, lowMult, midMult, highMult);
        if (t >= t0Sec && t < t1Sec)
            energy += static_cast<double>(outL) * outL + static_cast<double>(outR) * outR;
        CHECK(std::isfinite(outL) && std::isfinite(outR));
    }
    return energy;
}

void testChamberRoom()
{
    // At size 100 the shortest base delay is DENSE 1117 samples,
    // CHAMBER 911, ROOM 389 at 44.1 kHz; at 48 kHz they scale by
    // srRatio (48000/44100 = 1.0884) to 25.3 ms, 20.7 ms, and 8.8 ms.
    // So the 0-15 ms window holds only Room, and the 0-22 ms window
    // holds Room and Chamber but no DENSE.
    const double eDense15 = impulseWindowEnergy(Algo::Dense, 0.8f, 100.0f, 0.0, 0.015);
    const double eCham15  = impulseWindowEnergy(Algo::Chamber, 0.8f, 100.0f, 0.0, 0.015);
    const double eRoom15  = impulseWindowEnergy(Algo::Room, 0.8f, 100.0f, 0.0, 0.015);
    const double eDense22 = impulseWindowEnergy(Algo::Dense, 0.8f, 100.0f, 0.0, 0.022);
    const double eCham22  = impulseWindowEnergy(Algo::Chamber, 0.8f, 100.0f, 0.0, 0.022);
    const double eRoom22  = impulseWindowEnergy(Algo::Room, 0.8f, 100.0f, 0.0, 0.022);
    std::cout << "  0-15ms energy: DENSE=" << eDense15 << " CHAMBER=" << eCham15 << " ROOM=" << eRoom15 << "\n";
    std::cout << "  0-22ms energy: DENSE=" << eDense22 << " CHAMBER=" << eCham22 << " ROOM=" << eRoom22 << "\n";
    CHECK(eDense15 == 0.0);
    CHECK(eCham15 == 0.0);
    CHECK(eRoom15 > 1.0e-6);
    CHECK(eDense22 == 0.0);
    CHECK(eCham22 > 1.0e-6);
    CHECK(eRoom22 > eCham22); // Room has 7 lines sounding by 22 ms, Chamber 1

    // All three produce a real tail, and Chamber / Room differ from DENSE
    const double eDenseTail = impulseWindowEnergy(Algo::Dense, 0.8f, 100.0f, 0.1, 1.0);
    const double eChamTail  = impulseWindowEnergy(Algo::Chamber, 0.8f, 100.0f, 0.1, 1.0);
    const double eRoomTail  = impulseWindowEnergy(Algo::Room, 0.8f, 100.0f, 0.1, 1.0);
    std::cout << "  0.1-1s tail energy: DENSE=" << eDenseTail << " CHAMBER=" << eChamTail << " ROOM=" << eRoomTail << "\n";
    CHECK(eDenseTail > 1.0e-6);
    CHECK(eChamTail > 1.0e-6);
    CHECK(eRoomTail > 1.0e-6);
    CHECK(std::abs(eChamTail - eDenseTail) / eDenseTail > 0.01);
    CHECK(std::abs(eRoomTail - eDenseTail) / eDenseTail > 0.01);

    std::cout << "  [OK] Chamber / Room sound, build up earlier than DENSE, differ from DENSE\n";
}

void testDiffusion()
{
    // Noise burst 0.1 s, Decay 1.0 s: the 0.2-0.8 s tail must differ
    // between full diffusion (100%) and self-feedback only (0%).
    auto tailEnergy = [](float diffusion)
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSampleRate);
        verb.setAlgorithm(Algo::Dense);
        verb.updateFilters(20.0f, 20000.0f);
        std::mt19937 rng(777);
        std::uniform_real_distribution<float> dist(-0.5f, 0.5f);
        double energy = 0.0;
        const int total = static_cast<int>(1.0 * kSampleRate);
        for (int n = 0; n < total; ++n)
        {
            const double t = static_cast<double>(n) / kSampleRate;
            const float in = (t < 0.1) ? dist(rng) : 0.0f;
            float outL = 0.0f, outR = 0.0f;
            verb.processSample(in, in, 0.0f, 100.0f, 1.0f, 0.0f, false, outL, outR,
                               0.0f, 0.0f, 2.0f, 0.3f, diffusion, 1.0f, 1.0f, 1.0f);
            if (t >= 0.2 && t < 0.8)
                energy += static_cast<double>(outL) * outL + static_cast<double>(outR) * outR;
            CHECK(std::isfinite(outL) && std::isfinite(outR));
        }
        return energy;
    };
    const double e100 = tailEnergy(100.0f);
    const double e0 = tailEnergy(0.0f);
    std::cout << "  diffusion tail energy: 100%=" << e100 << " 0%=" << e0 << "\n";
    CHECK(e100 > 1.0e-6);
    CHECK(e0 > 1.0e-6);
    CHECK(std::abs(e0 - e100) / e100 > 0.05);

    // Determinism: the same run twice is bit-identical
    const double e100b = tailEnergy(100.0f);
    CHECK(e100b == e100);

    std::cout << "  [OK] Diffusion changes the tail, output is deterministic\n";
}

void testBandDecay()
{
    // 100 Hz sine burst 0.25 s, Decay 1.0 s. The tail window starts
    // 0.15 s after the burst ends, so the direct burst content has
    // flushed out of the delay lines and only feedback remains.
    const double eLow1  = sineTailEnergy(100.0f, 0.25, 0.40, 0.90, 1.0f, 1.0f, 1.0f, 1.0f);
    const double eLow4  = sineTailEnergy(100.0f, 0.25, 0.40, 0.90, 1.0f, 4.0f, 1.0f, 1.0f);
    const double eLowH4 = sineTailEnergy(100.0f, 0.25, 0.40, 0.90, 1.0f, 1.0f, 1.0f, 4.0f);
    std::cout << "  100Hz tail: low x1=" << eLow1 << " low x4=" << eLow4 << " high x4=" << eLowH4 << "\n";
    CHECK(eLow1 > 1.0e-6);
    CHECK(eLow4 > 1.5 * eLow1); // low multiplier lengthens the low tail
    CHECK(std::abs(eLowH4 - eLow1) / eLow1 < 0.10); // high multiplier leaves the low tail alone

    // 4 kHz sine burst: the mirror image
    const double eHigh1  = sineTailEnergy(4000.0f, 0.25, 0.40, 0.90, 1.0f, 1.0f, 1.0f, 1.0f);
    const double eHigh4  = sineTailEnergy(4000.0f, 0.25, 0.40, 0.90, 1.0f, 1.0f, 1.0f, 4.0f);
    const double eHighL4 = sineTailEnergy(4000.0f, 0.25, 0.40, 0.90, 1.0f, 4.0f, 1.0f, 1.0f);
    std::cout << "  4kHz tail: high x1=" << eHigh1 << " high x4=" << eHigh4 << " low x4=" << eHighL4 << "\n";
    CHECK(eHigh1 > 1.0e-6);
    CHECK(eHigh4 > 1.5 * eHigh1);
    CHECK(std::abs(eHighL4 - eHigh1) / eHigh1 < 0.10);

    // All multipliers at 1.0 (the shipped default) takes the band
    // path's bypass: two identical runs are bit-identical
    const double eA = sineTailEnergy(100.0f, 0.25, 0.40, 0.90, 1.0f, 1.0f, 1.0f, 1.0f);
    CHECK(eA == eLow1);

    std::cout << "  [OK] Band Decay changes each band's tail independently\n";
}

void testModRate()
{
    // 1 kHz sine burst 0.5 s through MOD (depth 50%): the output must
    // differ between a 0.05 Hz and a 10 Hz LFO rate.
    auto runMod = [](float rateHz)
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSampleRate);
        verb.setAlgorithm(Algo::Mod);
        verb.updateFilters(20.0f, 20000.0f);
        std::vector<float> out;
        const int total = static_cast<int>(1.0 * kSampleRate);
        const double phaseStep = 2.0 * 3.14159265358979323846 * 1000.0 / kSampleRate;
        for (int n = 0; n < total; ++n)
        {
            const double t = static_cast<double>(n) / kSampleRate;
            const float in = (t < 0.5) ? static_cast<float>(0.5 * std::sin(phaseStep * n)) : 0.0f;
            float outL = 0.0f, outR = 0.0f;
            verb.processSample(in, in, 0.0f, 100.0f, 1.0f, 0.0f, false, outL, outR,
                               50.0f, 0.0f, 2.0f, rateHz, 100.0f, 1.0f, 1.0f, 1.0f);
            out.push_back(outL);
            CHECK(std::isfinite(outL) && std::isfinite(outR));
        }
        return out;
    };
    const auto slow = runMod(0.05f);
    const auto fast = runMod(10.0f);
    int differing = 0;
    double maxDiff = 0.0;
    for (size_t i = 0; i < slow.size(); ++i)
    {
        const double d = std::abs(static_cast<double>(slow[i]) - static_cast<double>(fast[i]));
        maxDiff = std::max(maxDiff, d);
        if (d > 1.0e-6)
            ++differing;
    }
    std::cout << "  MOD rate 0.05 vs 10 Hz: differing samples=" << differing << " max diff=" << maxDiff << "\n";
    CHECK(differing > 100);
    CHECK(maxDiff > 1.0e-4);

    std::cout << "  [OK] MOD Rate changes the modulation\n";
}

} // namespace

int main()
{
    std::cout << "Running V150FeaturesTest...\n";
    testChamberRoom();
    testDiffusion();
    testBandDecay();
    testModRate();
    std::cout << "All V150FeaturesTest checks PASSED.\n";
    return 0;
}
