// v1.6.2 feature tests (F1-F12): Tail Mode rename + Nonlin Hold
// parameter, SHIMMER cap normalization + skip flag, ER source select,
// Lo-Fi quantization steps + anti-alias filter, algorithm-switch
// crossfade, CONV Freeze / Decay spec + trigger fallback flag, mono
// output / mono sidechain, A/B recall host notification, duck ratio
// true dB law + 2-Stage release, Decay Sync note values, Mix Law,
// output limiter sample-peak spec.
// Processor-level checks (needs JUCE, like V160AuditFixesTest) plus
// engine-level checks on EarlyReflections / ConvWetPost / quantizeLoFi.
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <vector>

#include "../Source/PluginProcessor.h"
#include "../Source/StrictParse.h"
#include "../Source/dsp/FdnReverb.h"
#include "../Source/dsp/RateTables.h"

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

// Runs the processor for numSamples of input (a function of the sample
// index) and returns the stereo output.
std::vector<float> runProcessor(SDVerbAudioProcessor& proc, int numSamples,
                                const std::function<float(int)>& inputFn)
{
    juce::MidiBuffer midi;
    std::vector<float> out;
    out.reserve(static_cast<size_t>(numSamples));
    int done = 0;
    while (done < numSamples)
    {
        const int chunk = std::min(512, numSamples - done);
        juce::AudioBuffer<float> buf(2, chunk);
        for (int i = 0; i < chunk; ++i)
        {
            const float v = inputFn(done + i);
            buf.setSample(0, i, v);
            buf.setSample(1, i, v);
        }
        proc.processBlock(buf, midi);
        for (int i = 0; i < chunk; ++i)
            out.push_back(buf.getSample(0, i));
        done += chunk;
    }
    return out;
}

double rmsInWindow(const std::vector<float>& v, int from, int to)
{
    double sum = 0.0;
    int count = 0;
    for (int i = std::max(0, from); i < std::min(to, static_cast<int>(v.size())); ++i)
    {
        sum += static_cast<double>(v[static_cast<size_t>(i)]) * v[static_cast<size_t>(i)];
        ++count;
    }
    CHECK(count > 0);
    return std::sqrt(sum / count);
}

// Counts host notifications (audioProcessorParameterChanged) for
// every parameter index (v1.6.2 F11 test; same pattern as the
// ParamChangeCounter in ProcessorTest, but counting all indices).
struct AllParamChangeCounter : juce::AudioProcessorListener
{
    int total = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override
    {
        ++total;
    }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
};

// Runs the processor for numSamples of stereo input (a function of
// the sample index returning {L, R}) and returns the stereo output.
// Switches the algo parameter to switchAlgo at switchSample
// (a chunk boundary, -1 = no switch).
std::vector<std::array<float, 2>> runProcessorStereo(SDVerbAudioProcessor& proc, int numSamples,
                                const std::function<std::array<float, 2>(int)>& inputFn,
                                int switchSample = -1, float switchAlgo = 0.0f)
{
    juce::MidiBuffer midi;
    std::vector<std::array<float, 2>> out;
    out.reserve(static_cast<size_t>(numSamples));
    int done = 0;
    while (done < numSamples)
    {
        const int chunk = std::min(512, numSamples - done);
        if (switchSample >= 0 && done == switchSample)
            setParam(proc, "algo", switchAlgo);
        juce::AudioBuffer<float> buf(2, chunk);
        for (int i = 0; i < chunk; ++i)
        {
            const auto v = inputFn(done + i);
            buf.setSample(0, i, v[0]);
            buf.setSample(1, i, v[1]);
        }
        proc.processBlock(buf, midi);
        for (int i = 0; i < chunk; ++i)
            out.push_back({ buf.getSample(0, i), buf.getSample(1, i) });
        done += chunk;
    }
    return out;
}

// F1: the Tail Mode choice index 1 is now "SWELL", the old index still
// restores from a saved state, and nonlin_hold_ms has the documented
// default (320 ms = 40% of the 0.8 s default Decay).
void testTailModeRenameAndDefaults()
{
    SDVerbAudioProcessor proc;
    checkNear(getPlain(proc, "nonlin_hold_ms"), 320.0f, 0.01f, "nonlin_hold_ms default");
    checkNear(getPlain(proc, "er_source"), 0.0f, 0.01f, "er_source default");
    checkNear(getPlain(proc, "lofi_steps"), 384.0f, 0.01f, "lofi_steps default");

    setParam(proc, "tail_mode", 1.0f);
    auto* tailParam = proc.getAPVTS().getParameter("tail_mode");
    CHECK(tailParam != nullptr);
    CHECK(tailParam->getCurrentValueAsText() == "SWELL");

    setParam(proc, "nonlin_hold_ms", 50.0f);
    checkNear(getPlain(proc, "nonlin_hold_ms"), 50.0f, 0.01f, "nonlin_hold_ms min");
    setParam(proc, "nonlin_hold_ms", 2000.0f);
    checkNear(getPlain(proc, "nonlin_hold_ms"), 2000.0f, 0.01f, "nonlin_hold_ms max");
    setParam(proc, "lofi_steps", 256.0f);
    checkNear(getPlain(proc, "lofi_steps"), 256.0f, 0.01f, "lofi_steps min");
    setParam(proc, "lofi_steps", 1024.0f);
    checkNear(getPlain(proc, "lofi_steps"), 1024.0f, 0.01f, "lofi_steps max");

    // Old state (tail_mode index 1, nonlin_hold_ms 1000, er_source 1,
    // lofi_steps 256) restores into a fresh processor with the same
    // values, and the choice still reads SWELL.
    setParam(proc, "tail_mode", 1.0f);
    setParam(proc, "nonlin_hold_ms", 1000.0f);
    setParam(proc, "er_source", 1.0f);
    setParam(proc, "lofi_steps", 256.0f);
    juce::MemoryBlock state;
    proc.getStateInformation(state);
    SDVerbAudioProcessor restored;
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    checkNear(getPlain(restored, "tail_mode"), 1.0f, 0.01f, "restored tail_mode");
    CHECK(restored.getAPVTS().getParameter("tail_mode")->getCurrentValueAsText() == "SWELL");
    checkNear(getPlain(restored, "nonlin_hold_ms"), 1000.0f, 0.01f, "restored nonlin_hold_ms");
    checkNear(getPlain(restored, "er_source"), 1.0f, 0.01f, "restored er_source");
    checkNear(getPlain(restored, "lofi_steps"), 256.0f, 0.01f, "restored lofi_steps");
    std::cout << "  F1 rename/defaults/restore: OK\n";
}

// F1: the NONLIN hold time follows nonlin_hold_ms, not Decay.
// 0.5 s of sine, then silence; the wet must be cut in the
// 700-900 ms window after the dry ends with hold 200 ms, and must
// still be there with hold 2000 ms (same 5 s Decay in both cases:
// the old 40%-of-Decay rule would hold for 2000 ms in both).
void testNonlinHoldNotLinkedToDecay()
{
    auto run = [](float holdMs)
    {
        SDVerbAudioProcessor proc;
        proc.prepareToPlay(kSampleRate, 512);
        setParam(proc, "algo", 0.0f); // DENSE
        setParam(proc, "size", 35.0f);
        setParam(proc, "decay", 5.0f);
        setParam(proc, "predelay", 0.0f);
        setParam(proc, "damping", 0.0f);
        setParam(proc, "mix", 100.0f);
        setParam(proc, "width", 100.0f);
        setParam(proc, "tail_mode", 2.0f); // NONLIN
        setParam(proc, "nonlin_hold_ms", holdMs);
        setParam(proc, "er_amount", 0.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 0.0f);
        setParam(proc, "lofi_enabled", 0.0f);
        setParam(proc, "out_limit", 0.0f);
        const int burstSamples = static_cast<int>(0.5 * kSampleRate);
        const int totalSamples = static_cast<int>(2.0 * kSampleRate);
        const auto out = runProcessor(proc, totalSamples, [burstSamples](int n)
        {
            if (n >= burstSamples)
                return 0.0f;
            return 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * n / kSampleRate));
        });
        const int winFrom = burstSamples + static_cast<int>(0.7 * kSampleRate);
        const int winTo = burstSamples + static_cast<int>(0.9 * kSampleRate);
        return rmsInWindow(out, winFrom, winTo);
    };

    const double cutRms = run(200.0f);
    const double holdRms = run(2000.0f);
    std::cout << "  F1 NONLIN hold: rms(hold 200ms)=" << cutRms << " rms(hold 2000ms)=" << holdRms << "\n";
    CHECK(holdRms > 0.005);
    CHECK(cutRms < 1.0e-3);
    CHECK(cutRms < 0.05 * holdRms);
}

