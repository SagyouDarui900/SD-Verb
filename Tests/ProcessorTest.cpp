#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <random>
#include <utility>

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

// Counts host notifications for one parameter index (v1.3.2 L4 test)
struct ParamChangeCounter : juce::AudioProcessorListener
{
    int watchedIndex = -1;
    int count = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int index, float) override
    {
        if (index == watchedIndex)
            ++count;
    }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
};

void testPresets()
{
    SDVerbAudioProcessor proc;
    CHECK(proc.getNumPrograms() == sdverb::kNumFactoryPresets);
    CHECK(sdverb::kNumFactoryPresets == 48);

    // Each preset value must lie inside its parameter range
    for (int i = 0; i < sdverb::kNumFactoryPresets; ++i)
    {
        const auto& p = sdverb::kFactoryPresets[i];
        CHECK(p.algo >= 0 && p.algo <= 8);
        CHECK(p.size >= 10.0f && p.size <= 100.0f);
        CHECK(p.decay >= 0.05f && p.decay <= 10.0f);
        CHECK(p.predelay >= 0.0f && p.predelay <= 100.0f);
        CHECK(p.pdlyRate >= 0 && p.pdlyRate <= 9);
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
        CHECK(p.modDepth >= 0.0f && p.modDepth <= 100.0f);
        CHECK(p.shimAmount >= 0.0f && p.shimAmount <= 100.0f);
        CHECK(p.shimInterval >= 0 && p.shimInterval <= 2);
        CHECK(p.irSelect >= 0 && p.irSelect <= 3);
        CHECK(p.bpmManual >= 20.0f && p.bpmManual <= 300.0f);
        CHECK(p.wetHpf >= 20.0f && p.wetHpf <= 1000.0f);
        CHECK(p.wetLpf >= 1000.0f && p.wetLpf <= 20000.0f);
        CHECK(p.wetMid >= -24.0f && p.wetMid <= 6.0f);
        CHECK(p.erAmount >= 0.0f && p.erAmount <= 100.0f);
        CHECK(p.duckMode >= 0 && p.duckMode <= 1);
        CHECK(p.lrDelay >= 0.0f && p.lrDelay <= 40.0f);
        // v1.4.0 preset fields (all default to the old behaviour)
        CHECK(p.duckThresh >= -60.0f && p.duckThresh <= 0.0f);
        CHECK(p.duckRatio >= 1.0f && p.duckRatio <= 10.0f);
        CHECK(p.duckRelease >= 10.0f && p.duckRelease <= 500.0f);
        CHECK(p.outGain >= -24.0f && p.outGain <= 12.0f);
        CHECK(p.erBalance >= 0.0f && p.erBalance <= 100.0f);
        CHECK(p.erSize >= 0.5f && p.erSize <= 2.0f);
        // v1.5.0 / P1 / v1.6.2 preset fields
        CHECK(p.decayLow >= 0.25f && p.decayLow <= 4.0f);
        CHECK(p.decayMid >= 0.25f && p.decayMid <= 4.0f);
        CHECK(p.decayHigh >= 0.25f && p.decayHigh <= 4.0f);
        CHECK(p.modRate >= 0.05f && p.modRate <= 10.0f);
        CHECK(p.diffusion >= 0.0f && p.diffusion <= 100.0f);
        CHECK(p.tailMode >= 0 && p.tailMode <= 2);
        CHECK(p.wetMidFreq >= 100.0f && p.wetMidFreq <= 5000.0f);
        CHECK(p.trigSource >= 0 && p.trigSource <= 1);
        CHECK(p.nonlinHoldMs >= 50.0f && p.nonlinHoldMs <= 2000.0f);
        CHECK(p.erSource >= 0 && p.erSource <= 1);
        CHECK(p.lofiSteps >= 256.0f && p.lofiSteps <= 1024.0f);
        CHECK(p.decayRate >= 0 && p.decayRate <= 5);
        CHECK(p.mixLaw >= 0 && p.mixLaw <= 1);
        CHECK(!p.freeze);
    }

    // At least one factory preset per mode (0..8: DENSE, METAL, PLATE, MOD, SHIMMER, SPRING, CONV, CHAMBER, ROOM)
    {
        bool seen[9] = {};
        for (int i = 0; i < sdverb::kNumFactoryPresets; ++i)
            seen[sdverb::kFactoryPresets[i].algo] = true;
        for (int a = 0; a < 9; ++a)
            CHECK(seen[a]);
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
        checkNear(getPlain(proc, "mod_depth"), p.modDepth, 0.02f, "mod_depth");
        checkNear(getPlain(proc, "shim_amount"), p.shimAmount, 0.02f, "shim_amount");
        checkNear(getPlain(proc, "shim_interval"), static_cast<float>(p.shimInterval), 0.5f, "shim_interval");
        checkNear(getPlain(proc, "ir_select"), static_cast<float>(p.irSelect), 0.5f, "ir_select");
        checkNear(getPlain(proc, "ir_reverse"), p.irReverse ? 1.0f : 0.0f, 0.5f, "ir_reverse");
        checkNear(getPlain(proc, "bpm_manual"), p.bpmManual, 0.02f, "bpm_manual");
        checkNear(getPlain(proc, "bpm_host"), p.bpmHost ? 1.0f : 0.0f, 0.5f, "bpm_host");
        checkNear(getPlain(proc, "decay_sync"), p.decaySync ? 1.0f : 0.0f, 0.5f, "decay_sync");
        checkNear(getPlain(proc, "wet_hpf"), p.wetHpf, 0.02f, "wet_hpf");
        checkNear(getPlain(proc, "wet_lpf"), p.wetLpf, 0.02f, "wet_lpf");
        checkNear(getPlain(proc, "wet_mid"), p.wetMid, 0.02f, "wet_mid");
        checkNear(getPlain(proc, "er_amount"), p.erAmount, 0.02f, "er_amount");
        checkNear(getPlain(proc, "freeze"), p.freeze ? 1.0f : 0.0f, 0.5f, "freeze");
        checkNear(getPlain(proc, "duck_mode"), static_cast<float>(p.duckMode), 0.5f, "duck_mode");
        checkNear(getPlain(proc, "lr_delay"), p.lrDelay, 0.02f, "lr_delay");
        checkNear(getPlain(proc, "duck_thresh"), p.duckThresh, 0.02f, "duck_thresh");
        checkNear(getPlain(proc, "duck_ratio"), p.duckRatio, 0.02f, "duck_ratio");
        checkNear(getPlain(proc, "duck_release"), p.duckRelease, 0.02f, "duck_release");
        checkNear(getPlain(proc, "out_gain"), p.outGain, 0.02f, "out_gain");
        checkNear(getPlain(proc, "out_limit"), p.outLimit ? 1.0f : 0.0f, 0.5f, "out_limit");
        checkNear(getPlain(proc, "er_balance"), p.erBalance, 0.02f, "er_balance");
        checkNear(getPlain(proc, "er_size"), p.erSize, 0.02f, "er_size");
        checkNear(getPlain(proc, "decay_low"), p.decayLow, 0.02f, "decay_low");
        checkNear(getPlain(proc, "decay_mid"), p.decayMid, 0.02f, "decay_mid");
        checkNear(getPlain(proc, "decay_high"), p.decayHigh, 0.02f, "decay_high");
        checkNear(getPlain(proc, "mod_rate"), p.modRate, 0.02f, "mod_rate");
        checkNear(getPlain(proc, "diffusion"), p.diffusion, 0.02f, "diffusion");
        checkNear(getPlain(proc, "tail_mode"), static_cast<float>(p.tailMode), 0.5f, "tail_mode");
        checkNear(getPlain(proc, "wet_mid_freq"), p.wetMidFreq, 1.0f, "wet_mid_freq");
        checkNear(getPlain(proc, "trig_source"), static_cast<float>(p.trigSource), 0.5f, "trig_source");
        checkNear(getPlain(proc, "nonlin_hold_ms"), p.nonlinHoldMs, 1.0f, "nonlin_hold_ms");
        checkNear(getPlain(proc, "er_source"), static_cast<float>(p.erSource), 0.5f, "er_source");
        checkNear(getPlain(proc, "lofi_steps"), p.lofiSteps, 1.0f, "lofi_steps");
        checkNear(getPlain(proc, "decay_rate"), static_cast<float>(p.decayRate), 0.5f, "decay_rate");
        checkNear(getPlain(proc, "mix_law"), static_cast<float>(p.mixLaw), 0.5f, "mix_law");
    }

    std::cout << "  [OK] 48 factory presets: values in range and applied correctly\n";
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

struct ConvResult
{
    bool allFinite = true;
    float maxAbs = 0.0f;
    double totalEnergy = 0.0; // energy over the full 2 s
    double tailEnergy = 0.0;  // energy in the 1-2 s window
    int lastAbove80dB = -1;   // last sample index with |x| > 1e-4
};

// Run a 2 s L-only impulse through CONV mode and collect output statistics
ConvResult runConvImpulse(int irSelect, float sizePct, float decaySec, bool irReverse)
{
    SDVerbAudioProcessor proc;
    setParam(proc, "algo", 6.0f);
    setParam(proc, "ir_select", static_cast<float>(irSelect));
    setParam(proc, "ir_reverse", irReverse ? 1.0f : 0.0f);
    setParam(proc, "size", sizePct);
    setParam(proc, "decay", decaySec);
    setParam(proc, "mix", 100.0f);
    setParam(proc, "gate_enabled", 0.0f);
    setParam(proc, "duck_amount", 0.0f);
    setParam(proc, "predelay", 0.0f);
    setParam(proc, "pdly_sync", 0.0f);
    setParam(proc, "damping", 0.0f);
    setParam(proc, "lofi_enabled", 0.0f);
    setParam(proc, "width", 100.0f);
    proc.prepareToPlay(kSampleRate, 512);
    // No refreshConvolutionIr() here: prepareToPlay already loads the IR
    // synchronously (load-before-prepare), and a second load would queue an
    // asynchronous rebuild on the convolution background thread.

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    ConvResult r;
    const int total = static_cast<int>(2.0 * kSampleRate);
    for (int s = 0; s < total; s += 512)
    {
        buf.clear();
        if (s == 0)
            buf.setSample(0, 0, 1.0f); // L-only impulse
        proc.processBlock(buf, midi);
        for (int n = 0; n < buf.getNumSamples(); ++n)
        {
            const int idx = s + n;
            for (int ch = 0; ch < 2; ++ch)
            {
                const float v = buf.getSample(ch, n);
                if (!std::isfinite(v))
                    r.allFinite = false;
                r.maxAbs = std::max(r.maxAbs, std::abs(v));
                r.totalEnergy += static_cast<double>(v) * v;
                if (idx >= static_cast<int>(kSampleRate))
                    r.tailEnergy += static_cast<double>(v) * v;
                if (std::abs(v) > 1.0e-4f)
                    r.lastAbove80dB = idx;
            }
        }
    }
    return r;
}

void testConvolution()
{
    // Zero latency in every mode (the convolution is built with Latency{0})
    {
        SDVerbAudioProcessor proc;
        proc.prepareToPlay(kSampleRate, 512);
        CHECK(proc.getConvolutionLatency() == 0);
        CHECK(proc.getLatencySamples() == 0);
    }

    // Built-in Hall IR: finite, non-zero tail, IR loaded
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "algo", 6.0f);
        setParam(proc, "ir_select", 2.0f);
        proc.prepareToPlay(kSampleRate, 512);
        CHECK(proc.getCurrentIrSizeSamples() > 0);
        CHECK(proc.getCurrentIrDisplayName() == "Hall 2.0s");

        const ConvResult r = runConvImpulse(2, 100.0f, 2.0f, false);
        std::cout << "  CONV Hall: maxAbs=" << r.maxAbs << " tailEnergy=" << r.tailEnergy
                  << " lastAbove80dB=" << r.lastAbove80dB << "\n";
        CHECK(r.allFinite);
        CHECK(r.maxAbs > 0.01f && r.maxAbs < 5.0f);
        CHECK(r.tailEnergy > 1.0e-6);
    }

    // Each built-in IR produces a different (finite, non-zero) output
    {
        const ConvResult room = runConvImpulse(0, 100.0f, 0.8f, false);
        const ConvResult plate = runConvImpulse(1, 100.0f, 1.2f, false);
        CHECK(room.allFinite && plate.allFinite);
        CHECK(room.totalEnergy > 1.0e-6 && plate.totalEnergy > 1.0e-6);
        CHECK(std::abs(room.totalEnergy - plate.totalEnergy) > 0.01 * room.totalEnergy);
    }

    // Size trims the IR: a 20% Hall IR ends much earlier than a 100% one
    {
        const ConvResult full = runConvImpulse(2, 100.0f, 2.0f, false);
        const ConvResult trimmed = runConvImpulse(2, 20.0f, 2.0f, false);
        std::cout << "  CONV Size: 100% last=" << full.lastAbove80dB
                  << " 20% last=" << trimmed.lastAbove80dB << "\n";
        CHECK(trimmed.allFinite);
        CHECK(trimmed.lastAbove80dB > 0);
        CHECK(trimmed.lastAbove80dB < full.lastAbove80dB / 2);
    }

    // Decay shortens the tail (same IR, faster fade)
    {
        const ConvResult slow = runConvImpulse(2, 100.0f, 2.0f, false);
        const ConvResult fast = runConvImpulse(2, 100.0f, 0.3f, false);
        std::cout << "  CONV Decay: 2.0s tailEnergy=" << slow.tailEnergy
                  << " 0.3s tailEnergy=" << fast.tailEnergy << "\n";
        CHECK(fast.allFinite);
        CHECK(fast.tailEnergy < slow.tailEnergy * 0.5);
    }

    // IR reverse: finite output, different from the forward IR
    {
        const ConvResult fwd = runConvImpulse(2, 100.0f, 2.0f, false);
        const ConvResult rev = runConvImpulse(2, 100.0f, 2.0f, true);
        CHECK(rev.allFinite);
        CHECK(rev.maxAbs > 0.01f);
        CHECK(std::abs(rev.tailEnergy - fwd.tailEnergy) > 0.01 * fwd.tailEnergy);
    }

    // CONV tail length follows the loaded IR
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "algo", 6.0f);
        setParam(proc, "ir_select", 2.0f);
        setParam(proc, "size", 100.0f);
        setParam(proc, "decay", 2.0f);
        setParam(proc, "predelay", 0.0f);
        setParam(proc, "pdly_sync", 0.0f);
        proc.prepareToPlay(kSampleRate, 512);
        // Hall 2.0 s IR + 0.1 s margin
        checkNear(static_cast<float>(proc.getTailLengthSeconds()), 2.1f, 0.05f, "conv tail length");
    }

    // Non-finite input guard in CONV mode
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "algo", 6.0f);
        setParam(proc, "mix", 100.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 0.0f);
        proc.prepareToPlay(kSampleRate, 512);

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int n = 0; n < 512; ++n)
        {
            buf.setSample(0, n, std::nan(""));
            buf.setSample(1, n, std::nan(""));
        }
        proc.processBlock(buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int n = 0; n < 512; ++n)
                CHECK(std::isfinite(buf.getSample(ch, n)));
    }

    // Changing a parameter after prepareToPlay and calling refreshConvolutionIr()
    // swaps the IR on the convolution background thread (the timer path)
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "algo", 6.0f);
        setParam(proc, "ir_select", 2.0f); // Hall 2.0s
        setParam(proc, "size", 100.0f);
        setParam(proc, "decay", 2.0f);
        proc.prepareToPlay(kSampleRate, 512);
        const int hallSize = proc.getCurrentIrSizeSamples();
        CHECK(hallSize > 0);

        setParam(proc, "ir_select", 0.0f); // Room 0.8s
        proc.refreshConvolutionIr();

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        const auto start = juce::Time::getMillisecondCounter();
        int roomSize = hallSize;
        while (juce::Time::getMillisecondCounter() - start < 5000)
        {
            buf.clear();
            proc.processBlock(buf, midi);
            roomSize = proc.getCurrentIrSizeSamples();
            if (roomSize != hallSize)
                break;
            juce::Thread::sleep(5);
        }
        std::cout << "  CONV async reload: Hall IR size=" << hallSize << " Room IR size=" << roomSize << "\n";
        CHECK(roomSize != hallSize);
        CHECK(roomSize > 0);
        CHECK(roomSize < hallSize / 2); // Room 0.8s vs Hall 2.0s
    }

    std::cout << "  [OK] convolution: zero latency, built-in IRs, Size trim, Decay fade, reverse, tail length\n";
}

