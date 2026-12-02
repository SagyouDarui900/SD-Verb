#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_formats/juce_audio_formats.h>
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
    CHECK(sdverb::kNumFactoryPresets == 15);

    // Each preset value must lie inside its parameter range
    for (int i = 0; i < sdverb::kNumFactoryPresets; ++i)
    {
        const auto& p = sdverb::kFactoryPresets[i];
        CHECK(p.algo >= 0 && p.algo <= 6);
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
        CHECK(p.modDepth >= 0.0f && p.modDepth <= 100.0f);
        CHECK(p.shimAmount >= 0.0f && p.shimAmount <= 100.0f);
        CHECK(p.shimInterval >= 0 && p.shimInterval <= 2);
        CHECK(p.irSelect >= 0 && p.irSelect <= 3);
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
    }

    std::cout << "  [OK] 15 factory presets: values in range and applied correctly\n";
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

    std::cout << "All ProcessorTest checks PASSED.\n";
    return 0;
}