// F2: the SHIMMER knob is normalized to the stability cap.
// Size 35% / Decay 0.8 s, amount 100%: the effective gain is the cap
// 0.2 * (1 - maxLineGain), about 0.0147 for the shortest effective
// DENSE line (1117 * 0.35 = 391 samples at 44.1 kHz). Amount 50% is
// half the cap. Size 10% / Decay 10 s squeezes the cap below 0.001,
// so the shifter read is skipped and the flag is set.
void testShimmerNormalization()
{
    SDVerbAudioProcessor proc;
    proc.prepareToPlay(kSampleRate, 512);
    setParam(proc, "algo", 4.0f); // SHIMMER
    setParam(proc, "size", 35.0f);
    setParam(proc, "decay", 0.8f);
    setParam(proc, "predelay", 0.0f);
    setParam(proc, "damping", 0.0f);
    setParam(proc, "mix", 100.0f);
    setParam(proc, "shim_amount", 100.0f);
    setParam(proc, "er_amount", 0.0f);
    setParam(proc, "gate_enabled", 0.0f);
    setParam(proc, "duck_amount", 0.0f);
    setParam(proc, "lofi_enabled", 0.0f);
    setParam(proc, "out_limit", 0.0f);
    const auto sine = [](int n)
    {
        return 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * n / kSampleRate));
    };
    (void) runProcessor(proc, static_cast<int>(kSampleRate), sine);

    const float shortestLen = 1117.0f * 0.35f;
    const float tau = shortestLen / static_cast<float>(kSampleRate);
    const float maxLineGain = std::pow(10.0f, -3.0f * tau / 0.8f);
    const float expectedCap = 0.2f * (1.0f - maxLineGain);
    const float eff100 = proc.getEffectiveShimGain();
    std::cout << "  F2 SHIMMER: effective(100%)=" << eff100 << " expected cap=" << expectedCap
              << " skipped=" << proc.isShimmerSkipped() << "\n";
    checkNear(eff100, expectedCap, 0.0015f, "shimmer effective gain at 100%");
    CHECK(!proc.isShimmerSkipped());

    setParam(proc, "shim_amount", 50.0f);
    (void) runProcessor(proc, static_cast<int>(kSampleRate), sine);
    const float eff50 = proc.getEffectiveShimGain();
    std::cout << "  F2 SHIMMER: effective(50%)=" << eff50 << " expected=" << 0.5f * expectedCap << "\n";
    checkNear(eff50, 0.5f * expectedCap, 0.0015f, "shimmer effective gain at 50%");
    CHECK(!proc.isShimmerSkipped());

    setParam(proc, "size", 10.0f);
    setParam(proc, "decay", 10.0f);
    setParam(proc, "shim_amount", 100.0f);
    (void) runProcessor(proc, static_cast<int>(kSampleRate), sine);
    const float effSkip = proc.getEffectiveShimGain();
    std::cout << "  F2 SHIMMER: effective(squeezed)=" << effSkip << " skipped=" << proc.isShimmerSkipped() << "\n";
    CHECK(effSkip < 0.001f);
    CHECK(proc.isShimmerSkipped());
}

// A-1: the S-1 fast-path display update. While the tail is silent the
// FDN core takes the early return, so the shimmer display values must
// still be recomputed with the same formula as the normal path:
// a knob change made during silence shows up, and a squeezed cap
// keeps the skip flag set (the SHIMMER OFF label must not flip back
// to SHIMMER on every silence). getFastPathSkipCount() proves the
// fast path actually engaged during the silent runs.
void testShimmerDisplayDuringSilence()
{
    sdverb::FdnReverb verb;
    verb.prepare(kSampleRate);
    verb.setAlgorithm(sdverb::FdnReverb::Algorithm::Shimmer);

    const auto run = [&](int numSamples, float shimPercent, float sizePercent,
                         float decaySec, bool silent)
    {
        for (int n = 0; n < numSamples; ++n)
        {
            const float in = silent ? 0.0f
                : 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * n / kSampleRate));
            float oL = 0.0f, oR = 0.0f;
            verb.processSample(in, in, 0.0f, sizePercent, decaySec, 0.0f, false,
                               oL, oR, 0.0f, shimPercent);
            CHECK(std::isfinite(oL) && std::isfinite(oR));
        }
    };

    // 1 s of sine at Size 35% / Decay 0.8 s / shim 100%: the effective
    // gain is the cap, about 0.0147, and the shifter is not skipped.
    run(static_cast<int>(kSampleRate), 100.0f, 35.0f, 0.8f, false);
    const float shortestLen = 1117.0f * 0.35f;
    const float tau = shortestLen / static_cast<float>(kSampleRate);
    const float maxLineGain = std::pow(10.0f, -3.0f * tau / 0.8f);
    const float expectedCap = 0.2f * (1.0f - maxLineGain);
    std::cout << "  A-1 shimmer display in silence: effective=" << verb.getEffectiveShimGain()
              << " expected cap=" << expectedCap << " skipped=" << verb.isShimmerSkipped() << "\n";
    checkNear(verb.getEffectiveShimGain(), expectedCap, 0.0015f, "shimmer display before silence");
    CHECK(!verb.isShimmerSkipped());

    // 4 s of silence: the tail falls below -100 dBFS and the fast path
    // takes over. The display value must still be the cap.
    const uint64_t skipsBefore = verb.getFastPathSkipCount();
    run(static_cast<int>(4.0 * kSampleRate), 100.0f, 35.0f, 0.8f, true);
    const uint64_t skips = verb.getFastPathSkipCount() - skipsBefore;
    std::cout << "  A-1 shimmer display in silence: fast-path skips=" << skips
              << " effective=" << verb.getEffectiveShimGain() << "\n";
    CHECK(skips > 10000);
    checkNear(verb.getEffectiveShimGain(), expectedCap, 0.0015f, "shimmer display after silence");
    CHECK(!verb.isShimmerSkipped());

    // The knob still moves the display while silent: 50% is half the
    // cap. A frozen display would still read the cap here.
    run(static_cast<int>(kSampleRate), 50.0f, 35.0f, 0.8f, true);
    checkNear(verb.getEffectiveShimGain(), 0.5f * expectedCap, 0.0015f, "shimmer display at 50% while silent");
    CHECK(!verb.isShimmerSkipped());

    // 0% is 0 / not skipped, also while silent.
    run(static_cast<int>(kSampleRate), 0.0f, 35.0f, 0.8f, true);
    checkNear(verb.getEffectiveShimGain(), 0.0f, 0.0f, "shimmer display at 0% while silent");
    CHECK(!verb.isShimmerSkipped());

    // Squeezed cap: Size 10% / Decay 4 s pushes the cap below 0.001,
    // so the shifter is skipped. After the tail dies away the fast
    // path engages and the skip flag must stay set: the SHIMMER OFF
    // label must not flip back to SHIMMER on every silence.
    run(static_cast<int>(kSampleRate), 100.0f, 10.0f, 4.0f, false);
    CHECK(verb.getEffectiveShimGain() < 0.001f);
    CHECK(verb.isShimmerSkipped());
    const uint64_t skipsBefore2 = verb.getFastPathSkipCount();
    run(static_cast<int>(8.0 * kSampleRate), 100.0f, 10.0f, 4.0f, true);
    const uint64_t skips2 = verb.getFastPathSkipCount() - skipsBefore2;
    std::cout << "  A-1 shimmer display in silence: squeezed fast-path skips=" << skips2
              << " effective=" << verb.getEffectiveShimGain()
              << " skipped=" << verb.isShimmerSkipped() << "\n";
    CHECK(skips2 > 10000);
    CHECK(verb.getEffectiveShimGain() < 0.001f);
    CHECK(verb.isShimmerSkipped());
    std::cout << "  A-1 shimmer display during silence: OK\n";
}