void testEditor()
{
    // Headless instantiation: exercises the constructor (attachments,
    // listeners, layout) and destructor for every mode without showing UI
    SDVerbAudioProcessor proc;
    proc.prepareToPlay(kSampleRate, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    CHECK(editor != nullptr);

    for (int algo = 0; algo < 9; ++algo)
    {
        setParam(proc, "algo", static_cast<float>(algo));
        setParam(proc, "ir_select", 2.0f);
        setParam(proc, "ir_reverse", 1.0f);
        setParam(proc, "mod_depth", 50.0f);
        setParam(proc, "shim_amount", 50.0f);
        setParam(proc, "shim_interval", 1.0f);
        // v1.4.0: exercise the new knobs / buttons through the editor
        setParam(proc, "duck_thresh", -20.0f);
        setParam(proc, "duck_ratio", 3.0f);
        setParam(proc, "duck_release", 150.0f);
        setParam(proc, "out_gain", 3.0f);
        setParam(proc, "out_limit", 0.0f);
        setParam(proc, "er_balance", 70.0f);
        setParam(proc, "er_size", 1.5f);
        // v1.5.0: exercise the new knobs / combo through the editor
        setParam(proc, "decay_low", 2.0f);
        setParam(proc, "decay_mid", 0.5f);
        setParam(proc, "decay_high", 2.0f);
        setParam(proc, "mod_rate", 2.0f);
        setParam(proc, "diffusion", 50.0f);
        setParam(proc, "tail_mode", static_cast<float>(algo % 3));
        proc.setMixLock(algo % 2 == 0);
        // Let the editor's timer / parameter callbacks run briefly
        juce::Thread::sleep(20);
    }
    editor.reset();

    std::cout << "  [OK] editor instantiates and survives all 9 modes\n";
}

// Run a 1 s L-only impulse through the processor with the given extra
// parameter overrides and return the output energy in the 0.5-1.0 s window.
double runImpulseTailEnergy(const std::vector<std::pair<const char*, float>>& overrides,
                            float mixPct = 100.0f)
{
    SDVerbAudioProcessor proc;
    setParam(proc, "algo", 0.0f);
    setParam(proc, "mix", mixPct);
    setParam(proc, "gate_enabled", 0.0f);
    setParam(proc, "duck_amount", 0.0f);
    setParam(proc, "decay", 0.8f);
    setParam(proc, "size", 50.0f);
    setParam(proc, "damping", 0.0f);
    setParam(proc, "lofi_enabled", 0.0f);
    setParam(proc, "predelay", 0.0f);
    setParam(proc, "pdly_sync", 0.0f);
    setParam(proc, "width", 100.0f);
    for (const auto& [id, v] : overrides)
        setParam(proc, id, v);
    proc.prepareToPlay(kSampleRate, 512);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double energy = 0.0;
    const int total = static_cast<int>(1.0 * kSampleRate);
    for (int s0 = 0; s0 < total; s0 += 512)
    {
        buf.clear();
        if (s0 == 0)
            buf.setSample(0, 0, 1.0f);
        proc.processBlock(buf, midi);
        for (int n = 0; n < buf.getNumSamples(); ++n)
        {
            const int idx = s0 + n;
            if (idx < static_cast<int>(0.5 * kSampleRate))
                continue;
            for (int ch = 0; ch < 2; ++ch)
            {
                const float v = buf.getSample(ch, n);
                CHECK(std::isfinite(v));
                energy += static_cast<double>(v) * v;
            }
        }
    }
    return energy;
}

void testV130Integration()
{
    // All new parameters set at once: finite output, non-zero tail
    {
        const double e = runImpulseTailEnergy({
            { "bpm_manual", 140.0f }, { "bpm_host", 0.0f }, { "decay_sync", 1.0f },
            { "wet_hpf", 200.0f }, { "wet_lpf", 8000.0f }, { "wet_mid", -6.0f },
            { "er_amount", 50.0f }, { "freeze", 0.0f }, { "duck_mode", 1.0f },
            { "lr_delay", 20.0f }, { "duck_amount", 50.0f },
        });
        std::cout << "  v1.3.0 all-params tail energy=" << e << "\n";
        CHECK(e > 1.0e-6);
    }

    // Freeze sustains the tail: feed the impulse with Freeze off, then
    // switch Freeze on at 0.1 s (Freeze mutes the core input and holds the
    // feedback at a 30 s decay, so the tail already in the lines sustains).
    // The 0.5-1.0 s tail energy must be far larger than with Freeze off.
    {
        auto freezeRun = [](bool useFreeze)
        {
            SDVerbAudioProcessor proc;
            setParam(proc, "algo", 0.0f);
            setParam(proc, "mix", 100.0f);
            setParam(proc, "gate_enabled", 0.0f);
            setParam(proc, "duck_amount", 0.0f);
            setParam(proc, "decay", 0.8f);
            setParam(proc, "size", 50.0f);
            setParam(proc, "damping", 0.0f);
            setParam(proc, "lofi_enabled", 0.0f);
            setParam(proc, "predelay", 0.0f);
            setParam(proc, "freeze", 0.0f);
            proc.prepareToPlay(kSampleRate, 512);
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double energy = 0.0;
            const int total = static_cast<int>(1.0 * kSampleRate);
            for (int s0 = 0; s0 < total; s0 += 512)
            {
                buf.clear();
                if (s0 == 0)
                    buf.setSample(0, 0, 1.0f);
                if (useFreeze && s0 >= static_cast<int>(0.1 * kSampleRate)
                    && s0 < static_cast<int>(0.1 * kSampleRate) + 512)
                    setParam(proc, "freeze", 1.0f);
                proc.processBlock(buf, midi);
                for (int n = 0; n < buf.getNumSamples(); ++n)
                {
                    const int idx = s0 + n;
                    if (idx < static_cast<int>(0.5 * kSampleRate))
                        continue;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float v = buf.getSample(ch, n);
                        CHECK(std::isfinite(v));
                        energy += static_cast<double>(v) * v;
                    }
                }
            }
            return energy;
        };
        const double frozen = freezeRun(true);
        const double normal = freezeRun(false);
        std::cout << "  freeze tail energy: on=" << frozen << " off=" << normal << "\n";
        CHECK(frozen > 10.0 * normal);
    }

    // Decay Sync at manual 140 BPM (host BPM off): tail follows 4.29 s,
    // so it must exceed the 0.8 s decay tail
    {
        const double synced = runImpulseTailEnergy({
            { "decay_sync", 1.0f }, { "bpm_host", 0.0f }, { "bpm_manual", 140.0f },
        });
        const double normal = runImpulseTailEnergy({ { "decay_sync", 0.0f } });
        std::cout << "  decay sync tail energy: synced=" << synced << " normal=" << normal << "\n";
        CHECK(synced > 2.0 * normal);
    }

    // Early reflections add energy right after the impulse (0-50 ms window)
    {
        auto earlyEnergy = [](float erAmt)
        {
            SDVerbAudioProcessor proc;
            setParam(proc, "algo", 0.0f);
            setParam(proc, "mix", 100.0f);
            setParam(proc, "gate_enabled", 0.0f);
            setParam(proc, "duck_amount", 0.0f);
            setParam(proc, "decay", 0.8f);
            setParam(proc, "size", 50.0f);
            setParam(proc, "damping", 0.0f);
            setParam(proc, "lofi_enabled", 0.0f);
            setParam(proc, "predelay", 0.0f);
            setParam(proc, "er_amount", erAmt);
            proc.prepareToPlay(kSampleRate, 512);
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double energy = 0.0;
            for (int s0 = 0; s0 < static_cast<int>(0.05 * kSampleRate); s0 += 512)
            {
                buf.clear();
                if (s0 == 0)
                    buf.setSample(0, 0, 1.0f);
                proc.processBlock(buf, midi);
                for (int n = 0; n < buf.getNumSamples(); ++n)
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float v = buf.getSample(ch, n);
                        CHECK(std::isfinite(v));
                        energy += static_cast<double>(v) * v;
                    }
            }
            return energy;
        };
        const double withEr = earlyEnergy(100.0f);
        const double withoutEr = earlyEnergy(0.0f);
        std::cout << "  early refl energy: 100%=" << withEr << " 0%=" << withoutEr << "\n";
        CHECK(withEr > withoutEr);
    }

    // 2-Stage ducking returns more slowly than Single (v1.6.2, F6:
    // the second stage is a separate release, not a widening, so
    // the two modes agree while the input stays loud and differ
    // only in the return): feed a loud constant dry signal for
    // 0.5 s, then silence, and compare the wet output energy in
    // the 100-300 ms window after the dry stops. 2-Stage holds
    // the duck down longer, so its tail energy there is lower.
    // Ratio 4 here so the duck actually engages (ratio 1.0 is no
    // reduction in the v1.6.2 law).
    {
        auto duckReturnEnergy = [](float duckMode)
        {
            SDVerbAudioProcessor proc;
            setParam(proc, "algo", 0.0f);
            setParam(proc, "mix", 100.0f);
            setParam(proc, "gate_enabled", 0.0f);
            setParam(proc, "duck_amount", 100.0f);
            setParam(proc, "duck_thresh", -36.0f);
            setParam(proc, "duck_ratio", 4.0f);
            setParam(proc, "duck_mode", duckMode);
            setParam(proc, "decay", 1.0f);
            setParam(proc, "size", 50.0f);
            setParam(proc, "damping", 0.0f);
            setParam(proc, "lofi_enabled", 0.0f);
            setParam(proc, "predelay", 0.0f);
            setParam(proc, "width", 100.0f);
            proc.prepareToPlay(kSampleRate, 512);
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double energy = 0.0;
            const int total = static_cast<int>(1.0 * kSampleRate);
            const int loudSamples = static_cast<int>(0.5 * kSampleRate);
            const int winFrom = loudSamples + static_cast<int>(0.1 * kSampleRate);
            const int winTo = loudSamples + static_cast<int>(0.3 * kSampleRate);
            for (int s0 = 0; s0 < total; s0 += 512)
            {
                buf.clear();
                if (s0 < loudSamples)
                {
                    // Loud constant dry input keeps the ducker engaged
                    for (int n = 0; n < 512; ++n)
                    {
                        buf.setSample(0, n, 0.8f);
                        buf.setSample(1, n, 0.8f);
                    }
                    if (s0 == 0)
                        buf.setSample(0, 0, 1.0f);
                }
                proc.processBlock(buf, midi);
                for (int n = 0; n < buf.getNumSamples(); ++n)
                {
                    const int idx = s0 + n;
                    if (idx < winFrom || idx >= winTo)
                        continue;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float v = buf.getSample(ch, n);
                        CHECK(std::isfinite(v));
                        energy += static_cast<double>(v) * v;
                    }
                }
            }
            return energy;
        };
        const double single = duckReturnEnergy(0.0f);
        const double twoStage = duckReturnEnergy(1.0f);
        std::cout << "  duck return energy: Single=" << single << " 2-Stage=" << twoStage << "\n";
        CHECK(twoStage < 0.7 * single);
    }

    std::cout << "  [OK] v1.3.0: all new params, Freeze, Decay Sync, Early Refl, 2-Stage Duck\n";
}

