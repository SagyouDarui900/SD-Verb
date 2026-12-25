#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "StrictParse.h"
#include "dsp/FactoryPresets.h"
#include "dsp/RateTables.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <random>

using sdverb::kFactoryPresets;
using sdverb::kNumFactoryPresets;

SDVerbAudioProcessor::SDVerbAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         // Audit fix (P1): external sidechain bus for the
                         // gate/ducker trigger (VST3 kAux: REAPER shows it
                         // as channels 3/4). Disabled by default, so hosts
                         // that never enable it see the old stereo-only
                         // layout and existing projects are unaffected.
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "Parameters", createParameterLayout())
{
    algoParam        = apvts.getRawParameterValue("algo");
    sizeParam        = apvts.getRawParameterValue("size");
    decayParam       = apvts.getRawParameterValue("decay");
    pdlySyncParam    = apvts.getRawParameterValue("pdly_sync");
    predelayParam    = apvts.getRawParameterValue("predelay");
    pdlyRateParam    = apvts.getRawParameterValue("pdly_rate");
    dampingParam     = apvts.getRawParameterValue("damping");
    inHpfParam       = apvts.getRawParameterValue("in_hpf");
    inLpfParam       = apvts.getRawParameterValue("in_lpf");
    gateEnabledParam = apvts.getRawParameterValue("gate_enabled");
    gateThreshParam  = apvts.getRawParameterValue("gate_thresh");
    gateSyncParam    = apvts.getRawParameterValue("gate_sync");
    gateHoldParam    = apvts.getRawParameterValue("gate_hold");
    gateRateParam    = apvts.getRawParameterValue("gate_rate");
    gateRelParam     = apvts.getRawParameterValue("gate_rel");
    duckAmountParam  = apvts.getRawParameterValue("duck_amount");
    duckThreshParam  = apvts.getRawParameterValue("duck_thresh");
    duckRatioParam   = apvts.getRawParameterValue("duck_ratio");
    duckReleaseParam = apvts.getRawParameterValue("duck_release");
    outGainParam     = apvts.getRawParameterValue("out_gain");
    outLimitParam    = apvts.getRawParameterValue("out_limit");
    erBalanceParam   = apvts.getRawParameterValue("er_balance");
    erSizeParam      = apvts.getRawParameterValue("er_size");
    decayLowParam    = apvts.getRawParameterValue("decay_low");
    decayMidParam    = apvts.getRawParameterValue("decay_mid");
    decayHighParam   = apvts.getRawParameterValue("decay_high");
    modRateParam     = apvts.getRawParameterValue("mod_rate");
    diffusionParam   = apvts.getRawParameterValue("diffusion");
    tailModeParam    = apvts.getRawParameterValue("tail_mode");
    lofiEnabledParam = apvts.getRawParameterValue("lofi_enabled");
    widthParam       = apvts.getRawParameterValue("width");
    mixParam         = apvts.getRawParameterValue("mix");
    modDepthParam    = apvts.getRawParameterValue("mod_depth");
    shimAmountParam  = apvts.getRawParameterValue("shim_amount");
    shimIntervalParam = apvts.getRawParameterValue("shim_interval");
    irSelectParam    = apvts.getRawParameterValue("ir_select");
    irReverseParam   = apvts.getRawParameterValue("ir_reverse");
    bpmManualParam   = apvts.getRawParameterValue("bpm_manual");
    bpmHostParam     = apvts.getRawParameterValue("bpm_host");
    decaySyncParam   = apvts.getRawParameterValue("decay_sync");
    wetHpfParam      = apvts.getRawParameterValue("wet_hpf");
    wetLpfParam      = apvts.getRawParameterValue("wet_lpf");
    wetMidParam      = apvts.getRawParameterValue("wet_mid");
    wetMidFreqParam  = apvts.getRawParameterValue("wet_mid_freq");
    erAmountParam    = apvts.getRawParameterValue("er_amount");
    freezeParam      = apvts.getRawParameterValue("freeze");
    duckModeParam    = apvts.getRawParameterValue("duck_mode");
    lrDelayParam     = apvts.getRawParameterValue("lr_delay");
    trigSourceParam  = apvts.getRawParameterValue("trig_source");

    // Rebuild the convolution IR when a relevant parameter changes
    // (ir_select / ir_reverse / size / decay / sample rate / user IR source)
    startTimerHz(15);
}

juce::AudioProcessorValueTreeState::ParameterLayout SDVerbAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("algo", 1), "Mode",
        juce::StringArray { "DENSE", "METAL", "PLATE", "MOD", "SHIMMER", "SPRING", "CONV", "CHAMBER", "ROOM" }, 0));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("size", 1), "Size",
        juce::NormalisableRange<float>(10.0f, 100.0f, 0.1f), 35.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    // v1.5.0: Decay range extended from 0.05-5.0 s to 0.05-10.0 s.
    // Old saved states store normalised values, so setStateInformation
    // re-decodes Decay through the old range for states saved before
    // v1.5.0 (see there); presets use plain values and are unaffected.
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("decay", 1), "Decay",
        juce::NormalisableRange<float>(0.05f, 10.0f, 0.01f, 0.45f), 0.80f,
        juce::AudioParameterFloatAttributes().withLabel("s")));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("pdly_sync", 1), "Pre-Delay Sync", false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("predelay", 1), "Pre-Delay",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 10.0f,
        juce::AudioParameterFloatAttributes().withLabel("ms")));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("pdly_rate", 1), "Pre-Delay Rate",
        juce::StringArray { "1/64", "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4", "1/2", "1/8D", "1/4D" }, 1));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("damping", 1), "Damping",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 40.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("in_hpf", 1), "Low Cut",
        juce::NormalisableRange<float>(20.0f, 1000.0f, 1.0f, 0.35f), 120.0f,
        juce::AudioParameterFloatAttributes().withLabel("Hz")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("in_lpf", 1), "High Cut",
        juce::NormalisableRange<float>(1000.0f, 20000.0f, 1.0f, 0.35f), 12000.0f,
        juce::AudioParameterFloatAttributes().withLabel("Hz")));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("gate_enabled", 1), "Gate Active", false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("gate_thresh", 1), "Gate Thresh",
        juce::NormalisableRange<float>(-60.0f, 0.0f, 0.1f), -24.0f,
        juce::AudioParameterFloatAttributes().withLabel("dB")));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("gate_sync", 1), "Hold Sync", false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("gate_hold", 1), "Hold Time",
        juce::NormalisableRange<float>(0.0f, 500.0f, 0.5f), 80.0f,
        juce::AudioParameterFloatAttributes().withLabel("ms")));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("gate_rate", 1), "Hold Rate",
        juce::StringArray { "1/32", "1/16", "1/8", "1/4", "1/16T", "1/8D" }, 1));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("gate_rel", 1), "Gate Rel",
        juce::NormalisableRange<float>(5.0f, 300.0f, 0.5f, 0.6f), 30.0f,
        juce::AudioParameterFloatAttributes().withLabel("ms")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("duck_amount", 1), "Ducking",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("lofi_enabled", 1), "Lo-Fi Feedback", false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("width", 1), "Width",
        juce::NormalisableRange<float>(0.0f, 200.0f, 0.5f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("mix", 1), "Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 30.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    // --- v1.2.0 parameters (appended at the end; existing order is unchanged) ---
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("mod_depth", 1), "Mod Depth",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("shim_amount", 1), "Shimmer Amount",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("shim_interval", 1), "Shimmer Interval",
        juce::StringArray { "+12", "+7", "+19" }, 0));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("ir_select", 1), "Impulse Response",
        juce::StringArray { "Room", "Plate", "Hall", "User File" }, 2));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("ir_reverse", 1), "IR Reverse", false));

    // --- v1.3.0 parameters (appended at the end; existing order is unchanged) ---
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("bpm_manual", 1), "Manual BPM",
        juce::NormalisableRange<float>(20.0f, 300.0f, 0.5f), 120.0f,
        juce::AudioParameterFloatAttributes().withLabel("BPM")));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("bpm_host", 1), "Use Host BPM", true));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("decay_sync", 1), "Decay Sync", false));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("wet_hpf", 1), "Wet Low Cut",
        juce::NormalisableRange<float>(20.0f, 1000.0f, 1.0f, 0.35f), 20.0f,
        juce::AudioParameterFloatAttributes().withLabel("Hz")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("wet_lpf", 1), "Wet High Cut",
        juce::NormalisableRange<float>(1000.0f, 20000.0f, 1.0f, 0.35f), 20000.0f,
        juce::AudioParameterFloatAttributes().withLabel("Hz")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("wet_mid", 1), "Wet Mid",
        juce::NormalisableRange<float>(-24.0f, 6.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("dB")));

    // Audit fix (P1): Wet Mid frequency (was a fixed 500 Hz in
    // WetEq). 100-5000 Hz, default 500 Hz = the old fixed value,
    // so existing presets sound the same.
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("wet_mid_freq", 1), "Wet Mid Freq",
        juce::NormalisableRange<float>(100.0f, 5000.0f, 1.0f, 0.35f), 500.0f,
        juce::AudioParameterFloatAttributes().withLabel("Hz")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("er_amount", 1), "Early Refl",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("freeze", 1), "Freeze", false));

    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("duck_mode", 1), "Duck Mode",
        juce::StringArray { "Single", "2-Stage" }, 0));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("lr_delay", 1), "L/R Delay",
        juce::NormalisableRange<float>(0.0f, 40.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("ms")));

    // --- v1.4.0 parameters (appended at the end; existing order is unchanged) ---
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("duck_thresh", 1), "Duck Thresh",
        juce::NormalisableRange<float>(-60.0f, 0.0f, 0.1f), -36.0f,
        juce::AudioParameterFloatAttributes().withLabel("dB")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("duck_ratio", 1), "Duck Ratio",
        juce::NormalisableRange<float>(1.0f, 10.0f, 0.1f), 1.0f,
        juce::AudioParameterFloatAttributes().withLabel(":1")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("duck_release", 1), "Duck Release",
        juce::NormalisableRange<float>(10.0f, 500.0f, 1.0f, 0.5f), 80.0f,
        juce::AudioParameterFloatAttributes().withLabel("ms")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("out_gain", 1), "Output Gain",
        juce::NormalisableRange<float>(-24.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("dB")));

    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID("out_limit", 1), "Output Limiter", true));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("er_balance", 1), "ER Balance",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 50.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("er_size", 1), "ER Size",
        juce::NormalisableRange<float>(0.5f, 2.0f, 0.01f), 1.0f,
        juce::AudioParameterFloatAttributes().withLabel("x")));

    // --- v1.5.0 parameters (appended at the end; existing order is unchanged) ---
    // Band Decay (low / mid / high multipliers, 0.25-4.0x, default 1.0x):
    // one control set, so decay_low is the low band of it, not a
    // separate feature. Only the FDN cores use them (DENSE / PLATE /
    // MOD / SHIMMER / CHAMBER / ROOM); METAL / SPRING / CONV ignore them.
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("decay_low", 1), "Low Decay",
        juce::NormalisableRange<float>(0.25f, 4.0f, 0.01f), 1.0f,
        juce::AudioParameterFloatAttributes().withLabel("x")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("decay_mid", 1), "Mid Decay",
        juce::NormalisableRange<float>(0.25f, 4.0f, 0.01f), 1.0f,
        juce::AudioParameterFloatAttributes().withLabel("x")));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("decay_high", 1), "High Decay",
        juce::NormalisableRange<float>(0.25f, 4.0f, 0.01f), 1.0f,
        juce::AudioParameterFloatAttributes().withLabel("x")));

    // MOD Rate (0.05-10 Hz, default 0.3 Hz = the fixed rate before v1.5.0)
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("mod_rate", 1), "Mod Rate",
        juce::NormalisableRange<float>(0.05f, 10.0f, 0.01f, 0.5f), 0.3f,
        juce::AudioParameterFloatAttributes().withLabel("Hz")));

    // Diffusion (0-100%, default 100% = the old full Hadamard mixing)
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("diffusion", 1), "Diffusion",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));

    // Tail Mode: Normal / Reverse / Nonlin (default Normal = bypass).
    // Reverse and Nonlin are wet-envelope shapes, not a lookahead:
    // latency stays 0 samples.
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("tail_mode", 1), "Tail Mode",
        juce::StringArray { "NORMAL", "REVERSE", "NONLIN" }, 0));

    // Audit fix (P1): gate/ducker trigger source. Internal (default)
    // is the dry input, as before; External takes the detection
    // signal from the sidechain bus (channels 3/4). With no sidechain
    // connected, External falls back to the dry input.
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("trig_source", 1), "Trigger Source",
        juce::StringArray { "Internal", "External" }, 0));

    return { params.begin(), params.end() };
}

void SDVerbAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    const double safeSr = (sampleRate > 0.0) ? sampleRate : 44100.0;

    reverbEngine.prepare(safeSr);
    gateDucker.prepare(safeSr);
    wetEq.prepare(safeSr);
    earlyRefl.prepare(safeSr);
    wetDelay.prepare(safeSr);
    scopeFifo.reset();

    // Convolution (CONV mode, zero latency). The IR buffers hold at least one
    // host block (min 1024 samples); processBlock chunks larger blocks.
    convBufferSize = std::max(1024, samplesPerBlock);
    convInBuffer.setSize(2, convBufferSize, false, true, false);
    convOutBuffer.setSize(2, convBufferSize, false, true, false);
    convWetPost.prepare(safeSr);
    // Load the IR BEFORE prepare(): a load after prepare() is applied on a
    // background thread, so the convolver would start silent until it lands.
    // (JUCE's own convolution test uses the same load-then-prepare order.)
    rebuildConvolutionIr(true);
    convolution.prepare(juce::dsp::ProcessSpec { safeSr, static_cast<juce::uint32>(convBufferSize), 2 });
    convolution.reset();

    // 5.0 ms smoothing for all continuous parameters
    constexpr double smoothTimeSec = 0.005;
    sizeSmooth.reset(safeSr, smoothTimeSec);
    decaySmooth.reset(safeSr, smoothTimeSec);
    predelaySmooth.reset(safeSr, smoothTimeSec);
    dampingSmooth.reset(safeSr, smoothTimeSec);
    inHpfSmooth.reset(safeSr, smoothTimeSec);
    inLpfSmooth.reset(safeSr, smoothTimeSec);
    gateThreshSmooth.reset(safeSr, smoothTimeSec);
    gateHoldSmooth.reset(safeSr, smoothTimeSec);
    gateRelSmooth.reset(safeSr, smoothTimeSec);
    duckAmountSmooth.reset(safeSr, smoothTimeSec);
    widthSmooth.reset(safeSr, smoothTimeSec);
    mixSmooth.reset(safeSr, smoothTimeSec);
    modDepthSmooth.reset(safeSr, smoothTimeSec);
    shimAmountSmooth.reset(safeSr, smoothTimeSec);
    wetHpfSmooth.reset(safeSr, smoothTimeSec);
    wetLpfSmooth.reset(safeSr, smoothTimeSec);
    wetMidSmooth.reset(safeSr, smoothTimeSec);
    wetMidFreqSmooth.reset(safeSr, smoothTimeSec);
    erAmountSmooth.reset(safeSr, smoothTimeSec);
    lrDelaySmooth.reset(safeSr, smoothTimeSec);
    outGainSmooth.reset(safeSr, smoothTimeSec);

    // v1.4.0 output limiter: 1 ms attack / 100 ms release on the
    // stereo-linked gain reduction
    outLimAttackAlpha  = std::exp(-1.0f / (0.001f * static_cast<float>(safeSr)));
    outLimReleaseAlpha = std::exp(-1.0f / (0.100f * static_cast<float>(safeSr)));
    outLimGain = 1.0f;
    outLimCeilingLin = std::pow(10.0f, kOutCeilingDb / 20.0f);

    sizeSmooth.setCurrentAndTargetValue(sizeParam->load());
    decaySmooth.setCurrentAndTargetValue(decayParam->load());
    predelaySmooth.setCurrentAndTargetValue(predelayParam->load());
    dampingSmooth.setCurrentAndTargetValue(dampingParam->load());
    inHpfSmooth.setCurrentAndTargetValue(inHpfParam->load());
    inLpfSmooth.setCurrentAndTargetValue(inLpfParam->load());
    gateThreshSmooth.setCurrentAndTargetValue(gateThreshParam->load());
    gateHoldSmooth.setCurrentAndTargetValue(gateHoldParam->load());
    gateRelSmooth.setCurrentAndTargetValue(gateRelParam->load());
    duckAmountSmooth.setCurrentAndTargetValue(duckAmountParam->load());
    widthSmooth.setCurrentAndTargetValue(widthParam->load());
    mixSmooth.setCurrentAndTargetValue(mixParam->load());
    modDepthSmooth.setCurrentAndTargetValue(modDepthParam->load());
    shimAmountSmooth.setCurrentAndTargetValue(shimAmountParam->load());
    wetHpfSmooth.setCurrentAndTargetValue(wetHpfParam->load());
    wetLpfSmooth.setCurrentAndTargetValue(wetLpfParam->load());
    wetMidSmooth.setCurrentAndTargetValue(wetMidParam->load());
    wetMidFreqSmooth.setCurrentAndTargetValue(wetMidFreqParam->load());
    erAmountSmooth.setCurrentAndTargetValue(erAmountParam->load());
    lrDelaySmooth.setCurrentAndTargetValue(lrDelayParam->load());
    // v1.4.0: the output-gain smoother tracks the linear gain, not dB,
    // so the per-sample path never calls std::pow (see outLimCeilingLin)
    outGainSmooth.setCurrentAndTargetValue(std::pow(10.0f, outGainParam->load() / 20.0f));

    // v1.5.0 Tail modes: one-pole alphas for the dry envelope follower
    // and the wet gain slews (5 ms fast, 150 ms Reverse swell, 40 ms
    // Nonlin cut, 50 ms dry-envelope release)
    tailDryEnvReleaseAlpha = std::exp(-1.0f / (0.050f * static_cast<float>(safeSr)));
    tailGainFastAlpha  = std::exp(-1.0f / (0.005f * static_cast<float>(safeSr)));
    tailGainSwellAlpha = std::exp(-1.0f / (0.150f * static_cast<float>(safeSr)));
    tailGainCutAlpha   = std::exp(-1.0f / (0.040f * static_cast<float>(safeSr)));
    tailDryEnv = 0.0f;
    tailGain = 1.0f;
    tailSamplesSinceDryEnd = 1 << 24;
    lastTailMode = -1; // force the mode-change reset on the first block

    // 8 ms downsampling window for 160-point visualizer
    scopeSamplesPerPoint = std::max(1, static_cast<int>(std::round(0.008 * safeSr)));
    scopeSampleCounter = 0;
    scopeMaxDry = 0.0f;
    scopeMaxWet = 0.0f;
    scopeMinDuck = 1.0f;

    // Bypass fade state starts empty: prepareToPlay is a fresh start,
    // so no tail may be fading.
    bypassFadeRemaining = 0;
    bypassFadeTotal = std::max(1, static_cast<int>(std::round(kBypassFadeMs * 0.001 * safeSr)));
    dspPrepared = true;

    silentThresholdSamples = static_cast<int>(safeSr); // 1.0 second
    silentSampleCounter = 0;
    audioSilentAtomic.store(false, std::memory_order_relaxed);
}

void SDVerbAudioProcessor::releaseResources()
{
    dspPrepared = false;
    reverbEngine.reset();
    gateDucker.reset();
    wetEq.reset();
    earlyRefl.reset();
    wetDelay.reset();
    convolution.reset();
    convWetPost.reset();
}

bool SDVerbAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn  = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();

    // Output must be stereo
    if (mainOut != juce::AudioChannelSet::stereo())
        return false;

    // Input can be Stereo (default) or Mono (fallback)
    if (mainIn != juce::AudioChannelSet::stereo()
        && mainIn != juce::AudioChannelSet::mono())
        return false;

    // Audit fix (P1): the sidechain bus (index 1) may be disabled
    // or stereo. Anything else (e.g. mono sidechain) is rejected,
    // so the trigger always has two channels when it is connected.
    if (layouts.inputBuses.size() > 1)
    {
        const auto& sideIn = layouts.inputBuses[1];
        if (sideIn != juce::AudioChannelSet::disabled()
            && sideIn != juce::AudioChannelSet::stereo())
            return false;
    }

    return true;
}

float SDVerbAudioProcessor::getRateBeats(int rateIndex) noexcept
{
    return sdverb::getRateBeats(rateIndex);
}

float SDVerbAudioProcessor::getPreDelayRateBeats(int rateIndex) noexcept
{
    return sdverb::getPreDelayRateBeats(rateIndex);
}

sdverb::FdnReverb::Algorithm SDVerbAudioProcessor::algoFromIndex(int idx) noexcept
{
    switch (idx)
    {
        case 1: return sdverb::FdnReverb::Algorithm::Metal;
        case 2: return sdverb::FdnReverb::Algorithm::Plate;
        case 3: return sdverb::FdnReverb::Algorithm::Mod;
        case 4: return sdverb::FdnReverb::Algorithm::Shimmer;
        case 5: return sdverb::FdnReverb::Algorithm::Spring;
        case 6: return sdverb::FdnReverb::Algorithm::Conv;
        case 7: return sdverb::FdnReverb::Algorithm::Chamber;
        case 8: return sdverb::FdnReverb::Algorithm::Room;
        default: return sdverb::FdnReverb::Algorithm::Dense;
    }
}

// v1.5.0 Tail modes (Reverse / Nonlin): zero-latency wet-envelope
// shaping. The dry envelope (instant attack, 50 ms release) decides
// whether dry input is active (above about -34 dBFS). Reverse: the wet
// is suppressed while dry is active and swells up over ~150 ms after
// the dry stops, using the tail already in the core. Nonlin: after the
// dry stops the wet holds at full level for 40% of the Decay time
// (50 ms..2 s), then cuts to silence with a ~40 ms slew. Both are
// per-sample gains on the Wet signal only; Normal mode returns 1.0
// without touching any state, so existing presets are bit-identical.
float SDVerbAudioProcessor::updateTailModeGain(float dryL, float dryR, float decaySec, int tailMode, double sampleRate)
{
    // Sanitized so an extreme finite peak cannot hold the dry
    // envelope (and with it the Reverse suppression) for seconds
    const float xPeak = sdverb::sanitizeSample(std::max(std::abs(dryL), std::abs(dryR)));
    if (xPeak > tailDryEnv)
        tailDryEnv = xPeak;
    else
        tailDryEnv = tailDryEnvReleaseAlpha * tailDryEnv + (1.0f - tailDryEnvReleaseAlpha) * xPeak;

    const bool dryActive = tailDryEnv > 0.02f;
    float target = 1.0f;
    float alpha = tailGainFastAlpha;

    if (tailMode == 1) // Reverse
    {
        target = dryActive ? 0.0f : 1.0f;
        alpha = (target < tailGain) ? tailGainFastAlpha : tailGainSwellAlpha;
    }
    else if (tailMode == 2) // Nonlin
    {
        if (dryActive)
        {
            tailSamplesSinceDryEnd = 0;
            target = 1.0f;
            alpha = tailGainFastAlpha;
        }
        else
        {
            if (tailSamplesSinceDryEnd < (1 << 24))
                ++tailSamplesSinceDryEnd;
            const float holdSec = juce::jlimit(0.05f, 2.0f, 0.4f * std::max(0.05f, decaySec));
            const double sr = (sampleRate > 0.0) ? sampleRate : 44100.0;
            const int holdSamples = static_cast<int>(holdSec * sr);
            target = (tailSamplesSinceDryEnd < holdSamples) ? 1.0f : 0.0f;
            alpha = (target < tailGain) ? tailGainCutAlpha : tailGainFastAlpha;
        }
    }

    tailGain = alpha * tailGain + (1.0f - alpha) * target;
    return tailGain;
}

