// v1.4.0 "light 4" tests: EarlyReflections balance / size.
// The ducking parameters are covered in GateDuckerTest; the output
// limiter / gain, A/B slots, Mix lock, legacy-state defaults and CPU
// timings are covered in ProcessorTest (they need the full processor).
#include <cmath>
#include <cstdlib>
#include <iostream>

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
// 48 kHz: all four tap delays (5/11/19/29 ms) and their 0.5x / 2.0x
// scalings land on integer sample positions, so linear interpolation
// cannot change the tap energies (at 44.1 kHz the fractional delays
// split an impulse across two samples and the energy comparison
// between sizes becomes unreliable).
constexpr double kSampleRate = 48000.0;

// Energy of the ER output in a time window [t0Ms, t1Ms) after a unit
// impulse at sample 0, with the given amount / balance / size.
double erWindowEnergy(float amount, float balance, float size, float t0Ms, float t1Ms)
{
    sdverb::EarlyReflections er;
    er.prepare(kSampleRate);
    double energy = 0.0;
    const int total = static_cast<int>(0.2 * kSampleRate);
    for (int n = 0; n < total; ++n)
    {
        const float in = (n == 0) ? 1.0f : 0.0f;
        float oL = 0.0f, oR = 0.0f;
        er.process(in, in, amount, balance, size, oL, oR);
        const float tMs = static_cast<float>(n) / static_cast<float>(kSampleRate) * 1000.0f;
        if (tMs >= t0Ms && tMs < t1Ms)
            energy += static_cast<double>(oL) * oL + static_cast<double>(oR) * oR;
    }
    return energy;
}

void testErBalance()
{
    // Balance 0% silences the ERs entirely
    const double e0 = erWindowEnergy(100.0f, 0.0f, 1.0f, 0.0f, 100.0f);
    CHECK(e0 == 0.0);

    // Balance 100% doubles the ER level vs 50% -> 4x the energy
    const double e50 = erWindowEnergy(100.0f, 50.0f, 1.0f, 0.0f, 100.0f);
    const double e100 = erWindowEnergy(100.0f, 100.0f, 1.0f, 0.0f, 100.0f);
    CHECK(e50 > 0.0);
    std::cout << "  ER balance 50% energy=" << e50 << " 100% energy=" << e100 << "\n";
    CHECK(std::abs(e100 / e50 - 4.0) < 0.05);

    // Amount 0% is still a true bypass
    const double eAmt0 = erWindowEnergy(0.0f, 100.0f, 1.0f, 0.0f, 100.0f);
    CHECK(eAmt0 == 0.0);

    std::cout << "  [OK] ER balance scales the early reflections\n";
}

void testErSize()
{
    // Size 1.0: all four taps (5/11/19/29 ms) land inside 0-35 ms
    const double early1 = erWindowEnergy(100.0f, 50.0f, 1.0f, 0.0f, 35.0f);
    const double late1 = erWindowEnergy(100.0f, 50.0f, 1.0f, 35.0f, 100.0f);
    CHECK(early1 > 0.0);
    CHECK(late1 == 0.0);

    // Size 2.0: taps at 10/22/38/58 ms, so energy moves out of the
    // 0-35 ms window and into the 35-100 ms window
    const double early2 = erWindowEnergy(100.0f, 50.0f, 2.0f, 0.0f, 35.0f);
    const double late2 = erWindowEnergy(100.0f, 50.0f, 2.0f, 35.0f, 100.0f);
    CHECK(late2 > 0.0);
    CHECK(early2 < early1);
    std::cout << "  ER size 1.0 early=" << early1 << " late=" << late1
              << " | size 2.0 early=" << early2 << " late=" << late2 << "\n";

    // Size 0.5: taps at 2.5/5.5/9.5/14.5 ms, all inside 0-20 ms
    const double early05 = erWindowEnergy(100.0f, 50.0f, 0.5f, 0.0f, 20.0f);
    const double late05 = erWindowEnergy(100.0f, 50.0f, 0.5f, 20.0f, 100.0f);
    CHECK(early05 > 0.0);
    CHECK(late05 == 0.0);

    // Total energy stays in the same range with size (same taps, only
    // shifted in time; the exact value varies because linear
    // interpolation splits an impulse across two samples by a
    // fraction that depends on the tap delay)
    const double total1 = erWindowEnergy(100.0f, 50.0f, 1.0f, 0.0f, 100.0f);
    const double total2 = erWindowEnergy(100.0f, 50.0f, 2.0f, 0.0f, 100.0f);
    CHECK(total2 > 0.5 * total1 && total2 < 2.0 * total1);

    std::cout << "  [OK] ER size scales the tap delays\n";
}
} // namespace

int main()
{
    std::cout << "Running V140Light4Test...\n";

    testErBalance();
    testErSize();

    std::cout << "All V140Light4Test checks PASSED.\n";
    return 0;
}