void testUserIrFile()
{
    // Write a small test IR WAV (0.5 s decaying noise) to the temp directory
    juce::File irFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("sdverb_test_ir.wav");
    {
        juce::AudioBuffer<float> data(2, 22050);
        for (int n = 0; n < 22050; ++n)
        {
            const float env = std::pow(10.0f, -3.0f * static_cast<float>(n) / 22050.0f);
            const float noise = static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX) * 2.0f - 1.0f;
            data.setSample(0, n, noise * env * 0.5f);
            data.setSample(1, n, noise * env * 0.5f);
        }
        juce::WavAudioFormat wavFormat;
        std::unique_ptr<juce::FileOutputStream> outStream(irFile.createOutputStream());
        CHECK(outStream != nullptr);
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wavFormat.createWriterFor(outStream.release(), 44100.0, 2, 16, {}, 0));
        CHECK(writer != nullptr);
        CHECK(writer->writeFromAudioSampleBuffer(data, 0, data.getNumSamples()));
    }

    SDVerbAudioProcessor proc;
    CHECK(proc.loadUserIrFile(irFile));
    CHECK(proc.hasUserIr());
    CHECK(proc.getCurrentIrDisplayName() == irFile.getFileName());
    CHECK(proc.getUserIrPath() == irFile.getFullPathName());
    checkNear(getPlain(proc, "ir_select"), 3.0f, 0.5f, "ir_select User File");

    // The user IR convolves: finite, non-zero output
    setParam(proc, "algo", 6.0f);
    setParam(proc, "size", 100.0f);
    setParam(proc, "decay", 2.0f);
    setParam(proc, "mix", 100.0f);
    setParam(proc, "gate_enabled", 0.0f);
    setParam(proc, "duck_amount", 0.0f);
    setParam(proc, "predelay", 0.0f);
    proc.prepareToPlay(kSampleRate, 512);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double energy = 0.0;
    const int total = static_cast<int>(2.0 * kSampleRate);
    for (int s = 0; s < total; s += 512)
    {
        buf.clear();
        if (s == 0)
            buf.setSample(0, 0, 1.0f);
        proc.processBlock(buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int n = 0; n < 512; ++n)
            {
                const float v = buf.getSample(ch, n);
                CHECK(std::isfinite(v));
                energy += static_cast<double>(v) * v;
            }
    }
    CHECK(energy > 1.0e-6);

    // Loading a missing file fails and keeps the previous IR
    CHECK(!proc.loadUserIrFile(juce::File("/nonexistent/sdverb_ir.wav")));
    CHECK(proc.hasUserIr());
    CHECK(proc.getUserIrPath() == irFile.getFullPathName());

    // State round-trip keeps the user IR path
    juce::MemoryBlock state;
    proc.getStateInformation(state);
    {
        SDVerbAudioProcessor restored;
        restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        CHECK(restored.hasUserIr());
        CHECK(restored.getUserIrPath() == irFile.getFullPathName());
        checkNear(getPlain(restored, "ir_select"), 3.0f, 0.5f, "restored ir_select");
    }

    // A saved path that no longer exists falls back to the built-in Hall IR
    {
        std::unique_ptr<juce::XmlElement> xml(
            juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize())));
        CHECK(xml != nullptr);
        xml->setAttribute("userIrPath", "/nonexistent/sdverb_ir.wav");
        juce::MemoryBlock state2;
        juce::AudioProcessor::copyXmlToBinary(*xml, state2);

        SDVerbAudioProcessor restored;
        restored.setStateInformation(state2.getData(), static_cast<int>(state2.getSize()));
        CHECK(!restored.hasUserIr());
        checkNear(getPlain(restored, "ir_select"), 2.0f, 0.5f, "ir_select fallback to Hall");
        restored.prepareToPlay(kSampleRate, 512);
        buf.clear();
        buf.setSample(0, 0, 1.0f);
        restored.processBlock(buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int n = 0; n < 512; ++n)
                CHECK(std::isfinite(buf.getSample(ch, n)));
    }

    irFile.deleteFile();
    std::cout << "  [OK] user IR file load, state round-trip, missing-file fallback to Hall\n";
}

void testV131Performance()
{
    // v1.3.1 Freeze exhaustion: impulse, Freeze on at 0.1 s, then 60 s of
    // silence. The frozen tail (30 s decay) falls below -90 dBFS after
    // ~45 s, so the exhaustion flag must be set by 60 s and the last
    // second must be silent. Turning Freeze off and feeding a new impulse
    // must bring the tail back (the core is not left broken).
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "algo", 0.0f);
        setParam(proc, "mix", 100.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 0.0f);
        setParam(proc, "decay", 0.8f);
        setParam(proc, "size", 50.0f);
        setParam(proc, "damping", 0.0f);
        setParam(proc, "lofi_enabled", 0.0f);
        setParam(proc, "predelay", 0.0f);
        setParam(proc, "freeze", 0.0f);
        proc.prepareToPlay(kSampleRate, 512);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        double lastSecondEnergy = 0.0;
        const int total = static_cast<int>(60.0 * kSampleRate);
        for (int s0 = 0; s0 < total; s0 += 512)
        {
            buf.clear();
            if (s0 == 0)
                buf.setSample(0, 0, 1.0f);
            if (s0 >= static_cast<int>(0.1 * kSampleRate)
                && s0 < static_cast<int>(0.1 * kSampleRate) + 512)
                setParam(proc, "freeze", 1.0f);
            proc.processBlock(buf, midi);
            if (s0 >= total - static_cast<int>(kSampleRate))
            {
                for (int n = 0; n < buf.getNumSamples(); ++n)
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float v = buf.getSample(ch, n);
                        CHECK(std::isfinite(v));
                        lastSecondEnergy += static_cast<double>(v) * v;
                    }
            }
        }
        std::cout << "  freeze exhaustion: exhausted=" << proc.isFreezeTailExhausted()
                  << " last-second energy=" << lastSecondEnergy << "\n";
        CHECK(proc.isFreezeTailExhausted());
        CHECK(lastSecondEnergy < 1.0e-10);

        // Freeze off + a new impulse: the tail comes back
        setParam(proc, "freeze", 0.0f);
        double energy = 0.0;
        for (int s0 = 0; s0 < static_cast<int>(kSampleRate); s0 += 512)
        {
            buf.clear();
            if (s0 == 0)
                buf.setSample(0, 0, 1.0f);
            proc.processBlock(buf, midi);
            for (int n = 0; n < buf.getNumSamples(); ++n)
            {
                const int idx = s0 + n;
                if (idx < static_cast<int>(0.5 * kSampleRate))
                    continue;
                for (int ch = 0; ch < 2; ++ch)
                    energy += static_cast<double>(buf.getSample(ch, n)) * buf.getSample(ch, n);
            }
        }
        CHECK(energy > 1.0e-6);
    }

    // v1.3.1 user IR cap: a 4 s IR file must be truncated to ~2 s at load.
    // Behavioural check: the convolved tail must end well before 4 s.
    {
        juce::File irFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                .getChildFile("sdverb_test_ir_4s.wav");
        {
            juce::AudioBuffer<float> data(2, 176400); // 4 s at 44.1 kHz
            for (int n = 0; n < 176400; ++n)
            {
                const float env = std::pow(10.0f, -3.0f * static_cast<float>(n) / 176400.0f);
                const float noise = static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX) * 2.0f - 1.0f;
                data.setSample(0, n, noise * env * 0.5f);
                data.setSample(1, n, noise * env * 0.5f);
            }
            juce::WavAudioFormat wavFormat;
            std::unique_ptr<juce::FileOutputStream> outStream(irFile.createOutputStream());
            CHECK(outStream != nullptr);
            std::unique_ptr<juce::AudioFormatWriter> writer(
                wavFormat.createWriterFor(outStream.release(), 44100.0, 2, 16, {}, 0));
            CHECK(writer != nullptr);
            CHECK(writer->writeFromAudioSampleBuffer(data, 0, data.getNumSamples()));
        }

        SDVerbAudioProcessor proc;
        CHECK(proc.loadUserIrFile(irFile));
        setParam(proc, "algo", 6.0f);
        setParam(proc, "size", 100.0f);
        setParam(proc, "decay", 5.0f);
        setParam(proc, "mix", 100.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 0.0f);
        setParam(proc, "predelay", 0.0f);
        proc.prepareToPlay(kSampleRate, 512);
        const int irSize = proc.getCurrentIrSizeSamples();
        std::cout << "  user IR 4 s file: loaded IR size=" << irSize << " samples\n";
        CHECK(irSize > 0);
        CHECK(irSize < static_cast<int>(2.5 * kSampleRate));

        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        int lastAbove80dB = -1;
        const int total = static_cast<int>(4.0 * kSampleRate);
        for (int s = 0; s < total; s += 512)
        {
            buf.clear();
            if (s == 0)
                buf.setSample(0, 0, 1.0f);
            proc.processBlock(buf, midi);
            for (int n = 0; n < buf.getNumSamples(); ++n)
            {
                const int idx = s + n;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float v = buf.getSample(ch, n);
                    CHECK(std::isfinite(v));
                    if (std::abs(v) > 1.0e-4f)
                        lastAbove80dB = idx;
                }
            }
        }
        std::cout << "  user IR tail: last above -80 dB at " << lastAbove80dB << " samples\n";
        CHECK(lastAbove80dB > 0);
        CHECK(lastAbove80dB < static_cast<int>(2.5 * kSampleRate));
        irFile.deleteFile();
    }

    // v1.3.1 processor timing (informational only: printed, not asserted,
    // so CI load cannot flake the suite; the DSP test carries the timing
    // assertions). 10 s of audio, defaults vs every v1.3.0 feature on.
    {
        auto runTimed = [](bool allFeaturesOn)
        {
            SDVerbAudioProcessor proc;
            setParam(proc, "algo", 0.0f);
            setParam(proc, "mix", 100.0f);
            setParam(proc, "gate_enabled", 0.0f);
            setParam(proc, "duck_amount", allFeaturesOn ? 50.0f : 0.0f);
            setParam(proc, "decay", 0.8f);
            setParam(proc, "size", 50.0f);
            setParam(proc, "damping", 40.0f);
            setParam(proc, "lofi_enabled", 0.0f);
            setParam(proc, "predelay", 0.0f);
            setParam(proc, "width", 100.0f);
            if (allFeaturesOn)
            {
                setParam(proc, "mod_depth", 0.0f);
                setParam(proc, "wet_hpf", 200.0f);
                setParam(proc, "wet_lpf", 8000.0f);
                setParam(proc, "wet_mid", -6.0f);
                setParam(proc, "er_amount", 50.0f);
                setParam(proc, "lr_delay", 20.0f);
                setParam(proc, "duck_mode", 1.0f);
            }
            proc.prepareToPlay(kSampleRate, 512);
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            for (int n = 0; n < 512; ++n)
            {
                buf.setSample(0, n, 0.3f * std::sin(6.283185307179586f * 440.0f * n / 44100.0f));
                buf.setSample(1, n, 0.3f * std::sin(6.283185307179586f * 440.0f * n / 44100.0f));
            }
            const auto t0 = std::chrono::steady_clock::now();
            const int total = static_cast<int>(10.0 * kSampleRate);
            double sink = 0.0;
            for (int s0 = 0; s0 < total; s0 += 512)
            {
                proc.processBlock(buf, midi);
                sink += buf.getSample(0, 0) + buf.getSample(1, 0);
            }
            const auto t1 = std::chrono::steady_clock::now();
            volatile double keep = sink;
            (void)keep;
            return std::chrono::duration<double, std::milli>(t1 - t0).count();
        };
        const double defaultsMs = runTimed(false);
        const double allOnMs = runTimed(true);
        std::cout << "  processor 10 s: defaults=" << defaultsMs
                  << " ms all-features-on=" << allOnMs << " ms\n";
    }

    std::cout << "  [OK] v1.3.1: Freeze exhaustion, user IR 2 s cap, processor timing\n";
}