sdverb::GateDucker::ProcessResult SDVerbAudioProcessor::processPostCore(
    float dryL, float dryR, float wetL, float wetR,
    bool gateEnabled, float gateThresh, int holdSamples, float gateRelMs, float duckAmt,
    float width, float mix, bool isPlaying, float& outL, float& outR,
    float detL, float detR,
    int duckMode, float lrDelayMs,
    float duckThreshDb, float duckRatio, float duckReleaseMs)
{
    // 2. Envelope Follower + Gate & Hold + Ducking. The detection
    // signal is detL/detR (dry input, or the external sidechain when
    // trig_source is External); the dry signal itself is untouched.
    auto gdResult = gateDucker.processSample(detL, detR, gateEnabled, gateThresh, holdSamples, gateRelMs, duckAmt,
                                             duckThreshDb, duckRatio, duckReleaseMs);

    const float vcaGain = gdResult.gateGain * gdResult.duckGain;
    wetL *= vcaGain;
    wetR *= vcaGain;

    // 3. Stereo Width (M/S). 2-Stage ducking (v1.3.0): while the ducker is
    // active, the second stage widens the tail further (side grows as the
    // duck gain falls) and applies a second, shallower duck on top.
    const float w = width * 0.01f;
    float widL = 0.0f, widR = 0.0f;
    // v1.3.1: Width 100% with Single ducking is the identity (mid + side
    // is the left channel, mid - side is the right), so the M/S math is
    // skipped entirely. The difference from the computed form is only
    // float rounding (~1e-7).
    if (duckMode == 0 && std::abs(w - 1.0f) < 1.0e-4f)
    {
        widL = wetL;
        widR = wetR;
    }
    else
    {
        const float mid  = 0.5f * (wetL + wetR);
        const float side = 0.5f * (wetL - wetR);
        widL = mid + w * side;
        widR = mid - w * side;
        if (duckMode == 1)
        {
            const float duckDepth = 1.0f - gdResult.duckGain;
            if (duckDepth > 0.0f)
            {
                const float w2 = w * (1.0f + 0.5f * duckDepth);
                widL = mid + w2 * side;
                widR = mid - w2 * side;
                const float stage2Gain = 1.0f - 0.3f * std::clamp(duckAmt * 0.01f, 0.0f, 1.0f) * duckDepth;
                widL *= stage2Gain;
                widR *= stage2Gain;
            }
        }
    }

    // 3b. L/R delay offset (v1.3.0): delays only the right wet channel,
    // applied after width so the dry signal is never delayed.
    {
        float dL = 0.0f, dR = 0.0f;
        wetDelay.process(widL, widR, lrDelayMs, dL, dR);
        widL = dL;
        widR = dR;
    }

    // 4. Dry / Wet Mix (output gain / limiter run afterwards in
    // applyOutputStage, as a separate pass over the finished block)
    const float m = mix * 0.01f;
    outL = (1.0f - m) * dryL + m * widL;
    outR = (1.0f - m) * dryR + m * widR;

    // 5. Downsampling for 160-point GUI Envelope Scope (every 8 ms)
    const float dryAbs = std::max(std::abs(dryL), std::abs(dryR));
    const float wetAbs = std::max(std::abs(widL), std::abs(widR));
    scopeMaxDry  = std::max(scopeMaxDry, dryAbs);
    scopeMaxWet  = std::max(scopeMaxWet, wetAbs);
    scopeMinDuck = std::min(scopeMinDuck, gdResult.duckGain);

    if (++scopeSampleCounter >= scopeSamplesPerPoint)
    {
        scopeFifo.push({ scopeMaxDry, scopeMaxWet, scopeMinDuck });
        scopeSampleCounter = 0;
        scopeMaxDry = 0.0f;
        scopeMaxWet = 0.0f;
        scopeMinDuck = 1.0f;
    }

    // 6. Idle silence detection (stopped & < -90 dB for 1 second)
    if (!isPlaying && dryAbs < kSilenceThreshold && wetAbs < kSilenceThreshold)
    {
        if (silentSampleCounter < silentThresholdSamples)
            ++silentSampleCounter;
    }
    else
    {
        silentSampleCounter = 0;
    }

    return gdResult;
}

// v1.4.0 output stage: output gain + soft limiter (ceiling -0.2 dBFS).
// Stereo-linked: one gain for both channels, so the stereo image never
// shifts. At 0 dB gain and below the ceiling the limiter gain stays at
// 1.0 and the hard clamp is a no-op, so existing presets sound exactly
// as before. With the limiter off, only the gain applies and the output
// is unclamped (pre-v1.4.0 behaviour). The gain smoother tracks linear
// gain (converted from dB once per block), so this loop contains no
// std::pow calls. This runs as a separate pass over the finished block
// instead of inside processPostCore, so the FDN loop keeps its v1.3.2
// shape and speed; the limiter gain is only updated when a sample
// exceeds the ceiling or is still recovering, and the limiter state is
// hoisted into locals for the pass.
void SDVerbAudioProcessor::applyOutputStage(float* outL, float* outR, int numSamples, bool outLimitOn)
{
    const float ceilingLin = outLimCeilingLin;
    // The limiter gain is only touched when a sample actually exceeds
    // the ceiling or the gain is still recovering; below the ceiling
    // with the gain at 1.0 the output is untouched. The limiter state
    // is hoisted into locals for the duration of the pass (the loop
    // writes through the output pointers, so member loads in the loop
    // cannot be hoisted by the compiler); the audio thread owns this
    // state, so writing it back at the end is exact.
    float limGain = outLimGain;
    const float atkAlpha = outLimAttackAlpha;
    const float relAlpha = outLimReleaseAlpha;
    for (int i = 0; i < numSamples; ++i)
    {
        const float og = outGainSmooth.getNextValue();
        float l = outL[i] * og;
        float r = outR[i] * og;
        if (outLimitOn)
        {
            const float det = std::max(std::abs(l), std::abs(r));
            if (det > ceilingLin)
            {
                const float target = ceilingLin / det;
                if (target < limGain)
                    limGain = atkAlpha * limGain + (1.0f - atkAlpha) * target;
                else
                    limGain = relAlpha * limGain + (1.0f - relAlpha) * target;
                l = std::clamp(l * limGain, -ceilingLin, ceilingLin);
                r = std::clamp(r * limGain, -ceilingLin, ceilingLin);
            }
            else if (limGain < 1.0f)
            {
                limGain = relAlpha * limGain + (1.0f - relAlpha) * 1.0f;
                l *= limGain;
                r *= limGain;
            }
        }
        else if (limGain < 1.0f)
        {
            limGain = relAlpha * limGain + (1.0f - relAlpha) * 1.0f;
            l *= limGain;
            r *= limGain;
        }
        // Final guard: the DSP paths above guarantee finite
        // samples, but a non-finite value must never reach the
        // host buffer (it would poison everything downstream).
        outL[i] = sdverb::sanitizeFinite(l);
        outR[i] = sdverb::sanitizeFinite(r);
    }
    outLimGain = std::isfinite(limGain) ? limGain : 1.0f;
}

void SDVerbAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    wasBypassed = false;
    // Un-bypassing mid-fade resumes the live tail: no fade state
    // may leak into normal processing.
    bypassFadeRemaining = 0;

    const int numSamples = buffer.getNumSamples();
    // Audit fix (P1): the main input bus channel count, not the
    // total (which now includes the sidechain bus when it is
    // enabled). A mono main input with a stereo sidechain is
    // 1 + 2 = 3 total input channels, and channel 1 is the
    // sidechain left, not the main right.
    const int numMainInputChannels = getChannelCountOfBus(true, 0);
    const int numOutputChannels = getTotalNumOutputChannels();

    if (numOutputChannels < 2 || numMainInputChannels < 1 || numSamples == 0)
        return;

    // Audit fix (P1): external trigger from the sidechain bus via
    // getBusBuffer so both mono-main + stereo-SC (total 3 ch) and
    // stereo-main + stereo-SC (total 4 ch) read the exact sidechain
    // channels. With no sidechain connected, External falls back to
    // the dry input, so the parameter alone never silences the gate.
    const bool trigExternal = (trigSourceParam != nullptr) && (trigSourceParam->load() >= 0.5f);
    const auto sidechainBus = (getBusCount(true) > 1 && getChannelCountOfBus(true, 1) >= 2)
        ? getBusBuffer(buffer, true, 1)
        : juce::AudioBuffer<float>();
    const bool sidechainConnected = (sidechainBus.getNumChannels() >= 2 && sidechainBus.getNumSamples() >= numSamples);
    const bool useExtTrig = trigExternal && sidechainConnected;
    const float* trigL = useExtTrig ? sidechainBus.getReadPointer(0) : nullptr;
    const float* trigR = useExtTrig ? sidechainBus.getReadPointer(1) : nullptr;

    // Algorithm selection (auto-flushes buffers on change)
    const int algoIdx = static_cast<int>(algoParam->load());
    reverbEngine.setAlgorithm(algoFromIndex(algoIdx));
    const bool isConv = (algoIdx == static_cast<int>(sdverb::FdnReverb::Algorithm::Conv));

    // Shimmer interval ratio (+12 / +7 / +19 semitones)
    const int shimIntervalIdx = juce::jlimit(0, 2, static_cast<int>(shimIntervalParam->load()));
    const float shimRatio = kShimRatios[shimIntervalIdx];

    // Update smoothed parameter targets
    sizeSmooth.setTargetValue(sizeParam->load());
    decaySmooth.setTargetValue(decayParam->load());
    predelaySmooth.setTargetValue(predelayParam->load());
    dampingSmooth.setTargetValue(dampingParam->load());
    inHpfSmooth.setTargetValue(inHpfParam->load());
    inLpfSmooth.setTargetValue(inLpfParam->load());
    gateThreshSmooth.setTargetValue(gateThreshParam->load());
    gateHoldSmooth.setTargetValue(gateHoldParam->load());
    gateRelSmooth.setTargetValue(gateRelParam->load());
    duckAmountSmooth.setTargetValue(duckAmountParam->load());
    widthSmooth.setTargetValue(widthParam->load());
    mixSmooth.setTargetValue(mixParam->load());
    modDepthSmooth.setTargetValue(modDepthParam->load());
    shimAmountSmooth.setTargetValue(shimAmountParam->load());
    wetHpfSmooth.setTargetValue(wetHpfParam->load());
    wetLpfSmooth.setTargetValue(wetLpfParam->load());
    wetMidSmooth.setTargetValue(wetMidParam->load());
    wetMidFreqSmooth.setTargetValue(wetMidFreqParam->load());
    erAmountSmooth.setTargetValue(erAmountParam->load());
    lrDelaySmooth.setTargetValue(lrDelayParam->load());
    outGainSmooth.setTargetValue(std::pow(10.0f, outGainParam->load() / 20.0f));

    // v1.4.0 block-constant duck / ER parameters (no per-sample
    // smoothing needed: duck gains are smoothed by their own attack /
    // release alphas, ER balance/size only move tap reads and gains)
    const float duckThreshDb  = duckThreshParam->load();
    const float duckRatio     = duckRatioParam->load();
    const float duckReleaseMs = duckReleaseParam->load();
    const bool  outLimitOn    = outLimitParam->load() >= 0.5f;
    const float erBalancePct  = erBalanceParam->load();
    const float erSizeFactor  = erSizeParam->load();

    // v1.5.0 block-constant parameters (no per-sample smoothing needed:
    // the FDN caches gains and only recomputes them when these change,
    // and the Tail-mode gain has its own one-pole slew)
    const float modRateHz     = modRateParam->load();
    const float diffusionPct  = diffusionParam->load();
    const float decayLowMult  = decayLowParam->load();
    const float decayMidMult  = decayMidParam->load();
    const float decayHighMult = decayHighParam->load();
    const int   tailMode      = juce::jlimit(0, 2, static_cast<int>(tailModeParam->load()));

    // Tail-mode state reset on every mode change (including
    // NORMAL -> Reverse / Nonlin and Reverse <-> Nonlin):
    // updateTailModeGain() only runs while a mode is engaged, so
    // without this the gain / envelope / hold counter would resume
    // from whatever an earlier engagement left behind (e.g. Nonlin
    // cut to silence, switched off, then back on in silence would
    // stay cut until dry input arrived). Plain member writes only:
    // audio-thread safe, no allocation.
    if (tailMode != lastTailMode)
    {
        lastTailMode = tailMode;
        tailGain = 1.0f;
        tailDryEnv = 0.0f;
        tailSamplesSinceDryEnd = 1 << 24;
    }

    const bool pdlySync    = pdlySyncParam->load() >= 0.5f;
    const int  pdlyRateIdx = static_cast<int>(pdlyRateParam->load());
    const bool lofiEnabled = lofiEnabledParam->load() >= 0.5f;
    const bool gateEnabled = gateEnabledParam->load() >= 0.5f;
    const bool gateSync    = gateSyncParam->load() >= 0.5f;
    const int  gateRateIdx = static_cast<int>(gateRateParam->load());
    const bool decaySync    = decaySyncParam->load() >= 0.5f;
    const bool freezeOn     = freezeParam->load() >= 0.5f;
    const bool bpmHostOn    = bpmHostParam->load() >= 0.5f;
    const int  duckMode     = juce::jlimit(0, 1, static_cast<int>(duckModeParam->load()));

    // Retrieve DAW BPM and transport playing state. v1.3.0: when "Use Host
    // BPM" is off (or the host gives no BPM), the Manual BPM knob is used.
    double bpm = 120.0;
    bool hostBpmValid = false;
    bool isPlaying = true;
    if (auto* ph = getPlayHead())
    {
        if (const auto pos = ph->getPosition())
        {
            if (pos->getBpm().hasValue() && *pos->getBpm() > 0.0)
            {
                bpm = *pos->getBpm();
                hostBpmValid = true;
            }
            isPlaying = pos->getIsPlaying();
        }
    }
    // v1.3.2 (M1 fix): read Manual BPM straight from the parameter. The
    // value only feeds block-constant sync values (pre-delay / decay /
    // hold), so no per-sample smoothing is needed and a knob turn is
    // reflected in the very next block instead of ~240 blocks later.
    const double manualBpm = static_cast<double>(bpmManualParam->load());
    const double effBpm = (bpmHostOn && hostBpmValid) ? bpm : manualBpm;
    bpm = effBpm;
    lastBpmAtomic.store(bpm, std::memory_order_relaxed);
    // Decay Sync (v1.3.0): 60 / BPM * 10 s, capped at 10.0 s (see RateTables)
    const float syncDecaySec = sdverb::decaySyncSeconds(bpm);
    // v1.5.0: block-constant Decay for the Tail-mode hold time (the
    // per-sample smoothed curDecay is only used inside the FDN loop)
    const float tailDecaySec = decaySync ? syncDecaySec : decayParam->load();

    const float* inL = buffer.getReadPointer(0);
    const float* inR = (numMainInputChannels >= 2) ? buffer.getReadPointer(1) : inL;
    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getWritePointer(1);

    const double sr = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;

    const int syncHoldSamples = gateSync
        ? static_cast<int>(std::round((60.0 / bpm) * static_cast<double>(getRateBeats(gateRateIdx)) * sr))
        : 0;
    const float syncPreDelayMs = pdlySync
        ? std::clamp(static_cast<float>((60.0 / bpm) * static_cast<double>(getPreDelayRateBeats(pdlyRateIdx)) * 1000.0),
                     0.0f, sdverb::FdnReverb::kMaxPreDelayMs)
        : 0.0f;

    if (isConv)
    {
        // CONV: Pre-Delay + Input Filters (per sample) -> Convolution (per chunk)
        //       -> Damping / Lo-Fi wet post -> shared post-core (gate / width / mix).
        // The buffers are in-place: each sample is read before it is written,
        // and phase A of a chunk only reads samples phase C of earlier chunks
        // has not touched yet, so the chunked processing is safe.
        sdverb::GateDucker::ProcessResult lastGdResult {};

        for (int chunkStart = 0; chunkStart < numSamples; chunkStart += convBufferSize)
        {
            const int chunkSamples = std::min(convBufferSize, numSamples - chunkStart);

            // Phase A: build the convolution input (pre-delay + input filters)
            for (int i = 0; i < chunkSamples; ++i)
            {
                const int idx = chunkStart + i;
                const float dryL = std::isfinite(inL[idx]) ? inL[idx] : 0.0f;
                const float dryR = std::isfinite(inR[idx]) ? inR[idx] : 0.0f;

                const float curPredelay = pdlySync ? syncPreDelayMs : predelaySmooth.getNextValue();
                const float curHpf = inHpfSmooth.getNextValue();
                const float curLpf = inLpfSmooth.getNextValue();
                // Size / Decay shape the IR (rebuilt off the audio thread),
                // so their smoothers are only advanced here to track targets
                sizeSmooth.getNextValue();
                decaySmooth.getNextValue();
                modDepthSmooth.getNextValue();
                shimAmountSmooth.getNextValue();

                reverbEngine.updateFilters(curHpf, curLpf);
                float filtL = 0.0f, filtR = 0.0f;
                reverbEngine.processInputStage(dryL, dryR, curPredelay, filtL, filtR);
                convInBuffer.setSample(0, i, filtL);
                convInBuffer.setSample(1, i, filtR);
            }

            // Phase B: convolution (stereo, zero latency)
            juce::dsp::AudioBlock<float> inBlock(convInBuffer);
            juce::dsp::AudioBlock<float> outBlock(convOutBuffer);
            juce::dsp::AudioBlock<const float> inSub(inBlock.getSubBlock(0, static_cast<size_t>(chunkSamples)));
            juce::dsp::AudioBlock<float> outSub(outBlock.getSubBlock(0, static_cast<size_t>(chunkSamples)));
            juce::dsp::ProcessContextNonReplacing<float> ctx(inSub, outSub);
            convolution.process(ctx);

            // Phase C: damping / Lo-Fi wet post, then the shared post-core
            for (int i = 0; i < chunkSamples; ++i)
            {
                const int idx = chunkStart + i;
                const float dryL = std::isfinite(inL[idx]) ? inL[idx] : 0.0f;
                const float dryR = std::isfinite(inR[idx]) ? inR[idx] : 0.0f;

                const float curDamping    = dampingSmooth.getNextValue();
                const float curGateThresh = gateThreshSmooth.getNextValue();
                const float curGateHoldMs = gateHoldSmooth.getNextValue();
                const float curGateRelMs  = gateRelSmooth.getNextValue();
                const float curDuckAmt    = duckAmountSmooth.getNextValue();
                const float curWidth      = widthSmooth.getNextValue();
                const float curMix        = mixSmooth.getNextValue();
                const float curWetHpf     = wetHpfSmooth.getNextValue();
                const float curWetLpf     = wetLpfSmooth.getNextValue();
                const float curWetMid     = wetMidSmooth.getNextValue();
                const float curWetMidFreq = wetMidFreqSmooth.getNextValue();
                const float curErAmount   = erAmountSmooth.getNextValue();
                const float curLrDelay    = lrDelaySmooth.getNextValue();

                const int holdSamples = gateSync
                    ? syncHoldSamples
                    : static_cast<int>(std::round(static_cast<double>(curGateHoldMs) * 0.001 * sr));

                float wetL = convOutBuffer.getSample(0, i);
                float wetR = convOutBuffer.getSample(1, i);
                // Convolution self-recovery: the IR and the input
                // are sanitized, so this should never trigger. If
                // a non-finite sample ever appears, clear the
                // convolver state instead of staying poisoned.
                if (!std::isfinite(wetL + wetR))
                {
                    wetL = 0.0f;
                    wetR = 0.0f;
                    convolution.reset();
                    convWetPost.reset();
                }
                const float dampAlpha = reverbEngine.getDampingAlpha(curDamping);
                convWetPost.processSample(wetL, wetR, dampAlpha, lofiEnabled, wetL, wetR);

                // v1.3.0 wet path: early reflections + wet-only EQ (Freeze is
                // not applied to CONV: the IR tail cannot be held by the core)
                // v1.3.1: both are skipped at their bypass values (ER 0%,
                // WetEq at its defaults), so the default CONV path pays no
                // wet-path cost at all.
                if (curErAmount > 0.0f)
                {
                    float erL = 0.0f, erR = 0.0f;
                    earlyRefl.process(dryL, dryR, curErAmount, erBalancePct, erSizeFactor, erL, erR);
                    wetL += erL;
                    wetR += erR;
                }
                // update() is cheap (four cached compares) and must run
                // every sample: skipping it while bypassed would leave the
                // bypass flag stale and the EQ would never come back when
                // a knob moves away from the defaults.
                wetEq.update(curWetHpf, curWetLpf, curWetMid, curWetMidFreq);
                if (!wetEq.isBypassed())
                    wetEq.processSample(wetL, wetR, wetL, wetR);

                // v1.5.0 Tail mode (Reverse / Nonlin), same as the FDN path
                if (tailMode != 0)
                {
                    const float tg = updateTailModeGain(dryL, dryR, tailDecaySec, tailMode, sr);
                    wetL *= tg;
                    wetR *= tg;
                }

                lastGdResult = processPostCore(dryL, dryR, wetL, wetR,
                                               gateEnabled, curGateThresh, holdSamples,
                                               curGateRelMs, curDuckAmt, curWidth, curMix,
                                               isPlaying, outL[idx], outR[idx],
                                               useExtTrig ? trigL[idx] : dryL,
                                               useExtTrig ? trigR[idx] : dryR,
                                               duckMode, curLrDelay,
                                               duckThreshDb, duckRatio, duckReleaseMs);
            }

            // v1.4.0 output stage for this chunk
            applyOutputStage(outL + chunkStart, outR + chunkStart, chunkSamples, outLimitOn);
        }

        gateStateAtomic.store(static_cast<int>(lastGdResult.state), std::memory_order_relaxed);
        duckGainAtomic.store(lastGdResult.duckGain, std::memory_order_relaxed);
        audioSilentAtomic.store(silentSampleCounter >= silentThresholdSamples, std::memory_order_relaxed);
        return;
    }

    sdverb::GateDucker::ProcessResult lastGdResult {};

    for (int i = 0; i < numSamples; ++i)
    {
        // Non-finite input guard: NaN / inf would poison the delay lines
        // and filters, so replace them with silence (same idea as SD-Tune)
        const float dryL = std::isfinite(inL[i]) ? inL[i] : 0.0f;
        const float dryR = std::isfinite(inR[i]) ? inR[i] : 0.0f;

        const float curSize       = sizeSmooth.getNextValue();
        const float curDecayRaw   = decaySmooth.getNextValue();
        // v1.3.0: Decay Sync overrides the Decay knob; Freeze feeds the core
        // silence and holds the feedback at a 30 s decay so the tail sustains
        const float curDecay      = decaySync ? syncDecaySec : curDecayRaw;
        const float coreDecay     = freezeOn ? 30.0f : curDecay;
        const float coreInL       = freezeOn ? 0.0f : dryL;
        const float coreInR       = freezeOn ? 0.0f : dryR;
        const float curPredelay   = pdlySync ? syncPreDelayMs : predelaySmooth.getNextValue();
        const float curDamping    = dampingSmooth.getNextValue();
        const float curHpf        = inHpfSmooth.getNextValue();
        const float curLpf        = inLpfSmooth.getNextValue();
        const float curGateThresh = gateThreshSmooth.getNextValue();
        const float curGateHoldMs = gateHoldSmooth.getNextValue();
        const float curGateRelMs  = gateRelSmooth.getNextValue();
        const float curDuckAmt    = duckAmountSmooth.getNextValue();
        const float curWidth      = widthSmooth.getNextValue();
        const float curMix        = mixSmooth.getNextValue();
        const float curModDepth   = modDepthSmooth.getNextValue();
        const float curShimAmount = shimAmountSmooth.getNextValue();
        const float curWetHpf     = wetHpfSmooth.getNextValue();
        const float curWetLpf     = wetLpfSmooth.getNextValue();
        const float curWetMid     = wetMidSmooth.getNextValue();
        const float curWetMidFreq = wetMidFreqSmooth.getNextValue();
        const float curErAmount   = erAmountSmooth.getNextValue();
        const float curLrDelay    = lrDelaySmooth.getNextValue();

        // Update input filter coefficients if changed
        reverbEngine.updateFilters(curHpf, curLpf);

        // Compute Hold samples
        const int holdSamples = gateSync
            ? syncHoldSamples
            : static_cast<int>(std::round(static_cast<double>(curGateHoldMs) * 0.001 * sr));

        // 1. Reverb Core (MOD / SHIMMER values are ignored by the other modes)
        float wetL = 0.0f;
        float wetR = 0.0f;
        // v1.3.1 Freeze exhaustion: once the frozen tail has stayed below
        // -90 dBFS for 0.5 s, the core is skipped until Freeze is switched
        // off. The input stage still runs so the pre-delay line and the
        // input filters stay fresh for when Freeze is released.
        if (freezeOn && freezeExhausted)
        {
            float dummyL = 0.0f, dummyR = 0.0f;
            reverbEngine.processInputStage(coreInL, coreInR, curPredelay, dummyL, dummyR);
        }
        else
        {
            reverbEngine.processSample(coreInL, coreInR, curPredelay, curSize, coreDecay, curDamping,
                                       lofiEnabled, wetL, wetR, curModDepth, curShimAmount, shimRatio,
                                       modRateHz, diffusionPct, decayLowMult, decayMidMult, decayHighMult);
            if (freezeOn)
            {
                const float wetPeak = std::max(std::abs(wetL), std::abs(wetR));
                if (wetPeak < 3.16227766e-5f) // -90 dBFS
                {
                    if (++freezeSilentCounter >= static_cast<int>(sr * 0.5))
                        freezeExhausted = true;
                }
                else
                {
                    freezeSilentCounter = 0;
                }
            }
        }
        if (!freezeOn)
        {
            freezeExhausted = false;
            freezeSilentCounter = 0;
        }
        // Belt and braces: FdnReverb guarantees finite output
        // (read-side guards + a final reset), so this never
        // triggers in practice.
        if (!std::isfinite(wetL + wetR))
        {
            wetL = 0.0f;
            wetR = 0.0f;
            reverbEngine.reset();
        }

        // 1b. v1.3.0 wet path: early reflections + wet-only EQ
        // v1.3.1: both are skipped at their bypass values (ER 0%, WetEq
        // at its defaults). WetEq::update() still runs every sample (see
        // the CONV path): skipping it while bypassed would leave the
        // bypass flag stale.
        if (curErAmount > 0.0f)
        {
            float erL = 0.0f, erR = 0.0f;
            earlyRefl.process(dryL, dryR, curErAmount, erBalancePct, erSizeFactor, erL, erR);
            wetL += erL;
            wetR += erR;
        }
        wetEq.update(curWetHpf, curWetLpf, curWetMid, curWetMidFreq);
        if (!wetEq.isBypassed())
            wetEq.processSample(wetL, wetR, wetL, wetR);

        // 1c. v1.5.0 Tail mode (Reverse / Nonlin): wet-envelope shaping.
        // Normal mode is a pass-through (no per-sample work).
        if (tailMode != 0)
        {
            const float tg = updateTailModeGain(dryL, dryR, tailDecaySec, tailMode, sr);
            wetL *= tg;
            wetR *= tg;
        }

        // 2-6. Gate & Ducking -> Width -> Mix -> Scope -> Silence detection
        lastGdResult = processPostCore(dryL, dryR, wetL, wetR,
                                       gateEnabled, curGateThresh, holdSamples,
                                       curGateRelMs, curDuckAmt, curWidth, curMix,
                                       isPlaying, outL[i], outR[i],
                                       useExtTrig ? trigL[i] : dryL,
                                       useExtTrig ? trigR[i] : dryR,
                                       duckMode, curLrDelay,
                                       duckThreshDb, duckRatio, duckReleaseMs);
    }

    // v1.4.0 output stage for the finished block
    applyOutputStage(outL, outR, numSamples, outLimitOn);

    gateStateAtomic.store(static_cast<int>(lastGdResult.state), std::memory_order_relaxed);
    duckGainAtomic.store(lastGdResult.duckGain, std::memory_order_relaxed);
    audioSilentAtomic.store(silentSampleCounter >= silentThresholdSamples, std::memory_order_relaxed);
}

