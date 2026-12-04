#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <chrono>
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
    CHECK(sdverb::kNumFactoryPresets == 17);

    // Each preset value must lie inside its parameter range
    for (int i = 0; i < sdverb::kNumFactoryPresets; ++i)
    {
        const auto& p = sdverb::kFactoryPresets[i];
        CHECK(p.algo >= 0 && p.algo <= 6);
        CHECK(p.size >= 10.0f && p.size <= 100.0f);
        CHECK(p.decay >= 0.05f && p.decay <= 5.0f);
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
    }

    // One factory preset per mode (DENSE 0, METAL 1, PLATE 2, MOD 3, SHIMMER 4, SPRING 5, CONV 6)
    {
        bool seen[7] = {};
        for (int i = 0; i < sdverb::kNumFactoryPresets; ++i)
            seen[sdverb::kFactoryPresets[i].algo] = true;
        for (int a = 0; a < 7; ++a)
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
    }

    std::cout << "  [OK] 17 factory presets: values in range and applied correctly\n";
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

    for (int algo = 0; algo < 7; ++algo)
    {
        setParam(proc, "algo", static_cast<float>(algo));
        setParam(proc, "ir_select", 2.0f);
        setParam(proc, "ir_reverse", 1.0f);
        setParam(proc, "mod_depth", 50.0f);
        setParam(proc, "shim_amount", 50.0f);
        setParam(proc, "shim_interval", 1.0f);
        // Let the editor's timer / parameter callbacks run briefly
        juce::Thread::sleep(20);
    }
    editor.reset();

    std::cout << "  [OK] editor instantiates and survives all 7 modes\n";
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

    // 2-Stage ducking ducks more than Single at Width 0% (width boost
    // cannot inflate the result there): feed a loud constant dry signal
    // and compare the wet output energy over 0.5 s
    {
        auto duckEnergy = [](float duckMode)
        {
            SDVerbAudioProcessor proc;
            setParam(proc, "algo", 0.0f);
            setParam(proc, "mix", 100.0f);
            setParam(proc, "gate_enabled", 0.0f);
            setParam(proc, "duck_amount", 100.0f);
            setParam(proc, "duck_mode", duckMode);
            setParam(proc, "decay", 1.0f);
            setParam(proc, "size", 50.0f);
            setParam(proc, "damping", 0.0f);
            setParam(proc, "lofi_enabled", 0.0f);
            setParam(proc, "predelay", 0.0f);
            setParam(proc, "width", 0.0f);
            proc.prepareToPlay(kSampleRate, 512);
            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            double energy = 0.0;
            const int total = static_cast<int>(0.5 * kSampleRate);
            for (int s0 = 0; s0 < total; s0 += 512)
            {
                buf.clear();
                // Loud constant dry input keeps the ducker engaged
                for (int n = 0; n < 512; ++n)
                {
                    buf.setSample(0, n, 0.8f);
                    buf.setSample(1, n, 0.8f);
                }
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
        const double single = duckEnergy(0.0f);
        const double twoStage = duckEnergy(1.0f);
        std::cout << "  duck energy: Single=" << single << " 2-Stage=" << twoStage << "\n";
        CHECK(twoStage < single);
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

    std::cout << "All ProcessorTest checks PASSED.\n";
    return 0;
}