void testV132Fixes()
{
    // M1: Manual BPM takes effect in the very next block after the knob
    // moves (was ~240 blocks / ~2.6 s at 512 samples in the FDN path)
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "bpm_host", 0.0f);
        setParam(proc, "bpm_manual", 120.0f);
        proc.prepareToPlay(kSampleRate, 512);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        buf.clear();
        proc.processBlock(buf, midi);
        checkNear(static_cast<float>(proc.getLastKnownBpm()), 120.0f, 0.5f, "manual BPM 120 after prepare");

        setParam(proc, "bpm_manual", 60.0f);
        buf.clear();
        proc.processBlock(buf, midi);
        std::cout << "  manual BPM after one block at 60 BPM: " << proc.getLastKnownBpm() << "\n";
        checkNear(static_cast<float>(proc.getLastKnownBpm()), 60.0f, 0.5f, "M1: manual BPM 60 in next block");
    }

    // L1: synced pre-delay tail at 60 BPM, 1/2 note = 2000 ms
    // (was clamped to 500 ms, tail would have been 1.4 s)
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "decay", 0.8f);
        setParam(proc, "pdly_sync", 1.0f);
        setParam(proc, "pdly_rate", 7.0f); // 1/2
        setParam(proc, "bpm_host", 0.0f);
        setParam(proc, "bpm_manual", 60.0f);
        proc.prepareToPlay(kSampleRate, 512);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        buf.clear();
        proc.processBlock(buf, midi); // updates lastBpmAtomic to 60
        std::cout << "  tail at 60 BPM 1/2: " << proc.getTailLengthSeconds() << " s\n";
        checkNear(static_cast<float>(proc.getTailLengthSeconds()), 2.9f, 0.02f,
                  "L1: tail = 0.8 decay + 2.0 pre-delay + 0.1");
    }

    // L4: loadUserIrFile must not notify the host on the restore path
    // (notifyHost=false), but must notify on the user-action path
    {
        juce::File irFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                .getChildFile("sdverb_test_ir_v132.wav");
        {
            juce::AudioBuffer<float> data(2, 22050);
            for (int n = 0; n < 22050; ++n)
            {
                const float env = std::pow(10.0f, -3.0f * static_cast<float>(n) / 22050.0f);
                const float noise = static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX) * 2.0f - 1.0f;
                data.setSample(0, n, noise * env * 0.5f);
                data.setSample(1, n, noise * env * 0.5f);
            }
            juce::WavAudioFormat wavFormat;
            std::unique_ptr<juce::FileOutputStream> outStream(irFile.createOutputStream());
            CHECK(outStream != nullptr);
            std::unique_ptr<juce::AudioFormatWriter> writer(
                wavFormat.createWriterFor(outStream.release(), 44100.0, 2, 16, {}, 0));
            CHECK(writer != nullptr);
            CHECK(writer->writeFromAudioSampleBuffer(data, 0, data.getNumSamples()));
        }

        SDVerbAudioProcessor proc;
        ParamChangeCounter counter;
        counter.watchedIndex = proc.getAPVTS().getParameter("ir_select")->getParameterIndex();
        proc.addListener(&counter);

        // Restore path: no host notification for ir_select
        setParam(proc, "ir_select", 0.0f);
        counter.count = 0;
        CHECK(proc.loadUserIrFile(irFile, false));
        checkNear(getPlain(proc, "ir_select"), 3.0f, 0.5f, "restore path selects User File");
        CHECK(counter.count == 0);

        // User-action path: the host is notified
        setParam(proc, "ir_select", 0.0f);
        counter.count = 0;
        CHECK(proc.loadUserIrFile(irFile));
        checkNear(getPlain(proc, "ir_select"), 3.0f, 0.5f, "user path selects User File");
        CHECK(counter.count >= 1);

        proc.removeListener(&counter);
        irFile.deleteFile();
        std::cout << "  [OK] L4: restore path silent, user path notifies host\n";
    }

    std::cout << "  [OK] v1.3.2: M1 immediate Manual BPM, L1 2000 ms pre-delay cap, L4 silent restore\n";
}

// --- v1.4.0 "light 4" tests -------------------------------------------

struct BurstResult
{
    float peak = 0.0f;
    double rms = 0.0;
};

// Runs `seconds` of a constant level through the processor with the
// given parameter overrides (applied before prepareToPlay) and measures
// the peak / RMS of the last half of the output.
BurstResult runConstantBurst(const std::vector<std::pair<const char*, float>>& overrides,
                             float level, float seconds)
{
    SDVerbAudioProcessor proc;
    for (const auto& [id, v] : overrides)
        setParam(proc, id, v);
    proc.prepareToPlay(kSampleRate, 512);

    juce::AudioBuffer<float> buf(2, 512);
    const int total = static_cast<int>(seconds * kSampleRate);
    const int measureFrom = total / 2;
    float peak = 0.0f;
    double sumSq = 0.0;
    int count = 0;
    int done = 0;
    while (done < total)
    {
        const int n = std::min(512, total - done);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < n; ++i)
                buf.setSample(ch, i, level);
        juce::MidiBuffer midi;
        proc.processBlock(buf, midi);
        if (done + n > measureFrom)
        {
            const int start = std::max(0, measureFrom - done);
            for (int ch = 0; ch < 2; ++ch)
            {
                for (int i = start; i < n; ++i)
                {
                    const float s = buf.getSample(ch, i);
                    peak = std::max(peak, std::abs(s));
                    sumSq += static_cast<double>(s) * s;
                    ++count;
                }
            }
        }
        done += n;
    }
    BurstResult r;
    r.peak = peak;
    r.rms = std::sqrt(sumSq / std::max(1, count));
    proc.releaseResources();
    return r;
}

void testV140OutputLimiterGain()
{
    const float kCeiling = 0.977237f; // -0.2 dBFS
    // Mix 0%: the output is the dry signal, so the limiter is tested
    // on a plain constant level.
    {
        const auto r = runConstantBurst({ { "mix", 0.0f }, { "out_limit", 1.0f } }, 1.2f, 1.0f);
        CHECK(r.peak <= kCeiling + 1e-3f);
        std::cout << "  limiter ON, 1.2 DC -> peak=" << r.peak << " (ceiling " << kCeiling << ")\n";
    }
    {
        const auto r = runConstantBurst({ { "mix", 0.0f }, { "out_limit", 0.0f } }, 1.2f, 1.0f);
        CHECK(std::abs(r.peak - 1.2f) < 0.01f);
        std::cout << "  limiter OFF, 1.2 DC -> peak=" << r.peak << "\n";
    }
    // Output gain +12 dB on a 0.5 DC signal would reach 1.99 without
    // the limiter; with it, the output is clamped at the ceiling.
    {
        const auto r = runConstantBurst({ { "mix", 0.0f }, { "out_gain", 12.0f }, { "out_limit", 1.0f } }, 0.5f, 1.0f);
        CHECK(r.peak <= kCeiling + 1e-3f);
        std::cout << "  out_gain +12dB + limiter, 0.5 DC -> peak=" << r.peak << "\n";
    }
    {
        const auto r = runConstantBurst({ { "mix", 0.0f }, { "out_gain", 12.0f }, { "out_limit", 0.0f } }, 0.5f, 1.0f);
        CHECK(std::abs(r.peak - 0.5f * 3.9810717f) < 0.02f);
        std::cout << "  out_gain +12dB, limiter OFF, 0.5 DC -> peak=" << r.peak << "\n";
    }
    // Output gain -24 dB scales the signal down
    {
        const auto r = runConstantBurst({ { "mix", 0.0f }, { "out_gain", -24.0f } }, 0.5f, 1.0f);
        CHECK(std::abs(r.peak - 0.5f * 0.0630957f) < 0.002f);
        std::cout << "  out_gain -24dB, 0.5 DC -> peak=" << r.peak << "\n";
    }

    std::cout << "  [OK] v1.4.0 output limiter clamps at -0.2 dBFS, output gain -24..+12 dB\n";
}

// Impulse window energy through the full processor, with the given
// parameter overrides. The ER contribution is isolated by comparing
// er_balance 0% against 100%. Runs at 48 kHz so all ER tap delays
// (5/11/19/29 ms, and their 0.5x / 2.0x scalings) land on integer
// sample positions; at 44.1 kHz the fractional delays split an
// impulse across two samples and the energy comparison between sizes
// becomes unreliable (see V140Light4Test).
double runImpulseWindowEnergyV140(const std::vector<std::pair<const char*, float>>& overrides,
                                  float t0Ms, float t1Ms)
{
    constexpr double kRate = 48000.0;
    SDVerbAudioProcessor proc;
    for (const auto& [id, v] : overrides)
        setParam(proc, id, v);
    proc.prepareToPlay(kRate, 512);

    juce::AudioBuffer<float> buf(2, 512);
    const int total = static_cast<int>(0.5 * kRate);
    double energy = 0.0;
    int done = 0;
    while (done < total)
    {
        const int n = std::min(512, total - done);
        buf.clear();
        if (done == 0)
        {
            buf.setSample(0, 0, 1.0f);
            buf.setSample(1, 0, 1.0f);
        }
        juce::MidiBuffer midi;
        proc.processBlock(buf, midi);
        for (int i = 0; i < n; ++i)
        {
            const float tMs = static_cast<float>(done + i) / static_cast<float>(kRate) * 1000.0f;
            if (tMs >= t0Ms && tMs < t1Ms)
            {
                const float l = buf.getSample(0, i);
                const float r = buf.getSample(1, i);
                energy += static_cast<double>(l) * l + static_cast<double>(r) * r;
            }
        }
        done += n;
    }
    proc.releaseResources();
    return energy;
}

void testV140ErBalanceSize()
{
    const std::vector<std::pair<const char*, float>> base = {
        { "algo", 0.0f }, { "mix", 100.0f }, { "decay", 0.8f }, { "size", 50.0f },
        { "damping", 0.0f }, { "er_amount", 100.0f }, { "predelay", 0.0f },
    };
    auto with = [&base](const std::vector<std::pair<const char*, float>>& extra)
    {
        auto v = base;
        v.insert(v.end(), extra.begin(), extra.end());
        return v;
    };

    // ER contribution = balance 100% minus balance 0% (same FDN tail)
    const double early0 = runImpulseWindowEnergyV140(with({ { "er_balance", 0.0f }, { "er_size", 1.0f } }), 0.0f, 35.0f);
    const double early100 = runImpulseWindowEnergyV140(with({ { "er_balance", 100.0f }, { "er_size", 1.0f } }), 0.0f, 35.0f);
    const double erEarly1 = early100 - early0;
    CHECK(erEarly1 > 0.0);
    std::cout << "  ER size 1.0, early window: balance 0=" << early0 << " 100=" << early100 << "\n";

    const double late0 = runImpulseWindowEnergyV140(with({ { "er_balance", 0.0f }, { "er_size", 1.0f } }), 35.0f, 100.0f);
    const double late100 = runImpulseWindowEnergyV140(with({ { "er_balance", 100.0f }, { "er_size", 1.0f } }), 35.0f, 100.0f);
    const double erLate1 = late100 - late0;
    // Size 1.0: all taps (5/11/19/29 ms) are inside the early window
    CHECK(erLate1 <= 0.01 * std::max(1.0, erEarly1));

    // Size 2.0: taps at 10/22/38/58 ms move energy into the late window
    const double early0b = runImpulseWindowEnergyV140(with({ { "er_balance", 0.0f }, { "er_size", 2.0f } }), 0.0f, 35.0f);
    const double early100b = runImpulseWindowEnergyV140(with({ { "er_balance", 100.0f }, { "er_size", 2.0f } }), 0.0f, 35.0f);
    const double erEarly2 = early100b - early0b;
    const double late0b = runImpulseWindowEnergyV140(with({ { "er_balance", 0.0f }, { "er_size", 2.0f } }), 35.0f, 100.0f);
    const double late100b = runImpulseWindowEnergyV140(with({ { "er_balance", 100.0f }, { "er_size", 2.0f } }), 35.0f, 100.0f);
    const double erLate2 = late100b - late0b;
    CHECK(erEarly2 < erEarly1);
    CHECK(erLate2 > 0.0);
    std::cout << "  ER size 2.0, early ER=" << erEarly2 << " late ER=" << erLate2 << "\n";

    std::cout << "  [OK] v1.4.0 ER balance / size change the ER amount and timing\n";
}

