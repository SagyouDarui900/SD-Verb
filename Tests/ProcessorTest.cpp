#include <juce_audio_utils/juce_audio_utils.h>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

#include "../Source/PluginProcessor.h"
#include "dsp/FactoryPresets.h"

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

void setParam(SDVerbAudioProcessor& proc, const char* id, float plainVal)
{
    auto* p = proc.getAPVTS().getParameter(id);
    CHECK(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(plainVal));
}

float getPlain(SDVerbAudioProcessor& proc, const char* id)
{
    auto* p = proc.getAPVTS().getParameter(id);
    CHECK(p != nullptr);
    return p->convertFrom0to1(p->getValue());
}

void checkNear(float actual, float expected, float tol, const char* what)
{
    if (std::abs(actual - expected) > tol)
    {
        std::cerr << "FAILED: " << what << " actual=" << actual
                  << " expected=" << expected << " tol=" << tol << std::endl;
        std::exit(1);
    }
}

void testPresets()
{
    SDVerbAudioProcessor proc;
    CHECK(proc.getNumPrograms() == sdverb::kNumFactoryPresets);
    CHECK(sdverb::kNumFactoryPresets == 10);

    // Each preset value must lie inside its parameter range
    for (int i = 0; i < sdverb::kNumFactoryPresets; ++i)
    {
        const auto& p = sdverb::kFactoryPresets[i];
        CHECK(p.algo >= 0 && p.algo <= 1);
        CHECK(p.size >= 10.0f && p.size <= 100.0f);
        CHECK(p.decay >= 0.05f && p.decay <= 5.0f);
        CHECK(p.predelay >= 0.0f && p.predelay <= 100.0f);
        CHECK(p.pdlyRate >= 0 && p.pdlyRate <= 5);
        CHECK(p.damping >= 0.0f && p.damping <= 100.0f);
        CHECK(p.inHpf >= 20.0f && p.inHpf <= 1000.0f);
        CHECK(p.inLpf >= 1000.0f && p.inLpf <= 20000.0f);
        CHECK(p.gateThresh >= -60.0f && p.gateThresh <= 0.0f);
        CHECK(p.gateHold >= 0.0f && p.gateHold <= 500.0f);
        CHECK(p.gateRate >= 0 && p.gateRate <= 5);
        CHECK(p.gateRel >= 5.0f && p.gateRel <= 300.0f);
        CHECK(p.duckAmount >= 0.0f && p.duckAmount <= 100.0f);
        CHECK(p.width >= 0.0f && p.width <= 200.0f);
        CHECK(p.mix >= 0.0f && p.mix <= 100.0f);
    }

    // Applying each preset must set every parameter to the table value
    for (int i = 0; i < sdverb::kNumFactoryPresets; ++i)
    {
        const auto& p = sdverb::kFactoryPresets[i];
        proc.setCurrentProgram(i);
        CHECK(proc.getCurrentProgram() == i);
        CHECK(proc.getProgramName(i) == juce::String(p.name));

        checkNear(getPlain(proc, "algo"), static_cast<float>(p.algo), 0.5f, "algo");
        checkNear(getPlain(proc, "size"), p.size, 0.02f, "size");
        checkNear(getPlain(proc, "decay"), p.decay, 0.02f, "decay");
        checkNear(getPlain(proc, "pdly_sync"), p.pdlySync ? 1.0f : 0.0f, 0.5f, "pdly_sync");
        checkNear(getPlain(proc, "predelay"), p.predelay, 0.02f, "predelay");
        checkNear(getPlain(proc, "pdly_rate"), static_cast<float>(p.pdlyRate), 0.5f, "pdly_rate");
        checkNear(getPlain(proc, "damping"), p.damping, 0.02f, "damping");
        checkNear(getPlain(proc, "in_hpf"), p.inHpf, 0.02f, "in_hpf");
        checkNear(getPlain(proc, "in_lpf"), p.inLpf, 0.02f, "in_lpf");
        checkNear(getPlain(proc, "gate_enabled"), p.gateEnabled ? 1.0f : 0.0f, 0.5f, "gate_enabled");
        checkNear(getPlain(proc, "gate_thresh"), p.gateThresh, 0.02f, "gate_thresh");
        checkNear(getPlain(proc, "gate_sync"), p.gateSync ? 1.0f : 0.0f, 0.5f, "gate_sync");
        checkNear(getPlain(proc, "gate_hold"), p.gateHold, 0.02f, "gate_hold");
        checkNear(getPlain(proc, "gate_rate"), static_cast<float>(p.gateRate), 0.5f, "gate_rate");
        checkNear(getPlain(proc, "gate_rel"), p.gateRel, 0.02f, "gate_rel");
        checkNear(getPlain(proc, "duck_amount"), p.duckAmount, 0.02f, "duck_amount");
        checkNear(getPlain(proc, "lofi_enabled"), p.lofiEnabled ? 1.0f : 0.0f, 0.5f, "lofi_enabled");
        checkNear(getPlain(proc, "width"), p.width, 0.02f, "width");
        checkNear(getPlain(proc, "mix"), p.mix, 0.02f, "mix");
    }

    std::cout << "  [OK] 10 factory presets: values in range and applied correctly\n";
}