// F3: the ER source select, engine level. Dry via processWithSource
// is bit-identical to process(); Filtered with Low Cut 1000 Hz
// strongly attenuates a 100 Hz sine; Filtered at the default cutoffs
// (20 Hz / 20 kHz) is the bypass, so it equals Dry.
void testErSource()
{
    const auto runEr = [](bool filtered, float hpfHz, float lpfHz, bool useWithSource)
    {
        sdverb::EarlyReflections er;
        er.prepare(kSampleRate);
        er.updateErFilters(hpfHz, lpfHz);
        double sum = 0.0;
        int count = 0;
        const int total = static_cast<int>(kSampleRate);
        for (int n = 0; n < total; ++n)
        {
            const float in = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 100.0 * n / kSampleRate));
            float outL = 0.0f, outR = 0.0f;
            if (useWithSource)
                er.processWithSource(in, in, filtered, 100.0f, 50.0f, 1.0f, outL, outR);
            else
                er.process(in, in, 100.0f, 50.0f, 1.0f, outL, outR);
            if (n >= total / 2)
            {
                sum += static_cast<double>(outL) * outL + static_cast<double>(outR) * outR;
                ++count;
            }
        }
        return std::sqrt(sum / (2.0 * count));
    };

    const double dryRms = runEr(false, 120.0f, 12000.0f, false);
    const double dryViaWithSource = runEr(false, 120.0f, 12000.0f, true);
    const double filteredRms = runEr(true, 1000.0f, 20000.0f, true);
    const double filteredDefaultRms = runEr(true, 20.0f, 20000.0f, true);
    std::cout << "  F3 ER: dry=" << dryRms << " dry-via-withSource=" << dryViaWithSource
              << " filtered(1kHz)=" << filteredRms << " filtered(default)=" << filteredDefaultRms << "\n";
    CHECK(dryRms > 0.01);
    checkNear(static_cast<float>(dryViaWithSource), static_cast<float>(dryRms), 1.0e-7f, "ER Dry via processWithSource");
    CHECK(filteredRms < 0.05 * dryRms);
    CHECK(std::abs(filteredDefaultRms - dryRms) < 0.02 * dryRms);
}

// F12: quantization steps. The default 384 is bit-identical to the
// old fixed quantizer; 256 is coarser than 384.
void testLofiSteps()
{
    checkNear(sdverb::quantizeLoFi(0.1f), 38.0f / 384.0f, 1.0e-7f, "quantizeLoFi(0.1) at 384");
    checkNear(sdverb::quantizeLoFi(0.1f, 256.0f), 25.0f / 256.0f, 1.0e-7f, "quantizeLoFi(0.1) at 256");
    checkNear(sdverb::quantizeLoFi(0.5f, 256.0f), 0.5f, 1.0e-7f, "quantizeLoFi(0.5) at 256");
    checkNear(sdverb::quantizeLoFi(0.1234f, 384.0f), sdverb::quantizeLoFi(0.1234f), 0.0f, "quantizeLoFi default is 384");
    const float err256 = std::abs(sdverb::quantizeLoFi(0.1234f, 256.0f) - 0.1234f);
    const float err384 = std::abs(sdverb::quantizeLoFi(0.1234f, 384.0f) - 0.1234f);
    CHECK(err256 > err384);
    std::cout << "  F12 quantize steps: OK (err256=" << err256 << " err384=" << err384 << ")\n";
}

// F12: the anti-alias 1-pole before the hold, ConvWetPost level.
// Damping 0% (near pass-through) with Lo-Fi on: a 10 kHz sine is
// attenuated by the 7.35 kHz anti-alias filter, while a 1 kHz sine
// passes almost unchanged.
void testLofiAntiAlias()
{
    const auto runWetPost = [](double freqHz)
    {
        sdverb::ConvWetPost wet;
        wet.prepare(kSampleRate);
        const float dampAlpha = sdverb::dampingAlphaFor(0.0f, kSampleRate);
        double sum = 0.0;
        int count = 0;
        const int total = static_cast<int>(kSampleRate);
        for (int n = 0; n < total; ++n)
        {
            const float in = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * freqHz * n / kSampleRate));
            float outL = 0.0f, outR = 0.0f;
            wet.processSample(in, in, dampAlpha, true, outL, outR, 1024.0f);
            if (n >= total / 2)
            {
                sum += static_cast<double>(outL) * outL;
                ++count;
            }
        }
        return std::sqrt(sum / count) / (0.5 / std::sqrt(2.0));
    };

    const double ratio10k = runWetPost(10000.0);
    const double ratio1k = runWetPost(1000.0);
    std::cout << "  F12 anti-alias: ratio(10kHz)=" << ratio10k << " ratio(1kHz)=" << ratio1k << "\n";
    CHECK(ratio10k > 0.4 && ratio10k < 0.8);
    CHECK(ratio1k > 0.9 && ratio1k < 1.05);
}

// F4: same-core switch keeps the tail (engine level). DENSE ->
// PLATE mid-tail: the FDN lines keep their contents and only the
// read positions glide to the new table, so the tail in the
// 50-200 ms window after the switch is still there. DENSE -> METAL
// is a topology change, so the core resets and the tail is gone.
void testFdnFamilySwitchKeepsTail()
{
    const auto runSwitch = [](sdverb::FdnReverb::Algorithm toAlgo)
    {
        sdverb::FdnReverb verb;
        verb.prepare(kSampleRate);
        verb.setAlgorithm(sdverb::FdnReverb::Algorithm::Dense);
        for (int n = 0; n < static_cast<int>(0.5 * kSampleRate); ++n)
        {
            const float in = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * n / kSampleRate));
            float oL = 0.0f, oR = 0.0f;
            verb.processSample(in, in, 0.0f, 35.0f, 2.0f, 0.0f, false, oL, oR);
            CHECK(std::isfinite(oL) && std::isfinite(oR));
        }
        verb.setAlgorithm(toAlgo);
        double sum = 0.0;
        int count = 0;
        for (int n = 0; n < static_cast<int>(0.3 * kSampleRate); ++n)
        {
            float oL = 0.0f, oR = 0.0f;
            verb.processSample(0.0f, 0.0f, 0.0f, 35.0f, 2.0f, 0.0f, false, oL, oR);
            CHECK(std::isfinite(oL) && std::isfinite(oR));
            if (n >= static_cast<int>(0.05 * kSampleRate) && n < static_cast<int>(0.2 * kSampleRate))
            {
                sum += static_cast<double>(oL) * oL + static_cast<double>(oR) * oR;
                ++count;
            }
        }
        return std::sqrt(sum / (2.0 * count));
    };

    const double plateRms = runSwitch(sdverb::FdnReverb::Algorithm::Plate);
    const double metalRms = runSwitch(sdverb::FdnReverb::Algorithm::Metal);
    std::cout << "  F4 family switch: tail rms PLATE=" << plateRms << " METAL=" << metalRms << "\n";
    CHECK(plateRms > 0.005);
    // The METAL residual is not the old tail: setAlgorithm keeps
    // the input filters (only the processor-level switch resets
    // them), so their ring at the switch is injected into the new
    // core and recirculates there. It is ~2% of the kept tail, so
    // the ratio -- not an absolute silence -- is the check that the
    // old FDN tail itself is gone after a topology switch.
    CHECK(metalRms < 0.05 * plateRms);
}

