// Audit fixes 2026-12-22 (P0-P2): missing user IR alert, external
// sidechain trigger, bypass tail fade-out, Wet Mid frequency,
// A/B slot persistence, scope FIFO clear on bypass.
// Processor-level checks (needs JUCE, like ProcessorTest).
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>

#include "../Source/PluginProcessor.h"

#define CHECK(cond)                                                                         \
    do                                                                                      \
    {                                                                                         \
        if (!(cond))                                                                        \
        {                                                                                     \
            std::cerr << "FAILED: " << #cond << " at line " << __LINE__ << std::endl;       \
            std::exit(1);                                                                   \
        }                                                                                     \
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

// A small test IR WAV (0.5 s decaying noise) in the temp directory.
juce::File writeTestIrFile(const juce::String& name)
{
    juce::File irFile = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(name);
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
    return irFile;
}

// P0: a saved user IR path that no longer exists must raise the
// missing-IR flag (with the path) instead of silently falling back
// to Hall, and the flag must clear when a user IR loads again.
void testMissingIrAlert()
{
    juce::File irFile = writeTestIrFile("sdverb_audit_test_ir.wav");

    SDVerbAudioProcessor proc;
    CHECK(proc.loadUserIrFile(irFile));
    CHECK(!proc.isUserIrMissing());

    juce::MemoryBlock state;
    proc.getStateInformation(state);

    // Point the saved path at a file that does not exist
    std::unique_ptr<juce::XmlElement> xml(
        juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize())));
    CHECK(xml != nullptr);
    xml->setAttribute("userIrPath", "/nonexistent/sdverb_audit_ir.wav");
    juce::MemoryBlock state2;
    juce::AudioProcessor::copyXmlToBinary(*xml, state2);

    {
        SDVerbAudioProcessor restored;
        restored.setStateInformation(state2.getData(), static_cast<int>(state2.getSize()));
        CHECK(restored.isUserIrMissing());
        CHECK(restored.getMissingUserIrPath() == "/nonexistent/sdverb_audit_ir.wav");
        // The fallback itself is unchanged: Hall, no user IR loaded
        CHECK(!restored.hasUserIr());
        checkNear(getPlain(restored, "ir_select"), 2.0f, 0.5f, "missing IR falls back to Hall");
    }

    // The original state (file exists) restores with no flag
    {
        SDVerbAudioProcessor restored;
        restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        CHECK(!restored.isUserIrMissing());
        CHECK(restored.getMissingUserIrPath().isEmpty());
        CHECK(restored.hasUserIr());
    }

    // A state with no user IR path at all has nothing missing
    {
        std::unique_ptr<juce::XmlElement> xmlNoIr(
            juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize())));
        CHECK(xmlNoIr != nullptr);
        xmlNoIr->removeAttribute("userIrPath");
        juce::MemoryBlock state3;
        juce::AudioProcessor::copyXmlToBinary(*xmlNoIr, state3);
        SDVerbAudioProcessor restored;
        restored.setStateInformation(state3.getData(), static_cast<int>(state3.getSize()));
        CHECK(!restored.isUserIrMissing());
    }

    // Loading a user IR after a missing flag clears the flag
    {
        SDVerbAudioProcessor restored;
        restored.setStateInformation(state2.getData(), static_cast<int>(state2.getSize()));
        CHECK(restored.isUserIrMissing());
        CHECK(restored.loadUserIrFile(irFile));
        CHECK(!restored.isUserIrMissing());
        CHECK(restored.getMissingUserIrPath().isEmpty());
    }

    irFile.deleteFile();
    std::cout << "  [OK] missing user IR raises the alert flag, clears on load\n";
}

