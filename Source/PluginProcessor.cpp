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
    // v1.6.2 parameters
    nonlinHoldParam  = apvts.getRawParameterValue("nonlin_hold_ms");
    erSourceParam    = apvts.getRawParameterValue("er_source");
    lofiStepsParam   = apvts.getRawParameterValue("lofi_steps");
    // v1.6.2 parameters, phase C
    decayRateParam   = apvts.getRawParameterValue("decay_rate");
    mixLawParam      = apvts.getRawParameterValue("mix_law");

    // v1.6.2 (F10): mono-output scratch (right channel of the
    // stereo mix). Sized to the convolution buffers in
    // prepareToPlay; 1024 samples here so an unprepared block
    // cannot run without one.
    monoScratchBuffer.setSize(1, 1024, false, true, false);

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

    // Tail Mode: Normal / Swell / Nonlin (default Normal = bypass).
    // Swell and Nonlin are wet-envelope shapes, not a lookahead:
    // latency stays 0 samples. v1.6.2 (F1): the second choice was
    // "REVERSE" in v1.6.1 and earlier; it is renamed "SWELL" because
    // the processing never time-reverses anything (only the CONV
    // ir_reverse actually reverses an IR). The index (1) is unchanged,
    // so saved projects keep the same tail behaviour.
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("tail_mode", 1), "Tail Mode",
        juce::StringArray { "NORMAL", "SWELL", "NONLIN" }, 0));

    // Audit fix (P1): gate/ducker trigger source. Internal (default)
    // is the dry input, as before; External takes the detection
    // signal from the sidechain bus (channels 3/4). With no sidechain
    // connected, External falls back to the dry input.
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("trig_source", 1), "Trigger Source",
        juce::StringArray { "Internal", "External" }, 0));

    // --- v1.6.2 parameters (appended at the end; existing order is unchanged) ---
    // Nonlin Hold (50-2000 ms, default 320 ms = 40% of the 0.8 s
    // default Decay): the NONLIN tail-mode hold time, no longer tied
    // to Decay (F1), so it no longer overlaps the Gate Hold role.
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("nonlin_hold_ms", 1), "Nonlin Hold",
        juce::NormalisableRange<float>(50.0f, 2000.0f, 1.0f), 320.0f,
        juce::AudioParameterFloatAttributes().withLabel("ms")));

    // ER Source (Dry / Filtered, default Dry = the old behaviour):
    // Filtered runs the early reflections through a parallel HPF ->
    // LPF at the input Low/High Cut values (no pre-delay), so the
    // reflections follow the input band (F3).
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("er_source", 1), "ER Source",
        juce::StringArray { "Dry", "Filtered" }, 0));

    // Lo-Fi Steps (256-1024, default 384 = the old fixed quantization
    // depth, ~8.6 bit). The anti-alias filter before the hold (F12)
    // is always on when Lo-Fi is on; only the step count is a knob.
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID("lofi_steps", 1), "Lo-Fi Steps",
        juce::NormalisableRange<float>(256.0f, 1024.0f, 1.0f), 384.0f));

    // --- v1.6.2 parameters, phase C (appended at the end; existing order is unchanged) ---
    // Decay Rate (F7): the note value Decay Sync follows. 1/4, 1/2,
    // 1 Bar, 2 Bars, 4 Bars, plus the legacy 10 Beats. The default
    // is 10 Beats (index 4): the old fixed rule was 60 / BPM * 10 s,
    // so old projects keep exactly their old Decay seconds. 4 Bars
    // is 16 beats (8 s at 120 BPM), not 10 beats.
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("decay_rate", 1), "Decay Rate",
        juce::StringArray { "1/4", "1/2", "1 Bar", "2 Bars", "10 Beats", "4 Bars" }, 4));

    // Mix Law (F8): Linear is the default (the old behaviour,
    // bit-identical); Equal Power uses cos/sin so an uncorrelated
    // wet at 50% no longer sits 3 dB down.
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID("mix_law", 1), "Mix Law",
        juce::StringArray { "Linear", "Equal Power" }, 0));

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
    // v1.6.2 (F10): mono-output scratch, same size as the
    // convolution buffers (it must hold a whole host block).
    monoScratchBuffer.setSize(1, convBufferSize, false, true, false);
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
    outLimActiveAtomic.store(false, std::memory_order_relaxed);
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
    // and the wet gain slews (5 ms fast, 150 ms Swell swell, 40 ms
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

    // v1.6.2 (F4): a fresh start has no tail to fade and no pending
    // topology switch; the running algorithm is the parameter.
    currentAlgoIdx = (algoParam != nullptr) ? static_cast<int>(algoParam->load()) : 0;
    reverbEngine.setAlgorithm(algoFromIndex(currentAlgoIdx));
    algoFadeState = AlgoFadeState::None;
    algoFadeRemaining = 0;
    pendingAlgoIdx = -1;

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

    // v1.6.2 (F10): output can be Stereo (default) or Mono (the
    // stereo mix is folded to 0.5 * (L + R) in processBlock).
    if (mainOut != juce::AudioChannelSet::stereo()
        && mainOut != juce::AudioChannelSet::mono())
        return false;

    // Input can be Stereo (default) or Mono (fallback)
    if (mainIn != juce::AudioChannelSet::stereo()
        && mainIn != juce::AudioChannelSet::mono())
        return false;

    // Audit fix (P1): the sidechain bus (index 1) may be disabled,
    // stereo or mono (v1.6.2, F10: a mono sidechain feeds the
    // detector as L = R). Anything else is rejected.
    if (layouts.inputBuses.size() > 1)
    {
        const auto& sideIn = layouts.inputBuses[1];
        if (sideIn != juce::AudioChannelSet::disabled()
            && sideIn != juce::AudioChannelSet::stereo()
            && sideIn != juce::AudioChannelSet::mono())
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

// v1.5.0 Tail modes (Swell / Nonlin): zero-latency wet-envelope
// shaping. The dry envelope (instant attack, 50 ms release) decides
// whether dry input is active (above about -34 dBFS). Swell: the wet
// is suppressed while dry is active and swells up over ~150 ms after
// the dry stops, using the tail already in the core. Nonlin: after the
// dry stops the wet holds at full level for nonlin_hold_ms
// (50 ms..2 s, v1.6.2: no longer 40% of Decay), then cuts to silence
// with a ~40 ms slew. Both are per-sample gains on the Wet signal
// only; Normal mode returns 1.0 without touching any state, so
// existing presets are bit-identical.
float SDVerbAudioProcessor::updateTailModeGain(float dryL, float dryR, float nonlinHoldMs, int tailMode, double sampleRate)
{
    // Sanitized so an extreme finite peak cannot hold the dry
    // envelope (and with it the Swell suppression) for seconds
    const float xPeak = sdverb::sanitizeSample(std::max(std::abs(dryL), std::abs(dryR)));
    if (xPeak > tailDryEnv)
        tailDryEnv = xPeak;
    else
        tailDryEnv = tailDryEnvReleaseAlpha * tailDryEnv + (1.0f - tailDryEnvReleaseAlpha) * xPeak;

    const bool dryActive = tailDryEnv > 0.02f;
    float target = 1.0f;
    float alpha = tailGainFastAlpha;

    if (tailMode == 1) // Swell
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
            // v1.6.2 (F1): the hold time is the nonlin_hold_ms
            // parameter, clamped to 50 ms..2 s as before.
            const float holdSec = juce::jlimit(0.05f, 2.0f, std::max(0.05f, nonlinHoldMs) * 0.001f);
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
    float duckThreshDb, float duckRatio, float duckReleaseMs, int mixLaw)
{
    // 2. Envelope Follower + Gate & Hold + Ducking. The detection
    // signal is detL/detR (dry input, or the external sidechain when
    // trig_source is External); the dry signal itself is untouched.
    // v1.6.2 (F6): 2-Stage mode is a second release stage in the
    // ducker (fast close + slow return), passed through here as
    // duckMode == 1; it no longer widens the tail.
    auto gdResult = gateDucker.processSample(detL, detR, gateEnabled, gateThresh, holdSamples, gateRelMs, duckAmt,
                                             duckThreshDb, duckRatio, duckReleaseMs, duckMode == 1);

    const float vcaGain = gdResult.gateGain * gdResult.duckGain;
    wetL *= vcaGain;
    wetR *= vcaGain;

    // 3. Stereo Width (M/S). v1.6.2 (F6): the old 2-Stage widening
    // (side * (1 + 0.5 * duckDepth) plus a second duck on top) is
    // gone: it doubled the Width knob, and the second stage is now
    // a separate release in the ducker instead.
    const float w = width * 0.01f;
    float widL = 0.0f, widR = 0.0f;
    // v1.3.1: Width 100% is the identity (mid + side is the left
    // channel, mid - side is the right), so the M/S math is skipped
    // entirely. The difference from the computed form is only float
    // rounding (~1e-7). v1.6.2 (F6): the shortcut used to be Single
    // only because the old 2-Stage block modified the result even
    // at Width 100%; with that widening gone the M/S math is the
    // same in both modes, so the shortcut applies to both.
    if (std::abs(w - 1.0f) < 1.0e-4f)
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
    // applyOutputStage, as a separate pass over the finished block).
    // v1.6.2 (F8): Linear is the default and is the old behaviour,
    // bit-identical; Equal Power uses cos/sin so an uncorrelated
    // wet at 50% no longer sits 3 dB down. The gains are computed
    // per sample from the smoothed mix value, so a mix move during
    // smoothing follows the same curve throughout. The trig calls
    // only run in Equal Power mode; the Linear branch costs nothing
    // extra.
    const float m = mix * 0.01f;
    if (mixLaw == 1)
    {
        if (m != lastMixEqPowM)
        {
            lastMixEqPowM = m;
            const float angle = m * (juce::MathConstants<float>::pi * 0.5f);
            cachedEqPowDry = std::cos(angle);
            cachedEqPowWet = std::sin(angle);
        }
        outL = cachedEqPowDry * dryL + cachedEqPowWet * widL;
        outR = cachedEqPowDry * dryR + cachedEqPowWet * widR;
    }
    else
    {
        outL = (1.0f - m) * dryL + m * widL;
        outR = (1.0f - m) * dryR + m * widR;
    }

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
    bool limActive = false;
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
                limActive = true;
            }
            else if (limGain < 1.0f)
            {
                limGain = relAlpha * limGain + (1.0f - relAlpha) * 1.0f;
                l *= limGain;
                r *= limGain;
                if (limGain < 0.999f)
                    limActive = true;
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
    outLimActiveAtomic.store(limActive, std::memory_order_relaxed);
}

// v1.6.2 (F10): folds a finished stereo mix to mono in place:
// outL[i] = 0.5 * (outL[i] + outR[i]). outR is the scratch buffer
// (or the buffer's second channel in the degenerate fallback).
static void foldStereoToMono(float* outL, const float* outR, int numSamples) noexcept
{
    for (int i = 0; i < numSamples; ++i)
        outL[i] = 0.5f * (outL[i] + outR[i]);
}

// v1.6.2 (F4): the wet gain for this sample while a topology
// change is fading (equal-power out / in), 1.0 otherwise. Advances
// the fade by one sample; call once per output sample.
float SDVerbAudioProcessor::nextAlgoFadeGain() noexcept
{
    if (algoFadeState == AlgoFadeState::None)
        return 1.0f;
    if (algoFadeRemaining <= 0)
        return (algoFadeState == AlgoFadeState::FadingIn) ? 1.0f : 0.0f;
    // t runs 0 -> 1 across the phase: the fade-out is cos (1 -> 0)
    // and the fade-in is sin (0 -> 1), so the wet power stays flat
    // across the swap instead of dipping linearly.
    const float t = 1.0f - static_cast<float>(algoFadeRemaining) / static_cast<float>(algoFadeTotal);
    --algoFadeRemaining;
    const float halfPiT = t * 1.5707963267948966f;
    return (algoFadeState == AlgoFadeState::FadingOut) ? std::cos(halfPiT) : std::sin(halfPiT);
}

// v1.6.2 (F4): re-evaluates the running algorithm against the
// parameter at the start of a block.
void SDVerbAudioProcessor::updateAlgoTransition(int targetAlgoIdx) noexcept
{
    const bool targetIsFdn = sdverb::FdnReverb::isFdnAlgorithm(algoFromIndex(targetAlgoIdx));
    const bool runningIsFdn = sdverb::FdnReverb::isFdnAlgorithm(algoFromIndex(currentAlgoIdx));

    if (algoFadeState == AlgoFadeState::FadingOut)
    {
        // The fade-out is still running: the user may have changed
        // their mind. Back to the running algorithm cancels it;
        // another FDN-family target switches at once instead;
        // another topology just retargets the pending switch.
        if (targetAlgoIdx == currentAlgoIdx)
        {
            algoFadeState = AlgoFadeState::None;
            algoFadeRemaining = 0;
            pendingAlgoIdx = -1;
        }
        else if (targetIsFdn && runningIsFdn)
        {
            algoFadeState = AlgoFadeState::None;
            algoFadeRemaining = 0;
            pendingAlgoIdx = -1;
            reverbEngine.setAlgorithm(algoFromIndex(targetAlgoIdx));
            currentAlgoIdx = targetAlgoIdx;
        }
        else
        {
            pendingAlgoIdx = targetAlgoIdx;
        }
        return;
    }
    if (algoFadeState == AlgoFadeState::FadingIn)
    {
        // Let the fade-in finish; the next block picks up any new
        // target (at most ~8 ms + one block later).
        return;
    }
    if (targetAlgoIdx == currentAlgoIdx)
        return;
    if (targetIsFdn && runningIsFdn)
    {
        // Same FDN core: switch at once, the engine keeps the tail
        // and glides the read positions to the new table.
        reverbEngine.setAlgorithm(algoFromIndex(targetAlgoIdx));
        currentAlgoIdx = targetAlgoIdx;
        return;
    }
    // Topology change: fade the wet out first; the core swaps at
    // the next block boundary (finalizeAlgoTransition).
    const double sr = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    algoFadeTotal = std::max(1, static_cast<int>(std::round(static_cast<double>(kAlgoFadeMs) * 0.001 * sr)));
    algoFadeRemaining = algoFadeTotal;
    pendingAlgoIdx = targetAlgoIdx;
    algoFadeState = AlgoFadeState::FadingOut;
}

// v1.6.2 (F4): completes a finished fade phase at a block boundary.
void SDVerbAudioProcessor::finalizeAlgoTransition() noexcept
{
    if (algoFadeState == AlgoFadeState::FadingOut && algoFadeRemaining <= 0)
    {
        // Fade-out done: swap and reset the core behind the
        // silence, then fade the new core in.
        switchAlgorithmCore(pendingAlgoIdx);
        currentAlgoIdx = pendingAlgoIdx;
        pendingAlgoIdx = -1;
        algoFadeState = AlgoFadeState::FadingIn;
        algoFadeRemaining = algoFadeTotal;
    }
    else if (algoFadeState == AlgoFadeState::FadingIn && algoFadeRemaining <= 0)
    {
        algoFadeState = AlgoFadeState::None;
        pendingAlgoIdx = -1;
    }
}

// v1.6.2 (F4): switches the running core to a new topology and
// resets it. Only called behind the fade-out, never mid-block.
void SDVerbAudioProcessor::switchAlgorithmCore(int newAlgoIdx) noexcept
{
    reverbEngine.setAlgorithm(algoFromIndex(newAlgoIdx));
    // A topology change resets the core even if setAlgorithm would
    // not: the pre-delay line and the input filters are cleared too,
    // so no stale input drains through the new core, and the
    // convolver drops the old tail (the fade-out already silenced
    // it). The convolution IR itself is not rebuilt here: the timer
    // rebuilds it off the audio thread, and until it lands the
    // convolver keeps sounding the old IR.
    reverbEngine.reset();
    convolution.reset();
    convWetPost.reset();
    freezeExhausted = false;
    freezeSilentCounter = 0;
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

    if (numOutputChannels < 1 || numMainInputChannels < 1 || numSamples == 0)
        return;

    // Audit fix (P1): external trigger from the sidechain bus via
    // getBusBuffer so both mono-main + stereo-SC (total 3 ch) and
    // stereo-main + stereo-SC (total 4 ch) read the exact sidechain
    // channels. With no sidechain connected, External falls back to
    // the dry input, so the parameter alone never silences the gate.
    const bool trigExternal = (trigSourceParam != nullptr) && (trigSourceParam->load() >= 0.5f);
    const auto sidechainBus = (getBusCount(true) > 1 && getChannelCountOfBus(true, 1) >= 1)
        ? getBusBuffer(buffer, true, 1)
        : juce::AudioBuffer<float>();
    const bool sidechainConnected = (sidechainBus.getNumChannels() >= 1 && sidechainBus.getNumSamples() >= numSamples);
    const bool useExtTrig = trigExternal && sidechainConnected;
    // v1.6.2 (F10): a mono sidechain feeds the detector as L = R.
    const float* trigL = useExtTrig ? sidechainBus.getReadPointer(0) : nullptr;
    const float* trigR = useExtTrig
        ? (sidechainBus.getNumChannels() >= 2 ? sidechainBus.getReadPointer(1) : trigL)
        : nullptr;
    // v1.6.2 (F5): External with no sidechain connected falls back
    // to the dry input; the flag below says so instead of staying
    // silent about it (same pattern as the missing-IR flag).
    extTrigFallbackAtomic.store(trigExternal && !sidechainConnected, std::memory_order_relaxed);

    // v1.6.2 (F4): algorithm selection. The running algorithm is
    // currentAlgoIdx, not the parameter: a same-family FDN switch
    // (DENSE / PLATE / MOD / SHIMMER / CHAMBER / ROOM) moves at
    // once with the tail kept (the engine glides the read
    // positions), while a topology change (FDN <-> Schroeder <->
    // CONV) fades the wet out, swaps the core at the next block
    // boundary and fades back in (see finalizeAlgoTransition,
    // called at the end of each path below).
    const int algoIdx = static_cast<int>(algoParam->load());
    updateAlgoTransition(algoIdx);
    const bool isConv = (currentAlgoIdx == static_cast<int>(sdverb::FdnReverb::Algorithm::Conv));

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
    {
        const float ogDb = outGainParam->load();
        if (std::abs(ogDb - lastOutGainDb) > 1.0e-5f)
        {
            lastOutGainDb = ogDb;
            cachedOutGainLin = std::exp(ogDb * 0.11512925464970229f); // ln(10)/20
        }
        outGainSmooth.setTargetValue(cachedOutGainLin);
    }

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
    // v1.6.2 block-constant parameters (F1 / F3 / F12)
    const float nonlinHoldMs  = (nonlinHoldParam != nullptr) ? nonlinHoldParam->load() : 320.0f;
    const int   erSource      = juce::jlimit(0, 1, static_cast<int>((erSourceParam != nullptr) ? erSourceParam->load() : 0.0f));
    const float lofiSteps     = (lofiStepsParam != nullptr) ? lofiStepsParam->load() : 384.0f;

    // Tail-mode state reset on every mode change (including
    // NORMAL -> Swell / Nonlin and Swell <-> Nonlin):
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
    // v1.6.2 (F7): the Decay Sync note value (default 4 = 10 beats =
    // the old fixed rule). v1.6.2 (F8): the mix law (0 = Linear,
    // 1 = Equal Power).
    const int  decayRateIdx = juce::jlimit(0, 5, static_cast<int>(decayRateParam->load()));
    const int  mixLaw       = juce::jlimit(0, 1, static_cast<int>(mixLawParam->load()));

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
    // Decay Sync (v1.3.0): 60 / BPM * beats, capped at 10.0 s (see
    // RateTables). The beat count is the decay_rate parameter
    // (v1.6.2, F7); the default 10 beats is the old fixed rule.
    const float syncDecaySec = sdverb::decaySyncSeconds(bpm, decayRateIdx);

    const float* inL = buffer.getReadPointer(0);
    const float* inR = (numMainInputChannels >= 2) ? buffer.getReadPointer(1) : inL;
    // v1.6.2 (F10): mono output still runs the stereo mix, then
    // folds it to 0.5 * (L + R) after the output stage (at the end
    // of each path below). The right channel goes to the scratch
    // buffer (sized in prepareToPlay); if it ever cannot hold the
    // block, the buffer's second channel is used when it is the
    // main right input (stereo main input), and the left channel
    // itself as a last resort (mono input, unprepared: the fold
    // then keeps the left mix).
    // v1.6.2 (S-B2): with a mono main input the buffer's channel 1
    // is the sidechain left, not the main right, so it must never
    // be used as the right mix: writing the mix there would
    // corrupt the detector's trigger signal mid-block.
    const bool monoOut = (numOutputChannels < 2);
    float* outL = buffer.getWritePointer(0);
    float* outR = nullptr;
    if (monoOut)
    {
        if (monoScratchBuffer.getNumSamples() >= numSamples)
            outR = monoScratchBuffer.getWritePointer(0);
        else if (numMainInputChannels >= 2 && buffer.getNumChannels() >= 2)
            outR = buffer.getWritePointer(1);
        else
            outR = outL;
    }
    else
    {
        outR = buffer.getWritePointer(1);
    }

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

        // v1.6.2 (F3): the input-filter values of the last phase-A
        // sample, for the Filtered ER source in phase C (phase C
        // does not advance the input smoothers itself).
        float lastHpf = inHpfParam->load();
        float lastLpf = inLpfParam->load();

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
                lastHpf = curHpf;
                lastLpf = curLpf;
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
                convWetPost.processSample(wetL, wetR, dampAlpha, lofiEnabled, wetL, wetR, lofiSteps);

                // v1.3.0 wet path: early reflections + wet-only EQ (Freeze is
                // not applied to CONV: the IR tail cannot be held by the core)
                // v1.3.1: both are skipped at their bypass values (ER 0%,
                // WetEq at its defaults), so the default CONV path pays no
                // wet-path cost at all.
                // v1.6.2 (F3): the ER source select (Dry / Filtered).
                // v1.6.2 (S-4): the ER filters only run for the
                // Filtered source, so skip the coefficient update
                // while Dry (the states are reset on the Dry ->
                // Filtered switch in processWithSource()).
                if (curErAmount > 0.0f)
                {
                    float erL = 0.0f, erR = 0.0f;
                    if (erSource == 1)
                        earlyRefl.updateErFilters(lastHpf, lastLpf);
                    earlyRefl.processWithSource(dryL, dryR, erSource == 1, curErAmount, erBalancePct, erSizeFactor, erL, erR);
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

                // v1.6.2 (F4): topology-change crossfade: the wet
                // (not the dry) fades out / in around the core swap.
                // 1.0 outside a transition; one call per output sample.
                const float fadeGain = nextAlgoFadeGain();
                wetL *= fadeGain;
                wetR *= fadeGain;

                // v1.5.0 Tail mode (Swell / Nonlin), same as the FDN path
                if (tailMode != 0)
                {
                    const float tg = updateTailModeGain(dryL, dryR, nonlinHoldMs, tailMode, sr);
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
                                               duckThreshDb, duckRatio, duckReleaseMs, mixLaw);
            }

            // v1.4.0 output stage for this chunk
            applyOutputStage(outL + chunkStart, outR + chunkStart, chunkSamples, outLimitOn);
        }

        // v1.6.2 (F10): mono output folds the finished stereo mix
        // to 0.5 * (L + R) in place.
        if (monoOut)
            foldStereoToMono(outL, outR, numSamples);
        // v1.6.2 (F4): a finished fade-out swaps the core here, at
        // the block boundary, and starts the fade-in.
        finalizeAlgoTransition();

        gateStateAtomic.store(static_cast<int>(lastGdResult.state), std::memory_order_relaxed);
        duckGainAtomic.store(lastGdResult.duckGain, std::memory_order_relaxed);
        audioSilentAtomic.store(silentSampleCounter >= silentThresholdSamples, std::memory_order_relaxed);
        // v1.6.2 (F2): the shimmer core does not run on the CONV path
        shimSkippedAtomic.store(false, std::memory_order_relaxed);
        effectiveShimGainAtomic.store(0.0f, std::memory_order_relaxed);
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
                                       modRateHz, diffusionPct, decayLowMult, decayMidMult, decayHighMult, lofiSteps);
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
            // v1.6.2 (F3): the ER source select (Dry / Filtered)
            // v1.6.2 (S-4): the ER filters only run for the
            // Filtered source, so skip the coefficient update
            // while Dry (the states are reset on the Dry ->
            // Filtered switch in processWithSource()).
            if (erSource == 1)
                earlyRefl.updateErFilters(curHpf, curLpf);
            earlyRefl.processWithSource(dryL, dryR, erSource == 1, curErAmount, erBalancePct, erSizeFactor, erL, erR);
            wetL += erL;
            wetR += erR;
        }
        wetEq.update(curWetHpf, curWetLpf, curWetMid, curWetMidFreq);
        if (!wetEq.isBypassed())
            wetEq.processSample(wetL, wetR, wetL, wetR);

        // v1.6.2 (F4): topology-change crossfade: the wet (not the
        // dry) fades out / in around the core swap. 1.0 outside a
        // transition; one call per output sample.
        // v1.6.2 (S-B1): the fade is applied after the ER and the
        // wet EQ, so the whole wet fades (the same order as the
        // CONV path); fading the core output first would leave
        // the ER unfaded.
        const float fadeGain = nextAlgoFadeGain();
        wetL *= fadeGain;
        wetR *= fadeGain;

        // 1c. v1.5.0 Tail mode (Swell / Nonlin): wet-envelope shaping.
        // Normal mode is a pass-through (no per-sample work).
        if (tailMode != 0)
        {
            const float tg = updateTailModeGain(dryL, dryR, nonlinHoldMs, tailMode, sr);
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
                                       duckThreshDb, duckRatio, duckReleaseMs, mixLaw);
    }

    // v1.4.0 output stage for the finished block
    applyOutputStage(outL, outR, numSamples, outLimitOn);

    // v1.6.2 (F10): mono output folds the finished stereo mix to
    // 0.5 * (L + R) in place.
    if (monoOut)
        foldStereoToMono(outL, outR, numSamples);
    // v1.6.2 (F4): a finished fade-out swaps the core here, at the
    // block boundary, and starts the fade-in.
    finalizeAlgoTransition();

    gateStateAtomic.store(static_cast<int>(lastGdResult.state), std::memory_order_relaxed);
    duckGainAtomic.store(lastGdResult.duckGain, std::memory_order_relaxed);
    audioSilentAtomic.store(silentSampleCounter >= silentThresholdSamples, std::memory_order_relaxed);
    // v1.6.2 (F2): mirror the shimmer effective gain / skip flag
    // from the FDN core for the editor.
    shimSkippedAtomic.store(reverbEngine.isShimmerSkipped(), std::memory_order_relaxed);
    effectiveShimGainAtomic.store(reverbEngine.getEffectiveShimGain(), std::memory_order_relaxed);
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
    outLimActiveAtomic.store(false, std::memory_order_relaxed);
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
    // v1.6.2 (F4): the bypass fade is done and the core is reset,
    // so no topology transition may be pending; the running
    // algorithm re-syncs to the parameter (the next processBlock
    // would otherwise start a fade-out of silence).
    algoFadeState = AlgoFadeState::None;
    algoFadeRemaining = 0;
    pendingAlgoIdx = -1;
    currentAlgoIdx = (algoParam != nullptr) ? static_cast<int>(algoParam->load()) : 0;
    reverbEngine.setAlgorithm(algoFromIndex(currentAlgoIdx));
    // v1.6.2 (F5): the trigger fallback flag is cleared with the
    // rest of the DSP state (it is re-evaluated on the next
    // processBlock).
    extTrigFallbackAtomic.store(false, std::memory_order_relaxed);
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

    // v1.6.2 (S-B6): keep the trigger fallback flag fresh while
    // bypassed, too: processBlock does not run, so without this the
    // editor's TRIG: EXT (INT) display would hold the pre-bypass
    // value. The same connection test as in processBlock; the audio
    // path is untouched.
    {
        const bool trigExternal = (trigSourceParam != nullptr) && (trigSourceParam->load() >= 0.5f);
        const bool sidechainConnected = (getBusCount(true) > 1 && getChannelCountOfBus(true, 1) >= 1)
            && getBusBuffer(buffer, true, 1).getNumSamples() >= numSamples;
        extTrigFallbackAtomic.store(trigExternal && !sidechainConnected, std::memory_order_relaxed);
    }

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
    // v1.6.2 (F10): mono output folds the stereo dry to
    // 0.5 * (L + R). This reads channel 1, so it must run before
    // the clear loop below zeroes the non-output channels. The
    // tail fade in processBypassFade adds its wet at half weight
    // per channel, so the sum stays the same fold.
    if (numOutputChannels < 2 && numInputChannels >= 2)
    {
        float* out0 = buffer.getWritePointer(0);
        const float* in1 = buffer.getReadPointer(1);
        for (int i = 0; i < numSamples; ++i)
            out0[i] = 0.5f * (out0[i] + in1[i]);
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
// the wet tail is scaled by Mix under the same mix law as the live
// mix (v1.6.2 S-C2: Equal Power uses sin(m * pi/2) for the wet, so
// at 50% the tail is 0.7071, not 0.5), so the tail level matches
// what was heard just before bypass. The dry passes through at
// full level during bypass (it is the bypassed signal itself), so
// only the wet gain follows the law. Returns the number of faded
// samples.
int SDVerbAudioProcessor::processBypassFade(juce::AudioBuffer<float>& buffer, int numSamples)
{
    const int fadeSamples = std::min(bypassFadeRemaining, numSamples);
    if (fadeSamples <= 0)
        return 0;

    // v1.6.2 (F4): the fade plays the algorithm actually running
    // in the core, not the parameter (a topology switch may still
    // be fading out when bypass engages).
    const int algoIdx = currentAlgoIdx;
    const bool isConv = (algoIdx == static_cast<int>(sdverb::FdnReverb::Algorithm::Conv));

    // Block-constant parameters, read raw: no smoothers run while
    // bypassed, and a 100 ms fade does not need them. The values are
    // the current knob positions, so a parameter moved during bypass
    // shapes the fading tail from the next bypassed block.
    const float sizePct = (sizeParam != nullptr) ? sizeParam->load() : 35.0f;
    const double bpm = lastBpmAtomic.load(std::memory_order_relaxed);
    const bool decaySyncOn = (decaySyncParam != nullptr) && (decaySyncParam->load() >= 0.5f);
    const float decaySec = decaySyncOn
        ? sdverb::decaySyncSeconds(bpm, (decayRateParam != nullptr)
                                        ? juce::jlimit(0, 5, static_cast<int>(decayRateParam->load())) : 4)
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
    // v1.6.2 (F12): Lo-Fi quantization steps for the fading tail
    const float lofiStepsFade = (lofiStepsParam != nullptr) ? lofiStepsParam->load() : 384.0f;
    const float wetHpfHz = (wetHpfParam != nullptr) ? wetHpfParam->load() : 20.0f;
    const float wetLpfHz = (wetLpfParam != nullptr) ? wetLpfParam->load() : 20000.0f;
    const float wetMidDb = (wetMidParam != nullptr) ? wetMidParam->load() : 0.0f;
    const float wetMidFreqHz = (wetMidFreqParam != nullptr) ? wetMidFreqParam->load() : 500.0f;
    const float mixLevel = std::clamp(((mixParam != nullptr) ? mixParam->load() : 30.0f) * 0.01f, 0.0f, 1.0f);
    // v1.6.2 (S-C2): the fading tail follows the mix law. Linear
    // keeps the old mixLevel; Equal Power scales the wet by
    // sin(m * pi/2), the same wet gain processPostCore uses.
    const bool mixEqualPower = (mixLawParam != nullptr) && (mixLawParam->load() >= 0.5f);
    const float wetMixGain = mixEqualPower
        ? std::sin(mixLevel * (juce::MathConstants<float>::pi * 0.5f))
        : mixLevel;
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
    // v1.6.2 (F10): mono output runs the fade in stereo (right
    // into the scratch buffer, cleared first because the loops
    // below add into it) and folds it after, at half weight per
    // channel so the sum is 0.5 * (L + R). The scratch is sized in
    // prepareToPlay to hold the block, but a host that hands over
    // a larger block than prepareToPlay promised would overflow
    // it, so the size is checked below (S-B7) and the wet
    // addition is skipped when the scratch is too short.
    // v1.6.2 (S-B7): the same size check as processBlock: if the
    // scratch cannot hold the fade, the wet addition is skipped
    // (the dry signal stays) instead of writing past the end of
    // the scratch buffer.
    const bool monoOut = (getTotalNumOutputChannels() < 2);
    const bool monoScratchOk = !monoOut || monoScratchBuffer.getNumSamples() >= fadeSamples;
    float* outR = monoOut ? monoScratchBuffer.getWritePointer(0) : buffer.getWritePointer(1);
    const float wetScale = monoOut ? 0.5f : 1.0f;
    if (monoOut && monoScratchOk)
        monoScratchBuffer.clear(0, fadeSamples);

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
                                       modRateHz, diffusionPct, decayLowMult, decayMidMult, decayHighMult, lofiStepsFade);
            if (wetEqActive)
                wetEq.processSample(wetL, wetR, wetL, wetR);
            // v1.6.2 (S-B7): no wet is added when the mono scratch
            // is too short (the dry signal stays).
            if (monoScratchOk)
            {
                outL[i] += wetL * fadeGain * wetMixGain * wetScale;
                outR[i] += wetR * fadeGain * wetMixGain * wetScale;
            }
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
                convWetPost.processSample(wetL, wetR, dampAlpha, lofi, wetL, wetR, lofiStepsFade);
                if (wetEqActive)
                    wetEq.processSample(wetL, wetR, wetL, wetR);
                // v1.6.2 (S-B7): no wet is added when the mono
                // scratch is too short (the dry signal stays).
                if (monoScratchOk)
                {
                    outL[idx] += wetL * fadeGain * wetMixGain * wetScale;
                    outR[idx] += wetR * fadeGain * wetMixGain * wetScale;
                }
            }
            done += chunk;
        }
    }
    // If the CONV buffers were never sized (prepareToPlay never
    // ran), there is no tail to fade: the samples stay dry.
    // v1.6.2 (F10): mono output folds the faded stereo tail into
    // the (already folded) dry: 0.5 * (L + R) overall.
    // v1.6.2 (S-B7): no fold when the scratch was too short, since
    // no wet was added to it.
    if (monoOut && monoScratchOk)
        for (int i = 0; i < fadeSamples; ++i)
            outL[i] += outR[i];

    bypassFadeRemaining -= fadeSamples;
    // v1.6.2 (F2): keep the shimmer readouts in step with the core
    // while the tail fades.
    shimSkippedAtomic.store(reverbEngine.isShimmerSkipped(), std::memory_order_relaxed);
    effectiveShimGainAtomic.store(reverbEngine.getEffectiveShimGain(), std::memory_order_relaxed);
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
        const int rateIdx = (decayRateParam != nullptr)
            ? juce::jlimit(0, 5, static_cast<int>(decayRateParam->load())) : 4;
        decay = sdverb::decaySyncSeconds(bpm, rateIdx);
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