// F4: topology switch crossfades (processor level). Continuous sine,
// mix 100%, DENSE -> METAL mid-stream: the wet must not cut dead at
// the switch (the old reset gave ~0 for the first 25 ms: the
// shortest METAL comb needs 1117 samples to fill), and the new core
// must build a tail from the continuing input. With mix 0% the dry
// must be bit-identical to the input across the switch. DENSE ->
// CONV must also stay finite and build a convolution tail.
void testTopologySwitchCrossfade()
{
    const auto setup = [](SDVerbAudioProcessor& proc, float mixPct)
    {
        setParam(proc, "algo", 0.0f); // DENSE
        setParam(proc, "size", 35.0f);
        setParam(proc, "decay", 2.0f);
        setParam(proc, "predelay", 0.0f);
        setParam(proc, "damping", 0.0f);
        setParam(proc, "mix", mixPct);
        setParam(proc, "width", 100.0f);
        setParam(proc, "er_amount", 0.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 0.0f);
        setParam(proc, "lofi_enabled", 0.0f);
        setParam(proc, "out_limit", 0.0f);
    };
    const auto sineFn = [](int n)
    {
        const float v = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * n / kSampleRate));
        return std::array<float, 2> { v, v };
    };
    const int switchSample = 86 * 512; // chunk boundary, ~0.998 s
    const int total = static_cast<int>(2.0 * kSampleRate);

    // (a) mix 100%, DENSE -> METAL
    {
        SDVerbAudioProcessor proc;
        setup(proc, 100.0f);
        proc.prepareToPlay(kSampleRate, 512);
        const auto out = runProcessorStereo(proc, total, sineFn, switchSample, 1.0f);
        std::vector<float> left;
        left.reserve(out.size());
        for (const auto& s : out)
        {
            CHECK(std::isfinite(s[0]) && std::isfinite(s[1]));
            left.push_back(s[0]);
        }
        const double fadeOutRms = rmsInWindow(left, switchSample, switchSample + 176);
        const double newTailRms = rmsInWindow(left, switchSample + 13230, switchSample + 22050);
        std::cout << "  F4 topology switch: fade-out rms=" << fadeOutRms
                  << " new-tail rms=" << newTailRms << "\n";
        CHECK(fadeOutRms > 0.005);
        CHECK(newTailRms > 0.005);
    }

    // (b) mix 0%: the dry is never muted by the switch
    {
        SDVerbAudioProcessor proc;
        setup(proc, 0.0f);
        proc.prepareToPlay(kSampleRate, 512);
        const auto out = runProcessorStereo(proc, total, sineFn, switchSample, 1.0f);
        double maxErr = 0.0;
        for (int n = 0; n < total; ++n)
        {
            const float expected = sineFn(n)[0];
            maxErr = std::max(maxErr, static_cast<double>(std::abs(out[static_cast<size_t>(n)][0] - expected)));
            maxErr = std::max(maxErr, static_cast<double>(std::abs(out[static_cast<size_t>(n)][1] - expected)));
        }
        std::cout << "  F4 topology switch: dry max error=" << maxErr << "\n";
        CHECK(maxErr < 1.0e-6);
    }

    // (c) DENSE -> CONV: finite output, convolution tail builds up
    {
        SDVerbAudioProcessor proc;
        setup(proc, 100.0f);
        proc.prepareToPlay(kSampleRate, 512);
        const auto out = runProcessorStereo(proc, total, sineFn, switchSample, 6.0f);
        std::vector<float> left;
        left.reserve(out.size());
        for (const auto& s : out)
        {
            CHECK(std::isfinite(s[0]) && std::isfinite(s[1]));
            left.push_back(s[0]);
        }
        const double fadeOutRms = rmsInWindow(left, switchSample, switchSample + 176);
        const double newTailRms = rmsInWindow(left, switchSample + 13230, switchSample + 22050);
        std::cout << "  F4 FDN->CONV switch: fade-out rms=" << fadeOutRms
                  << " new-tail rms=" << newTailRms << "\n";
        CHECK(fadeOutRms > 0.005);
        CHECK(newTailRms > 0.005);
    }
}

// F5: Freeze returns to 0 while the mode is CONV (host parameter,
// with notification), and stays alone in the FDN modes.
void testConvFreezeReturnsToZero()
{
    SDVerbAudioProcessor proc;
    AllParamChangeCounter counter;
    const int freezeIndex = proc.getAPVTS().getParameter("freeze")->getParameterIndex();
    proc.addListener(&counter);

    setParam(proc, "algo", 6.0f); // CONV
    setParam(proc, "freeze", 1.0f);
    checkNear(getPlain(proc, "freeze"), 1.0f, 0.01f, "freeze on before rule");
    counter.total = 0;
    proc.applyConvFreezeRule();
    checkNear(getPlain(proc, "freeze"), 0.0f, 0.01f, "freeze returns to 0 in CONV");
    CHECK(counter.total >= 1);
    (void) freezeIndex;

    // Already 0: the rule is a no-op (no notification fired).
    counter.total = 0;
    proc.applyConvFreezeRule();
    CHECK(counter.total == 0);

    // DENSE leaves Freeze alone.
    setParam(proc, "algo", 0.0f);
    setParam(proc, "freeze", 1.0f);
    counter.total = 0;
    proc.applyConvFreezeRule();
    checkNear(getPlain(proc, "freeze"), 1.0f, 0.01f, "freeze stays on in DENSE");
    CHECK(counter.total == 0);

    proc.removeListener(&counter);
    std::cout << "  F5 CONV Freeze returns to 0: OK\n";
}

// F5: External with no sidechain connected falls back to the dry
// input and raises the fallback flag; Internal never raises it.
// With the fallback active and a silent dry input, the duck gain
// stays at 1 (nothing is detected).
void testExtTrigFallbackFlag()
{
    SDVerbAudioProcessor proc;
    proc.prepareToPlay(kSampleRate, 512);
    setParam(proc, "trig_source", 1.0f); // External
    setParam(proc, "duck_amount", 100.0f);
    setParam(proc, "duck_thresh", -36.0f);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    buf.clear();
    proc.processBlock(buf, midi);
    CHECK(proc.isExtTrigFallback());
    checkNear(proc.getDuckGainAtomic(), 1.0f, 0.01f, "duck gain stays 1 on fallback to silent dry");

    setParam(proc, "trig_source", 0.0f); // Internal
    proc.processBlock(buf, midi);
    CHECK(!proc.isExtTrigFallback());
    std::cout << "  F5 trigger fallback flag: OK\n";
}

// F10: mono output is the stereo mix folded to 0.5 * (L + R).
// Same input and parameters as a stereo run: the mono channel must
// match the fold of the stereo outputs sample by sample. L and R
// use different frequencies so the fold is actually exercised.
void testMonoOutput()
{
    const auto inputFn = [](int n)
    {
        const float l = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * n / kSampleRate));
        const float r = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 660.0 * n / kSampleRate));
        return std::array<float, 2> { l, r };
    };
    const auto setup = [](SDVerbAudioProcessor& proc)
    {
        setParam(proc, "algo", 0.0f); // DENSE
        setParam(proc, "size", 35.0f);
        setParam(proc, "decay", 1.0f);
        setParam(proc, "predelay", 0.0f);
        setParam(proc, "damping", 0.0f);
        setParam(proc, "mix", 100.0f);
        setParam(proc, "width", 100.0f);
        setParam(proc, "er_amount", 0.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 0.0f);
        setParam(proc, "lofi_enabled", 0.0f);
        setParam(proc, "out_limit", 0.0f);
    };
    const int total = static_cast<int>(kSampleRate);

    SDVerbAudioProcessor stereoProc;
    setup(stereoProc);
    stereoProc.prepareToPlay(kSampleRate, 512);
    const auto stereoOut = runProcessorStereo(stereoProc, total, inputFn);

    SDVerbAudioProcessor monoProc;
    auto monoLayout = monoProc.getBusesLayout();
    monoLayout.outputBuses.set(0, juce::AudioChannelSet::mono());
    CHECK(monoProc.setBusesLayout(monoLayout));
    CHECK(monoProc.getTotalNumOutputChannels() == 1);
    setup(monoProc);
    monoProc.prepareToPlay(kSampleRate, 512);
    std::vector<float> monoResult;
    {
        juce::MidiBuffer midi;
        int done = 0;
        while (done < total)
        {
            const int chunk = std::min(512, total - done);
            juce::AudioBuffer<float> buf(2, chunk); // stereo in, mono out
            for (int i = 0; i < chunk; ++i)
            {
                const auto v = inputFn(done + i);
                buf.setSample(0, i, v[0]);
                buf.setSample(1, i, v[1]);
            }
            monoProc.processBlock(buf, midi);
            for (int i = 0; i < chunk; ++i)
                monoResult.push_back(buf.getSample(0, i));
            done += chunk;
        }
    }
    CHECK(monoResult.size() == stereoOut.size());
    double maxErr = 0.0;
    for (size_t i = 0; i < monoResult.size(); ++i)
    {
        const float expected = 0.5f * (stereoOut[i][0] + stereoOut[i][1]);
        maxErr = std::max(maxErr, static_cast<double>(std::abs(monoResult[i] - expected)));
    }
    std::cout << "  F10 mono out: max fold error=" << maxErr << "\n";
    CHECK(maxErr < 1.0e-6);
}