// Sum of |L - R| over a 2 s L-only impulse response at the given Width.
double runWidthDiffSum(float widthPct)
{
    SDVerbAudioProcessor proc;
    setParam(proc, "mix", 100.0f);
    setParam(proc, "width", widthPct);
    setParam(proc, "gate_enabled", 0.0f);
    setParam(proc, "duck_amount", 0.0f);
    setParam(proc, "decay", 1.0f);
    setParam(proc, "size", 50.0f);
    setParam(proc, "damping", 0.0f);
    setParam(proc, "lofi_enabled", 0.0f);
    setParam(proc, "predelay", 0.0f);
    setParam(proc, "pdly_sync", 0.0f);
    proc.prepareToPlay(kSampleRate, 512);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double diffSum = 0.0;
    const int total = static_cast<int>(2.0 * kSampleRate);
    for (int s = 0; s < total; s += 512)
    {
        buf.clear();
        if (s == 0)
            buf.setSample(0, 0, 1.0f); // L-only impulse
        proc.processBlock(buf, midi);
        for (int n = 0; n < buf.getNumSamples(); ++n)
            diffSum += std::abs(buf.getSample(0, n) - buf.getSample(1, n));
    }
    return diffSum;
}

void testStereoWidth()
{
    // M/S width: outL - outR = 2 * w * side, so the L/R difference is 0 at
    // Width 0%, unchanged at 100%, and doubled at 200%
    const double s0 = runWidthDiffSum(0.0f);
    const double s100 = runWidthDiffSum(100.0f);
    const double s200 = runWidthDiffSum(200.0f);

    std::cout << "  width diff sums: 0%=" << s0 << " 100%=" << s100 << " 200%=" << s200 << "\n";
    CHECK(s100 > 0.0);
    CHECK(s0 < 0.001 * s100);
    CHECK(std::abs(s200 / s100 - 2.0) < 0.05);

    std::cout << "  [OK] stereo width 0% mono / 100% unchanged / 200% doubled difference\n";
}

void testNonFiniteInputGuard()
{
    SDVerbAudioProcessor proc;
    setParam(proc, "mix", 100.0f);
    setParam(proc, "gate_enabled", 0.0f);
    setParam(proc, "duck_amount", 0.0f);
    proc.prepareToPlay(kSampleRate, 512);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;

    auto checkAllFinite = [&]()
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int n = 0; n < buf.getNumSamples(); ++n)
                CHECK(std::isfinite(buf.getSample(ch, n)));
    };

    // NaN block, then inf block: without the guard these poison the delay
    // lines and every later output stays NaN
    for (int n = 0; n < 512; ++n)
    {
        buf.setSample(0, n, std::nan(""));
        buf.setSample(1, n, std::nan(""));
    }
    proc.processBlock(buf, midi);
    checkAllFinite();

    for (int n = 0; n < 512; ++n)
    {
        buf.setSample(0, n, std::numeric_limits<float>::infinity());
        buf.setSample(1, n, -std::numeric_limits<float>::infinity());
    }
    proc.processBlock(buf, midi);
    checkAllFinite();

    // Clean signal afterwards must still produce finite output
    buf.clear();
    buf.setSample(0, 0, 1.0f);
    proc.processBlock(buf, midi);
    checkAllFinite();
    for (int b = 0; b < 4; ++b)
    {
        buf.clear();
        proc.processBlock(buf, midi);
        checkAllFinite();
    }

    std::cout << "  [OK] NaN / inf input replaced with silence, no state poisoning\n";
}

void testTailLength()
{
    SDVerbAudioProcessor proc;
    proc.prepareToPlay(kSampleRate, 512);

    setParam(proc, "decay", 1.0f);
    setParam(proc, "pdly_sync", 0.0f);
    setParam(proc, "predelay", 10.0f);
    checkNear(static_cast<float>(proc.getTailLengthSeconds()), 1.11f, 0.01f, "tail ms predelay");

    // Synced pre-delay: 1/8 note at 120 BPM = 250 ms
    setParam(proc, "pdly_sync", 1.0f);
    setParam(proc, "pdly_rate", 5.0f);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    buf.clear();
    proc.processBlock(buf, midi); // exercises the BPM path (fallback 120 BPM)
    checkNear(static_cast<float>(proc.getTailLengthSeconds()), 1.35f, 0.01f, "tail sync predelay");

    std::cout << "  [OK] tail length includes synced pre-delay\n";
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    std::cout << "Running ProcessorTest...\n";
    testPresets();
    testStereoWidth();
    testNonFiniteInputGuard();
    testTailLength();

    std::cout << "All ProcessorTest checks PASSED.\n";
    return 0;
}