// P1: external sidechain bus (3/4) drives the gate/ducker when
// trig_source is External; Internal ignores the sidechain, and
// External with no sidechain connected falls back to the dry input.
void testSidechainTrigger()
{
    // Default layout: the sidechain bus exists but is disabled,
    // so a host that never enables it sees stereo in/out only.
    {
        SDVerbAudioProcessor proc;
        CHECK(proc.getBusCount(true) == 2);
        CHECK(proc.getTotalNumInputChannels() == 2);
        CHECK(proc.getTotalNumOutputChannels() == 2);
        checkNear(getPlain(proc, "trig_source"), 0.0f, 0.5f, "trig_source defaults to Internal");
    }

    // Layout negotiation: stereo and mono sidechains are accepted
    // (v1.6.2, F10: a mono sidechain feeds the detector as L = R).
    juce::AudioProcessor::BusesLayout stereoSide;
    stereoSide.inputBuses.add(juce::AudioChannelSet::stereo());
    stereoSide.inputBuses.add(juce::AudioChannelSet::stereo());
    stereoSide.outputBuses.add(juce::AudioChannelSet::stereo());
    juce::AudioProcessor::BusesLayout monoSide = stereoSide;
    monoSide.inputBuses.set(1, juce::AudioChannelSet::mono());
    {
        SDVerbAudioProcessor proc;
        CHECK(proc.isBusesLayoutSupported(stereoSide));
        CHECK(proc.isBusesLayoutSupported(monoSide));
        CHECK(proc.setBusesLayout(stereoSide));
        CHECK(proc.getTotalNumInputChannels() == 4);
    }

    // Ducking driven by the sidechain while the dry input is silent.
    auto duckGainAfter = [&](bool external, bool sidechainLoud, bool dryLoud)
    {
        SDVerbAudioProcessor proc;
        CHECK(proc.setBusesLayout(stereoSide));
        setParam(proc, "algo", 0.0f);
        setParam(proc, "mix", 100.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 100.0f);
        setParam(proc, "duck_thresh", -36.0f);
        setParam(proc, "duck_ratio", 4.0f); // v1.6.2 (F6): ratio 1.0 is no reduction now
        setParam(proc, "decay", 2.0f);
        setParam(proc, "size", 50.0f);
        setParam(proc, "damping", 0.0f);
        setParam(proc, "predelay", 0.0f);
        setParam(proc, "trig_source", external ? 1.0f : 0.0f);
        proc.prepareToPlay(kSampleRate, 512);
        juce::AudioBuffer<float> buf(4, 512);
        juce::MidiBuffer midi;
        const int total = static_cast<int>(kSampleRate);
        for (int s = 0; s < total; s += 512)
        {
            buf.clear();
            for (int n = 0; n < 512; ++n)
            {
                const float sine = 0.5f * std::sin(6.283185307179586f * 440.0f
                                                   * static_cast<float>(s + n) / 44100.0f);
                if (dryLoud)
                {
                    buf.setSample(0, n, sine);
                    buf.setSample(1, n, sine);
                }
                if (sidechainLoud)
                {
                    buf.setSample(2, n, sine);
                    buf.setSample(3, n, sine);
                }
            }
            proc.processBlock(buf, midi);
        }
        return proc.getDuckGainAtomic();
    };

    const float extSideLoud = duckGainAfter(true, true, false);
    std::cout << "  sidechain duck gain (ext trig, side loud, dry silent): " << extSideLoud << "\n";
    CHECK(extSideLoud < 0.5f); // sidechain ducks the wet
    const float intSideLoud = duckGainAfter(false, true, false);
    std::cout << "  sidechain duck gain (int trig, side loud, dry silent): " << intSideLoud << "\n";
    CHECK(intSideLoud > 0.99f); // internal trigger ignores the sidechain
    const float extDryLoud = duckGainAfter(true, false, true);
    std::cout << "  sidechain duck gain (ext trig, side silent, dry loud): " << extDryLoud << "\n";
    // External with the sidechain bus connected takes detection from
    // the sidechain only: a silent sidechain means no ducking, even
    // with a loud dry input. The dry fallback below applies only
    // when the sidechain bus is not connected at all.
    CHECK(extDryLoud > 0.99f);

    // External with no sidechain connected (2-channel buffer, bus
    // never enabled) falls back to the dry input.
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "algo", 0.0f);
        setParam(proc, "mix", 100.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 100.0f);
        setParam(proc, "duck_thresh", -36.0f);
        setParam(proc, "duck_ratio", 4.0f); // v1.6.2 (F6): ratio 1.0 is no reduction now
        setParam(proc, "decay", 2.0f);
        setParam(proc, "size", 50.0f);
        setParam(proc, "damping", 0.0f);
        setParam(proc, "predelay", 0.0f);
        setParam(proc, "trig_source", 1.0f);
        proc.prepareToPlay(kSampleRate, 512);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int s = 0; s < static_cast<int>(kSampleRate); s += 512)
        {
            buf.clear();
            for (int n = 0; n < 512; ++n)
            {
                const float sine = 0.5f * std::sin(6.283185307179586f * 440.0f
                                                   * static_cast<float>(s + n) / 44100.0f);
                buf.setSample(0, n, sine);
                buf.setSample(1, n, sine);
            }
            proc.processBlock(buf, midi);
        }
        CHECK(proc.getDuckGainAtomic() < 0.5f); // dry fallback ducks
    }

    std::cout << "  [OK] sidechain trigger: external drives ducking, internal ignores it, fallback works\n";
}