// F10: a mono sidechain feeds the detector as L = R. Main input
// silent, trig External, duck 100% / thresh -36 dB: a loud mono
// sidechain must duck as much as the same signal on a stereo
// sidechain; with no sidechain the detector falls back to the
// silent dry input and the gain stays 1.
void testMonoSidechain()
{
    const auto runDuck = [](bool connected, bool monoSc)
    {
        SDVerbAudioProcessor proc;
        if (connected)
        {
            auto layout = proc.getBusesLayout();
            layout.inputBuses.set(1, monoSc ? juce::AudioChannelSet::mono()
                                             : juce::AudioChannelSet::stereo());
            CHECK(proc.setBusesLayout(layout));
        }
        setParam(proc, "trig_source", 1.0f); // External
        setParam(proc, "duck_amount", 100.0f);
        setParam(proc, "duck_thresh", -36.0f);
        setParam(proc, "duck_ratio", 4.0f); // v1.6.2 (F6): ratio 1.0 is no reduction now
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "mix", 100.0f);
        proc.prepareToPlay(kSampleRate, 512);
        juce::MidiBuffer midi;
        const int numChannels = connected ? (monoSc ? 3 : 4) : 2;
        const int total = static_cast<int>(kSampleRate);
        int done = 0;
        while (done < total)
        {
            const int chunk = std::min(512, total - done);
            juce::AudioBuffer<float> buf(numChannels, chunk);
            buf.clear();
            if (connected)
            {
                const int scCh = 2; // first sidechain channel
                for (int i = 0; i < chunk; ++i)
                {
                    const float v = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * (done + i) / kSampleRate));
                    buf.setSample(scCh, i, v);
                    if (!monoSc)
                        buf.setSample(scCh + 1, i, v);
                }
            }
            proc.processBlock(buf, midi);
            done += chunk;
        }
        return std::pair<float, bool> { proc.getDuckGainAtomic(), proc.isExtTrigFallback() };
    };

    const auto mono = runDuck(true, true);
    const auto stereo = runDuck(true, false);
    const auto unconnected = runDuck(false, false);
    std::cout << "  F10 mono SC: duckGain mono=" << mono.first << " stereo=" << stereo.first
              << " unconnected=" << unconnected.first
              << " fallback=" << unconnected.second << "\n";
    CHECK(mono.first < 0.3f);
    CHECK(stereo.first < 0.3f);
    CHECK(std::abs(mono.first - stereo.first) < 0.05f);
    CHECK(!mono.second);
    CHECK(!stereo.second);
    checkNear(unconnected.first, 1.0f, 0.01f, "unconnected sidechain does not duck silent dry");
    CHECK(unconnected.second);
}

// F11: A/B recall notifies the host only for parameters whose
// value changed (54 in v1.6.2 when every parameter moved: the
// memo's "48" is wrong, see VERIFICATION-2026-12-30.md; 52 from
// phases A/B plus decay_rate and mix_law from phase C),
// through the same setParamValue route as preset apply. Mix Lock
// writes the locked mix back last, so that recall notifies once
// more.
void testAbRecallNotifiesHost()
{
    SDVerbAudioProcessor proc;
    AllParamChangeCounter counter;
    proc.addListener(&counter);

    setParam(proc, "size", 77.0f);
    setParam(proc, "decay", 3.3f);
    setParam(proc, "mix", 66.0f);
    setParam(proc, "algo", 2.0f); // PLATE
    proc.storeAbSlot(0);

    // Move every parameter away from the stored values, so each
    // recall write is a real change as well as a notification.
    for (auto* p : proc.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p);
        CHECK(ranged != nullptr);
        const auto& range = ranged->getNormalisableRange();
        const float cur = ranged->convertFrom0to1(ranged->getValue());
        const float other = (cur > (range.start + range.end) * 0.5f) ? range.start : range.end;
        ranged->setValueNotifyingHost(ranged->convertTo0to1(other));
    }

    counter.total = 0;
    proc.recallAbSlot(0);
    std::cout << "  F11 A/B recall: notifications=" << counter.total << "\n";
    CHECK(counter.total == 54);
    checkNear(getPlain(proc, "size"), 77.0f, 0.01f, "recalled size");
    checkNear(getPlain(proc, "decay"), 3.3f, 0.01f, "recalled decay");
    checkNear(getPlain(proc, "mix"), 66.0f, 0.01f, "recalled mix");
    checkNear(getPlain(proc, "algo"), 2.0f, 0.01f, "recalled algo");

    // Mix Lock: the mix comes back from the lock, not the slot,
    // and that write-back notifies once more. Only the mix moved
    // since the previous recall, so the other 51 parameters are
    // unchanged and notify nothing: 1 (mix 10 -> 66) + 1 (Mix Lock
    // write-back to 10) = 2.
    setParam(proc, "mix", 10.0f);
    proc.setMixLock(true);
    counter.total = 0;
    proc.recallAbSlot(0);
    std::cout << "  F11 A/B recall with Mix Lock: notifications=" << counter.total << "\n";
    CHECK(counter.total == 2);
    checkNear(getPlain(proc, "mix"), 10.0f, 0.01f, "mix lock keeps mix");

    proc.setMixLock(false);

    // No-op recall: restore the mix to the slot value first, so
    // every parameter already holds its stored value. No
    // parameter may notify. This guards the 1e-6 tolerance in
    // the skip comparison (S-B4a): with a skewed range the
    // plain -> normalised round trip can be off by 1 ulp, and
    // without the tolerance that would notify once per such
    // parameter.
    setParam(proc, "mix", 66.0f);
    counter.total = 0;
    proc.recallAbSlot(0);
    std::cout << "  F11 A/B recall with no changes: notifications=" << counter.total << "\n";
    CHECK(counter.total == 0);

    proc.removeListener(&counter);
    std::cout << "  F11 A/B recall notifies host: OK\n";
}