void SDVerbAudioProcessor::resetDspState()
{
    reverbEngine.reset();
    gateDucker.reset();
    wetEq.reset();
    earlyRefl.reset();
    wetDelay.reset();
    convolution.reset();
    convWetPost.reset();
    outLimGain = 1.0f;
    tailGain = 1.0f;
    tailDryEnv = 0.0f;
    tailSamplesSinceDryEnd = 1 << 24;
    lastTailMode = -1;
    freezeExhausted = false;
    freezeSilentCounter = 0;
    silentSampleCounter = 0;
    scopeSampleCounter = 0;
    scopeMaxDry = 0.0f;
    scopeMaxWet = 0.0f;
    scopeMinDuck = 1.0f;
    // Audit fix (P2): the scope FIFO itself is cleared too, so the
    // GUI envelope display blanks on bypass instead of holding the
    // last pre-bypass points until new audio arrives.
    scopeFifo.reset();
    // The fade state is done: the tail is gone.
    bypassFadeRemaining = 0;
}

void SDVerbAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    // Use the main input bus channel count (not total, which also
    // includes the sidechain bus when enabled) so mono main + stereo
    // sidechain duplicates ch 0 to R instead of leaking sidechain L.
    const int numInputChannels = getChannelCountOfBus(true, 0);
    const int numOutputChannels = getTotalNumOutputChannels();
    if (numSamples == 0 || numOutputChannels < 1)
        return;

    // Dry pass-through at 0 latency (normal processing also
    // reports 0 latency, so bypassing does not shift timing).
    // Channels with a matching input already hold the dry signal
    // (in-place buffer); output channels beyond the input count
    // (mono in -> stereo out) receive a copy of input channel 0
    // instead of the silence JUCE's default bypass would leave.
    for (int ch = 0; ch < numOutputChannels; ++ch)
    {
        if (numInputChannels < 1)
        {
            buffer.clear(ch, 0, numSamples);
        }
        else if (ch >= numInputChannels)
        {
            buffer.copyFrom(ch, 0, buffer, 0, 0, numSamples);
        }
    }
    for (int ch = numOutputChannels; ch < buffer.getNumChannels(); ++ch)
        buffer.clear(ch, 0, numSamples);

    // Audit fix (P1): the old behaviour reset all DSP state on the
    // first bypassed block, so the reverb tail cut dead the moment
    // bypass was engaged. Now the tail fades out over
    // kBypassFadeMs of bypassed audio (processBypassFade() keeps
    // running the core on zero input and mixes the fading wet tail
    // into the dry signal) and the state is only reset once the
    // fade has finished. Un-bypassing mid-fade resumes the live
    // tail; un-bypassing after the fade starts from silence, as
    // before. The scope FIFO is cleared on entry, so the envelope
    // display blanks at once instead of holding stale points.
    if (!wasBypassed)
    {
        wasBypassed = true;
        scopeFifo.reset();
        scopeSampleCounter = 0;
        scopeMaxDry = 0.0f;
        scopeMaxWet = 0.0f;
        scopeMinDuck = 1.0f;
        if (dspPrepared)
        {
            const double sr = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
            bypassFadeTotal = std::max(1, static_cast<int>(std::round(static_cast<double>(kBypassFadeMs) * 0.001 * sr)));
            bypassFadeRemaining = bypassFadeTotal;
        }
        else
        {
            // Never prepared: there is no tail to fade (and the
            // delay lines are unallocated), so reset at once.
            resetDspState();
        }
    }
    if (bypassFadeRemaining > 0)
    {
        processBypassFade(buffer, numSamples);
        if (bypassFadeRemaining <= 0)
            resetDspState();
    }
}