// P1: bypass fades the tail out over ~100 ms instead of cutting it
// dead on the first bypassed block; the state resets only once the
// fade has finished. Un-bypassing mid-fade resumes the live tail.
void testBypassFade()
{
    juce::MidiBuffer midi;

    // No tail, no fade: a fresh processor still passes dry bit-exact
    {
        SDVerbAudioProcessor proc;
        proc.prepareToPlay(kSampleRate, 512);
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
        CHECK(maxDiff < 1.0e-12f);
    }

    auto makeTailedProc = [&]()
    {
        // Returns a processor with a live tail (impulse + 0.25 s),
        // owned by the caller via unique_ptr (processor is non-copyable).
        auto proc = std::make_unique<SDVerbAudioProcessor>();
        setParam(*proc, "algo", 0.0f);
        setParam(*proc, "mix", 100.0f);
        setParam(*proc, "gate_enabled", 0.0f);
        setParam(*proc, "duck_amount", 0.0f);
        setParam(*proc, "decay", 2.0f);
        setParam(*proc, "size", 50.0f);
        setParam(*proc, "damping", 0.0f);
        setParam(*proc, "predelay", 0.0f);
        proc->prepareToPlay(kSampleRate, 512);
        juce::AudioBuffer<float> buf(2, 512);
        buf.clear();
        buf.setSample(0, 0, 1.0f);
        buf.setSample(1, 0, 1.0f);
        proc->processBlock(buf, midi);
        for (int s = 0; s < static_cast<int>(0.25 * kSampleRate); s += 512)
        {
            buf.clear();
            proc->processBlock(buf, midi);
        }
        return proc;
    };

    auto bypassBlocks = [&](SDVerbAudioProcessor& proc, double seconds)
    {
        juce::AudioBuffer<float> buf(2, 512);
        float maxAbs = 0.0f;
        const int blocks = static_cast<int>(std::ceil(seconds * kSampleRate / 512.0));
        for (int b = 0; b < blocks; ++b)
        {
            buf.clear();
            proc.processBlockBypassed(buf, midi);
            if (b == 0)
                for (int ch = 0; ch < 2; ++ch)
                    for (int n = 0; n < 512; ++n)
                        maxAbs = std::max(maxAbs, std::abs(buf.getSample(ch, n)));
        }
        return maxAbs;
    };

    auto tailEnergyAfterResume = [&](SDVerbAudioProcessor& proc, double seconds)
    {
        juce::AudioBuffer<float> buf(2, 512);
        double energy = 0.0;
        for (int s = 0; s < static_cast<int>(seconds * kSampleRate); s += 512)
        {
            buf.clear();
            proc.processBlock(buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int n = 0; n < 512; ++n)
                    energy += static_cast<double>(buf.getSample(ch, n)) * buf.getSample(ch, n);
        }
        return energy;
    };

    // First bypassed block carries the fading tail (not silence)
    {
        auto proc = makeTailedProc();
        const float firstBlockTail = bypassBlocks(*proc, 512.0 / kSampleRate);
        std::cout << "  first bypassed block tail peak: " << firstBlockTail << "\n";
        CHECK(firstBlockTail > 1.0e-4f);
        CHECK(firstBlockTail < 1.0f);
    }

    // After the full fade (150 ms of bypassed blocks) the tail is gone
    {
        auto proc = makeTailedProc();
        bypassBlocks(*proc, 0.15);
        const double energy = tailEnergyAfterResume(*proc, 0.5);
        std::cout << "  tail energy after full fade + resume: " << energy << "\n";
        CHECK(energy < 1.0e-9);
    }

    // Un-bypassing mid-fade (one 512-sample block into a 100 ms
    // fade) resumes the live tail
    {
        auto proc = makeTailedProc();
        bypassBlocks(*proc, 512.0 / kSampleRate);
        const double energy = tailEnergyAfterResume(*proc, 0.5);
        std::cout << "  tail energy after mid-fade unbypass: " << energy << "\n";
        CHECK(energy > 1.0e-6);
    }

    // CONV mode fades the convolver tail the same way
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "algo", 6.0f);
        setParam(proc, "mix", 100.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 0.0f);
        setParam(proc, "decay", 2.0f);
        setParam(proc, "size", 100.0f);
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
        const float firstBlockTail = bypassBlocks(proc, 512.0 / kSampleRate);
        std::cout << "  CONV first bypassed block tail peak: " << firstBlockTail << "\n";
        CHECK(firstBlockTail > 1.0e-6f);
        bypassBlocks(proc, 0.15);
        const double energy = tailEnergyAfterResume(proc, 0.5);
        std::cout << "  CONV tail energy after full fade + resume: " << energy << "\n";
        CHECK(energy < 1.0e-9);
    }

    std::cout << "  [OK] bypass fades the tail out, resets after the fade, resumes mid-fade\n";
}