// F6/F7/F8: the phase-C parameters have their documented defaults,
// survive a state save/restore round trip, and are set by preset
// apply (factory presets keep the old behaviour: Decay Sync at
// 10 beats, Linear mix).
void testPhaseCDefaultsAndRestore()
{
    SDVerbAudioProcessor proc;
    checkNear(getPlain(proc, "duck_ratio"), 1.0f, 0.01f, "duck_ratio default");
    checkNear(getPlain(proc, "duck_mode"), 0.0f, 0.01f, "duck_mode default");
    checkNear(getPlain(proc, "decay_rate"), 4.0f, 0.01f, "decay_rate default (10 beats)");
    checkNear(getPlain(proc, "mix_law"), 0.0f, 0.01f, "mix_law default (Linear)");
    CHECK(proc.getAPVTS().getParameter("decay_rate")->getCurrentValueAsText() == "10 Beats");
    CHECK(proc.getAPVTS().getParameter("mix_law")->getCurrentValueAsText() == "Linear");
    CHECK(proc.getAPVTS().getParameter("duck_mode")->getCurrentValueAsText() == "Single");

    setParam(proc, "duck_ratio", 4.0f);
    setParam(proc, "duck_mode", 1.0f);
    setParam(proc, "decay_rate", 5.0f);
    setParam(proc, "mix_law", 1.0f);
    CHECK(proc.getAPVTS().getParameter("decay_rate")->getCurrentValueAsText() == "4 Bars");
    CHECK(proc.getAPVTS().getParameter("mix_law")->getCurrentValueAsText() == "Equal Power");
    CHECK(proc.getAPVTS().getParameter("duck_mode")->getCurrentValueAsText() == "2-Stage");
    juce::MemoryBlock state;
    proc.getStateInformation(state);
    SDVerbAudioProcessor restored;
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    checkNear(getPlain(restored, "duck_ratio"), 4.0f, 0.01f, "restored duck_ratio");
    checkNear(getPlain(restored, "duck_mode"), 1.0f, 0.01f, "restored duck_mode");
    checkNear(getPlain(restored, "decay_rate"), 5.0f, 0.01f, "restored decay_rate");
    checkNear(getPlain(restored, "mix_law"), 1.0f, 0.01f, "restored mix_law");

    // Preset apply sets the new parameters to the preset values
    // (all factory presets keep the defaults: decay_rate 10 beats,
    // mix_law Linear).
    proc.setCurrentProgram(0);
    checkNear(getPlain(proc, "decay_rate"), 4.0f, 0.01f, "preset 0 decay_rate");
    checkNear(getPlain(proc, "mix_law"), 0.0f, 0.01f, "preset 0 mix_law");
    proc.setCurrentProgram(15); // Vocal - BPM Sync + Wet EQ (decay_sync on)
    checkNear(getPlain(proc, "decay_sync"), 1.0f, 0.01f, "preset 15 decay_sync");
    checkNear(getPlain(proc, "decay_rate"), 4.0f, 0.01f, "preset 15 decay_rate");
    std::cout << "  F6/F7/F8 phase-C defaults/restore/preset: OK\n";
}

// v1.6.2 (S-C3): a state saved by v1.6.1 (49 parameters, without
// the five new ones) restores with the new parameters at their
// defaults and the existing parameters at their saved values.
// The state is built by saving a current state and stripping the
// five PARAM children, the same XML round-trip pattern as the
// version-1 state test in V160AuditFixesTest. The restored
// instance first has the five moved away from their defaults, so
// the test only passes if setStateInformation resets a parameter
// missing from the state (JUCE's replaceState alone leaves it
// untouched). The task text says "52 parameters" for the v1.6.1
// state; the count is 49 (54 now, minus the five new ones).
void testV161StateRestoresWithNewParamDefaults()
{
    static const char* kV162ParamIds[] = {
        "nonlin_hold_ms", "er_source", "lofi_steps",
        "decay_rate", "mix_law"
    };

    SDVerbAudioProcessor proc;
    setParam(proc, "size", 77.0f);
    setParam(proc, "decay", 3.3f);
    setParam(proc, "mix", 66.0f);
    setParam(proc, "duck_ratio", 4.0f);
    setParam(proc, "algo", 2.0f); // PLATE
    setParam(proc, "nonlin_hold_ms", 1000.0f);
    setParam(proc, "er_source", 1.0f);
    setParam(proc, "lofi_steps", 256.0f);
    setParam(proc, "decay_rate", 5.0f);
    setParam(proc, "mix_law", 1.0f);

    juce::MemoryBlock state;
    proc.getStateInformation(state);
    std::unique_ptr<juce::XmlElement> xml(
        juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize())));
    CHECK(xml != nullptr);
    int paramCount = 0;
    for (int i = xml->getNumChildElements() - 1; i >= 0; --i)
    {
        auto* child = xml->getChildElement(i);
        if (child == nullptr || !child->hasTagName("PARAM"))
            continue;
        ++paramCount;
        const juce::String id = child->getStringAttribute("id");
        for (const char* v162id : kV162ParamIds)
        {
            if (id == v162id)
            {
                xml->removeChildElement(child, true);
                --paramCount;
                break;
            }
        }
    }
    // v1.6.1 saved 49 parameters (54 now, minus the five new ones).
    CHECK(paramCount == 49);
    juce::MemoryBlock stateV161;
    juce::AudioProcessor::copyXmlToBinary(*xml, stateV161);

    // Move the five new parameters away from their defaults first:
    // without the reset in setStateInformation they would keep
    // these stale values after the load.
    SDVerbAudioProcessor restored;
    setParam(restored, "nonlin_hold_ms", 1000.0f);
    setParam(restored, "er_source", 1.0f);
    setParam(restored, "lofi_steps", 256.0f);
    setParam(restored, "decay_rate", 5.0f);
    setParam(restored, "mix_law", 1.0f);
    restored.setStateInformation(stateV161.getData(), static_cast<int>(stateV161.getSize()));

    checkNear(getPlain(restored, "nonlin_hold_ms"), 320.0f, 0.01f, "v1.6.1 state nonlin_hold_ms default");
    checkNear(getPlain(restored, "er_source"), 0.0f, 0.01f, "v1.6.1 state er_source default (Dry)");
    checkNear(getPlain(restored, "lofi_steps"), 384.0f, 0.01f, "v1.6.1 state lofi_steps default");
    checkNear(getPlain(restored, "decay_rate"), 4.0f, 0.01f, "v1.6.1 state decay_rate default (10 Beats)");
    checkNear(getPlain(restored, "mix_law"), 0.0f, 0.01f, "v1.6.1 state mix_law default (Linear)");
    checkNear(getPlain(restored, "size"), 77.0f, 0.01f, "v1.6.1 state size");
    checkNear(getPlain(restored, "decay"), 3.3f, 0.01f, "v1.6.1 state decay");
    checkNear(getPlain(restored, "mix"), 66.0f, 0.01f, "v1.6.1 state mix");
    checkNear(getPlain(restored, "duck_ratio"), 4.0f, 0.01f, "v1.6.1 state duck_ratio");
    checkNear(getPlain(restored, "algo"), 2.0f, 0.01f, "v1.6.1 state algo");
    std::cout << "  v1.6.1 state restores with new-param defaults: OK\n";
}

// F6: ratio 1.0 at the processor level is bit-identical to the
// ducker off. Same input, same settings, only duck_amount /
// duck_ratio differ: with ratio 1 the duck gain stays at 1.0, so
// the wet (and the output) must match the duck-off run sample
// by sample. 2-Stage with ratio 1 must match as well: its second
// stage follows a first stage that never moves.
void testDuckRatioOneIsBitIdentical()
{
    const auto setup = [](SDVerbAudioProcessor& proc, float duckAmt, float ratio, float mode)
    {
        setParam(proc, "algo", 0.0f); // DENSE
        setParam(proc, "size", 35.0f);
        setParam(proc, "decay", 1.0f);
        setParam(proc, "predelay", 0.0f);
        setParam(proc, "damping", 0.0f);
        setParam(proc, "mix", 100.0f);
        setParam(proc, "width", 100.0f);
        setParam(proc, "er_amount", 0.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", duckAmt);
        setParam(proc, "duck_thresh", -36.0f);
        setParam(proc, "duck_ratio", ratio);
        setParam(proc, "duck_mode", mode);
        setParam(proc, "lofi_enabled", 0.0f);
        setParam(proc, "out_limit", 0.0f);
    };
    const auto sineFn = [](int n)
    {
        return 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * n / kSampleRate));
    };
    const int total = static_cast<int>(kSampleRate);

    SDVerbAudioProcessor procOff;
    setup(procOff, 0.0f, 1.0f, 0.0f);
    procOff.prepareToPlay(kSampleRate, 512);
    const auto outOff = runProcessor(procOff, total, sineFn);

    SDVerbAudioProcessor procRatio1;
    setup(procRatio1, 100.0f, 1.0f, 0.0f);
    procRatio1.prepareToPlay(kSampleRate, 512);
    const auto outRatio1 = runProcessor(procRatio1, total, sineFn);

    SDVerbAudioProcessor procRatio1Two;
    setup(procRatio1Two, 100.0f, 1.0f, 1.0f);
    procRatio1Two.prepareToPlay(kSampleRate, 512);
    const auto outRatio1Two = runProcessor(procRatio1Two, total, sineFn);

    CHECK(outOff.size() == outRatio1.size());
    CHECK(outOff.size() == outRatio1Two.size());
    double maxErr1 = 0.0, maxErr2 = 0.0;
    for (size_t i = 0; i < outOff.size(); ++i)
    {
        maxErr1 = std::max(maxErr1, static_cast<double>(std::abs(outRatio1[i] - outOff[i])));
        maxErr2 = std::max(maxErr2, static_cast<double>(std::abs(outRatio1Two[i] - outOff[i])));
    }
    std::cout << "  F6 ratio 1 vs duck off: max err=" << maxErr1
              << " (2-Stage: " << maxErr2 << ")\n";
    CHECK(maxErr1 <= 0.0);
    CHECK(maxErr2 <= 0.0);
}