void testV140AbMixLock()
{
    SDVerbAudioProcessor proc;
    proc.prepareToPlay(kSampleRate, 512);

    // First click on a never-stored slot: recalling B before either
    // slot was stored must switch to B (seeding it with the current
    // state), not stay on A. The editor flow is storeAbSlot(0) then
    // recallAbSlot(1); the old early return in recallAbSlot left
    // abActiveSlot at 0 and the editor timer forced the button
    // display back to A.
    CHECK(!proc.hasAbSlot(0) && !proc.hasAbSlot(1));
    CHECK(proc.getAbActiveSlot() == 0);
    setParam(proc, "mix", 42.0f);
    proc.storeAbSlot(0);
    proc.recallAbSlot(1);
    CHECK(proc.getAbActiveSlot() == 1);
    CHECK(proc.hasAbSlot(1));
    checkNear(getPlain(proc, "mix"), 42.0f, 0.02f, "A/B first B click keeps current state");
    // Symmetric: recalling a never-stored A from a fresh processor
    {
        SDVerbAudioProcessor fresh;
        fresh.prepareToPlay(kSampleRate, 512);
        fresh.storeAbSlot(1);
        fresh.recallAbSlot(0);
        CHECK(fresh.getAbActiveSlot() == 0);
        CHECK(fresh.hasAbSlot(0));
        fresh.releaseResources();
    }

    setParam(proc, "mix", 30.0f);
    setParam(proc, "size", 50.0f);
    proc.storeAbSlot(0);
    setParam(proc, "mix", 80.0f);
    setParam(proc, "size", 70.0f);
    proc.storeAbSlot(1);

    proc.recallAbSlot(0);
    checkNear(getPlain(proc, "mix"), 30.0f, 0.02f, "A/B slot A mix");
    checkNear(getPlain(proc, "size"), 50.0f, 0.02f, "A/B slot A size");
    proc.recallAbSlot(1);
    checkNear(getPlain(proc, "mix"), 80.0f, 0.02f, "A/B slot B mix");
    checkNear(getPlain(proc, "size"), 70.0f, 0.02f, "A/B slot B size");
    CHECK(proc.hasAbSlot(0) && proc.hasAbSlot(1));

    // Mix lock: switching presets keeps Mix, changes the rest
    setParam(proc, "mix", 55.0f);
    proc.setMixLock(true);
    proc.applyProgramWithMixLock(0); // Default: mix 30, size 35
    checkNear(getPlain(proc, "mix"), 55.0f, 0.02f, "Mix lock keeps Mix");
    checkNear(getPlain(proc, "size"), 35.0f, 0.02f, "Mix lock still applies preset size");
    proc.setMixLock(false);
    proc.applyProgramWithMixLock(1); // "Cathedral": mix 28
    checkNear(getPlain(proc, "mix"), 28.0f, 0.02f, "Mix lock off applies preset mix");

    proc.releaseResources();
    std::cout << "  [OK] v1.4.0 A/B slots save/recall, Mix lock keeps Mix on preset change\n";
}

void testV140LegacyStateDefaults()
{
    SDVerbAudioProcessor proc;
    proc.prepareToPlay(kSampleRate, 512);

    // Move all new parameters away from their defaults, save the state,
    // then delete the new PARAM entries (as an old saved state would
    // lack them) and restore.
    setParam(proc, "duck_thresh", -10.0f);
    setParam(proc, "duck_ratio", 5.0f);
    setParam(proc, "duck_release", 200.0f);
    setParam(proc, "out_gain", 6.0f);
    setParam(proc, "out_limit", 0.0f);
    setParam(proc, "er_balance", 80.0f);
    setParam(proc, "er_size", 1.5f);

    juce::MemoryBlock mb;
    proc.getStateInformation(mb);
    std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(mb.getData(), static_cast<int>(mb.getSize())));
    CHECK(xml != nullptr);
    static const char* kNewIds[] = { "duck_thresh", "duck_ratio", "duck_release", "out_gain",
                                     "out_limit", "er_balance", "er_size" };
    for (const char* id : kNewIds)
    {
        if (auto* el = xml->getChildByAttribute("id", id))
            xml->removeChildElement(el, true);
    }
    juce::MemoryBlock mb2;
    juce::AudioProcessor::copyXmlToBinary(*xml, mb2);
    proc.setStateInformation(mb2.getData(), static_cast<int>(mb2.getSize()));

    checkNear(getPlain(proc, "duck_thresh"), -36.0f, 0.02f, "legacy duck_thresh default");
    checkNear(getPlain(proc, "duck_ratio"), 1.0f, 0.02f, "legacy duck_ratio default");
    checkNear(getPlain(proc, "duck_release"), 80.0f, 0.02f, "legacy duck_release default");
    checkNear(getPlain(proc, "out_gain"), 0.0f, 0.02f, "legacy out_gain default");
    checkNear(getPlain(proc, "out_limit"), 1.0f, 0.5f, "legacy out_limit default");
    checkNear(getPlain(proc, "er_balance"), 50.0f, 0.02f, "legacy er_balance default");
    checkNear(getPlain(proc, "er_size"), 1.0f, 0.02f, "legacy er_size default");

    proc.releaseResources();
    std::cout << "  [OK] v1.4.0 legacy state without new parameters restores defaults\n";
}

// Noise-burst peak/RMS through the processor, used to check that the
// new parameters at their defaults leave the sound unchanged.
BurstResult runNoiseBurstV140(const std::vector<std::pair<const char*, float>>& overrides)
{
    SDVerbAudioProcessor proc;
    for (const auto& [id, v] : overrides)
        setParam(proc, id, v);
    proc.prepareToPlay(kSampleRate, 512);

    std::mt19937 rng(12345);
    std::uniform_real_distribution<float> dist(-0.5f, 0.5f);
    juce::AudioBuffer<float> buf(2, 512);
    const int total = static_cast<int>(2.0 * kSampleRate);
    float peak = 0.0f;
    double sumSq = 0.0;
    int count = 0;
    int done = 0;
    while (done < total)
    {
        const int n = std::min(512, total - done);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < n; ++i)
                buf.setSample(ch, i, dist(rng));
        juce::MidiBuffer midi;
        proc.processBlock(buf, midi);
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < n; ++i)
            {
                const float s = buf.getSample(ch, i);
                peak = std::max(peak, std::abs(s));
                sumSq += static_cast<double>(s) * s;
                ++count;
            }
        }
        done += n;
    }
    proc.releaseResources();
    BurstResult r;
    r.peak = peak;
    r.rms = std::sqrt(sumSq / std::max(1, count));
    return r;
}