// P1: Wet Mid frequency. The default (500 Hz) reproduces the old
// fixed 500 Hz exactly; moving it moves the notch.
void testWetMidFreq()
{
    // Parameter exists, defaults to 500 Hz, spans 100-5000 Hz
    {
        SDVerbAudioProcessor proc;
        checkNear(getPlain(proc, "wet_mid_freq"), 500.0f, 0.01f, "wet_mid_freq default 500 Hz");
        setParam(proc, "wet_mid_freq", 100.0f);
        checkNear(getPlain(proc, "wet_mid_freq"), 100.0f, 0.01f, "wet_mid_freq low end");
        setParam(proc, "wet_mid_freq", 5000.0f);
        checkNear(getPlain(proc, "wet_mid_freq"), 5000.0f, 0.01f, "wet_mid_freq high end");
    }

    // WetEq: default update() (no frequency) is bit-identical to an
    // explicit 500 Hz update, and a 1000 Hz notch attenuates a
    // 1000 Hz sine far more than a 500 Hz notch does.
    {
        auto rmsAt = [](float freqHz, float notchDb)
        {
            sdverb::WetEq eq;
            eq.prepare(44100.0);
            eq.update(20.0f, 20000.0f, notchDb, freqHz);
            double sumSq = 0.0;
            int count = 0;
            for (int n = 0; n < 44100; ++n)
            {
                const float in = 0.5f * std::sin(6.283185307179586f * 1000.0f * n / 44100.0f);
                float outL = 0.0f, outR = 0.0f;
                eq.processSample(in, in, outL, outR);
                if (n >= 22050) // settled (skip the filter ring-up)
                {
                    sumSq += static_cast<double>(outL) * outL;
                    ++count;
                }
            }
            return std::sqrt(sumSq / std::max(1, count));
        };
        const double rms500 = rmsAt(500.0f, -24.0f);
        const double rms1000 = rmsAt(1000.0f, -24.0f);
        std::cout << "  WetEq 1 kHz sine RMS: notch 500 Hz=" << rms500 << " notch 1000 Hz=" << rms1000 << "\n";
        CHECK(rms1000 < rms500 * 0.5);

        // Default-argument identity: two EQs, one updated with the
        // default frequency and one with an explicit 500 Hz, must
        // produce identical samples.
        sdverb::WetEq eqDefault, eqExplicit;
        eqDefault.prepare(44100.0);
        eqExplicit.prepare(44100.0);
        eqDefault.update(20.0f, 20000.0f, -6.0f);
        eqExplicit.update(20.0f, 20000.0f, -6.0f, 500.0f);
        for (int n = 0; n < 4410; ++n)
        {
            const float in = 0.5f * std::sin(6.283185307179586f * 440.0f * n / 44100.0f);
            float aL = 0.0f, aR = 0.0f, bL = 0.0f, bR = 0.0f;
            eqDefault.processSample(in, in, aL, aR);
            eqExplicit.processSample(in, in, bL, bR);
            CHECK(aL == bL && aR == bR);
        }
    }

    // Legacy state without the new parameters restores the defaults
    // (Internal trigger, 500 Hz), so old projects sound the same.
    {
        SDVerbAudioProcessor proc;
        proc.prepareToPlay(kSampleRate, 512);
        setParam(proc, "wet_mid_freq", 2000.0f);
        setParam(proc, "trig_source", 1.0f);
        juce::MemoryBlock mb;
        proc.getStateInformation(mb);
        std::unique_ptr<juce::XmlElement> xml(juce::AudioProcessor::getXmlFromBinary(mb.getData(), static_cast<int>(mb.getSize())));
        CHECK(xml != nullptr);
        for (const char* id : { "wet_mid_freq", "trig_source" })
        {
            if (auto* el = xml->getChildByAttribute("id", id))
                xml->removeChildElement(el, true);
        }
        juce::MemoryBlock mb2;
        juce::AudioProcessor::copyXmlToBinary(*xml, mb2);
        proc.setStateInformation(mb2.getData(), static_cast<int>(mb2.getSize()));
        checkNear(getPlain(proc, "wet_mid_freq"), 500.0f, 0.01f, "legacy wet_mid_freq default");
        checkNear(getPlain(proc, "trig_source"), 0.0f, 0.5f, "legacy trig_source default");
    }

    std::cout << "  [OK] Wet Mid frequency: 500 Hz default is identical, notch moves, legacy defaults\n";
}