// Audit fix (P1): bypass tail fade-out, see the header. The fade
// gain ramps linearly from 1.0 to 0.0 over bypassFadeTotal samples;
// the wet tail is scaled by Mix, so the tail level matches what was
// heard just before bypass. Returns the number of faded samples.
int SDVerbAudioProcessor::processBypassFade(juce::AudioBuffer<float>& buffer, int numSamples)
{
    const int fadeSamples = std::min(bypassFadeRemaining, numSamples);
    if (fadeSamples <= 0)
        return 0;

    const int algoIdx = (algoParam != nullptr) ? static_cast<int>(algoParam->load()) : 0;
    const bool isConv = (algoIdx == static_cast<int>(sdverb::FdnReverb::Algorithm::Conv));

    // Block-constant parameters, read raw: no smoothers run while
    // bypassed, and a 100 ms fade does not need them. The values are
    // the current knob positions, so a parameter moved during bypass
    // shapes the fading tail from the next bypassed block.
    const float sizePct = (sizeParam != nullptr) ? sizeParam->load() : 35.0f;
    const double bpm = lastBpmAtomic.load(std::memory_order_relaxed);
    const bool decaySyncOn = (decaySyncParam != nullptr) && (decaySyncParam->load() >= 0.5f);
    const float decaySec = decaySyncOn
        ? sdverb::decaySyncSeconds(bpm)
        : ((decayParam != nullptr) ? decayParam->load() : 0.8f);
    const float dampingPct = (dampingParam != nullptr) ? dampingParam->load() : 40.0f;
    const bool lofi = (lofiEnabledParam != nullptr) && (lofiEnabledParam->load() >= 0.5f);
    const bool freezeOn = (freezeParam != nullptr) && (freezeParam->load() >= 0.5f);
    const float coreDecay = freezeOn ? 30.0f : decaySec;
    // processSample() takes Mod Depth / Shimmer Amount as percents
    // (0-100) and converts them internally, exactly like
    // processBlock does: pass the raw percents, not the converted
    // sample / gain values.
    const float modDepthPct = (modDepthParam != nullptr) ? modDepthParam->load() : 0.0f;
    const float shimAmountPct = (shimAmountParam != nullptr) ? shimAmountParam->load() : 0.0f;
    const int shimIntervalIdx = (shimIntervalParam != nullptr)
        ? juce::jlimit(0, 2, static_cast<int>(shimIntervalParam->load())) : 0;
    const float shimRatio = kShimRatios[shimIntervalIdx];
    const float modRateHz = (modRateParam != nullptr) ? modRateParam->load() : sdverb::FdnReverb::kModRateHz;
    const float diffusionPct = (diffusionParam != nullptr) ? diffusionParam->load() : 100.0f;
    const float decayLowMult = (decayLowParam != nullptr) ? decayLowParam->load() : 1.0f;
    const float decayMidMult = (decayMidParam != nullptr) ? decayMidParam->load() : 1.0f;
    const float decayHighMult = (decayHighParam != nullptr) ? decayHighParam->load() : 1.0f;
    const float wetHpfHz = (wetHpfParam != nullptr) ? wetHpfParam->load() : 20.0f;
    const float wetLpfHz = (wetLpfParam != nullptr) ? wetLpfParam->load() : 20000.0f;
    const float wetMidDb = (wetMidParam != nullptr) ? wetMidParam->load() : 0.0f;
    const float wetMidFreqHz = (wetMidFreqParam != nullptr) ? wetMidFreqParam->load() : 500.0f;
    const float mixLevel = std::clamp(((mixParam != nullptr) ? mixParam->load() : 30.0f) * 0.01f, 0.0f, 1.0f);
    const float inHpfHz = (inHpfParam != nullptr) ? inHpfParam->load() : 120.0f;
    const float inLpfHz = (inLpfParam != nullptr) ? inLpfParam->load() : 12000.0f;
    // The input filters keep the coefficients from the last
    // processBlock(); refresh them so the pre-delay line drains
    // through the current input filtering.
    reverbEngine.updateFilters(inHpfHz, inLpfHz);
    const bool pdlySyncOn = (pdlySyncParam != nullptr) && (pdlySyncParam->load() >= 0.5f);
    const int pdlyRateIdx = (pdlyRateParam != nullptr) ? static_cast<int>(pdlyRateParam->load()) : 1;
    const float predelayMs = pdlySyncOn
        ? std::clamp(static_cast<float>((60.0 / std::max(1.0, bpm)) * static_cast<double>(getPreDelayRateBeats(pdlyRateIdx)) * 1000.0),
                     0.0f, sdverb::FdnReverb::kMaxPreDelayMs)
        : ((predelayParam != nullptr) ? predelayParam->load() : 10.0f);

    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getWritePointer(1);

    // Wet EQ params are block-constant during bypass fade; hoist
    // coefficient updates outside both per-sample loops.
    wetEq.update(wetHpfHz, wetLpfHz, wetMidDb, wetMidFreqHz);
    const bool wetEqActive = !wetEq.isBypassed();

    if (!isConv)
    {
        for (int i = 0; i < fadeSamples; ++i)
        {
            const float fadeGain = static_cast<float>(bypassFadeRemaining - i)
                / static_cast<float>(bypassFadeTotal);
            float wetL = 0.0f, wetR = 0.0f;
            reverbEngine.processSample(0.0f, 0.0f, predelayMs, sizePct, coreDecay, dampingPct,
                                       lofi, wetL, wetR, modDepthPct, shimAmountPct, shimRatio,
                                       modRateHz, diffusionPct, decayLowMult, decayMidMult, decayHighMult);
            if (wetEqActive)
                wetEq.processSample(wetL, wetR, wetL, wetR);
            outL[i] += wetL * fadeGain * mixLevel;
            outR[i] += wetR * fadeGain * mixLevel;
        }
    }
    else if (convInBuffer.getNumSamples() >= convBufferSize
             && convOutBuffer.getNumSamples() >= convBufferSize)
    {
        // CONV: the pre-delay line drains into the convolver (as in
        // processBlock phase A), then the convolver tail emerges
        // from zero input. Audio still sitting in the pre-delay
        // line when the fade ends is discarded by the reset.
        int done = 0;
        while (done < fadeSamples)
        {
            const int chunk = std::min(convBufferSize, fadeSamples - done);
            for (int i = 0; i < chunk; ++i)
            {
                float filtL = 0.0f, filtR = 0.0f;
                reverbEngine.processInputStage(0.0f, 0.0f, predelayMs, filtL, filtR);
                convInBuffer.setSample(0, i, filtL);
                convInBuffer.setSample(1, i, filtR);
            }
            juce::dsp::AudioBlock<float> inBlock(convInBuffer);
            juce::dsp::AudioBlock<float> outBlock(convOutBuffer);
            juce::dsp::AudioBlock<const float> inSub(inBlock.getSubBlock(0, static_cast<size_t>(chunk)));
            juce::dsp::AudioBlock<float> outSub(outBlock.getSubBlock(0, static_cast<size_t>(chunk)));
            juce::dsp::ProcessContextNonReplacing<float> ctx(inSub, outSub);
            convolution.process(ctx);
            const float dampAlpha = reverbEngine.getDampingAlpha(dampingPct);
            for (int i = 0; i < chunk; ++i)
            {
                const int idx = done + i;
                const float fadeGain = static_cast<float>(bypassFadeRemaining - idx)
                    / static_cast<float>(bypassFadeTotal);
                float wetL = convOutBuffer.getSample(0, i);
                float wetR = convOutBuffer.getSample(1, i);
                convWetPost.processSample(wetL, wetR, dampAlpha, lofi, wetL, wetR);
                if (wetEqActive)
                    wetEq.processSample(wetL, wetR, wetL, wetR);
                outL[idx] += wetL * fadeGain * mixLevel;
                outR[idx] += wetR * fadeGain * mixLevel;
            }
            done += chunk;
        }
    }
    // If the CONV buffers were never sized (prepareToPlay never
    // ran), there is no tail to fade: the samples stay dry.

    bypassFadeRemaining -= fadeSamples;
    return fadeSamples;
}

double SDVerbAudioProcessor::getTailLengthSeconds() const
{
    // Freeze holds the tail indefinitely (reported as 30 s, the core decay)
    if (freezeParam != nullptr && freezeParam->load() >= 0.5f)
        return 30.0;
    float decay = (decayParam != nullptr) ? decayParam->load() : 0.80f;
    if (decaySyncParam != nullptr && decaySyncParam->load() >= 0.5f)
    {
        const double bpm = lastBpmAtomic.load(std::memory_order_relaxed);
        decay = sdverb::decaySyncSeconds(bpm);
    }
    float pre = (predelayParam != nullptr) ? predelayParam->load() * 0.001f : 0.01f;
    if (pdlySyncParam != nullptr && pdlySyncParam->load() >= 0.5f && pdlyRateParam != nullptr)
    {
        const double bpm = lastBpmAtomic.load(std::memory_order_relaxed);
        const double safeBpm = (bpm > 0.0) ? bpm : 120.0;
        const float beats = getPreDelayRateBeats(static_cast<int>(pdlyRateParam->load()));
        // Same formula as processBlock: beats -> ms, clamped to
        // FdnReverb::kMaxPreDelayMs (2000 ms since v1.3.2)
        pre = std::clamp(static_cast<float>((60.0 / safeBpm) * static_cast<double>(beats) * 1000.0),
                         0.0f, sdverb::FdnReverb::kMaxPreDelayMs) * 0.001f;
    }

    // CONV: the tail is the loaded IR length (after Size trimming / Decay fade)
    if (algoParam != nullptr && static_cast<int>(algoParam->load()) == static_cast<int>(sdverb::FdnReverb::Algorithm::Conv))
    {
        const int irSamples = getCurrentIrSizeSamples();
        const double sr = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
        if (irSamples > 0 && sr > 0.0)
            return static_cast<double>(irSamples) / sr + static_cast<double>(pre) + 0.1;
        // No IR loaded yet: fall back to the Decay-based estimate below
    }

    return static_cast<double>(decay + pre + 0.1f);
}

int SDVerbAudioProcessor::getNumPrograms()
{
    return kNumFactoryPresets;
}

int SDVerbAudioProcessor::getCurrentProgram()
{
    return juce::jlimit(0, kNumFactoryPresets - 1, currentProgramAtomic.load(std::memory_order_relaxed));
}

void SDVerbAudioProcessor::applyProgramInternal(int index, bool preserveMix)
{
    const int idx = juce::jlimit(0, kNumFactoryPresets - 1, index);
    currentProgramAtomic.store(idx, std::memory_order_relaxed);
    const auto& p = kFactoryPresets[idx];

    auto setParamValue = [this](const char* id, float plainValue)
    {
        if (auto* param = apvts.getParameter(id))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost(param->convertTo0to1(plainValue));
            param->endChangeGesture();
        }
    };

    setParamValue("algo",         static_cast<float>(p.algo));
    setParamValue("size",         p.size);
    setParamValue("decay",        p.decay);
    setParamValue("pdly_sync",    p.pdlySync ? 1.0f : 0.0f);
    setParamValue("predelay",     p.predelay);
    setParamValue("pdly_rate",    static_cast<float>(p.pdlyRate));
    setParamValue("damping",      p.damping);
    setParamValue("in_hpf",       p.inHpf);
    setParamValue("in_lpf",       p.inLpf);
    setParamValue("gate_enabled", p.gateEnabled ? 1.0f : 0.0f);
    setParamValue("gate_thresh",  p.gateThresh);
    setParamValue("gate_sync",    p.gateSync ? 1.0f : 0.0f);
    setParamValue("gate_hold",    p.gateHold);
    setParamValue("gate_rate",    static_cast<float>(p.gateRate));
    setParamValue("gate_rel",     p.gateRel);
    setParamValue("duck_amount",  p.duckAmount);
    setParamValue("lofi_enabled", p.lofiEnabled ? 1.0f : 0.0f);
    setParamValue("width",        p.width);
    if (!preserveMix)
        setParamValue("mix",      p.mix);
    setParamValue("mod_depth",    p.modDepth);
    setParamValue("shim_amount",  p.shimAmount);
    setParamValue("shim_interval", static_cast<float>(p.shimInterval));
    setParamValue("ir_select",    static_cast<float>(p.irSelect));
    setParamValue("ir_reverse",   p.irReverse ? 1.0f : 0.0f);
    setParamValue("bpm_manual",   p.bpmManual);
    setParamValue("bpm_host",     p.bpmHost ? 1.0f : 0.0f);
    setParamValue("decay_sync",   p.decaySync ? 1.0f : 0.0f);
    setParamValue("wet_hpf",      p.wetHpf);
    setParamValue("wet_lpf",      p.wetLpf);
    setParamValue("wet_mid",      p.wetMid);
    setParamValue("wet_mid_freq", p.wetMidFreq);
    setParamValue("er_amount",    p.erAmount);
    setParamValue("freeze",       p.freeze ? 1.0f : 0.0f);
    setParamValue("duck_mode",    static_cast<float>(p.duckMode));
    setParamValue("lr_delay",     p.lrDelay);
    setParamValue("duck_thresh",  p.duckThresh);
    setParamValue("duck_ratio",   p.duckRatio);
    setParamValue("duck_release", p.duckRelease);
    setParamValue("out_gain",     p.outGain);
    setParamValue("out_limit",    p.outLimit ? 1.0f : 0.0f);
    setParamValue("er_balance",   p.erBalance);
    setParamValue("er_size",      p.erSize);
    setParamValue("decay_low",    p.decayLow);
    setParamValue("decay_mid",    p.decayMid);
    setParamValue("decay_high",   p.decayHigh);
    setParamValue("mod_rate",     p.modRate);
    setParamValue("diffusion",    p.diffusion);
    setParamValue("tail_mode",    static_cast<float>(p.tailMode));
    setParamValue("trig_source",  static_cast<float>(p.trigSource));
}

void SDVerbAudioProcessor::setCurrentProgram(int index)
{
    applyProgramInternal(index, false);
}

// --- v1.4.0: A/B slots and Mix lock ---
void SDVerbAudioProcessor::storeAbSlot(int slot)
{
    auto state = apvts.copyState();
    const juce::ScopedLock lock(abLock);
    if (slot == 0)
        abSlotA = state;
    else
        abSlotB = state;
    abActiveSlot.store(juce::jlimit(0, 1, slot), std::memory_order_relaxed);
}

bool SDVerbAudioProcessor::hasAbSlot(int slot) const noexcept
{
    const juce::ScopedLock lock(abLock);
    const auto& tree = (slot == 0) ? abSlotA : abSlotB;
    return tree.isValid() && tree.hasType(apvts.state.getType());
}

void SDVerbAudioProcessor::recallAbSlot(int slot)
{
    const int s = juce::jlimit(0, 1, slot);
    juce::ValueTree snapshot;
    {
        const juce::ScopedLock lock(abLock);
        const auto& tree = (s == 0) ? abSlotA : abSlotB;
        if (tree.isValid() && tree.hasType(apvts.state.getType()))
            snapshot = tree.createCopy();
    }
    if (!snapshot.isValid())
    {
        // First click on a never-stored slot: seed it with the current
        // state and switch to it so the click takes effect immediately.
        storeAbSlot(s);
        return;
    }
    const bool lockMix = getMixLock();
    const float lockedMix = lockMix ? mixParam->load() : 0.0f;
    // Pass a copy so subsequent edits to apvts.state never mutate the
    // stored snapshot in place (ValueTree assignment shares reference).
    apvts.replaceState(snapshot);
    if (lockMix)
    {
        if (auto* param = apvts.getParameter("mix"))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost(param->convertTo0to1(lockedMix));
            param->endChangeGesture();
        }
    }
    abActiveSlot.store(s, std::memory_order_relaxed);
}