void testV140PresetSoundUnchanged()
{
    const std::vector<std::pair<const char*, float>> base = {
        { "algo", 0.0f }, { "mix", 100.0f }, { "decay", 0.8f }, { "size", 50.0f },
        { "damping", 0.0f }, { "er_amount", 50.0f }, { "predelay", 0.0f },
    };
    const auto plain = runNoiseBurstV140(base);
    std::vector<std::pair<const char*, float>> withDefaults = base;
    withDefaults.insert(withDefaults.end(), {
        { "duck_thresh", -36.0f }, { "duck_ratio", 1.0f }, { "duck_release", 80.0f },
        { "out_gain", 0.0f }, { "out_limit", 1.0f }, { "er_balance", 50.0f }, { "er_size", 1.0f },
    });
    const auto withNew = runNoiseBurstV140(withDefaults);
    std::cout << "  noise burst plain peak=" << plain.peak << " rms=" << plain.rms
              << " | with new params at defaults peak=" << withNew.peak << " rms=" << withNew.rms << "\n";
    CHECK(withNew.peak == plain.peak);
    CHECK(withNew.rms == plain.rms);

    // Same check through a factory preset: two fresh processors, both
    // on the Default preset, one with the new parameters explicitly at
    // their defaults, must produce identical output for the same input.
    // (Fresh processors: re-applying a preset on the same processor
    // would leave the first run's tail in the delay lines.)
    const auto runDefaultPreset = [](const std::vector<std::pair<const char*, float>>& extra)
    {
        SDVerbAudioProcessor proc;
        proc.prepareToPlay(kSampleRate, 512);
        proc.setCurrentProgram(0);
        for (const auto& [id, v] : extra)
            setParam(proc, id, v);
        std::mt19937 rng(12345);
        std::uniform_real_distribution<float> dist(-0.5f, 0.5f);
        juce::AudioBuffer<float> buf(2, 512);
        const int total = static_cast<int>(2.0 * kSampleRate);
        float peak = 0.0f;
        double sumSq = 0.0;
        int count = 0;
        int done = 0;
        while (done < total)
        {
            const int n = std::min(512, total - done);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                    buf.setSample(ch, i, dist(rng));
            juce::MidiBuffer midi;
            proc.processBlock(buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                {
                    const float s = buf.getSample(ch, i);
                    peak = std::max(peak, std::abs(s));
                    sumSq += static_cast<double>(s) * s;
                    ++count;
                }
            done += n;
        }
        proc.releaseResources();
        BurstResult r;
        r.peak = peak;
        r.rms = std::sqrt(sumSq / std::max(1, count));
        return r;
    };
    const auto p1 = runDefaultPreset({});
    const auto p2 = runDefaultPreset({
        { "duck_thresh", -36.0f }, { "duck_ratio", 1.0f }, { "duck_release", 80.0f },
        { "out_gain", 0.0f }, { "out_limit", 1.0f }, { "er_balance", 50.0f }, { "er_size", 1.0f },
    });
    std::cout << "  Default preset noise peak=" << p1.peak << " rms=" << p1.rms
              << " | with new params at defaults peak=" << p2.peak << " rms=" << p2.rms << "\n";
    CHECK(p2.peak == p1.peak);
    CHECK(p2.rms == p1.rms);

    std::cout << "  [OK] v1.4.0 existing presets sound unchanged at defaults\n";
}

// Time a processBlock run over `seconds` of noise (or silence) and
// return the elapsed milliseconds.
double timeProcessV140(const std::vector<std::pair<const char*, float>>& overrides,
                       float seconds, bool silence)
{
    SDVerbAudioProcessor proc;
    for (const auto& [id, v] : overrides)
        setParam(proc, id, v);
    proc.prepareToPlay(kSampleRate, 512);

    std::mt19937 rng(999);
    std::uniform_real_distribution<float> dist(-0.5f, 0.5f);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    const int total = static_cast<int>(seconds * kSampleRate);
    // Warm up (smoothers, caches) outside the measurement
    {
        const int n = 512;
        buf.clear();
        proc.processBlock(buf, midi);
    }
    const auto t0 = std::chrono::steady_clock::now();
    int done = 0;
    while (done < total)
    {
        const int n = std::min(512, total - done);
        if (silence)
            buf.clear();
        else
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                    buf.setSample(ch, i, dist(rng));
        proc.processBlock(buf, midi);
        done += n;
    }
    const auto t1 = std::chrono::steady_clock::now();
    proc.releaseResources();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
}

void testV140Cpu()
{
    const std::vector<std::pair<const char*, float>> base = {
        { "algo", 0.0f }, { "mix", 100.0f }, { "decay", 0.8f }, { "size", 50.0f },
        { "damping", 0.0f }, { "er_amount", 50.0f },
    };
    const double msDefault = timeProcessV140(base, 5.0f, false);
    std::vector<std::pair<const char*, float>> active = base;
    active.insert(active.end(), {
        { "duck_amount", 50.0f }, { "duck_thresh", -20.0f }, { "duck_ratio", 5.0f },
        { "duck_release", 200.0f }, { "er_balance", 80.0f }, { "er_size", 1.5f },
        { "out_gain", 6.0f }, { "width", 150.0f },
    });
    const double msActive = timeProcessV140(active, 5.0f, false);
    const double msSilence = timeProcessV140(base, 5.0f, true);
    std::cout << "  CPU DENSE 5 s noise: defaults=" << msDefault << " ms, new features active="
              << msActive << " ms, silence=" << msSilence << " ms\n";
    // Ratio assertions only for the timing (like the v1.3.1 test, which
    // prints without asserting): absolute wall-clock bounds flake under
    // load on a shared machine. Silence must still be faster than noise
    // (the tail-silence fast path is intact).
    CHECK(msActive < 2.0 * msDefault);
    CHECK(msSilence < msDefault);
    CHECK(msDefault < 400.0); // sanity bound only

    std::cout << "  [OK] v1.4.0 CPU overhead of the new features is small, silence fast path intact\n";
}

void testV150DefaultsRanges()
{
    SDVerbAudioProcessor proc;
    proc.prepareToPlay(kSampleRate, 512);
    auto& apvts = proc.getAPVTS();
    auto checkRange = [&](const char* id, float defVal, float minVal, float maxVal)
    {
        auto* p = apvts.getParameter(id);
        CHECK(p != nullptr);
        checkNear(getPlain(proc, id), defVal, 0.001f, id);
        checkNear(p->convertFrom0to1(0.0f), minVal, 0.001f, id);
        checkNear(p->convertFrom0to1(1.0f), maxVal, 0.001f, id);
    };
    checkRange("decay_low", 1.0f, 0.25f, 4.0f);
    checkRange("decay_mid", 1.0f, 0.25f, 4.0f);
    checkRange("decay_high", 1.0f, 0.25f, 4.0f);
    checkRange("mod_rate", 0.3f, 0.05f, 10.0f);
    checkRange("diffusion", 100.0f, 0.0f, 100.0f);
    checkRange("decay", 0.8f, 0.05f, 10.0f); // range extended in v1.5.0
    // tail_mode: 3 choices, default NORMAL (index 0)
    auto* tailParam = apvts.getParameter("tail_mode");
    CHECK(tailParam != nullptr);
    checkNear(getPlain(proc, "tail_mode"), 0.0f, 0.001f, "tail_mode default");
    auto* tailChoice = dynamic_cast<juce::AudioParameterChoice*>(tailParam);
    CHECK(tailChoice != nullptr);
    CHECK(tailChoice->choices.size() == 3);
    // algo: 9 choices now (CHAMBER / ROOM appended)
    auto* algoParam = dynamic_cast<juce::AudioParameterChoice*>(apvts.getParameter("algo"));
    CHECK(algoParam != nullptr);
    CHECK(algoParam->choices.size() == 9);
    proc.releaseResources();

    std::cout << "  [OK] v1.5.0 new parameter defaults and ranges\n";
}

void testV150PresetSoundUnchanged()
{
    const std::vector<std::pair<const char*, float>> base = {
        { "algo", 0.0f }, { "mix", 100.0f }, { "decay", 0.8f }, { "size", 50.0f },
        { "damping", 0.0f }, { "er_amount", 50.0f }, { "predelay", 0.0f },
    };
    const auto plain = runNoiseBurstV140(base);
    std::vector<std::pair<const char*, float>> withDefaults = base;
    withDefaults.insert(withDefaults.end(), {
        { "decay_low", 1.0f }, { "decay_mid", 1.0f }, { "decay_high", 1.0f },
        { "mod_rate", 0.3f }, { "diffusion", 100.0f }, { "tail_mode", 0.0f },
    });
    const auto withNew = runNoiseBurstV140(withDefaults);
    std::cout << "  noise burst plain peak=" << plain.peak << " rms=" << plain.rms
              << " | with v1.5.0 params at defaults peak=" << withNew.peak << " rms=" << withNew.rms << "\n";
    CHECK(withNew.peak == plain.peak);
    CHECK(withNew.rms == plain.rms);

    // Same check through a factory preset: the Default preset must
    // sound identical with the new parameters at their defaults.
    const auto runDefaultPreset = [](const std::vector<std::pair<const char*, float>>& extra)
    {
        SDVerbAudioProcessor proc;
        proc.prepareToPlay(kSampleRate, 512);
        proc.setCurrentProgram(0);
        for (const auto& [id, v] : extra)
            setParam(proc, id, v);
        std::mt19937 rng(12345);
        std::uniform_real_distribution<float> dist(-0.5f, 0.5f);
        juce::AudioBuffer<float> buf(2, 512);
        const int total = static_cast<int>(2.0 * kSampleRate);
        float peak = 0.0f;
        double sumSq = 0.0;
        int count = 0;
        int done = 0;
        while (done < total)
        {
            const int n = std::min(512, total - done);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                    buf.setSample(ch, i, dist(rng));
            juce::MidiBuffer midi;
            proc.processBlock(buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                {
                    const float s = buf.getSample(ch, i);
                    peak = std::max(peak, std::abs(s));
                    sumSq += static_cast<double>(s) * s;
                    ++count;
                }
            done += n;
        }
        proc.releaseResources();
        BurstResult r;
        r.peak = peak;
        r.rms = std::sqrt(sumSq / std::max(1, count));
        return r;
    };
    const auto p1 = runDefaultPreset({});
    const auto p2 = runDefaultPreset({
        { "decay_low", 1.0f }, { "decay_mid", 1.0f }, { "decay_high", 1.0f },
        { "mod_rate", 0.3f }, { "diffusion", 100.0f }, { "tail_mode", 0.0f },
    });
    std::cout << "  Default preset noise peak=" << p1.peak << " rms=" << p1.rms
              << " | with v1.5.0 params at defaults peak=" << p2.peak << " rms=" << p2.rms << "\n";
    CHECK(p2.peak == p1.peak);
    CHECK(p2.rms == p1.rms);

    // Every factory preset loads without error and produces finite output
    {
        SDVerbAudioProcessor probe;
        const int numPrograms = probe.getNumPrograms();
        for (int prog = 0; prog < numPrograms; ++prog)
        {
            SDVerbAudioProcessor p;
            p.prepareToPlay(kSampleRate, 512);
            p.setCurrentProgram(prog);
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            buf.clear();
            buf.setSample(0, 0, 1.0f);
            p.processBlock(buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                CHECK(std::isfinite(buf.getSample(ch, 0)));
            p.releaseResources();
        }
    }

    std::cout << "  [OK] v1.5.0 existing presets sound unchanged at defaults\n";
}

void testV150LegacyStateDefaults()
{
    SDVerbAudioProcessor proc;
    proc.prepareToPlay(kSampleRate, 512);

    // Move all new parameters away from their defaults, save the state,
    // then delete the new PARAM entries (as an old saved state would
    // lack them) and restore.
    setParam(proc, "decay_low", 2.0f);
    setParam(proc, "decay_mid", 0.5f);
    setParam(proc, "decay_high", 4.0f);
    setParam(proc, "mod_rate", 5.0f);
    setParam(proc, "diffusion", 20.0f);
    setParam(proc, "tail_mode", 2.0f);

    juce::MemoryBlock mb;
    proc.getStateInformation(mb);
    std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(mb.getData(), static_cast<int>(mb.getSize())));
    CHECK(xml != nullptr);
    static const char* kNewIds[] = { "decay_low", "decay_mid", "decay_high",
                                     "mod_rate", "diffusion", "tail_mode" };
    for (const char* id : kNewIds)
    {
        if (auto* el = xml->getChildByAttribute("id", id))
            xml->removeChildElement(el, true);
    }
    juce::MemoryBlock mb2;
    juce::AudioProcessor::copyXmlToBinary(*xml, mb2);
    proc.setStateInformation(mb2.getData(), static_cast<int>(mb2.getSize()));

    checkNear(getPlain(proc, "decay_low"), 1.0f, 0.02f, "legacy decay_low default");
    checkNear(getPlain(proc, "decay_mid"), 1.0f, 0.02f, "legacy decay_mid default");
    checkNear(getPlain(proc, "decay_high"), 1.0f, 0.02f, "legacy decay_high default");
    checkNear(getPlain(proc, "mod_rate"), 0.3f, 0.02f, "legacy mod_rate default");
    checkNear(getPlain(proc, "diffusion"), 100.0f, 0.02f, "legacy diffusion default");
    checkNear(getPlain(proc, "tail_mode"), 0.0f, 0.5f, "legacy tail_mode default");

    proc.releaseResources();
    std::cout << "  [OK] v1.5.0 legacy state without new parameters restores defaults\n";
}

void testV150DecayOldStateLoads()
{
    // v1.5.0: the Decay range grew from 0.05..5.0 s to 0.05..10.0 s.
    // APVTS states store plain (denormalised) values, so a pre-v1.5.0
    // state holding Decay 0.80 s restores as 0.80 s with no migration.
    // Simulate one: strip the v1.5.0 PARAM entries and set the Decay
    // PARAM to the plain value 0.80.
    SDVerbAudioProcessor proc;
    proc.prepareToPlay(kSampleRate, 512);
    setParam(proc, "decay", 2.0f); // value in the saved state is overwritten below
    juce::MemoryBlock mb;
    proc.getStateInformation(mb);
    std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(mb.getData(), static_cast<int>(mb.getSize())));
    CHECK(xml != nullptr);
    // Strip the v1.5.0 entries to mark this as a pre-v1.5.0 state, and
    // set the Decay PARAM to the plain value 0.80 s
    static const char* kNewIds[] = { "decay_low", "decay_mid", "decay_high",
                                     "mod_rate", "diffusion", "tail_mode" };
    for (const char* id : kNewIds)
    {
        if (auto* el = xml->getChildByAttribute("id", id))
            xml->removeChildElement(el, true);
    }
    if (auto* el = xml->getChildByAttribute("id", "decay"))
        el->setAttribute("value", juce::String(0.8f));
    else
        CHECK(false);
    juce::MemoryBlock mb2;
    juce::AudioProcessor::copyXmlToBinary(*xml, mb2);

    SDVerbAudioProcessor restored;
    restored.prepareToPlay(kSampleRate, 512);
    restored.setStateInformation(mb2.getData(), static_cast<int>(mb2.getSize()));
    checkNear(getPlain(restored, "decay"), 0.8f, 0.02f, "old state decay 0.80 s");
    restored.releaseResources();

    // Control: a state saved by v1.5.0 keeps its Decay value as stored
    // (2.0 s in the new range).
    SDVerbAudioProcessor proc2;
    proc2.prepareToPlay(kSampleRate, 512);
    setParam(proc2, "decay", 2.0f);
    juce::MemoryBlock mb3;
    proc2.getStateInformation(mb3);
    SDVerbAudioProcessor restored2;
    restored2.prepareToPlay(kSampleRate, 512);
    restored2.setStateInformation(mb3.getData(), static_cast<int>(mb3.getSize()));
    checkNear(getPlain(restored2, "decay"), 2.0f, 0.02f, "new state decay 2.0 s kept");
    restored2.releaseResources();
    proc.releaseResources();
    proc2.releaseResources();

    std::cout << "  [OK] v1.5.0 old states load Decay unchanged (plain values)\n";
}

// Last sample index with |x| above `threshold` in a 12 s impulse run
int runImpulseLastAbove(float decaySec, float& peakOut)
{
    SDVerbAudioProcessor proc;
    setParam(proc, "algo", 0.0f);
    setParam(proc, "mix", 100.0f);
    setParam(proc, "decay", decaySec);
    setParam(proc, "size", 50.0f);
    setParam(proc, "damping", 0.0f);
    setParam(proc, "gate_enabled", 0.0f);
    setParam(proc, "duck_amount", 0.0f);
    setParam(proc, "predelay", 0.0f);
    setParam(proc, "pdly_sync", 0.0f);
    setParam(proc, "lofi_enabled", 0.0f);
    setParam(proc, "width", 100.0f);
    proc.prepareToPlay(kSampleRate, 512);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    const int total = static_cast<int>(12.0 * kSampleRate);
    std::vector<float> out;
    out.reserve(static_cast<size_t>(total) * 2);
    for (int s0 = 0; s0 < total; s0 += 512)
    {
        buf.clear();
        if (s0 == 0)
            buf.setSample(0, 0, 1.0f);
        proc.processBlock(buf, midi);
        for (int n = 0; n < 512; ++n)
            for (int ch = 0; ch < 2; ++ch)
            {
                const float v = buf.getSample(ch, n);
                CHECK(std::isfinite(v));
                peak = std::max(peak, std::abs(v));
                out.push_back(v);
            }
    }
    proc.releaseResources();
    peakOut = peak;
    // -60 dB relative to the measured peak: the crossing time scales
    // with Decay (see the caller), but it is NOT the nominal RT60 —
    // the peak measure runs at ~0.6x nominal (see testV150Decay10s).
    const float thresh = peak * 1.0e-3f;
    int last = -1;
    for (int i = 0; i < static_cast<int>(out.size()); ++i)
        if (std::abs(out[i]) > thresh)
            last = i / 2;
    return last;
}

void testV150Decay10s()
{
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "decay", 10.0f);
        setParam(proc, "predelay", 0.0f);
        setParam(proc, "pdly_sync", 0.0f);
        proc.prepareToPlay(kSampleRate, 512);
        checkNear(static_cast<float>(proc.getTailLengthSeconds()), 10.1f, 0.01f, "tail 10 s");
        proc.releaseResources();
    }

    float peak10 = 0.0f, peak5 = 0.0f;
    const int last10 = runImpulseLastAbove(10.0f, peak10);
    const int last5 = runImpulseLastAbove(5.0f, peak5);
    std::cout << "  Decay 10 s: peak=" << peak10 << " last above -60dB rel at " << last10 / kSampleRate << " s\n";
    std::cout << "  Decay 5 s:  peak=" << peak5 << " last above -60dB rel at " << last5 / kSampleRate << " s\n";
    // The peak -60 dB crossing is at ~0.6x the nominal RT60 (measured
    // 5.91 s / 3.09 s here; a DSP-level probe of FdnReverb alone gives
    // 6.18 s / 3.28 s). The EDC RT60 in FdnReverbTest is ~0.9x nominal,
    // so the peak measure simply runs shorter than the energy measure;
    // what the 10 s extension must guarantee is the scaling: the tail
    // at Decay 10 is ~1.9x the tail at Decay 5, and it extends well
    // past the old 5 s cap.
    CHECK(last10 > static_cast<int>(5.0 * kSampleRate));
    CHECK(last10 < static_cast<int>(8.0 * kSampleRate));
    CHECK(last5 > static_cast<int>(2.5 * kSampleRate));
    CHECK(last5 < static_cast<int>(4.0 * kSampleRate));
    CHECK(last10 > last5 + static_cast<int>(2.0 * kSampleRate));

    std::cout << "  [OK] v1.5.0 Decay 10 s produces a ~10 s tail\n";
}