// F7: Decay Sync follows the decay_rate note value: 60 / BPM *
// beats, capped at 10 s. 1/4 = 1 beat, 1/2 = 2, 1 bar = 4,
// 2 bars = 8, 10 beats = 10 (the legacy rule, the default),
// 4 bars = 16 beats -- not 10 beats (the memo's "4 bars =
// 10 beats" is wrong; see VERIFICATION-2026-12-30.md).
void testDecaySyncNoteValues()
{
    checkNear(sdverb::getDecayRateBeats(0), 1.0f, 0.0f, "decay rate 1/4");
    checkNear(sdverb::getDecayRateBeats(1), 2.0f, 0.0f, "decay rate 1/2");
    checkNear(sdverb::getDecayRateBeats(2), 4.0f, 0.0f, "decay rate 1 bar");
    checkNear(sdverb::getDecayRateBeats(3), 8.0f, 0.0f, "decay rate 2 bars");
    checkNear(sdverb::getDecayRateBeats(4), 10.0f, 0.0f, "decay rate 10 beats");
    checkNear(sdverb::getDecayRateBeats(5), 16.0f, 0.0f, "decay rate 4 bars");
    checkNear(sdverb::getDecayRateBeats(99), 16.0f, 0.0f, "decay rate clamps high");
    checkNear(sdverb::getDecayRateBeats(-1), 1.0f, 0.0f, "decay rate clamps low");

    checkNear(sdverb::decaySyncSeconds(120.0, 0), 0.5f, 0.001f, "decay sync 120 BPM 1/4");
    checkNear(sdverb::decaySyncSeconds(120.0, 1), 1.0f, 0.001f, "decay sync 120 BPM 1/2");
    checkNear(sdverb::decaySyncSeconds(120.0, 2), 2.0f, 0.001f, "decay sync 120 BPM 1 bar");
    checkNear(sdverb::decaySyncSeconds(120.0, 3), 4.0f, 0.001f, "decay sync 120 BPM 2 bars");
    checkNear(sdverb::decaySyncSeconds(120.0, 4), 5.0f, 0.001f, "decay sync 120 BPM 10 beats");
    checkNear(sdverb::decaySyncSeconds(120.0, 5), 8.0f, 0.001f, "decay sync 120 BPM 4 bars");
    checkNear(sdverb::decaySyncSeconds(240.0, 5), 4.0f, 0.001f, "decay sync 240 BPM 4 bars");
    checkNear(sdverb::decaySyncSeconds(30.0, 5), 10.0f, 0.001f, "decay sync 30 BPM 4 bars capped");
    checkNear(sdverb::decaySyncSeconds(60.0, 0), 1.0f, 0.001f, "decay sync 60 BPM 1/4");
    // No index: the legacy 60 / BPM * 10 s rule (V130 test covers
    // the same values; this pins the default index to 10 beats).
    checkNear(sdverb::decaySyncSeconds(120.0), 5.0f, 0.001f, "decay sync default index");

    // Processor level: Decay Sync on, Manual BPM 120, decay_rate
    // 4 bars -> the tail length is the 8 s sync decay plus the
    // 10 ms pre-delay and the 0.1 s report margin. With the
    // default 10 beats it is 5 s instead.
    const auto tailForRate = [](float rateIdx)
    {
        SDVerbAudioProcessor proc;
        proc.prepareToPlay(kSampleRate, 512);
        setParam(proc, "algo", 0.0f); // DENSE
        setParam(proc, "bpm_host", 0.0f);
        setParam(proc, "bpm_manual", 120.0f);
        setParam(proc, "decay_sync", 1.0f);
        setParam(proc, "decay_rate", rateIdx);
        setParam(proc, "predelay", 10.0f);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        buf.clear();
        proc.processBlock(buf, midi);
        return proc.getTailLengthSeconds();
    };
    const double tail4Bars = tailForRate(5.0f);
    const double tail10Beats = tailForRate(4.0f);
    std::cout << "  F7 tail length: 4 bars=" << tail4Bars << " 10 beats=" << tail10Beats << "\n";
    checkNear(static_cast<float>(tail4Bars), 8.11f, 0.01f, "tail length 4 bars at 120 BPM");
    checkNear(static_cast<float>(tail10Beats), 5.11f, 0.01f, "tail length 10 beats at 120 BPM");
    std::cout << "  F7 decay sync note values: OK\n";
}

// F8: the default mix law is Linear (the old behaviour), and
// Equal Power removes the 3 dB dip at 50% for uncorrelated wet.
// At mix 50% the equal-power output is exactly sqrt(2) times the
// linear output, sample by sample (both the dry and the wet are
// scaled by the same factor), whatever the correlation is. At
// the 0% and 100% endpoints both laws agree.
void testMixLaw()
{
    const auto runMix = [](float mixPct, float law)
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "algo", 0.0f); // DENSE
        setParam(proc, "size", 35.0f);
        setParam(proc, "decay", 1.0f);
        setParam(proc, "predelay", 0.0f);
        setParam(proc, "damping", 0.0f);
        setParam(proc, "mix", mixPct);
        setParam(proc, "width", 100.0f);
        setParam(proc, "mix_law", law);
        setParam(proc, "er_amount", 0.0f);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 0.0f);
        setParam(proc, "lofi_enabled", 0.0f);
        setParam(proc, "out_limit", 0.0f);
        // Params first, then prepare: prepareToPlay seeds the mix
        // smoother from the parameter, so the mix is exactly the
        // requested value from the first sample (a 5 ms ramp from
        // the 30% default would break the sqrt(2) proportionality
        // below, which only holds at exactly 50%).
        proc.prepareToPlay(kSampleRate, 512);
        const int total = static_cast<int>(kSampleRate);
        return runProcessor(proc, total, [](int n)
        {
            return 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * n / kSampleRate));
        });
    };

    // 50%: equal-power output is sqrt(2) x the linear output.
    const auto lin50 = runMix(50.0f, 0.0f);
    const auto eq50 = runMix(50.0f, 1.0f);
    CHECK(lin50.size() == eq50.size());
    const double sqrt2 = std::sqrt(2.0);
    double maxErr = 0.0;
    double linRms = 0.0, eqRms = 0.0;
    for (size_t i = 0; i < lin50.size(); ++i)
    {
        maxErr = std::max(maxErr, static_cast<double>(std::abs(eq50[i] - static_cast<float>(sqrt2 * lin50[i]))));
        linRms += static_cast<double>(lin50[i]) * lin50[i];
        eqRms += static_cast<double>(eq50[i]) * eq50[i];
    }
    linRms = std::sqrt(linRms / lin50.size());
    eqRms = std::sqrt(eqRms / eq50.size());
    std::cout << "  F8 mix 50%: linear rms=" << linRms << " equal-power rms=" << eqRms
              << " ratio=" << eqRms / linRms << " max err vs sqrt(2)=" << maxErr << "\n";
    CHECK(maxErr < 1.0e-5);
    CHECK(std::abs(eqRms / linRms - sqrt2) < 0.01);

    // Endpoints: both laws agree (0% is dry in both, 100% is wet
    // in both; the cos(pi/2) term at 100% is ~4e-8, not exactly 0,
    // so the endpoint check is a tight tolerance, not bit identity).
    const auto checkEndpoints = [&](float mixPct)
    {
        const auto lin = runMix(mixPct, 0.0f);
        const auto eq = runMix(mixPct, 1.0f);
        CHECK(lin.size() == eq.size());
        double err = 0.0;
        for (size_t i = 0; i < lin.size(); ++i)
            err = std::max(err, static_cast<double>(std::abs(eq[i] - lin[i])));
        std::cout << "  F8 mix endpoint " << mixPct << "%: max err=" << err << "\n";
        CHECK(err < 1.0e-6);
    };
    checkEndpoints(0.0f);
    checkEndpoints(100.0f);

    // The default law is Linear: a fresh processor (default
    // mix_law) renders bit-identically to an explicit Linear run.
    const auto freshDefault = runMix(50.0f, 0.0f);
    CHECK(freshDefault.size() == lin50.size());
    double defaultErr = 0.0;
    for (size_t i = 0; i < lin50.size(); ++i)
        defaultErr = std::max(defaultErr, static_cast<double>(std::abs(freshDefault[i] - lin50[i])));
    CHECK(defaultErr <= 0.0);
    std::cout << "  F8 mix law: OK\n";
}