void SDVerbAudioProcessor::applyProgramWithMixLock(int index)
{
    applyProgramInternal(index, getMixLock());
}

void SDVerbAudioProcessor::sanitizeSlotStateTree(juce::ValueTree& tree, bool stripAbHolders) const
{
    if (!tree.isValid())
        return;

    if (stripAbHolders)
    {
        for (const char* childName : { "ABSlotA", "ABSlotB" })
        {
            while (true)
            {
                auto child = tree.getChildWithName(childName);
                if (!child.isValid())
                    break;
                tree.removeChild(child, nullptr);
            }
        }
        tree.removeProperty("schemaVersion", nullptr);
        tree.removeProperty("abActiveSlot", nullptr);
    }

    const juce::Identifier paramTag("PARAM");
    const juce::Identifier idAttr("id");
    const juce::Identifier valueAttr("value");

    juce::StringArray seenIds;
    for (int i = tree.getNumChildren() - 1; i >= 0; --i)
    {
        auto child = tree.getChild(i);
        if (!child.hasType(paramTag))
            continue;

        const juce::String paramId = child.getProperty(idAttr).toString();
        if (paramId.isEmpty() || seenIds.contains(paramId))
        {
            tree.removeChild(i, nullptr);
            continue;
        }
        seenIds.add(paramId);

        auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(apvts.getParameter(paramId));
        if (ranged == nullptr)
            continue;

        const auto& range = ranged->getNormalisableRange();
        const float defPlain = range.convertFrom0to1(ranged->getDefaultValue());
        const juce::var rawVal = child.getProperty(valueAttr);
        double parsed = static_cast<double>(defPlain);
        bool valid = false;

        if (rawVal.isString())
        {
            if (auto v = sdverb::tryParseDouble(rawVal.toString().toStdString()))
            {
                parsed = *v;
                valid = true;
            }
        }
        else if (rawVal.isDouble() || rawVal.isInt() || rawVal.isInt64() || rawVal.isBool())
        {
            const double v = static_cast<double>(rawVal);
            if (std::isfinite(v))
            {
                parsed = v;
                valid = true;
            }
        }

        const float sanitizedPlain = valid
            ? range.snapToLegalValue(range.getRange().clipValue(static_cast<float>(parsed)))
            : defPlain;
        child.setProperty(valueAttr, static_cast<double>(sanitizedPlain), nullptr);
    }
}

const juce::String SDVerbAudioProcessor::getProgramName(int index)
{
    if (index >= 0 && index < kNumFactoryPresets)
        return kFactoryPresets[index].name;
    return {};
}

juce::AudioProcessorEditor* SDVerbAudioProcessor::createEditor()
{
    return new SDVerbAudioProcessorEditor(*this);
}

void SDVerbAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (xml != nullptr)
    {
        xml->setAttribute("currentProgram", currentProgramAtomic.load(std::memory_order_relaxed));
        // Audit fix (P1): schema version 2, same pattern as SD-Voice.
        // The A/B slots persist in the saved state: each stored slot
        // is a child element holding one copy of the APVTS state
        // tree, plus the active slot as an attribute. Old states
        // (no schemaVersion) have no A/B data and load with empty
        // slots, as before. Any stale ABSlot children already in the
        // copied tree are removed first, so a state can never carry
        // two copies of a slot.
        xml->setAttribute("schemaVersion", kStateSchemaVersion);
        xml->setAttribute("abActiveSlot", abActiveSlot.load(std::memory_order_relaxed));
        while (auto* staleA = xml->getChildByName("ABSlotA"))
            xml->removeChildElement(staleA, true);
        while (auto* staleB = xml->getChildByName("ABSlotB"))
            xml->removeChildElement(staleB, true);
        juce::ValueTree copyA, copyB;
        {
            const juce::ScopedLock lock(abLock);
            if (abSlotA.isValid() && abSlotA.hasType(apvts.state.getType()))
                copyA = abSlotA.createCopy();
            if (abSlotB.isValid() && abSlotB.hasType(apvts.state.getType()))
                copyB = abSlotB.createCopy();
        }
        if (copyA.isValid())
        {
            auto* holderA = new juce::XmlElement("ABSlotA");
            if (auto slotXml = copyA.createXml())
                holderA->addChildElement(slotXml.release());
            xml->addChildElement(holderA);
        }
        if (copyB.isValid())
        {
            auto* holderB = new juce::XmlElement("ABSlotB");
            if (auto slotXml = copyB.createXml())
                holderB->addChildElement(slotXml.release());
            xml->addChildElement(holderB);
        }
        {
            // Snapshot under irLock: setStateInformation() may be
            // rewriting userIrPath on another thread.
            const juce::ScopedLock lock(irLock);
            xml->setAttribute("userIrPath", userIrPath);
        }
        copyXmlToBinary(*xml, destData);
    }
}

void SDVerbAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName(apvts.state.getType()))
    {
        // Note: states saved by v1.5.0 and earlier carry a "uiTheme"
        // attribute. It is deliberately not read any more (fixed
        // Light / Orange palette): unknown attributes are ignored,
        // so old sessions still load.
        const int progIdx = juce::jlimit(0, kNumFactoryPresets - 1, xmlState->getIntAttribute("currentProgram", 0));
        currentProgramAtomic.store(progIdx, std::memory_order_relaxed);

        // Audit fix (P1): A/B slots, same pattern as SD-Voice
        // (schemaVersion 2). The slot holders are extracted before
        // replaceState, so they never land in the APVTS state tree.
        // States without the attribute are version 1 and have no
        // A/B data: the slots stay empty, as before.
        const int schemaVersion = xmlState->getIntAttribute("schemaVersion", 1);
        const int restoredActiveSlot = juce::jlimit(0, 1, xmlState->getIntAttribute("abActiveSlot", 0));
        juce::ValueTree restoredA, restoredB;
        if (schemaVersion >= kStateSchemaVersion)
        {
            while (auto* holderA = xmlState->getChildByName("ABSlotA"))
            {
                if (!restoredA.isValid() && holderA->getNumChildElements() > 0)
                    restoredA = juce::ValueTree::fromXml(*holderA->getChildElement(0));
                xmlState->removeChildElement(holderA, true);
            }
            while (auto* holderB = xmlState->getChildByName("ABSlotB"))
            {
                if (!restoredB.isValid() && holderB->getNumChildElements() > 0)
                    restoredB = juce::ValueTree::fromXml(*holderB->getChildElement(0));
                xmlState->removeChildElement(holderB, true);
            }
        }
        else
        {
            while (auto* holderA = xmlState->getChildByName("ABSlotA"))
                xmlState->removeChildElement(holderA, true);
            while (auto* holderB = xmlState->getChildByName("ABSlotB"))
                xmlState->removeChildElement(holderB, true);
        }

        juce::ValueTree mainTree = juce::ValueTree::fromXml(*xmlState);
        sanitizeSlotStateTree(mainTree, false);
        apvts.replaceState(mainTree);

        // Sanitize restored A/B snapshots and update under abLock.
        const auto stateType = apvts.state.getType();
        if (restoredA.isValid() && restoredA.hasType(stateType))
            sanitizeSlotStateTree(restoredA, true);
        else
            restoredA = juce::ValueTree();
        if (restoredB.isValid() && restoredB.hasType(stateType))
            sanitizeSlotStateTree(restoredB, true);
        else
            restoredB = juce::ValueTree();
        {
            const juce::ScopedLock lock(abLock);
            abSlotA = restoredA;
            abSlotB = restoredB;
            const bool hasA = abSlotA.isValid();
            const bool hasB = abSlotB.isValid();
            int active = restoredActiveSlot;
            if (!hasA && !hasB)
                active = 0;
            else if ((active == 0 && !hasA) || (active == 1 && !hasB))
                active = 1 - active;
            abActiveSlot.store(active, std::memory_order_relaxed);
        }

        // v1.4.0: states saved before the new parameters existed have
        // no entry for them. Reset those to their defaults (setValue,
        // no host notification — same silent-restore rule as L4) so an
        // old project never loads with a stale or arbitrary value.
        static const char* kV140ParamIds[] = {
            "duck_thresh", "duck_ratio", "duck_release",
            "out_gain", "out_limit", "er_balance", "er_size"
        };
        for (const char* id : kV140ParamIds)
        {
            if (xmlState->getChildByAttribute("id", juce::String(id)) != nullptr)
                continue;
            if (auto* param = apvts.getParameter(id))
                param->setValue(param->getDefaultValue());
        }

        // v1.5.0: same rule for the new parameters.
        static const char* kV150ParamIds[] = {
            "decay_low", "decay_mid", "decay_high",
            "mod_rate", "diffusion", "tail_mode"
        };
        for (const char* id : kV150ParamIds)
        {
            if (xmlState->getChildByAttribute("id", juce::String(id)) != nullptr)
                continue;
            if (auto* param = apvts.getParameter(id))
                param->setValue(param->getDefaultValue());
        }

        // Audit fix (P1): same rule for the new parameters. A state
        // saved before them has no entry, so the trigger stays
        // Internal and the Wet Mid frequency stays at 500 Hz (the
        // old fixed value); existing projects sound the same.
        static const char* kAuditParamIds[] = {
            "wet_mid_freq", "trig_source"
        };
        for (const char* id : kAuditParamIds)
        {
            if (xmlState->getChildByAttribute("id", juce::String(id)) != nullptr)
                continue;
            if (auto* param = apvts.getParameter(id))
                param->setValue(param->getDefaultValue());
        }

        // v1.5.0 note: the Decay range grew from 0.05..5.0 s to
        // 0.05..10.0 s, but no migration is needed. JUCE's
        // AudioProcessorValueTreeState stores denormalised (plain)
        // values in the state tree, so a pre-v1.5.0 state holding Decay
        // 0.80 s restores as 0.80 s under the new range. (An earlier
        // draft assumed normalised storage and re-decoded the value
        // through the old range; that corrupted the value and was
        // removed. Verified by testV150DecayOldStateLoads.)

        // Restore the user IR file path (stored outside the APVTS). If the
        // file still exists it is reloaded; otherwise fall back to the
        // built-in Hall IR and keep working (never fail to load).
        const juce::String savedIrPath = xmlState->getStringAttribute("userIrPath", {});
        if (savedIrPath.isNotEmpty())
        {
            const juce::File irFile(savedIrPath);
            if (irFile.existsAsFile())
            {
                // v1.3.2 (L4 fix): restore path must not notify the host
                if (!loadUserIrFile(irFile, false))
                {
                    // File exists but failed to decode (e.g. corrupt WAV):
                    // clear any stale user IR, raise the missing/unreadable
                    // flag, and fall back to Hall silently.
                    {
                        const juce::ScopedLock lock(irLock);
                        irSourceBuffer = juce::AudioBuffer<float>();
                        userIrPath.clear();
                        missingIrPath = savedIrPath;
                        userIrMissingAtomic.store(true, std::memory_order_relaxed);
                        irSourceGeneration.fetch_add(1, std::memory_order_relaxed);
                    }
                    if (auto* param = apvts.getParameter("ir_select"))
                        param->setValue(param->convertTo0to1(2.0f)); // Hall
                }
            }
            else
            {
                // Audit fix (P0): the saved file is gone. Remember
                // the path so the editor can tell the user, instead
                // of silently falling back to the built-in Hall IR.
                {
                    const juce::ScopedLock lock(irLock);
                    missingIrPath = savedIrPath;
                    userIrMissingAtomic.store(true, std::memory_order_relaxed);
                    userIrPath.clear();
                    // Bump the generation as loadUserIrFile() does, so
                    // a rebuild that snapshotted the old source while
                    // this restore ran cannot mark itself up to date.
                    irSourceGeneration.fetch_add(1, std::memory_order_relaxed);
                }
                // v1.3.2 (L4 fix): setValue (no host notification) on restore
                if (auto* param = apvts.getParameter("ir_select"))
                    param->setValue(param->convertTo0to1(2.0f)); // Hall
            }
        }
        else
        {
            // No user IR referenced by this state: nothing is missing.
            const juce::ScopedLock lock(irLock);
            missingIrPath.clear();
            userIrMissingAtomic.store(false, std::memory_order_relaxed);
        }
        {
            const juce::ScopedLock lock(irLock);
            convIrLoaded = false; // force a rebuild on the next timer tick
        }
    }
}