void testV150ChamberRoom()
{
    const double eDense = runImpulseTailEnergy({});
    const double eCham = runImpulseTailEnergy({ { "algo", 7.0f } });
    const double eRoom = runImpulseTailEnergy({ { "algo", 8.0f } });
    std::cout << "  0.5-1 s tail energy: DENSE=" << eDense << " CHAMBER=" << eCham << " ROOM=" << eRoom << "\n";
    CHECK(eDense > 1.0e-6);
    CHECK(eCham > 1.0e-6);
    CHECK(eRoom > 1.0e-6);
    CHECK(std::abs(eCham - eDense) / eDense > 0.01);
    CHECK(std::abs(eRoom - eDense) / eDense > 0.01);

    std::cout << "  [OK] v1.5.0 Chamber / Room sound and differ from DENSE\n";
}

struct BurstWindows
{
    double activeEnergy = 0.0; // 0-0.2 s (dry burst playing)
    double holdEnergy = 0.0;   // 0.25-0.5 s (just after the burst)
    double lateEnergy = 0.0;   // 0.8-1.5 s
    float maxAbs = 0.0f;
    bool allFinite = true;
};

// 0.2 s stereo noise burst, then silence until 2.0 s, through the given
// algorithm and tail mode. Returns the wet energy in three windows.
BurstWindows runBurstTailMode(int tailMode, int algo = 0)
{
    SDVerbAudioProcessor proc;
    setParam(proc, "algo", static_cast<float>(algo));
    setParam(proc, "mix", 100.0f);
    setParam(proc, "decay", 0.8f);
    setParam(proc, "size", 50.0f);
    setParam(proc, "damping", 0.0f);
    setParam(proc, "gate_enabled", 0.0f);
    setParam(proc, "duck_amount", 0.0f);
    setParam(proc, "predelay", 0.0f);
    setParam(proc, "pdly_sync", 0.0f);
    setParam(proc, "lofi_enabled", 0.0f);
    setParam(proc, "width", 100.0f);
    setParam(proc, "tail_mode", static_cast<float>(tailMode));
    proc.prepareToPlay(kSampleRate, 512);
    CHECK(proc.getLatencySamples() == 0);

    std::mt19937 rng(4242);
    std::uniform_real_distribution<float> dist(-0.5f, 0.5f);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    BurstWindows r;
    const int total = static_cast<int>(2.0 * kSampleRate);
    for (int s0 = 0; s0 < total; s0 += 512)
    {
        buf.clear();
        for (int n = 0; n < 512; ++n)
        {
            const int idx = s0 + n;
            if (idx < static_cast<int>(0.2 * kSampleRate))
            {
                buf.setSample(0, n, dist(rng));
                buf.setSample(1, n, dist(rng));
            }
        }
        proc.processBlock(buf, midi);
        for (int n = 0; n < 512; ++n)
        {
            const int idx = s0 + n;
            const double t = static_cast<double>(idx) / kSampleRate;
            for (int ch = 0; ch < 2; ++ch)
            {
                const float v = buf.getSample(ch, n);
                if (!std::isfinite(v))
                    r.allFinite = false;
                r.maxAbs = std::max(r.maxAbs, std::abs(v));
                const double e = static_cast<double>(v) * v;
                if (t < 0.2)
                    r.activeEnergy += e;
                else if (t >= 0.25 && t < 0.5)
                    r.holdEnergy += e;
                else if (t >= 0.8 && t < 1.5)
                    r.lateEnergy += e;
            }
        }
    }
    proc.releaseResources();
    return r;
}

void testV150TailModes()
{
    const auto normal = runBurstTailMode(0);
    const auto swell = runBurstTailMode(1);
    const auto nonlin = runBurstTailMode(2);
    std::cout << "  NORMAL  active=" << normal.activeEnergy << " hold=" << normal.holdEnergy << " late=" << normal.lateEnergy << " max=" << normal.maxAbs << "\n";
    std::cout << "  SWELL   active=" << swell.activeEnergy << " hold=" << swell.holdEnergy << " late=" << swell.lateEnergy << " max=" << swell.maxAbs << "\n";
    std::cout << "  NONLIN  active=" << nonlin.activeEnergy << " hold=" << nonlin.holdEnergy << " late=" << nonlin.lateEnergy << " max=" << nonlin.maxAbs << "\n";
    CHECK(normal.allFinite && swell.allFinite && nonlin.allFinite);
    CHECK(normal.maxAbs < 5.0f && swell.maxAbs < 5.0f && nonlin.maxAbs < 5.0f);
    CHECK(normal.activeEnergy > 1.0e-6 && normal.holdEnergy > 1.0e-6 && normal.lateEnergy > 1.0e-6);

    // Swell: the wet is suppressed while the dry burst is playing
    // (tailGain slews to 0 in ~15 ms), then swells up after the dry stops
    CHECK(swell.activeEnergy < 0.3 * normal.activeEnergy);
    CHECK(swell.lateEnergy > 1.0e-6);

    // Nonlin: full level just after the burst (hold = nonlin_hold_ms,
    // default 320 ms = 40% of the 0.8 s default Decay), then a hard
    // cut, so the late window is nearly silent
    CHECK(nonlin.holdEnergy > 0.5 * normal.holdEnergy);
    CHECK(nonlin.lateEnergy < 0.1 * normal.lateEnergy);

    // Same finiteness check through the CONV path (tail gain is applied
    // there too)
    const auto convSwell = runBurstTailMode(1, 6);
    CHECK(convSwell.allFinite);
    CHECK(convSwell.maxAbs < 5.0f);
    CHECK(convSwell.lateEnergy > 0.0);

    std::cout << "  [OK] v1.5.0 Swell / Nonlin tail modes behave as designed, latency 0\n";
}

void testV150Cpu()
{    const std::vector<std::pair<const char*, float>> base = {
        { "algo", 0.0f }, { "mix", 100.0f }, { "decay", 0.8f }, { "size", 50.0f },
        { "damping", 0.0f }, { "er_amount", 50.0f },
    };
    const double msDefault = timeProcessV140(base, 5.0f, false);
    std::vector<std::pair<const char*, float>> active = base;
    active.insert(active.end(), {
        { "decay_low", 0.25f }, { "decay_mid", 4.0f }, { "decay_high", 0.25f },
        { "diffusion", 0.0f }, { "mod_rate", 10.0f }, { "tail_mode", 1.0f },
    });
    const double msActive = timeProcessV140(active, 5.0f, false);
    const double msSilence = timeProcessV140(active, 5.0f, true);
    std::cout << "  CPU DENSE 5 s noise: defaults=" << msDefault << " ms, v1.5.0 features active="
              << msActive << " ms, silence=" << msSilence << " ms\n";
    CHECK(msActive < 2.0 * msDefault);
    CHECK(msSilence < msDefault);
    CHECK(msDefault < 400.0); // sanity bound only

    std::cout << "  [OK] v1.5.0 CPU overhead of the new features is small, silence fast path intact\n";
}

// Host bypass (processBlockBypassed): dry pass-through at 0
// latency, mono input duplicated to both outputs (JUCE's default
// bypass silences the right channel for mono input), and the DSP
// state is reset on bypass entry so unbypassing does not resume
// a stale tail.
void testHostBypass()
{
    juce::MidiBuffer midi;

    // Stereo pass-through is bit-exact and latency stays 0
    {
        SDVerbAudioProcessor proc;
        proc.prepareToPlay(kSampleRate, 512);
        CHECK(proc.getLatencySamples() == 0);
        juce::AudioBuffer<float> buf(2, 512);
        for (int n = 0; n < 512; ++n)
        {
            buf.setSample(0, n, 0.3f * std::sin(6.283185307179586f * 440.0f * n / 44100.0f));
            buf.setSample(1, n, 0.2f * std::cos(6.283185307179586f * 330.0f * n / 44100.0f));
        }
        juce::AudioBuffer<float> expected;
        expected.makeCopyOf(buf);
        proc.processBlockBypassed(buf, midi);
        float maxDiff = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int n = 0; n < 512; ++n)
                maxDiff = std::max(maxDiff, std::abs(buf.getSample(ch, n) - expected.getSample(ch, n)));
        CHECK(maxDiff < 1.0e-12f); // bit-exact pass-through
    }

    // Mono input: the right output must carry the dry signal too
    {
        SDVerbAudioProcessor proc;
        proc.setPlayConfigDetails(1, 2, kSampleRate, 512);
        proc.prepareToPlay(kSampleRate, 512);
        CHECK(proc.getTotalNumInputChannels() == 1);
        CHECK(proc.getTotalNumOutputChannels() == 2);
        juce::AudioBuffer<float> buf(2, 512);
        for (int n = 0; n < 512; ++n)
        {
            buf.setSample(0, n, 0.4f * std::sin(6.283185307179586f * 220.0f * n / 44100.0f));
            buf.setSample(1, n, 0.777f); // garbage: must be overwritten
        }
        proc.processBlockBypassed(buf, midi);
        float maxDiff = 0.0f;
        for (int n = 0; n < 512; ++n)
        {
            CHECK(std::isfinite(buf.getSample(1, n)));
            maxDiff = std::max(maxDiff, std::abs(buf.getSample(1, n) - buf.getSample(0, n)));
        }
        CHECK(maxDiff < 1.0e-12f); // right output is an exact copy of the mono input

        // Normal processing with mono input also drives both outputs
        setParam(proc, "mix", 100.0f);
        proc.prepareToPlay(kSampleRate, 512);
        double energyR = 0.0;
        for (int s = 0; s < static_cast<int>(kSampleRate); s += 512)
        {
            buf.clear();
            if (s == 0)
                buf.setSample(0, 0, 1.0f);
            proc.processBlock(buf, midi);
            for (int n = 0; n < 512; ++n)
            {
                CHECK(std::isfinite(buf.getSample(1, n)));
                energyR += static_cast<double>(buf.getSample(1, n)) * buf.getSample(1, n);
            }
        }
        CHECK(energyR > 1.0e-6);
    }

    // State reset after the bypass fade: the tail fades out over
    // ~100 ms of bypassed blocks instead of cutting dead on entry,
    // and only then is the state reset, so the tail must not resume
    // after the fade has finished.
    {
        auto tailEnergy = [&](bool bypassMid)
        {
            SDVerbAudioProcessor proc;
            setParam(proc, "mix", 100.0f);
            setParam(proc, "gate_enabled", 0.0f);
            setParam(proc, "duck_amount", 0.0f);
            setParam(proc, "decay", 2.0f);
            setParam(proc, "size", 50.0f);
            setParam(proc, "damping", 0.0f);
            setParam(proc, "predelay", 0.0f);
            proc.prepareToPlay(kSampleRate, 512);
            juce::AudioBuffer<float> buf(2, 512);

            buf.clear();
            buf.setSample(0, 0, 1.0f);
            buf.setSample(1, 0, 1.0f);
            proc.processBlock(buf, midi);
            for (int s = 0; s < static_cast<int>(0.25 * kSampleRate); s += 512)
            {
                buf.clear();
                proc.processBlock(buf, midi);
            }
            if (bypassMid)
            {
                // The first bypassed block carries the fading tail
                // (dry input is silence, so the output is the tail
                // itself): it must be present, not cut dead.
                buf.clear();
                proc.processBlockBypassed(buf, midi);
                float maxAbs = 0.0f;
                for (int ch = 0; ch < 2; ++ch)
                    for (int n = 0; n < 512; ++n)
                        maxAbs = std::max(maxAbs, std::abs(buf.getSample(ch, n)));
                CHECK(maxAbs > 1.0e-4f);
                // Bypass for the rest of the fade (150 ms total), so
                // the state reset has run before resuming.
                for (int s = 512; s < static_cast<int>(0.15 * kSampleRate); s += 512)
                {
                    buf.clear();
                    proc.processBlockBypassed(buf, midi);
                }
            }
            double energy = 0.0;
            for (int s = 0; s < static_cast<int>(0.5 * kSampleRate); s += 512)
            {
                buf.clear();
                proc.processBlock(buf, midi);
                for (int ch = 0; ch < 2; ++ch)
                    for (int n = 0; n < 512; ++n)
                        energy += static_cast<double>(buf.getSample(ch, n)) * buf.getSample(ch, n);
            }
            return energy;
        };
        const double withoutBypass = tailEnergy(false);
        const double withBypass = tailEnergy(true);
        std::cout << "  bypass tail energy: without=" << withoutBypass << " with=" << withBypass << "\n";
        CHECK(withoutBypass > 1.0e-4);
        CHECK(withBypass < 1.0e-9);

        // After unbypass a new impulse produces a tail again
        SDVerbAudioProcessor proc;
        setParam(proc, "mix", 100.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 0.0f);
        setParam(proc, "decay", 1.0f);
        setParam(proc, "predelay", 0.0f);
        proc.prepareToPlay(kSampleRate, 512);
        juce::AudioBuffer<float> buf(2, 512);
        buf.clear();
        proc.processBlockBypassed(buf, midi);
        double energy = 0.0;
        for (int s = 0; s < static_cast<int>(kSampleRate); s += 512)
        {
            buf.clear();
            if (s == 0)
                buf.setSample(0, 0, 1.0f);
            proc.processBlock(buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int n = 0; n < 512; ++n)
                    energy += static_cast<double>(buf.getSample(ch, n)) * buf.getSample(ch, n);
        }
        CHECK(energy > 1.0e-4);
    }

    std::cout << "  [OK] host bypass: stereo exact, mono duplicated, tail fades out then state resets\n";
}