// P1: A/B slots persist in the saved state (schemaVersion 2, same
// pattern as SD-Voice); version 1 states load with empty slots.
void testAbPersistence()
{
    SDVerbAudioProcessor proc;
    setParam(proc, "mix", 30.0f);
    proc.storeAbSlot(0);
    setParam(proc, "mix", 80.0f);
    proc.storeAbSlot(1);
    setParam(proc, "mix", 55.0f); // current state differs from both slots

    juce::MemoryBlock state;
    proc.getStateInformation(state);
    std::unique_ptr<juce::XmlElement> xml(
        juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize())));
    CHECK(xml != nullptr);
    CHECK(xml->getIntAttribute("schemaVersion", 0) == 2);

    {
        SDVerbAudioProcessor restored;
        restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        CHECK(restored.hasAbSlot(0));
        CHECK(restored.hasAbSlot(1));
        CHECK(restored.getAbActiveSlot() == 1);
        // The slot data must not leak into the APVTS state tree
        CHECK(!restored.getAPVTS().state.getChildWithName("ABSlotA").isValid());
        CHECK(!restored.getAPVTS().state.getChildWithName("ABSlotB").isValid());
        restored.recallAbSlot(0);
        checkNear(getPlain(restored, "mix"), 30.0f, 0.01f, "restored slot A mix");
        restored.recallAbSlot(1);
        checkNear(getPlain(restored, "mix"), 80.0f, 0.01f, "restored slot B mix");
        // A second round-trip keeps the slots
        juce::MemoryBlock state2;
        restored.getStateInformation(state2);
        SDVerbAudioProcessor restored2;
        restored2.setStateInformation(state2.getData(), static_cast<int>(state2.getSize()));
        CHECK(restored2.hasAbSlot(0));
        CHECK(restored2.hasAbSlot(1));
        restored2.recallAbSlot(0);
        checkNear(getPlain(restored2, "mix"), 30.0f, 0.01f, "second round-trip slot A mix");
    }

    // Version 1 state (no schemaVersion, no slot holders): empty slots
    {
        std::unique_ptr<juce::XmlElement> xmlV1(
            juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize())));
        CHECK(xmlV1 != nullptr);
        xmlV1->removeAttribute("schemaVersion");
        xmlV1->removeAttribute("abActiveSlot");
        if (auto* holderA = xmlV1->getChildByName("ABSlotA"))
            xmlV1->removeChildElement(holderA, true);
        if (auto* holderB = xmlV1->getChildByName("ABSlotB"))
            xmlV1->removeChildElement(holderB, true);
        juce::MemoryBlock stateV1;
        juce::AudioProcessor::copyXmlToBinary(*xmlV1, stateV1);
        SDVerbAudioProcessor restored;
        restored.setStateInformation(stateV1.getData(), static_cast<int>(stateV1.getSize()));
        CHECK(!restored.hasAbSlot(0));
        CHECK(!restored.hasAbSlot(1));
        CHECK(restored.getAbActiveSlot() == 0);
    }

    std::cout << "  [OK] A/B slots persist across save/load (schemaVersion 2), v1 loads empty\n";
}