void SDVerbAudioProcessor::setParamValueNotifying(const juce::String& id, float plainValue)
{
    if (auto* param = apvts.getParameter(id))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost(param->convertTo0to1(plainValue));
        param->endChangeGesture();
    }
}

void SDVerbAudioProcessor::applyProgramInternal(int index, bool preserveMix)
{
    const int idx = juce::jlimit(0, kNumFactoryPresets - 1, index);
    currentProgramAtomic.store(idx, std::memory_order_relaxed);
    const auto& p = kFactoryPresets[idx];

    setParamValueNotifying("algo",         static_cast<float>(p.algo));
    setParamValueNotifying("size",         p.size);
    setParamValueNotifying("decay",        p.decay);
    setParamValueNotifying("pdly_sync",    p.pdlySync ? 1.0f : 0.0f);
    setParamValueNotifying("predelay",     p.predelay);
    setParamValueNotifying("pdly_rate",    static_cast<float>(p.pdlyRate));
    setParamValueNotifying("damping",      p.damping);
    setParamValueNotifying("in_hpf",       p.inHpf);
    setParamValueNotifying("in_lpf",       p.inLpf);
    setParamValueNotifying("gate_enabled", p.gateEnabled ? 1.0f : 0.0f);
    setParamValueNotifying("gate_thresh",  p.gateThresh);
    setParamValueNotifying("gate_sync",    p.gateSync ? 1.0f : 0.0f);
    setParamValueNotifying("gate_hold",    p.gateHold);
    setParamValueNotifying("gate_rate",    static_cast<float>(p.gateRate));
    setParamValueNotifying("gate_rel",     p.gateRel);
    setParamValueNotifying("duck_amount",  p.duckAmount);
    setParamValueNotifying("lofi_enabled", p.lofiEnabled ? 1.0f : 0.0f);
    setParamValueNotifying("width",        p.width);
    if (!preserveMix)
        setParamValueNotifying("mix",      p.mix);
    setParamValueNotifying("mod_depth",    p.modDepth);
    setParamValueNotifying("shim_amount",  p.shimAmount);
    setParamValueNotifying("shim_interval", static_cast<float>(p.shimInterval));
    setParamValueNotifying("ir_select",    static_cast<float>(p.irSelect));
    setParamValueNotifying("ir_reverse",   p.irReverse ? 1.0f : 0.0f);
    setParamValueNotifying("bpm_manual",   p.bpmManual);
    setParamValueNotifying("bpm_host",     p.bpmHost ? 1.0f : 0.0f);
    setParamValueNotifying("decay_sync",   p.decaySync ? 1.0f : 0.0f);
    setParamValueNotifying("wet_hpf",      p.wetHpf);
    setParamValueNotifying("wet_lpf",      p.wetLpf);
    setParamValueNotifying("wet_mid",      p.wetMid);
    setParamValueNotifying("wet_mid_freq", p.wetMidFreq);
    setParamValueNotifying("er_amount",    p.erAmount);
    setParamValueNotifying("freeze",       p.freeze ? 1.0f : 0.0f);
    setParamValueNotifying("duck_mode",    static_cast<float>(p.duckMode));
    setParamValueNotifying("lr_delay",     p.lrDelay);
    setParamValueNotifying("duck_thresh",  p.duckThresh);
    setParamValueNotifying("duck_ratio",   p.duckRatio);
    setParamValueNotifying("duck_release", p.duckRelease);
    setParamValueNotifying("out_gain",     p.outGain);
    setParamValueNotifying("out_limit",    p.outLimit ? 1.0f : 0.0f);
    setParamValueNotifying("er_balance",   p.erBalance);
    setParamValueNotifying("er_size",      p.erSize);
    setParamValueNotifying("decay_low",    p.decayLow);
    setParamValueNotifying("decay_mid",    p.decayMid);
    setParamValueNotifying("decay_high",   p.decayHigh);
    setParamValueNotifying("mod_rate",     p.modRate);
    setParamValueNotifying("diffusion",    p.diffusion);
    setParamValueNotifying("tail_mode",    static_cast<float>(p.tailMode));
    setParamValueNotifying("trig_source",  static_cast<float>(p.trigSource));
    setParamValueNotifying("nonlin_hold_ms", p.nonlinHoldMs);
    setParamValueNotifying("er_source",    static_cast<float>(p.erSource));
    setParamValueNotifying("lofi_steps",   p.lofiSteps);
    setParamValueNotifying("decay_rate",   static_cast<float>(p.decayRate));
    setParamValueNotifying("mix_law",      static_cast<float>(p.mixLaw));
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
    // v1.6.2 (F11): write each stored value through the preset path
    // (setParamValueNotifying: beginChangeGesture /
    // setValueNotifyingHost / endChangeGesture) instead of
    // replaceState's silent bulk swap, so the host is notified and
    // undo / the editor stay in step. Writing the values one by one
    // cannot double-apply: each write sets the value it is given,
    // and no bulk restore runs alongside it. Values are clipped to
    // their ranges (the same sanitising the state restore applies),
    // so a stale snapshot can never push a parameter out of range;
    // unknown ids are skipped.
    // v1.6.2 (S-B4): only parameters whose value actually differs
    // are notified (the memo's "only the parameters that changed"):
    // an unchanged value is skipped, so a recall of a slot that
    // already matches the current state notifies nothing. The Mix
    // Lock write-back below is kept unconditional.
    const juce::Identifier paramTag("PARAM");
    const juce::Identifier idAttr("id");
    const juce::Identifier valueAttr("value");
    for (int i = 0; i < snapshot.getNumChildren(); ++i)
    {
        auto child = snapshot.getChild(i);
        if (!child.hasType(paramTag))
            continue;
        const juce::String paramId = child.getProperty(idAttr).toString();
        if (paramId.isEmpty())
            continue;
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(apvts.getParameter(paramId));
        if (ranged == nullptr)
            continue;
        const juce::var rawVal = child.getProperty(valueAttr);
        double parsed = 0.0;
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
        if (!valid)
            continue;
        const float plain = ranged->getNormalisableRange().getRange().clipValue(static_cast<float>(parsed));
        // Compare in normalised form: the stored value is the plain
        // value, so an equal plain value converts to the same
        // normalised value the parameter already holds. The
        // comparison uses a 1e-6 tolerance instead of exact
        // equality: with a skewed range the plain -> normalised
        // round trip can be off by 1 ulp, which would otherwise
        // send a notification for a value that did not change.
        if (std::abs(ranged->convertTo0to1(plain) - ranged->getValue()) <= 1e-6f)
            continue;
        setParamValueNotifying(paramId, plain);
    }
    if (lockMix)
        setParamValueNotifying("mix", lockedMix);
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

        // v1.6.2 (S-C3): same rule for the five new parameters.
        // A state saved by v1.6.1 (49 parameters) has no entry for
        // them, so they fall back to their defaults (Nonlin Hold
        // 320 ms, ER Source Dry, Lo-Fi Steps 384, Decay Rate
        // 10 Beats, Mix Law Linear) instead of keeping whatever
        // value this instance held: JUCE's replaceState leaves a
        // parameter absent from the state untouched, so without
        // this loop a stale value would survive the load. Existing
        // projects sound the same.
        static const char* kV162ParamIds[] = {
            "nonlin_hold_ms", "er_source", "lofi_steps",
            "decay_rate", "mix_law"
        };
        for (const char* id : kV162ParamIds)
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
                    irSourceBuffer = juce::AudioBuffer<float>();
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
    // v1.6.2 (F5): CONV has no Freeze; turn it back to 0 as a host
    // parameter while the mode is CONV (never from the audio thread).
    applyConvFreezeRule();
}

// v1.6.2 (F5): while the mode is CONV, the freeze parameter is
// returned to 0 with host notification. The CONV path ignores
// Freeze (the IR tail cannot be held by the core), so leaving the
// parameter on would let automation write ON with no audible
// effect; zeroing it keeps the button, the automation lane and the
// parameter in agreement. DENSE / METAL / PLATE / MOD / SHIMMER /
// SPRING / CHAMBER / ROOM are untouched.
void SDVerbAudioProcessor::applyConvFreezeRule()
{
    if (algoParam == nullptr || freezeParam == nullptr)
        return;
    if (static_cast<int>(algoParam->load()) != static_cast<int>(sdverb::FdnReverb::Algorithm::Conv))
        return;
    if (freezeParam->load() < 0.5f)
        return;
    setParamValueNotifying("freeze", 0.0f);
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
    const int decayRateIdx = (decayRateParam != nullptr)
        ? juce::jlimit(0, 5, static_cast<int>(decayRateParam->load())) : 4;
    const float decaySec = decaySyncOn
        ? sdverb::decaySyncSeconds(lastBpmAtomic.load(std::memory_order_relaxed), decayRateIdx)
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
    if (reader == nullptr || reader->numChannels < 1
        || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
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