// Extreme finite input (3e38 impulse) must not NaN the output:
// the limiter ceiling holds, and a later sine produces a normal
// wet signal again (FDN and CONV paths, limiter on and off).
void testExtremeInputRecovery()
{
    juce::MidiBuffer midi;
    constexpr float kCeiling = 0.978f; // -0.2 dBFS = 0.97724

    auto runCase = [&](float algo, bool limiterOn)
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "algo", algo);
        setParam(proc, "mix", 100.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 0.0f);
        setParam(proc, "decay", 0.8f);
        setParam(proc, "predelay", 10.0f);
        setParam(proc, "out_limit", limiterOn ? 1.0f : 0.0f);
        proc.prepareToPlay(kSampleRate, 512);

        juce::AudioBuffer<float> buf(2, 512);
        auto checkFinite = [&]()
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int n = 0; n < 512; ++n)
                {
                    const float v = buf.getSample(ch, n);
                    CHECK(std::isfinite(v));
                    if (limiterOn)
                        CHECK(std::abs(v) <= kCeiling);
                }
        };

        // 3e38 impulse
        buf.clear();
        buf.setSample(0, 0, 3.0e38f);
        buf.setSample(1, 0, -3.0e38f);
        proc.processBlock(buf, midi);
        checkFinite();
        for (int b = 0; b < 8; ++b)
        {
            buf.clear();
            proc.processBlock(buf, midi);
            checkFinite();
        }

        // NaN / Inf blocks
        for (int n = 0; n < 512; ++n)
        {
            buf.setSample(0, n, std::nan(""));
            buf.setSample(1, n, std::numeric_limits<float>::infinity());
        }
        proc.processBlock(buf, midi);
        checkFinite();

        // 3 s of sine: wet energy must be back to normal. The
        // clamped 1e6 impulse leaves a legitimately loud tail
        // for the first second (visible with the limiter off),
        // so only the last 0.5 s is measured.
        double energy = 0.0;
        float peak = 0.0f;
        const int total = static_cast<int>(3.0 * kSampleRate);
        for (int s = 0; s < total; s += 512)
        {
            for (int n = 0; n < 512; ++n)
            {
                const float v = 0.5f * std::sin(6.283185307179586f * 440.0f * (s + n) / 44100.0f);
                buf.setSample(0, n, v);
                buf.setSample(1, n, v);
            }
            proc.processBlock(buf, midi);
            checkFinite();
            if (s >= total - static_cast<int>(0.5 * kSampleRate))
                for (int ch = 0; ch < 2; ++ch)
                    for (int n = 0; n < 512; ++n)
                    {
                        const float v = buf.getSample(ch, n);
                        energy += static_cast<double>(v) * v;
                        peak = std::max(peak, std::abs(v));
                    }
        }
        std::cout << "  extreme recovery algo=" << algo << " limiter=" << limiterOn
                  << ": energy=" << energy << " peak=" << peak << "\n";
        CHECK(energy > 1.0e-3);
        CHECK(peak < 20.0f);
    };

    runCase(0.0f, true);  // DENSE, limiter on
    runCase(0.0f, false); // DENSE, limiter off
    runCase(1.0f, true);  // METAL
    runCase(5.0f, true);  // SPRING
    runCase(6.0f, true);  // CONV

    std::cout << "  [OK] 3e38 impulse / NaN / Inf: finite output, ceiling held, tail recovers\n";
}

// A user IR containing NaN/Inf/absurd samples must be sanitized
// at load: CONV output stays finite and audible.
void testUserIrNonFiniteSanitized()
{
    juce::File irFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("sdverb_test_ir_nan.wav");
    const int numSamples = 22050;
    juce::AudioBuffer<float> data(2, numSamples);
    for (int n = 0; n < numSamples; ++n)
    {
        const float env = std::pow(10.0f, -3.0f * static_cast<float>(n) / 22050.0f);
        const float noise = static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX) * 2.0f - 1.0f;
        data.setSample(0, n, noise * env * 0.5f);
        data.setSample(1, n, noise * env * 0.5f);
    }
    data.setSample(0, 100, std::nan(""));
    data.setSample(1, 200, std::numeric_limits<float>::infinity());
    data.setSample(0, 300, -std::numeric_limits<float>::infinity());
    data.setSample(1, 400, 3.0e38f);
    for (int n = 1000; n < 1100; ++n)
        data.setSample(0, n, std::nan(""));

    // Write a 32-bit float WAV by hand (JUCE's 16-bit writer
    // would quantize the NaN/Inf away and hide the bug)
    {
        juce::FileOutputStream out(irFile);
        CHECK(out.openedOk());
        const int dataBytes = 2 * numSamples * 4;
        out.write("RIFF", 4);
        out.writeInt(36 + dataBytes);
        out.write("WAVE", 4);
        out.write("fmt ", 4);
        out.writeInt(16);
        out.writeShort(3); // IEEE float
        out.writeShort(2);
        out.writeInt(44100);
        out.writeInt(44100 * 2 * 4);
        out.writeShort(8);
        out.writeShort(32);
        out.write("data", 4);
        out.writeInt(dataBytes);
        for (int n = 0; n < numSamples; ++n)
            for (int ch = 0; ch < 2; ++ch)
                out.writeFloat(data.getSample(ch, n));
        out.flush();
    }

    // Prove the file really carries a NaN (otherwise this test
    // would not exercise the sanitize path)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(irFile));
        CHECK(reader != nullptr);
        juce::AudioBuffer<float> back(2, 512);
        CHECK(reader->read(&back, 0, 512, 0, true, true));
        CHECK(!std::isfinite(back.getSample(0, 100)));
    }

    SDVerbAudioProcessor proc;
    CHECK(proc.loadUserIrFile(irFile));
    setParam(proc, "algo", 6.0f);
    setParam(proc, "size", 100.0f);
    setParam(proc, "decay", 2.0f);
    setParam(proc, "mix", 100.0f);
    setParam(proc, "gate_enabled", 0.0f);
    setParam(proc, "duck_amount", 0.0f);
    setParam(proc, "predelay", 0.0f);
    proc.prepareToPlay(kSampleRate, 512);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    double energy = 0.0;
    for (int s = 0; s < static_cast<int>(2.0 * kSampleRate); s += 512)
    {
        buf.clear();
        if (s == 0)
            buf.setSample(0, 0, 1.0f);
        if (s >= static_cast<int>(kSampleRate))
            for (int n = 0; n < 512; ++n)
                buf.setSample(0, n, 0.5f * std::sin(6.283185307179586f * 440.0f * (s + n) / 44100.0f));
        proc.processBlock(buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int n = 0; n < 512; ++n)
            {
                const float v = buf.getSample(ch, n);
                CHECK(std::isfinite(v));
                energy += static_cast<double>(v) * v;
            }
    }
    std::cout << "  NaN IR convolution energy=" << energy << "\n";
    CHECK(energy > 1.0e-6);

    std::cout << "  [OK] user IR with NaN/Inf samples sanitized, CONV output finite\n";
}

// 192 kHz end-to-end: finite, bounded, decaying tail; small and
// large blocks; non-finite recovery.
void test192kProcessor()
{
    constexpr double kSr192 = 192000.0;
    juce::MidiBuffer midi;

    auto runAlgo = [&](float algo, double seconds)
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "algo", algo);
        setParam(proc, "mix", 100.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 0.0f);
        setParam(proc, "decay", 1.0f);
        setParam(proc, "predelay", 0.0f);
        proc.prepareToPlay(kSr192, 512);
        juce::AudioBuffer<float> buf(2, 512);
        double firstEnergy = 0.0, secondEnergy = 0.0;
        float peak = 0.0f;
        const int total = static_cast<int>(seconds * kSr192);
        for (int s = 0; s < total; s += 512)
        {
            buf.clear();
            if (s == 0)
            {
                buf.setSample(0, 0, 1.0f);
                buf.setSample(1, 0, 1.0f);
            }
            proc.processBlock(buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int n = 0; n < 512; ++n)
                {
                    const float v = buf.getSample(ch, n);
                    CHECK(std::isfinite(v));
                    peak = std::max(peak, std::abs(v));
                    if (s < total / 2)
                        firstEnergy += static_cast<double>(v) * v;
                    else
                        secondEnergy += static_cast<double>(v) * v;
                }
        }
        std::cout << "  192k algo=" << algo << ": peak=" << peak
                  << " first=" << firstEnergy << " second=" << secondEnergy << "\n";
        CHECK(peak <= 0.978f);
        CHECK(firstEnergy > 1.0e-6);
        CHECK(secondEnergy < firstEnergy);
    };
    runAlgo(0.0f, 2.0); // DENSE
    runAlgo(1.0f, 1.0); // METAL
    runAlgo(5.0f, 1.0); // SPRING
    runAlgo(6.0f, 1.0); // CONV

    // Small block (32) and large block (16384) at 192 kHz
    for (float algo : { 0.0f, 6.0f })
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "algo", algo);
        setParam(proc, "mix", 100.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 0.0f);
        proc.prepareToPlay(kSr192, 32);
        juce::AudioBuffer<float> small(2, 32);
        for (int b = 0; b < 1500; ++b)
        {
            for (int n = 0; n < 32; ++n)
                small.setSample(0, n, 0.3f * std::sin(6.283185307179586f * 440.0f * (b * 32 + n) / 192000.0f));
            small.copyFrom(1, 0, small, 0, 0, 32);
            proc.processBlock(small, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int n = 0; n < 32; ++n)
                    CHECK(std::isfinite(small.getSample(ch, n)));
        }
        juce::AudioBuffer<float> large(2, 16384);
        large.clear();
        large.setSample(0, 0, 3.0e38f);
        proc.processBlock(large, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int n = 0; n < 16384; ++n)
                CHECK(std::isfinite(large.getSample(ch, n)));
    }

    std::cout << "  [OK] 192 kHz: finite, bounded, decaying; 32/16384-sample blocks safe\n";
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
    testConvolution();
    testEditor();
    testUserIrFile();
    testV130Integration();
    testV131Performance();
    testV132Fixes();
    testV140OutputLimiterGain();
    testV140ErBalanceSize();
    testV140AbMixLock();
    testV140LegacyStateDefaults();
    testV140PresetSoundUnchanged();
    testV140Cpu();
    testV150DefaultsRanges();
    testV150PresetSoundUnchanged();
    testV150LegacyStateDefaults();
    testV150DecayOldStateLoads();
    testV150Decay10s();
    testV150ChamberRoom();
    testV150TailModes();
    testV150Cpu();
    testHostBypass();
    testExtremeInputRecovery();
    testUserIrNonFiniteSanitized();
    test192kProcessor();

    std::cout << "All ProcessorTest checks PASSED.\n";
    return 0;
}