// v1.6.2 (S-C2): the bypass-fade tail follows the mix law. At
// mix 50% the Equal Power tail is sin(pi/4) = 0.7071 times the wet,
// the Linear tail 0.5 times: the Equal Power tail RMS is sqrt(2)
// times the Linear one. At 0% both are silent, at 100% both are
// identical (sin(pi/2) = 1). The dry input is silence during the
// bypassed block, so the output is the tail itself.
void testBypassFadeTailFollowsMixLaw()
{
    const auto tailRms = [](float mixLaw, float mixPct)
    {
        SDVerbAudioProcessor proc;
        setParam(proc, "algo", 0.0f); // DENSE
        setParam(proc, "size", 50.0f);
        setParam(proc, "decay", 2.0f);
        setParam(proc, "predelay", 0.0f);
        setParam(proc, "damping", 0.0f);
        setParam(proc, "mix", mixPct);
        setParam(proc, "mix_law", mixLaw);
        setParam(proc, "gate_enabled", 0.0f);
        setParam(proc, "duck_amount", 0.0f);
        setParam(proc, "er_amount", 0.0f);
        setParam(proc, "lofi_enabled", 0.0f);
        setParam(proc, "out_limit", 0.0f);
        proc.prepareToPlay(kSampleRate, 512);
        juce::MidiBuffer midi;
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
        // First bypassed block: dry input is silence, so the output
        // is the fading tail alone.
        buf.clear();
        proc.processBlockBypassed(buf, midi);
        double sum = 0.0;
        for (int ch = 0; ch < 2; ++ch)
            for (int n = 0; n < 512; ++n)
            {
                const double v = buf.getSample(ch, n);
                sum += v * v;
            }
        return std::sqrt(sum / (2 * 512));
    };

    const double lin50 = tailRms(0.0f, 50.0f);
    const double eq50 = tailRms(1.0f, 50.0f);
    std::cout << "  bypass fade tail RMS at 50%: Linear=" << lin50 << " EqualPower=" << eq50 << "\n";
    CHECK(lin50 > 1.0e-6);
    checkNear(static_cast<float>(eq50 / lin50), 1.41421356f, 0.001f, "bypass fade Equal Power / Linear ratio");
    const double lin0 = tailRms(0.0f, 0.0f);
    const double eq0 = tailRms(1.0f, 0.0f);
    // RMS is non-negative, so <= 0.0 is the exact-zero check
    // without a float == comparison.
    CHECK(lin0 <= 0.0);
    CHECK(eq0 <= 0.0);
    const double lin100 = tailRms(0.0f, 100.0f);
    const double eq100 = tailRms(1.0f, 100.0f);
    CHECK(lin100 > 1.0e-6);
    checkNear(static_cast<float>(eq100 / lin100), 1.0f, 0.001f, "bypass fade 100% ratio");
    std::cout << "  bypass fade tail follows mix law: OK\n";
}

// F9: no lookahead was added, so the reported latency stays 0
// and the limiter still clamps at the -0.2 dBFS ceiling on a
// sample-peak basis. The spec (sample peak, not true peak) is
// written in README.md / README.en.md; this test pins the two
// measurable halves of it (PDC 0, ceiling held sample by sample).
void testLimiterSamplePeakZeroLatency()
{
    SDVerbAudioProcessor proc;
    CHECK(proc.getLatencySamples() == 0);

    const auto runLimit = [](bool limitOn)
    {
        SDVerbAudioProcessor p;
        setParam(p, "algo", 0.0f); // DENSE
        setParam(p, "mix", 0.0f);  // dry only: the output is the input through the limiter
        setParam(p, "out_gain", 0.0f);
        setParam(p, "out_limit", limitOn ? 1.0f : 0.0f);
        p.prepareToPlay(kSampleRate, 512);
        const int total = static_cast<int>(kSampleRate);
        const auto out = runProcessor(p, total, [](int n)
        {
            return 2.0f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 440.0 * n / kSampleRate));
        });
        double peak = 0.0;
        for (const float s : out)
        {
            CHECK(std::isfinite(s));
            peak = std::max(peak, static_cast<double>(std::abs(s)));
        }
        return peak;
    };

    const float ceiling = std::pow(10.0f, -0.2f / 20.0f);
    const double peakOn = runLimit(true);
    const double peakOff = runLimit(false);
    std::cout << "  F9 limiter: peak on=" << peakOn << " off=" << peakOff
              << " ceiling=" << ceiling << "\n";
    CHECK(peakOn <= static_cast<double>(ceiling) + 1.0e-6);
    CHECK(peakOn > 0.9);
    CHECK(peakOff > 1.5);
    std::cout << "  F9 limiter sample peak, zero latency: OK\n";
}

void testParseFreqValueUnitless()
{
    CHECK(std::abs(sdverb::parseFreqValue("500", -1.0) - 500.0) < 1e-6);
    CHECK(std::abs(sdverb::parseFreqValue("1.5 kHz", -1.0) - 1500.0) < 1e-6);
    CHECK(std::abs(sdverb::parseFreqValue("2k", -1.0) - 2000.0) < 1e-6);
    CHECK(std::abs(sdverb::parseFreqValue("250Hz", -1.0) - 250.0) < 1e-6);
    CHECK(std::abs(sdverb::parseFreqValue("abc", 42.0) - 42.0) < 1e-6);
    std::cout << "  parseFreqValue unitless/suffix handling: OK\n";
}

} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    std::cout << "Running V162FeaturesTest...\n";
    testParseFreqValueUnitless();
    testTailModeRenameAndDefaults();
    testNonlinHoldNotLinkedToDecay();
    testShimmerNormalization();
    testShimmerDisplayDuringSilence();
    testErSource();
    testLofiSteps();
    testLofiAntiAlias();
    testFdnFamilySwitchKeepsTail();
    testTopologySwitchCrossfade();
    testConvFreezeReturnsToZero();
    testExtTrigFallbackFlag();
    testMonoOutput();
    testMonoSidechain();
    testAbRecallNotifiesHost();
    testPhaseCDefaultsAndRestore();
    testV161StateRestoresWithNewParamDefaults();
    testDuckRatioOneIsBitIdentical();
    testDecaySyncNoteValues();
    testMixLaw();
    testBypassFadeTailFollowsMixLaw();
    testLimiterSamplePeakZeroLatency();

    std::cout << "All V162FeaturesTest checks PASSED.\n";
    return 0;
}