// P2: bypass clears the scope FIFO, so the envelope display blanks
// at once instead of holding the last pre-bypass points.
void testScopeClearedOnBypass()
{
    auto fillScope = [](SDVerbAudioProcessor& proc)
    {
        proc.prepareToPlay(kSampleRate, 512);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        for (int s = 0; s < static_cast<int>(kSampleRate); s += 512)
        {
            buf.clear();
            for (int n = 0; n < 512; ++n)
                buf.setSample(0, n, 0.5f * std::sin(6.283185307179586f * 440.0f * (s + n) / 44100.0f));
            proc.processBlock(buf, midi);
        }
    };
    auto drainCount = [](SDVerbAudioProcessor& proc)
    {
        int drained = 0;
        proc.getScopeFifo().drain([&](const sdverb::ScopePoint&) { ++drained; });
        return drained;
    };

    // Control: without bypass the points are there to drain
    {
        SDVerbAudioProcessor proc;
        fillScope(proc);
        const int drained = drainCount(proc);
        std::cout << "  scope points without bypass: " << drained << "\n";
        CHECK(drained > 0);
    }

    // One bypassed block clears the FIFO (points were not drained
    // first, so this only passes if bypass really cleared them)
    {
        SDVerbAudioProcessor proc;
        fillScope(proc);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        buf.clear();
        proc.processBlockBypassed(buf, midi);
        CHECK(drainCount(proc) == 0);
    }

    std::cout << "  [OK] scope FIFO cleared on bypass\n";
}

} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    std::cout << "Running V160AuditFixesTest...\n";
    testMissingIrAlert();
    testSidechainTrigger();
    testBypassFade();
    testWetMidFreq();
    testAbPersistence();
    testScopeClearedOnBypass();

    std::cout << "All V160AuditFixesTest checks PASSED.\n";
    return 0;
}