void SDVerbAudioProcessor::timerCallback()
{
    rebuildConvolutionIr(false);
}

void SDVerbAudioProcessor::refreshConvolutionIr()
{
    rebuildConvolutionIr(true);
}

void SDVerbAudioProcessor::rebuildConvolutionIr(bool force)
{
    const int irSelect = juce::jlimit(0, 3, static_cast<int>(irSelectParam->load()));
    const bool irReverse = irReverseParam->load() >= 0.5f;
    const float sizePct = sizeParam->load();
    const bool decaySyncOn = (decaySyncParam != nullptr) && (decaySyncParam->load() >= 0.5f);
    const float decaySec = decaySyncOn
        ? sdverb::decaySyncSeconds(lastBpmAtomic.load(std::memory_order_relaxed))
        : decayParam->load();
    const double sr = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;

    // Snapshot phase under irLock: the no-op check and the source
    // copy. The trim / fade / reverse processing below runs on the
    // local copy without the lock, so a concurrent
    // setStateInformation() / loadUserIrFile() is only ever delayed
    // by the copy, never by the processing. If the source changes
    // while processing, irSourceGeneration moves on and the next
    // timer tick rebuilds again (lastAppliedIrGeneration below
    // records the generation this build actually used).
    juce::AudioBuffer<float> source;
    double sourceSr = sr;
    int generation = 0;
    {
        const juce::ScopedLock lock(irLock);
        generation = irSourceGeneration.load(std::memory_order_relaxed);

        // No-op if nothing relevant changed since the last build
        if (!force
            && irSelect == lastAppliedIrSelect
            && irReverse == lastAppliedIrReverse
            && std::abs(sizePct - lastAppliedConvSize) < 1.0e-4f
            && std::abs(decaySec - lastAppliedConvDecay) < 1.0e-4f
            && std::abs(sr - lastAppliedConvSampleRate) < 0.5
            && generation == lastAppliedIrGeneration
            && convIrLoaded)
            return;

        // 1. Source IR: the user file (if selected and loaded), else a built-in
        //    generated IR. "User File" with no file loaded falls back to Hall.
        //    v1.3.1: the user IR is truncated to 2.0 s at load time (see
        //    kMaxUserIrSeconds), so the rebuild below only ever trims from a
        //    source that is already short; built-in IRs come from the cache
        //    instead of being regenerated on every Size / Decay change, and
        //    IRs that are not selected are never generated at all.
        if (irSelect == 3 && irSourceBuffer.getNumSamples() > 0)
        {
            source.makeCopyOf(irSourceBuffer);
            sourceSr = irSourceSampleRate;
        }
        else
        {
            const int builtInIndex = (irSelect == 3) ? 2 : irSelect;
            source.makeCopyOf(getBuiltInIr(builtInIndex, sr));
            sourceSr = sr;
        }
    }

    // 2. Size trims the IR length (use the first 10-100% of the IR)
    const float sizeFrac = juce::jlimit(0.10f, 1.0f, sizePct * 0.01f);
    const int trimmedSamples = std::max(1, static_cast<int>(std::round(source.getNumSamples() * sizeFrac)));
    juce::AudioBuffer<float> effective;
    effective.setSize(source.getNumChannels(), trimmedSamples, false, true, false);
    for (int ch = 0; ch < source.getNumChannels(); ++ch)
        effective.copyFrom(ch, 0, source, ch, 0, trimmedSamples);

    // 3. Decay applies an exponential fade (RT60 = decaySec) to the IR.
    //    The built-in IRs already decay with their own RT60; the fade
    //    multiplies the envelopes, so the shorter of the two dominates.
    //    The fade is applied BEFORE the reverse below: a reversed IR swells
    //    from quiet to loud, and fading it afterwards would attenuate its
    //    loud end to silence.
    const float safeDecay = std::max(0.05f, sdverb::finiteOr(decaySec, 0.8f));
    for (int i = 0; i < trimmedSamples; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(sourceSr);
        const float gain = std::pow(10.0f, -3.0f * t / safeDecay);
        for (int ch = 0; ch < effective.getNumChannels(); ++ch)
            effective.setSample(ch, i, sdverb::sanitizeSample(effective.getSample(ch, i) * gain));
    }

    // 4. Reverse the IR before loading (if requested)
    if (irReverse)
    {
        for (int ch = 0; ch < effective.getNumChannels(); ++ch)
        {
            float* data = effective.getWritePointer(ch);
            std::reverse(data, data + trimmedSamples);
        }
    }

    // 5. Load into the convolver (stereo, zero latency, no extra trim/normalise:
    //    the IR is already trimmed and levelled above). The load is posted to
    //    the convolution message queue, so it is safe to call off the audio thread.
    convolution.loadImpulseResponse(std::move(effective), sourceSr,
                                    juce::dsp::Convolution::Stereo::yes,
                                    juce::dsp::Convolution::Trim::no,
                                    juce::dsp::Convolution::Normalise::no);

    {
        const juce::ScopedLock lock(irLock);
        lastAppliedIrSelect = irSelect;
        lastAppliedIrReverse = irReverse;
        lastAppliedConvSize = sizePct;
        lastAppliedConvDecay = decaySec;
        lastAppliedConvSampleRate = sr;
        lastAppliedIrGeneration = generation;
        convIrLoaded = true;
    }
}

const juce::AudioBuffer<float>& SDVerbAudioProcessor::getBuiltInIr(int index, double sampleRate)
{
    // Caller must hold irLock (see the declaration): the returned
    // reference points into the cache.
    const int safeIndex = juce::jlimit(0, 2, index);
    // The cache is per sample rate: a rate change invalidates all three.
    // Only the requested IR is generated; the other two stay empty until
    // they are selected. The rate comparison uses the same 0.5 Hz
    // tolerance as the rebuild no-op check, not exact equality.
    const bool rateChanged = std::abs(builtInIrCacheSampleRate - sampleRate) > 0.5;
    if (rateChanged
        || builtInIrCache[static_cast<size_t>(safeIndex)].getNumSamples() == 0)
    {
        if (rateChanged)
        {
            for (auto& cached : builtInIrCache)
                cached = juce::AudioBuffer<float>();
            builtInIrCacheSampleRate = sampleRate;
        }
        builtInIrCache[static_cast<size_t>(safeIndex)] = generateBuiltInIr(safeIndex, sampleRate);
    }
    return builtInIrCache[static_cast<size_t>(safeIndex)];
}

juce::AudioBuffer<float> SDVerbAudioProcessor::generateBuiltInIr(int index, double sampleRate)
{
    // Per-IR character: a one-pole low-pass on white noise gives each IR a
    // different brightness (Plate brightest, Hall darkest), and the exponential
    // envelope sets its RT60 to its length.
    static constexpr float kLpAlpha[3] = { 0.25f, 0.12f, 0.45f };
    const int safeIndex = juce::jlimit(0, 2, index);
    const double lenSec = kBuiltInIrLengths[static_cast<size_t>(safeIndex)];
    const int numSamples = std::max(1, static_cast<int>(std::round(lenSec * sampleRate)));

    juce::AudioBuffer<float> ir(2, numSamples);
    std::mt19937 rng(1234u + static_cast<unsigned>(safeIndex) * 7919u);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

    const float alpha = kLpAlpha[static_cast<size_t>(safeIndex)];
    float lpL = 0.0f, lpR = 0.0f;
    float peak = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(sampleRate);
        const float env = std::pow(10.0f, -3.0f * static_cast<float>(t / lenSec));
        lpL = (1.0f - alpha) * dist(rng) + alpha * lpL;
        lpR = (1.0f - alpha) * dist(rng) + alpha * lpR;
        const float sL = lpL * env;
        const float sR = lpR * env;
        ir.setSample(0, i, sL);
        ir.setSample(1, i, sR);
        peak = std::max(peak, std::max(std::abs(sL), std::abs(sR)));
    }
    if (peak > 1.0e-6f)
        ir.applyGain(0.8f / peak);
    return ir;
}

bool SDVerbAudioProcessor::loadUserIrFile(const juce::File& file, bool notifyHost)
{
    if (!file.existsAsFile())
        return false;

    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return false;

    const int maxSamples = static_cast<int>(std::llround(kMaxUserIrSeconds * reader->sampleRate));
    const int numSamples = static_cast<int>(std::min<int64_t>(reader->lengthInSamples, maxSamples));

    juce::AudioBuffer<float> temp(static_cast<int>(reader->numChannels), numSamples);
    if (!reader->read(&temp, 0, numSamples, 0, true, true))
        return false;

    // Convert to stereo (mono files are duplicated to both channels)
    juce::AudioBuffer<float> ir(2, numSamples);
    ir.copyFrom(0, 0, temp, 0, 0, numSamples);
    ir.copyFrom(1, 0, temp, reader->numChannels >= 2 ? 1 : 0, 0, numSamples);

    // Sanitize the IR samples: a float WAV can legally contain
    // NaN/Inf (or absurd magnitudes), and a single non-finite IR
    // sample would make every convolution output non-finite.
    // Non-finite samples become silence; finite samples are
    // clamped to the same safe bound as live input.
    for (int ch = 0; ch < ir.getNumChannels(); ++ch)
    {
        float* data = ir.getWritePointer(ch);
        for (int n = 0; n < numSamples; ++n)
            data[n] = sdverb::sanitizeSample(data[n]);
    }

    {
        // Publish under irLock. The file read above ran without the
        // lock, and the ir_select change below also stays outside
        // it: setValueNotifyingHost can run listeners synchronously,
        // and they must not execute with the lock held.
        const juce::ScopedLock lock(irLock);
        irSourceBuffer = std::move(ir);
        irSourceSampleRate = reader->sampleRate;
        userIrPath = file.getFullPathName();
        // Audit fix (P0): a user IR loaded successfully, so no saved
        // file is missing any more.
        missingIrPath.clear();
        userIrMissingAtomic.store(false, std::memory_order_relaxed);
        irSourceGeneration.fetch_add(1, std::memory_order_relaxed);
    }

    // Select "User File" so the editor and the timer pick the new IR up.
    // v1.3.2 (L4 fix): on the restore path this must not notify the host.
    if (auto* param = apvts.getParameter("ir_select"))
    {
        const float norm = param->convertTo0to1(3.0f);
        if (notifyHost)
            param->setValueNotifyingHost(norm);
        else
            param->setValue(norm);
    }

    return true;
}

bool SDVerbAudioProcessor::hasUserIr() const
{
    const juce::ScopedLock lock(irLock);
    return irSourceBuffer.getNumSamples() > 0;
}

juce::String SDVerbAudioProcessor::getUserIrPath() const
{
    const juce::ScopedLock lock(irLock);
    return userIrPath;
}

juce::String SDVerbAudioProcessor::getMissingUserIrPath() const
{
    const juce::ScopedLock lock(irLock);
    return missingIrPath;
}

juce::String SDVerbAudioProcessor::getCurrentIrDisplayName() const
{
    const int irSelect = (irSelectParam != nullptr)
        ? juce::jlimit(0, 3, static_cast<int>(irSelectParam->load())) : 2;

    if (irSelect == 3)
    {
        const juce::ScopedLock lock(irLock);
        if (irSourceBuffer.getNumSamples() > 0)
            return juce::File(userIrPath).getFileName();
        return "Hall 2.0s (fallback)";
    }

    switch (irSelect)
    {
        case 0: return "Room 0.8s";
        case 1: return "Plate 1.2s";
        default: return "Hall 2.0s";
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SDVerbAudioProcessor();
}
