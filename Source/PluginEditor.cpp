#include "PluginEditor.h"
#include "StrictParse.h"
#include "dsp/RateTables.h"
#include <cmath>

namespace
{
// Plan B full-width layout (no left sidebar): 800x524 base, fixed aspect ratio.
constexpr int kBaseWidth   = 800;
constexpr int kBaseHeight  = 524;
constexpr float kHdrH      = 32.0f;
constexpr float kVisH      = 94.0f;
constexpr float kFlowH     = 26.0f;
constexpr float kStripH    = 112.0f;

struct Layout
{
    float sc = 1.0f, ox = 0.0f, oy = 0.0f;
    float W = 800.0f, H = 524.0f;
    float hdrH = kHdrH, visH = kVisH, flowH = kFlowH, stripH = kStripH;
    float visY = 32.0f, flowY = 126.0f, mainY = 152.0f, mainH = 260.0f, stripY = 412.0f;
    float colW = 262.0f, bandH = sd::ui::kHeaderBandH;
};

inline Layout computeLayout(int width, int height)
{
    Layout l;
    l.sc = std::min(width / static_cast<float>(kBaseWidth), height / static_cast<float>(kBaseHeight));
    l.ox = (width - static_cast<float>(kBaseWidth) * l.sc) * 0.5f;
    l.oy = (height - static_cast<float>(kBaseHeight) * l.sc) * 0.5f;
    l.W = static_cast<float>(kBaseWidth) * l.sc;
    l.H = static_cast<float>(kBaseHeight) * l.sc;
    l.hdrH   = kHdrH * l.sc;
    l.visH   = kVisH * l.sc;
    l.flowH  = kFlowH * l.sc;
    l.stripH = kStripH * l.sc;
    l.visY   = l.oy + l.hdrH;
    l.flowY  = l.visY + l.visH;
    l.mainY  = l.flowY + l.flowH;
    l.stripY = l.oy + l.H - l.stripH;
    l.mainH  = l.stripY - l.mainY;
    l.colW   = (l.W - 12.0f * l.sc) / 3.0f;
    l.bandH  = juce::jmax(15.0f, sd::ui::kHeaderBandH * l.sc);
    return l;
}

juce::String versionBadgeText()
{
#ifdef JucePlugin_VersionString
    return "v" + juce::String(JucePlugin_VersionString);
#else
    return "v1.6.5";
#endif
}

juce::String formatDbValue(double v)
{
    if (std::abs(v) < 0.05)
        v = 0.0;
    return juce::String(v, 1) + " dB";
}

std::function<double(const juce::String&)> makeStrictStandardParser(juce::Slider& slider, const char* suffix)
{
    const std::string sfx(suffix);
    return [&slider, sfx](const juce::String& text) -> double
    {
        return sdverb::parseStandardValue(text.toStdString(), sfx, slider.getValue());
    };
}

std::function<double(const juce::String&)> makeStrictFreqParser(juce::Slider& slider)
{
    return [&slider](const juce::String& text) -> double
    {
        return sdverb::parseFreqValue(text.toStdString(), slider.getValue());
    };
}

bool isFdnAlgo(int algoIdx) noexcept
{
    return algoIdx == 0 || algoIdx == 2 || algoIdx == 3 ||
           algoIdx == 4 || algoIdx == 7 || algoIdx == 8;
}

const char* algoTopoTag(int algoIdx) noexcept
{
    if (algoIdx == 6) return "CONVOLUTION";
    return isFdnAlgo(algoIdx) ? "8CH FDN" : "SCHROEDER";
}
} // namespace

SDVerbAudioProcessorEditor::SDVerbAudioProcessorEditor(SDVerbAudioProcessor& p)
    : AudioProcessorEditor(&p),
      audioProcessor(p),
      visualizer(p, lookAndFeel)
{
    setLookAndFeel(&lookAndFeel);

    setResizable(true, true);
    if (auto* boundsConstrainer = getConstrainer())
    {
        boundsConstrainer->setFixedAspectRatio(static_cast<double>(kBaseWidth) / static_cast<double>(kBaseHeight));
        boundsConstrainer->setMinimumSize(680, 445);
        boundsConstrainer->setMaximumSize(1600, 1048);
    }
    setSize(kBaseWidth, kBaseHeight);

    addAndMakeVisible(visualizer);

    // Header: preset selector, A/B, MIX LOCK
    addAndMakeVisible(presetBox);
    for (int i = 0; i < audioProcessor.getNumPrograms(); ++i)
        presetBox.addItem(audioProcessor.getProgramName(i), i + 1);
    lastPresetIdx = audioProcessor.getCurrentProgram();
    presetBox.setSelectedItemIndex(lastPresetIdx, juce::dontSendNotification);
    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedItemIndex();
        if (idx >= 0)
        {
            lastPresetIdx = idx;
            audioProcessor.applyProgramWithMixLock(idx);
            audioProcessor.updateHostDisplay(juce::AudioProcessor::ChangeDetails().withProgramChanged(true));
        }
    };

    abAButton.setRadioGroupId(1001, juce::dontSendNotification);
    abAButton.setToggleState(true, juce::dontSendNotification);
    abAButton.setClickingTogglesState(true);
    abAButton.setTooltip("Snapshot A");
    abAButton.onClick = [this]
    {
        if (audioProcessor.getAbActiveSlot() == 0)
        {
            abAButton.setToggleState(true, juce::dontSendNotification);
            return;
        }
        audioProcessor.storeAbSlot(1);
        audioProcessor.recallAbSlot(0);
        lastAbSlot = 0;
        abAButton.setToggleState(true, juce::dontSendNotification);
        abBButton.setToggleState(false, juce::dontSendNotification);
    };
    addAndMakeVisible(abAButton);

    abBButton.setRadioGroupId(1001, juce::dontSendNotification);
    abBButton.setClickingTogglesState(true);
    abBButton.setTooltip("Snapshot B");
    abBButton.onClick = [this]
    {
        if (audioProcessor.getAbActiveSlot() == 1)
        {
            abBButton.setToggleState(true, juce::dontSendNotification);
            return;
        }
        audioProcessor.storeAbSlot(0);
        audioProcessor.recallAbSlot(1);
        lastAbSlot = 1;
        abAButton.setToggleState(false, juce::dontSendNotification);
        abBButton.setToggleState(true, juce::dontSendNotification);
    };
    addAndMakeVisible(abBButton);

    mixLockButton.setClickingTogglesState(true);
    mixLockButton.setTooltip("Keep current Mix value when switching presets");
    mixLockButton.onClick = [this]
    {
        audioProcessor.setMixLock(mixLockButton.getToggleState());
        lastMixLock = mixLockButton.getToggleState();
    };
    addAndMakeVisible(mixLockButton);

    // Column 1: SPACE CORE
    addAndMakeVisible(modeBox);
    static const char* kModeNames[9] = { "DENSE", "METAL", "PLATE", "MOD", "SHIMMER", "SPRING", "CONV", "CHAMBER", "ROOM" };
    for (int i = 0; i < 9; ++i)
        modeBox.addItem(kModeNames[i], i + 1);
    modeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.getAPVTS(), "algo", modeBox);

    addAndMakeVisible(pdlySyncButton);
    pdlySyncButton.setClickingTogglesState(true);
    pdlySyncButton.setTooltip("Sync Pre-Delay to host BPM note values");
    pdlySyncAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "pdly_sync", pdlySyncButton);

    setupKnob(sizeKnob, "size", "SIZE",
              [](double v) { return juce::String(v, 1) + " %"; },
              makeStrictStandardParser(sizeKnob.slider, "%"));
    setupKnob(decayKnob, "decay", "DECAY",
              [](double v) { return juce::String(v, 2) + " s"; },
              makeStrictStandardParser(decayKnob.slider, "s"));
    setupKnob(predelayKnob, "predelay", "PRE-DLY",
              [](double v) { return juce::String(v, 1) + " ms"; },
              makeStrictStandardParser(predelayKnob.slider, "ms"));
    setupKnob(predelayRateKnob, "pdly_rate", "PD-RATE",
              [](double v)
              {
                  static const char* kPdlyRates[10] = { "1/64", "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4", "1/2", "1/8D", "1/4D" };
                  const int idx = juce::jlimit(0, 9, static_cast<int>(std::round(v)));
                  return juce::String(kPdlyRates[idx]);
              },
              [this](const juce::String& text) -> double
              {
                  static const char* kPdlyRates[10] = { "1/64", "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4", "1/2", "1/8D", "1/4D" };
                  const auto trimmed = text.trim();
                  for (int i = 0; i < 10; ++i)
                      if (trimmed.equalsIgnoreCase(kPdlyRates[i]))
                          return static_cast<double>(i);
                  if (auto v = sdverb::tryParseDouble(trimmed.toStdString()); v && *v >= 0.0 && *v <= 9.0)
                      return *v;
                  return predelayRateKnob.slider.getValue();
              });
    setupKnob(dampingKnob, "damping", "DAMPING",
              [](double v) { return juce::String(v, 1) + " %"; },
              makeStrictStandardParser(dampingKnob.slider, "%"));

    setupKnob(modDepthKnob, "mod_depth", "MOD",
              [](double v) { return juce::String(v, 1) + " %"; },
              makeStrictStandardParser(modDepthKnob.slider, "%"));
    setupKnob(modRateKnob, "mod_rate", "MOD RATE",
              [](double v) { return juce::String(v, 2) + " Hz"; },
              makeStrictStandardParser(modRateKnob.slider, "Hz"));
    setupKnob(shimAmountKnob, "shim_amount", "SHIMMER",
              [](double v) { return juce::String(v, 1) + " %"; },
              makeStrictStandardParser(shimAmountKnob.slider, "%"));
    setupKnob(shimIntervalKnob, "shim_interval", "SHIM INT",
              [](double v)
              {
                  static const char* kIntervals[3] = { "+12", "+7", "+19" };
                  const int idx = juce::jlimit(0, 2, static_cast<int>(std::round(v)));
                  return juce::String(kIntervals[idx]);
              },
              [this](const juce::String& text) -> double
              {
                  static const char* kIntervals[3] = { "+12", "+7", "+19" };
                  const auto trimmed = text.trim();
                  for (int i = 0; i < 3; ++i)
                      if (trimmed.equalsIgnoreCase(kIntervals[i]))
                          return static_cast<double>(i);
                  if (auto v = sdverb::tryParseDouble(trimmed.toStdString()); v && *v >= 0.0 && *v <= 2.0)
                      return *v;
                  return shimIntervalKnob.slider.getValue();
              });

    irSelectLabel.setText("IR", juce::dontSendNotification);
    irSelectLabel.setJustificationType(juce::Justification::centred);
    irSelectLabel.setFont(lookAndFeel.monoFont(10.5f));
    addAndMakeVisible(irSelectLabel);

    addAndMakeVisible(irSelectBox);
    irSelectBox.addItem("Room", 1);
    irSelectBox.addItem("Plate", 2);
    irSelectBox.addItem("Hall", 3);
    irSelectBox.addItem("User File", 4);
    irSelectAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.getAPVTS(), "ir_select", irSelectBox);

    addAndMakeVisible(irLoadButton);
    irLoadButton.getProperties().set("singleShot", true);
    irLoadButton.onClick = [this]
    {
        irFileChooser = std::make_unique<juce::FileChooser>(
            "Load Impulse Response", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
        irFileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safeThis = juce::Component::SafePointer<SDVerbAudioProcessorEditor>(this)](const juce::FileChooser& chooser)
            {
                if (safeThis == nullptr)
                    return;
                const auto file = chooser.getResult();
                if (file.existsAsFile())
                {
                    if (!safeThis->audioProcessor.loadUserIrFile(file))
                    {
                        juce::AlertWindow::showMessageBoxAsync(
                            juce::AlertWindow::WarningIcon,
                            "IR Load Failed",
                            "Failed to load IR file:\n" + file.getFileName());
                    }
                    safeThis->updateSidebarReadouts();
                }
            });
    };

    addAndMakeVisible(irReverseButton);
    irReverseButton.setClickingTogglesState(true);
    irReverseAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "ir_reverse", irReverseButton);

    setupKnob(diffusionKnob, "diffusion", "DIFFUSE",
              [](double v) { return juce::String(v, 1) + " %"; },
              makeStrictStandardParser(diffusionKnob.slider, "%"));
    setupKnob(nonlinHoldKnob, "nonlin_hold_ms", "NL HOLD",
              [](double v) { return juce::String(static_cast<int>(std::round(v))) + " ms"; },
              makeStrictStandardParser(nonlinHoldKnob.slider, "ms"));

    // Column 2: GATE & DUCKING
    addAndMakeVisible(gateActiveButton);
    gateActiveButton.setClickingTogglesState(true);
    gateActiveAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "gate_enabled", gateActiveButton);

    addAndMakeVisible(holdSyncButton);
    holdSyncButton.setClickingTogglesState(true);
    holdSyncAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "gate_sync", holdSyncButton);

    setupKnob(gateThreshKnob, "gate_thresh", "THRESH",
              formatDbValue,
              makeStrictStandardParser(gateThreshKnob.slider, "dB"));
    setupKnob(gateHoldKnob, "gate_hold", "HOLD",
              [](double v) { return juce::String(static_cast<int>(std::round(v))) + " ms"; },
              makeStrictStandardParser(gateHoldKnob.slider, "ms"));
    setupKnob(gateRateKnob, "gate_rate", "HOLD RATE",
              [](double v)
              {
                  static const char* kRates[6] = { "1/32", "1/16", "1/8", "1/4", "1/16T", "1/8D" };
                  const int idx = juce::jlimit(0, 5, static_cast<int>(std::round(v)));
                  return juce::String(kRates[idx]);
              },
              [this](const juce::String& text) -> double
              {
                  static const char* kRates[6] = { "1/32", "1/16", "1/8", "1/4", "1/16T", "1/8D" };
                  const auto trimmed = text.trim();
                  for (int i = 0; i < 6; ++i)
                      if (trimmed.equalsIgnoreCase(kRates[i]))
                          return static_cast<double>(i);
                  if (auto v = sdverb::tryParseDouble(trimmed.toStdString()); v && *v >= 0.0 && *v <= 5.0)
                      return *v;
                  return gateRateKnob.slider.getValue();
              });
    setupKnob(gateRelKnob, "gate_rel", "RELEASE",
              [](double v) { return juce::String(v, 1) + " ms"; },
              makeStrictStandardParser(gateRelKnob.slider, "ms"));
    setupKnob(duckingKnob, "duck_amount", "DUCKING",
              [](double v) { return juce::String(v, 1) + " %"; },
              makeStrictStandardParser(duckingKnob.slider, "%"));

    setupKnob(duckThreshKnob, "duck_thresh", "D-THRESH",
              formatDbValue,
              makeStrictStandardParser(duckThreshKnob.slider, "dB"));
    setupKnob(duckRatioKnob, "duck_ratio", "D-RATIO",
              [](double v) { return juce::String(v, 1) + " :1"; },
              makeStrictStandardParser(duckRatioKnob.slider, ":1"));
    setupKnob(duckReleaseKnob, "duck_release", "D-REL",
              [](double v) { return juce::String(v, 1) + " ms"; },
              makeStrictStandardParser(duckReleaseKnob.slider, "ms"));

    addAndMakeVisible(tailModeBox);
    tailModeBox.addItem("TAIL: NORMAL", 1);
    tailModeBox.addItem("TAIL: SWELL", 2);
    tailModeBox.addItem("TAIL: NONLIN", 3);
    tailModeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.getAPVTS(), "tail_mode", tailModeBox);

    addAndMakeVisible(trigSourceBox);
    trigSourceBox.addItem("TRIG: INT", 1);
    trigSourceBox.addItem("TRIG: EXT", 2);
    trigSourceAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.getAPVTS(), "trig_source", trigSourceBox);

    // Column 3: TONE & MIX
    addAndMakeVisible(lofiButton);
    lofiButton.setClickingTogglesState(true);
    lofiAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "lofi_enabled", lofiButton);

    addAndMakeVisible(outLimitButton);
    outLimitButton.setClickingTogglesState(true);
    outLimitButton.setTooltip("Zero-latency sample-peak limiter (-0.2 dBFS)");
    outLimitAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "out_limit", outLimitButton);

    setupKnob(lowCutKnob, "in_hpf", "LOW CUT",
              [](double v) { return juce::String(static_cast<int>(std::round(v))) + " Hz"; },
              makeStrictFreqParser(lowCutKnob.slider));
    setupKnob(highCutKnob, "in_lpf", "HIGH CUT",
              [](double v)
              {
                  if (v >= 1000.0)
                      return juce::String(v / 1000.0, 1) + " kHz";
                  return juce::String(static_cast<int>(std::round(v))) + " Hz";
              },
              makeStrictFreqParser(highCutKnob.slider));
    setupKnob(widthKnob, "width", "WIDTH",
              [](double v) { return juce::String(static_cast<int>(std::round(v))) + " %"; },
              makeStrictStandardParser(widthKnob.slider, "%"));
    setupKnob(mixKnob, "mix", "MIX",
              [](double v) { return juce::String(v, 1) + " %"; },
              makeStrictStandardParser(mixKnob.slider, "%"));

    setupKnob(outGainKnob, "out_gain", "OUT GAIN",
              formatDbValue,
              makeStrictStandardParser(outGainKnob.slider, "dB"));
    setupKnob(erBalanceKnob, "er_balance", "ER BAL",
              [](double v) { return juce::String(v, 1) + " %"; },
              makeStrictStandardParser(erBalanceKnob.slider, "%"));

    setupKnob(decayLowKnob, "decay_low", "D-LOW",
              [](double v) { return juce::String(v, 2) + " x"; },
              makeStrictStandardParser(decayLowKnob.slider, "x"));
    setupKnob(decayMidKnob, "decay_mid", "D-MID",
              [](double v) { return juce::String(v, 2) + " x"; },
              makeStrictStandardParser(decayMidKnob.slider, "x"));
    setupKnob(decayHighKnob, "decay_high", "D-HIGH",
              [](double v) { return juce::String(v, 2) + " x"; },
              makeStrictStandardParser(decayHighKnob.slider, "x"));

    // Bottom Strip: 4. WET EQ, EARLY REFLECTIONS & SYNC
    addAndMakeVisible(freezeButton);
    freezeButton.setClickingTogglesState(true);
    freezeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "freeze", freezeButton);

    addAndMakeVisible(decaySyncButton);
    decaySyncButton.setClickingTogglesState(true);
    decaySyncAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "decay_sync", decaySyncButton);

    addAndMakeVisible(decayRateBox);
    decayRateBox.addItem("1/4", 1);
    decayRateBox.addItem("1/2", 2);
    decayRateBox.addItem("1 Bar", 3);
    decayRateBox.addItem("2 Bars", 4);
    decayRateBox.addItem("10 Beats", 5);
    decayRateBox.addItem("4 Bars", 6);
    decayRateAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.getAPVTS(), "decay_rate", decayRateBox);

    addAndMakeVisible(bpmHostButton);
    bpmHostButton.setClickingTogglesState(true);
    bpmHostAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "bpm_host", bpmHostButton);

    addAndMakeVisible(duckModeBox);
    duckModeBox.addItem("DUCK: SINGLE", 1);
    duckModeBox.addItem("DUCK: 2-STAGE", 2);
    duckModeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.getAPVTS(), "duck_mode", duckModeBox);

    // MIX LAW toggle button (exposes existing mix_law AudioParameterChoice)
    addAndMakeVisible(mixLawButton);
    mixLawButton.setClickingTogglesState(false);
    mixLawButton.setTooltip("Dry/Wet mixing law (Linear vs Equal Power)");
    mixLawButton.onClick = [this]
    {
        if (auto* param = audioProcessor.getAPVTS().getParameter("mix_law"))
        {
            const float next = (param->getValue() >= 0.5f) ? 0.0f : 1.0f;
            param->beginChangeGesture();
            param->setValueNotifyingHost(next);
            param->endChangeGesture();
        }
    };

    setupKnob(bpmManualKnob, "bpm_manual", "BPM",
              [](double v) { return juce::String(v, 1); },
              makeStrictStandardParser(bpmManualKnob.slider, "BPM"));
    setupKnob(wetHpfKnob, "wet_hpf", "WET LOW",
              [](double v) { return juce::String(static_cast<int>(std::round(v))) + " Hz"; },
              makeStrictFreqParser(wetHpfKnob.slider));
    setupKnob(wetLpfKnob, "wet_lpf", "WET HIGH",
              [](double v)
              {
                  if (v >= 1000.0)
                      return juce::String(v / 1000.0, 1) + " kHz";
                  return juce::String(static_cast<int>(std::round(v))) + " Hz";
              },
              makeStrictFreqParser(wetLpfKnob.slider));
    setupKnob(wetMidKnob, "wet_mid", "WET MID",
              formatDbValue,
              makeStrictStandardParser(wetMidKnob.slider, "dB"));
    setupKnob(wetMidFreqKnob, "wet_mid_freq", "MID FREQ",
              [](double v)
              {
                  if (v >= 1000.0)
                      return juce::String(v / 1000.0, 1) + " kHz";
                  return juce::String(static_cast<int>(std::round(v))) + " Hz";
              },
              makeStrictFreqParser(wetMidFreqKnob.slider));
    setupKnob(erAmountKnob, "er_amount", "EARLY",
              [](double v) { return juce::String(v, 0) + " %"; },
              makeStrictStandardParser(erAmountKnob.slider, "%"));
    setupKnob(erSizeKnob, "er_size", "ER SIZE",
              [](double v) { return juce::String(v, 2) + " x"; },
              makeStrictStandardParser(erSizeKnob.slider, "x"));
    setupKnob(lrDelayKnob, "lr_delay", "L/R DLY",
              [](double v) { return juce::String(v, 1) + " ms"; },
              makeStrictStandardParser(lrDelayKnob.slider, "ms"));

    for (const auto* id : { "algo", "tail_mode", "pdly_sync", "predelay", "pdly_rate", "decay",
                            "gate_enabled", "gate_thresh", "gate_sync", "gate_hold", "gate_rate", "gate_rel",
                            "lofi_enabled", "width", "mod_depth", "shim_amount", "shim_interval",
                            "ir_select", "ir_reverse", "nonlin_hold_ms", "duck_amount", "duck_ratio",
                            "in_hpf", "in_lpf", "er_size",
                            "bpm_manual", "bpm_host", "decay_sync", "decay_rate", "wet_hpf", "wet_lpf", "wet_mid",
                            "er_amount", "freeze", "duck_mode", "lr_delay", "out_limit", "mix_law" })
    {
        audioProcessor.getAPVTS().addParameterListener(id, this);
    }

    applyTheme();
    updateSidebarReadouts();
    updateVisualizerShape();
    startTimerHz(60);
}

SDVerbAudioProcessorEditor::~SDVerbAudioProcessorEditor()
{
    stopTimer();
    juce::PopupMenu::dismissAllActiveMenus();

    for (auto* sl : { &sizeKnob.slider, &decayKnob.slider, &predelayKnob.slider, &predelayRateKnob.slider, &dampingKnob.slider,
                      &modDepthKnob.slider, &modRateKnob.slider, &shimAmountKnob.slider, &shimIntervalKnob.slider, &diffusionKnob.slider, &nonlinHoldKnob.slider,
                      &gateThreshKnob.slider, &gateHoldKnob.slider, &gateRateKnob.slider, &gateRelKnob.slider, &duckingKnob.slider,
                      &duckThreshKnob.slider, &duckRatioKnob.slider, &duckReleaseKnob.slider,
                      &lowCutKnob.slider, &highCutKnob.slider, &widthKnob.slider, &mixKnob.slider,
                      &outGainKnob.slider, &erBalanceKnob.slider,
                      &decayLowKnob.slider, &decayMidKnob.slider, &decayHighKnob.slider,
                      &bpmManualKnob.slider, &wetHpfKnob.slider, &wetLpfKnob.slider, &wetMidKnob.slider,
                      &wetMidFreqKnob.slider, &erAmountKnob.slider, &lrDelayKnob.slider, &erSizeKnob.slider })
    {
        sl->removeMouseListener(this);
    }

    for (const auto* id : { "algo", "tail_mode", "pdly_sync", "predelay", "pdly_rate", "decay",
                            "gate_enabled", "gate_thresh", "gate_sync", "gate_hold", "gate_rate", "gate_rel",
                            "lofi_enabled", "width", "mod_depth", "shim_amount", "shim_interval",
                            "ir_select", "ir_reverse", "nonlin_hold_ms", "duck_amount", "duck_ratio",
                            "in_hpf", "in_lpf", "er_size",
                            "bpm_manual", "bpm_host", "decay_sync", "decay_rate", "wet_hpf", "wet_lpf", "wet_mid",
                            "er_amount", "freeze", "duck_mode", "lr_delay", "out_limit", "mix_law" })
    {
        audioProcessor.getAPVTS().removeParameterListener(id, this);
    }
    setLookAndFeel(nullptr);
}

void SDVerbAudioProcessorEditor::setupKnob(LabeledKnob& knob, const juce::String& paramId, const juce::String& name,
                                           std::function<juce::String(double)> textFormatter,
                                           std::function<double(const juce::String&)> textParser)
{
    knob.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    knob.slider.setRotaryParameters(sd::ui::kKnobStartAngle, sd::ui::kKnobEndAngle, true);
    knob.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 15);
    knob.slider.setComponentID(paramId);
    knob.slider.addMouseListener(this, true);
    addAndMakeVisible(knob.slider);

    if (auto* param = audioProcessor.getAPVTS().getParameter(paramId))
        knob.slider.setDoubleClickReturnValue(true, param->convertFrom0to1(param->getDefaultValue()));

    knob.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        audioProcessor.getAPVTS(), paramId, knob.slider);

    if (textFormatter)
        knob.slider.textFromValueFunction = std::move(textFormatter);
    if (textParser)
        knob.slider.valueFromTextFunction = std::move(textParser);
    knob.slider.updateText();

    knob.label.setText(name, juce::dontSendNotification);
    knob.label.setJustificationType(juce::Justification::centred);
    knob.label.setMinimumHorizontalScale(0.65f);
    knob.label.setFont(lookAndFeel.monoFont(10.5f));
    addAndMakeVisible(knob.label);
}

void SDVerbAudioProcessorEditor::mouseDown(const juce::MouseEvent& event)
{
    if (event.eventComponent == this && event.mods.isLeftButtonDown())
    {
        for (const auto& node : flowNodes)
        {
            if (node.rect.contains(event.position))
            {
                highlightColIdx = node.targetCol;
                highlightFramesLeft = 40;
                if (isSilentIdle)
                {
                    isSilentIdle = false;
                    startTimerHz(60);
                }
                repaint();
                return;
            }
        }
    }
}

void SDVerbAudioProcessorEditor::mouseUp(const juce::MouseEvent& event)
{
    if (dynamic_cast<juce::Label*>(event.eventComponent) != nullptr)
        return;

    if (event.mods.isPopupMenu() && event.eventComponent != nullptr)
    {
        juce::String paramId = event.eventComponent->getComponentID();
        if (paramId.isEmpty())
        {
            if (auto* parentSlider = event.eventComponent->findParentComponentOfClass<sdverb::RetroSlider>())
                paramId = parentSlider->getComponentID();
        }
        if (paramId.isNotEmpty())
        {
            if (auto* param = audioProcessor.getAPVTS().getParameter(paramId))
            {
                if (auto* hostCtx = getHostContext())
                {
                    if (auto menu = hostCtx->getContextMenuForParameter(param))
                        menu->getEquivalentPopupMenu().showMenuAsync(juce::PopupMenu::Options());
                }
            }
        }
    }
}

void SDVerbAudioProcessorEditor::parameterChanged(const juce::String&, float)
{
    paramsDirty.store(true, std::memory_order_release);
}

void SDVerbAudioProcessorEditor::updateSidebarReadouts()
{
    auto& apvts = audioProcessor.getAPVTS();

    const int algoIdx = static_cast<int>(std::lround(apvts.getRawParameterValue("algo")->load()));
    const bool algoChanged = (algoIdx != lastAlgoIdx);
    lastAlgoIdx = algoIdx;

    const bool isMod = (algoIdx == 3);
    const bool isShimmer = (algoIdx == 4);
    const bool isConv = (algoIdx == 6);
    const bool isFdn = isFdnAlgo(algoIdx);
    const bool isNonlin = (static_cast<int>(std::lround(apvts.getRawParameterValue("tail_mode")->load())) == 2);

    modDepthKnob.slider.setVisible(isMod);
    modDepthKnob.label.setVisible(isMod);
    modRateKnob.slider.setVisible(isMod);
    modRateKnob.label.setVisible(isMod);

    shimAmountKnob.slider.setVisible(isShimmer);
    shimAmountKnob.label.setVisible(isShimmer);
    shimIntervalKnob.slider.setVisible(isShimmer);
    shimIntervalKnob.label.setVisible(isShimmer);

    const bool shimSkipped = audioProcessor.isShimmerSkipped();
    if (shimSkipped != lastShimSkipped)
    {
        lastShimSkipped = shimSkipped;
        shimAmountKnob.label.setText(shimSkipped ? "SHIMMER OFF" : "SHIMMER", juce::dontSendNotification);
    }

    irSelectLabel.setVisible(isConv);
    irSelectBox.setVisible(isConv);
    irLoadButton.setVisible(isConv);
    irReverseButton.setVisible(isConv);

    diffusionKnob.slider.setVisible(isFdn);
    diffusionKnob.label.setVisible(isFdn);
    nonlinHoldKnob.slider.setVisible(isFdn && isNonlin);
    nonlinHoldKnob.label.setVisible(isFdn && isNonlin);
    decayLowKnob.slider.setVisible(isFdn);
    decayLowKnob.label.setVisible(isFdn);
    decayMidKnob.slider.setVisible(isFdn);
    decayMidKnob.label.setVisible(isFdn);
    decayHighKnob.slider.setVisible(isFdn);
    decayHighKnob.label.setVisible(isFdn);

    const bool irReverseOn = apvts.getRawParameterValue("ir_reverse")->load() >= 0.5f;
    irReverseButton.setButtonText(irReverseOn ? "REVERSE: ON" : "REVERSE: OFF");

    lastIrName = isConv ? audioProcessor.getCurrentIrDisplayName() : juce::String();
    irSelectBox.setTooltip(isConv ? ("Active IR: " + lastIrName) : juce::String());
    lastUserIrMissing = audioProcessor.isUserIrMissing();
    lastMissingIrPath = audioProcessor.getMissingUserIrPath();

    const bool gateOn = apvts.getRawParameterValue("gate_enabled")->load() >= 0.5f;
    gateActiveButton.setButtonText(gateOn ? "GATE ON" : "GATE OFF");
    holdSyncButton.setEnabled(gateOn);
    gateThreshKnob.slider.setEnabled(gateOn);
    gateThreshKnob.label.setEnabled(gateOn);
    gateHoldKnob.slider.setEnabled(gateOn);
    gateHoldKnob.label.setEnabled(gateOn);
    gateRateKnob.slider.setEnabled(gateOn);
    gateRateKnob.label.setEnabled(gateOn);
    gateRelKnob.slider.setEnabled(gateOn);
    gateRelKnob.label.setEnabled(gateOn);

    const bool extTrigFallback = audioProcessor.isExtTrigFallback();
    if (extTrigFallback != lastExtTrigFallback)
    {
        lastExtTrigFallback = extTrigFallback;
        trigSourceBox.changeItemText(2, extTrigFallback ? "TRIG: EXT (INT)" : "TRIG: EXT");
    }

    const bool syncOn = apvts.getRawParameterValue("gate_sync")->load() >= 0.5f;
    holdSyncButton.setButtonText(syncOn ? "SYNC: ON" : "SYNC: OFF");
    gateHoldKnob.slider.setVisible(!syncOn);
    gateHoldKnob.label.setVisible(!syncOn);
    gateRateKnob.slider.setVisible(syncOn);
    gateRateKnob.label.setVisible(syncOn);

    const bool pdlySyncOn = apvts.getRawParameterValue("pdly_sync")->load() >= 0.5f;
    pdlySyncButton.setButtonText(pdlySyncOn ? "PDLY: SYNC" : "PDLY: OFF");
    predelayKnob.slider.setVisible(!pdlySyncOn);
    predelayKnob.label.setVisible(!pdlySyncOn);
    predelayRateKnob.slider.setVisible(pdlySyncOn);
    predelayRateKnob.label.setVisible(pdlySyncOn);

    const bool decaySyncOn = apvts.getRawParameterValue("decay_sync")->load() >= 0.5f;
    const bool bpmHostOn = apvts.getRawParameterValue("bpm_host")->load() >= 0.5f;
    lofiButton.setButtonText(apvts.getRawParameterValue("lofi_enabled")->load() >= 0.5f ? "LO-FI: ON" : "LO-FI: OFF");
    freezeButton.setButtonText(apvts.getRawParameterValue("freeze")->load() >= 0.5f ? "FREEZE: ON" : "FREEZE: OFF");
    decaySyncButton.setButtonText(decaySyncOn ? "D-SYNC: ON" : "D-SYNC: OFF");
    decayRateBox.setEnabled(decaySyncOn);
    decayKnob.slider.setEnabled(!decaySyncOn);
    decayKnob.label.setEnabled(!decaySyncOn);
    bpmHostButton.setButtonText(bpmHostOn ? "BPM: HOST" : "BPM: MANUAL");
    bpmManualKnob.slider.setEnabled(!bpmHostOn);
    bpmManualKnob.label.setEnabled(!bpmHostOn);
    outLimitButton.setButtonText(apvts.getRawParameterValue("out_limit")->load() >= 0.5f ? "LIMIT: ON" : "LIMIT: OFF");

    const int mixLawVal = static_cast<int>(std::lround(apvts.getRawParameterValue("mix_law")->load()));
    if (mixLawVal != lastMixLaw)
    {
        lastMixLaw = mixLawVal;
        mixLawButton.setButtonText(mixLawVal == 1 ? "LAW: EQ PWR" : "LAW: LINEAR");
        mixLawButton.setToggleState(mixLawVal == 1, juce::dontSendNotification);
    }

    lastDecayVal = apvts.getRawParameterValue("decay_sync")->load() >= 0.5f
        ? sdverb::decaySyncSeconds(audioProcessor.getLastKnownBpm(),
                                   static_cast<int>(std::lround(apvts.getRawParameterValue("decay_rate")->load())))
        : apvts.getRawParameterValue("decay")->load();
    lastHoldVal     = apvts.getRawParameterValue("gate_hold")->load();
    lastHoldRateIdx = static_cast<int>(std::lround(apvts.getRawParameterValue("gate_rate")->load()));
    lastHoldSync    = syncOn;

    if (algoChanged)
        resized();

    repaint();
}

void SDVerbAudioProcessorEditor::updateVisualizerShape()
{
    auto& apvts = audioProcessor.getAPVTS();
    const bool  pdlySyncOn   = apvts.getRawParameterValue("pdly_sync")->load() >= 0.5f;
    float predelay           = apvts.getRawParameterValue("predelay")->load();
    const bool  decaySyncOn  = apvts.getRawParameterValue("decay_sync")->load() >= 0.5f;
    const double bpm         = audioProcessor.getLastKnownBpm();
    const float decay        = decaySyncOn
        ? sdverb::decaySyncSeconds(bpm, static_cast<int>(std::lround(apvts.getRawParameterValue("decay_rate")->load())))
        : apvts.getRawParameterValue("decay")->load();
    const bool  gateOn       = apvts.getRawParameterValue("gate_enabled")->load() >= 0.5f;
    const float gateThresh   = apvts.getRawParameterValue("gate_thresh")->load();
    const bool  syncOn       = apvts.getRawParameterValue("gate_sync")->load() >= 0.5f;
    float holdMs             = apvts.getRawParameterValue("gate_hold")->load();
    const float gateRel      = apvts.getRawParameterValue("gate_rel")->load();
    const float width        = apvts.getRawParameterValue("width")->load();
    const int   tailMode     = static_cast<int>(std::lround(apvts.getRawParameterValue("tail_mode")->load()));
    const float nonlinHoldMs = apvts.getRawParameterValue("nonlin_hold_ms")->load();
    const float erAmountPct  = apvts.getRawParameterValue("er_amount")->load();
    const float erSize       = apvts.getRawParameterValue("er_size")->load();
    const float duckAmtPct   = apvts.getRawParameterValue("duck_amount")->load();
    const float duckRatio    = apvts.getRawParameterValue("duck_ratio")->load();
    const int   duckMode     = static_cast<int>(std::lround(apvts.getRawParameterValue("duck_mode")->load()));
    const bool  outLimitOn   = apvts.getRawParameterValue("out_limit")->load() >= 0.5f;
    const bool  irMissing    = audioProcessor.isUserIrMissing();
    const juce::String missPath = audioProcessor.getMissingUserIrPath();

    if (pdlySyncOn)
    {
        const int rateIdx = static_cast<int>(std::lround(apvts.getRawParameterValue("pdly_rate")->load()));
        predelay = juce::jlimit(0.0f, 2000.0f,
            static_cast<float>((60.0 / bpm) * sdverb::getPreDelayRateBeats(rateIdx) * 1000.0));
    }
    if (syncOn)
    {
        const int rateIdx = static_cast<int>(std::lround(apvts.getRawParameterValue("gate_rate")->load()));
        holdMs = static_cast<float>((60.0 / bpm) * sdverb::getRateBeats(rateIdx) * 1000.0);
    }

    visualizer.updateShapeParameters(predelay, decay, gateOn, gateThresh, holdMs, gateRel, width,
                                     tailMode, nonlinHoldMs, erAmountPct, erSize,
                                     duckAmtPct, duckMode, outLimitOn, irMissing, missPath, duckRatio);
}

void SDVerbAudioProcessorEditor::applyTheme()
{
    const auto& pal = lookAndFeel.palette();

    for (auto* lbl : { &sizeKnob.label, &decayKnob.label, &predelayKnob.label, &predelayRateKnob.label, &dampingKnob.label,
                       &modDepthKnob.label, &modRateKnob.label, &shimAmountKnob.label, &shimIntervalKnob.label, &diffusionKnob.label, &nonlinHoldKnob.label, &irSelectLabel,
                       &gateThreshKnob.label, &gateHoldKnob.label, &gateRateKnob.label, &gateRelKnob.label, &duckingKnob.label,
                       &duckThreshKnob.label, &duckRatioKnob.label, &duckReleaseKnob.label,
                       &lowCutKnob.label, &highCutKnob.label, &widthKnob.label, &mixKnob.label,
                       &outGainKnob.label, &erBalanceKnob.label,
                       &decayLowKnob.label, &decayMidKnob.label, &decayHighKnob.label,
                       &bpmManualKnob.label, &wetHpfKnob.label, &wetLpfKnob.label, &wetMidKnob.label,
                       &wetMidFreqKnob.label, &erAmountKnob.label, &lrDelayKnob.label, &erSizeKnob.label })
    {
        lbl->setColour(juce::Label::textColourId, pal.textMain);
    }

    for (auto* sl : { &sizeKnob.slider, &decayKnob.slider, &predelayKnob.slider, &predelayRateKnob.slider, &dampingKnob.slider,
                      &modDepthKnob.slider, &modRateKnob.slider, &shimAmountKnob.slider, &shimIntervalKnob.slider, &diffusionKnob.slider, &nonlinHoldKnob.slider,
                      &gateThreshKnob.slider, &gateHoldKnob.slider, &gateRateKnob.slider, &gateRelKnob.slider, &duckingKnob.slider,
                      &duckThreshKnob.slider, &duckRatioKnob.slider, &duckReleaseKnob.slider,
                      &lowCutKnob.slider, &highCutKnob.slider, &widthKnob.slider, &mixKnob.slider,
                      &outGainKnob.slider, &erBalanceKnob.slider,
                      &decayLowKnob.slider, &decayMidKnob.slider, &decayHighKnob.slider,
                      &bpmManualKnob.slider, &wetHpfKnob.slider, &wetLpfKnob.slider, &wetMidKnob.slider,
                      &wetMidFreqKnob.slider, &erAmountKnob.slider, &lrDelayKnob.slider, &erSizeKnob.slider })
    {
        sl->setColour(juce::Slider::textBoxTextColourId, pal.textMain);
        sl->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }

    sendLookAndFeelChange();
    for (auto* box : { &presetBox, &modeBox, &irSelectBox, &duckModeBox, &decayRateBox, &tailModeBox, &trigSourceBox })
    {
        box->setColour(juce::ComboBox::textColourId, pal.textMain);
        box->setColour(juce::ComboBox::backgroundColourId, pal.baseBg);
        box->setColour(juce::ComboBox::outlineColourId, pal.textMain);
    }
    repaint();
}

void SDVerbAudioProcessorEditor::timerCallback()
{
    if (highlightFramesLeft > 0)
    {
        if (--highlightFramesLeft == 0)
        {
            highlightColIdx = -1;
            repaint();
        }
    }

    const int curProg = audioProcessor.getCurrentProgram();
    if (curProg != lastPresetIdx)
    {
        lastPresetIdx = curProg;
        presetBox.setSelectedItemIndex(curProg, juce::dontSendNotification);
    }

    const int curAb = audioProcessor.getAbActiveSlot();
    if (curAb != lastAbSlot)
    {
        lastAbSlot = curAb;
        abAButton.setToggleState(curAb == 0, juce::dontSendNotification);
        abBButton.setToggleState(curAb == 1, juce::dontSendNotification);
    }
    const bool curLock = audioProcessor.getMixLock();
    if (curLock != lastMixLock)
    {
        lastMixLock = curLock;
        mixLockButton.setToggleState(curLock, juce::dontSendNotification);
    }

    if (paramsDirty.exchange(false, std::memory_order_acq_rel))
    {
        updateSidebarReadouts();
        updateVisualizerShape();
    }

    const double curBpm = audioProcessor.getLastKnownBpm();
    if (std::abs(curBpm - lastKnownBpm) >= 0.05)
    {
        lastKnownBpm = curBpm;
        updateVisualizerShape();
    }

    if (audioProcessor.isUserIrMissing() != lastUserIrMissing)
    {
        updateSidebarReadouts();
        updateVisualizerShape();
    }

    const bool silent = audioProcessor.isAudioSilent();
    if (silent && highlightFramesLeft == 0)
    {
        if (!isSilentIdle)
        {
            isSilentIdle = true;
            startTimerHz(2);
        }
        return;
    }

    if (isSilentIdle)
    {
        isSilentIdle = false;
        startTimerHz(60);
    }

    if (!silent)
        visualizer.pushNewAudioData();
}

void SDVerbAudioProcessorEditor::drawFlowStrip(juce::Graphics& g, const juce::Rectangle<float>& area, float sc)
{
    const auto& pal = lookAndFeel.palette();
    auto& apvts = audioProcessor.getAPVTS();

    g.setColour(pal.baseBg);
    g.fillRect(area);
    const float midW = sd::ui::strokeWidth(sd::ui::kLineMid, sc);
    const float botY = sd::ui::snapForWidth(area.getBottom() - midW * 0.5f, midW);
    g.setColour(pal.textMain);
    g.drawLine(area.getX(), botY, area.getRight(), botY, midW);

    const float fontH = juce::jmax(10.5f, 10.5f * sc);
    const auto monoFont = lookAndFeel.monoFont(fontH);
    g.setFont(monoFont);

    // Left "FLOW" label (no hex mark)
    const float labelAreaW = 44.0f * sc;
    g.setColour(pal.textDisabled);
    g.drawText("FLOW", juce::Rectangle<float>(area.getX() + 10.0f * sc, area.getY(), 34.0f * sc, area.getHeight()),
               juce::Justification::centredLeft, false);

    // Signal flow blocks (aligned left->right)
    const int algoIdx = juce::jlimit(0, 8, lastAlgoIdx < 0 ? 0 : lastAlgoIdx);
    static const char* kModeNames[9] = { "DENSE", "METAL", "PLATE", "MOD", "SHIMMER", "SPRING", "CONV", "CHAMBER", "ROOM" };
    const bool inCutOn = (apvts.getRawParameterValue("in_hpf")->load() > 25.0f)
                      || (apvts.getRawParameterValue("in_lpf")->load() < 19000.0f);
    const bool pdlySyncOn = apvts.getRawParameterValue("pdly_sync")->load() >= 0.5f;
    const bool pdlyOn = pdlySyncOn || (apvts.getRawParameterValue("predelay")->load() > 0.5f);
    const bool lofiOn = apvts.getRawParameterValue("lofi_enabled")->load() >= 0.5f;
    const bool wetEqOn = (apvts.getRawParameterValue("wet_hpf")->load() > 25.0f)
                      || (apvts.getRawParameterValue("wet_lpf")->load() < 19500.0f)
                      || (std::abs(apvts.getRawParameterValue("wet_mid")->load()) > 0.1f);
    const bool erOn = apvts.getRawParameterValue("er_amount")->load() > 0.5f;
    const bool duckActive = (apvts.getRawParameterValue("duck_amount")->load() > 0.5f)
                         && (apvts.getRawParameterValue("duck_ratio")->load() > 1.01f);
    const bool gateOrDuckOn = (apvts.getRawParameterValue("gate_enabled")->load() >= 0.5f)
                           || duckActive;
    const bool limOn = apvts.getRawParameterValue("out_limit")->load() >= 0.5f;

    struct NodeSpec { const char* label; bool active; bool accent; int col; float weight; };
    const juce::String algoLabel = juce::String(kModeNames[algoIdx]) + (lofiOn ? "+LF" : "");
    const NodeSpec specs[9] = {
        { "IN",                        true,          false, 2, 0.72f },
        { "IN CUT",                    inCutOn,       false, 2, 1.05f },
        { pdlySyncOn ? "PD:SYNC" : "PRE-DLY", pdlyOn, false, 0, 1.10f },
        { algoLabel.toRawUTF8(),       true,          true,  0, 1.65f },
        { "WET EQ",                    wetEqOn,       false, 3, 1.10f },
        { "ER TAP",                    erOn,          false, 3, 1.00f },
        { "GATE/DUCK",                 gateOrDuckOn,  false, 1, 1.35f },
        { "MIX",                       true,          false, 2, 0.72f },
        { limOn ? "LIM" : "OUT",       limOn,         false, 2, 0.72f },
    };

    const float startX = area.getX() + labelAreaW;
    const float endX   = area.getRight() - 10.0f * sc;
    const float gap = 10.0f * sc;
    float weightSum = 0.0f;
    for (const auto& s : specs) weightSum += s.weight;
    const float availW = juce::jmax(100.0f, (endX - startX) - gap * 8.0f);

    float cx = startX;
    const float cy = area.getCentreY();
    const float nh = juce::jmax(15.0f, area.getHeight() - 7.0f * sc);
    const float ny = cy - nh * 0.5f;
    const float subW = sd::ui::strokeWidth(sd::ui::kLineSub, sc);

    for (int i = 0; i < 9; ++i)
    {
        const float nw = availW * (specs[i].weight / weightSum);
        const juce::Rectangle<float> r(cx, ny, nw, nh);
        flowNodes[static_cast<size_t>(i)] = { r, specs[i].col };

        if (i < 8)
        {
            const float x1 = r.getRight();
            const float x2 = x1 + gap;
            const bool linkOn = specs[i].active && specs[i + 1].active;
            g.setColour(linkOn ? pal.mainAccent : pal.borderLine);
            g.drawLine(x1, cy, x2, cy, midW);
            g.setColour(linkOn ? pal.textMain : pal.borderLine);
            g.fillEllipse((x1 + x2) * 0.5f - 2.0f * sc, cy - 2.0f * sc, 4.0f * sc, 4.0f * sc);
        }

        // Chamfered block
        juce::Path p;
        const float ch = 3.5f * sc;
        p.startNewSubPath(r.getX() + ch, r.getY());
        p.lineTo(r.getRight() - ch, r.getY());
        p.lineTo(r.getRight(), r.getY() + ch);
        p.lineTo(r.getRight(), r.getBottom() - ch);
        p.lineTo(r.getRight() - ch, r.getBottom());
        p.lineTo(r.getX() + ch, r.getBottom());
        p.lineTo(r.getX(), r.getBottom() - ch);
        p.lineTo(r.getX(), r.getY() + ch);
        p.closeSubPath();

        const juce::Colour fill = specs[i].accent ? pal.mainAccent
                                : specs[i].active ? pal.headerBandBg
                                : pal.baseBg;
        const juce::Colour stroke = specs[i].active ? pal.textMain : pal.borderLine;
        const juce::Colour textCol = specs[i].accent ? pal.textMain
                                   : specs[i].active ? pal.textInverted
                                   : pal.textDisabled;
        g.setColour(fill);
        g.fillPath(p);
        g.setColour(stroke);
        g.strokePath(p, sd::ui::strokeType(subW > 1.2f ? 1.2f : subW, 1.0f));
        g.setColour(textCol);
        g.drawFittedText(specs[i].label, r.reduced(2.0f, 0.0f).toNearestInt(),
                         juce::Justification::centred, 1, 0.65f);

        cx += nw + gap;
    }
}

void SDVerbAudioProcessorEditor::paint(juce::Graphics& g)
{
    const auto& pal = lookAndFeel.palette();
    const Layout L = computeLayout(getWidth(), getHeight());
    const float sc = L.sc;
    const float ox = L.ox, oy = L.oy;
    const float subW = sd::ui::strokeWidth(sd::ui::kLineSub, sc);
    const float midW = sd::ui::strokeWidth(sd::ui::kLineMid, sc);

    g.fillAll(pal.baseBg);

    // --- Header (32 px) ---
    {
        const float hy = sd::ui::snapForWidth(oy + L.hdrH - subW * 0.5f, subW);
        g.setColour(pal.textMain);
        g.drawLine(ox, hy, ox + L.W, hy, subW);

        // Title logo (Audiowide, aligned left without honeycomb mark)
        g.setColour(pal.textMain);
        g.setFont(lookAndFeel.displayFont(juce::jmax(13.0f, 18.0f * sc)));
        g.drawFittedText("SD-Verb",
                         juce::Rectangle<float>(ox + 10.0f * sc, oy, 100.0f * sc, L.hdrH).toNearestInt(),
                         juce::Justification::centredLeft, 1, 0.85f);

        // Dark chamfered version badge (white text)
        const juce::Rectangle<float> vRect(ox + 110.0f * sc, oy + (L.hdrH - 16.0f * sc) * 0.5f,
                                           52.0f * sc, juce::jmax(15.0f, 16.0f * sc));
        g.setColour(pal.headerBandBg);
        sd::ui::drawChamferedRect(g, vRect, 4.0f * sc);
        g.setColour(pal.textInverted);
        g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
        g.drawFittedText(versionBadgeText(), vRect.toNearestInt(), juce::Justification::centred, 1, 0.80f);

        // Spec tag + SD-AUDIO mark (hidden if tight width)
        if (L.W >= 740.0f)
        {
            const juce::Rectangle<float> sRect(vRect.getRight() + 6.0f * sc, vRect.getY(),
                                               144.0f * sc, vRect.getHeight());
            g.setColour(pal.headerBandBg);
            g.fillRect(sRect);
            g.setColour(pal.textInverted);
            g.drawFittedText("9 MODES // ZERO LATENCY", sRect.reduced(4.0f, 0.0f).toNearestInt(),
                             juce::Justification::centred, 1, 0.72f);

            g.setColour(pal.textDisabled);
            g.drawText("SD-AUDIO",
                       juce::Rectangle<float>(sRect.getRight() + 6.0f * sc, oy, 64.0f * sc, L.hdrH),
                       juce::Justification::centredLeft, false);
        }
    }

    // --- FLOW Schematic Strip (26 px) ---
    drawFlowStrip(g, { ox, L.flowY, L.W, L.flowH }, sc);

    // --- Main 3-Column Control Deck ---
    {
        const float padX = 6.0f * sc;
        const float bandY = L.mainY + 4.0f * sc;
        const float bandH = L.bandH;
        const char* colTitles[3] = { "1. SPACE CORE", "2. GATE & DUCKING", "3. TONE & MIX" };
        const char* colTags[3]   = { algoTopoTag(lastAlgoIdx < 0 ? 0 : lastAlgoIdx), "SIDECHAIN", "OUTPUT" };

        // Column dividers
        g.setColour(pal.borderLine);
        for (int i = 1; i < 3; ++i)
        {
            const float dx = sd::ui::snapForWidth(ox + padX + L.colW * static_cast<float>(i), midW);
            g.drawLine(dx, bandY, dx, L.stripY - 2.0f * sc, midW);
        }

        // Chamfered column headers
        for (int i = 0; i < 3; ++i)
        {
            const float bx = ox + padX + L.colW * static_cast<float>(i) + 5.0f * sc;
            const float bw = L.colW - 10.0f * sc;
            const juce::Rectangle<float> br(bx, bandY, bw, bandH);
            const bool hi = (highlightColIdx == i);
            g.setColour(hi ? pal.mainAccent : pal.headerBandBg);
            sd::ui::drawChamferedRect(g, br, sd::ui::kChamfer * sc);

            g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
            g.setColour(hi ? pal.textMain : pal.textInverted);
            g.drawFittedText(colTitles[i], br.reduced(7.0f * sc, 0.0f).toNearestInt(),
                             juce::Justification::centredLeft, 1, 0.80f);
            g.setColour(hi ? pal.textMain : pal.subDecor);
            g.drawFittedText(colTags[i], br.reduced(7.0f * sc, 0.0f).toNearestInt(),
                             juce::Justification::centredRight, 1, 0.72f);
        }

        // Horizontal bus line with vertical stubs & vias under column headers (SD-Tune style)
        const float busY = sd::ui::snapForWidth(bandY + bandH + 4.5f * sc, subW);
        g.setColour(pal.borderLine);
        g.drawLine(ox + 12.0f * sc, busY, ox + L.W - 12.0f * sc, busY, subW);
        for (int i = 0; i < 3; ++i)
        {
            const float cx = sd::ui::snapForWidth(ox + padX + L.colW * (static_cast<float>(i) + 0.5f), subW);
            g.setColour(pal.textMain);
            g.drawLine(cx, bandY + bandH, cx, busY, subW);
            g.setColour(pal.mainAccent);
            g.fillEllipse(cx - 2.3f * sc, busY - 2.3f * sc, 4.6f * sc, 4.6f * sc);
        }
    }

    // --- Bottom Strip: 4. WET EQ, EARLY REFLECTIONS & SYNC ---
    {
        const float divY = sd::ui::snapForWidth(L.stripY, midW);
        g.setColour(pal.borderLine);
        g.drawLine(ox, divY, ox + L.W, divY, midW);

        const float padX = 10.0f * sc;
        const juce::Rectangle<float> br(ox + padX, L.stripY + 2.0f * sc,
                                        L.W - padX * 2.0f, L.bandH);
        const bool hi = (highlightColIdx == 3);
        g.setColour(hi ? pal.mainAccent : pal.headerBandBg);
        sd::ui::drawChamferedRect(g, br, sd::ui::kChamfer * sc);
        g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
        g.setColour(hi ? pal.textMain : pal.textInverted);
        g.drawFittedText("4. WET EQ, EARLY REFLECTIONS & SYNC", br.reduced(7.0f * sc, 0.0f).toNearestInt(),
                         juce::Justification::centredLeft, 1, 0.80f);
        g.setColour(hi ? pal.textMain : pal.subDecor);
        g.drawFittedText("8 CONTROLS", br.reduced(7.0f * sc, 0.0f).toNearestInt(),
                         juce::Justification::centredRight, 1, 0.72f);

        // Bordered group boxes around TEMPO / WET EQ / EARLY & STEREO
        const float grpTop = L.stripY + L.bandH + 25.0f * sc;
        const float grpBot = L.oy + L.H - 4.0f * sc;
        const float grpH = juce::jmax(20.0f, grpBot - grpTop);
        const float grpGap = 5.0f * sc;
        const float innerW = L.W - padX * 2.0f - grpGap * 2.0f;
        const float wTempo = innerW * (1.0f / 8.0f);
        const float wWet   = innerW * (4.0f / 8.0f);
        const float wEr    = innerW - wTempo - wWet;
        const juce::Rectangle<float> gRects[3] = {
            { ox + padX, grpTop, wTempo, grpH },
            { ox + padX + wTempo + grpGap, grpTop, wWet, grpH },
            { ox + padX + wTempo + wWet + grpGap * 2.0f, grpTop, wEr, grpH }
        };
        const char* gTitles[3] = { "TEMPO", "WET EQ", "EARLY / STEREO" };
        for (int i = 0; i < 3; ++i)
        {
            g.setColour(pal.borderLine);
            g.drawRect(gRects[i], 1.0f);
            g.setColour(pal.textDisabled);
            g.setFont(lookAndFeel.monoFont(10.5f));
            g.drawFittedText(gTitles[i], gRects[i].withHeight(14.0f).reduced(4.0f, 1.5f).toNearestInt(),
                             juce::Justification::centredLeft, 1, 0.75f);
        }
    }
}

void SDVerbAudioProcessorEditor::resized()
{
    const Layout L = computeLayout(getWidth(), getHeight());
    const float sc = L.sc;
    lookAndFeel.setUiScale(sc);

    // Header right-side controls
    {
        const int h = juce::jmax(18, juce::roundToInt(21.0f * sc));
        const int y = juce::roundToInt(L.oy + (L.hdrH - static_cast<float>(h)) * 0.5f);
        const int gap = juce::roundToInt(4.0f * sc);
        int rx = juce::roundToInt(L.ox + L.W - 10.0f * sc);

        const int presetW = juce::jmax(116, juce::roundToInt(162.0f * sc));
        const int abW     = juce::jmax(22, juce::roundToInt(24.0f * sc));
        const int lockW   = juce::jmax(60, juce::roundToInt(70.0f * sc));

        rx -= presetW; presetBox.setBounds(rx, y, presetW, h); rx -= gap;
        rx -= abW;     abBButton.setBounds(rx, y, abW, h); rx -= gap;
        rx -= abW;     abAButton.setBounds(rx, y, abW, h); rx -= gap;
        rx -= lockW;   mixLockButton.setBounds(rx, y, lockW, h);
    }

    // Monitor Deck (VerbVisualizer)
    visualizer.setBounds(juce::roundToInt(L.ox), juce::roundToInt(L.visY),
                         juce::roundToInt(L.W), juce::roundToInt(L.visH));

    auto placeKnob = [this, sc](LabeledKnob& k, juce::Rectangle<int> cell)
    {
        const int lblH = juce::jmax(11, juce::roundToInt(11.0f * sc));
        const int tbH  = juce::jmax(13, juce::roundToInt(14.0f * sc));
        k.label.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
        k.label.setBounds(cell.removeFromTop(lblH));
        k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false,
                                 juce::jmin(cell.getWidth(), juce::roundToInt(68.0f * sc)), tbH);
        k.slider.setBounds(cell);
    };

    const int algoIdx = static_cast<int>(std::lround(audioProcessor.getAPVTS().getRawParameterValue("algo")->load()));
    const bool isFdn = isFdnAlgo(algoIdx);
    const bool hasModeRow = (algoIdx == 3 || algoIdx == 4 || algoIdx == 6);

    const int padX = juce::roundToInt(6.0f * sc);
    const int ctrlTop = juce::roundToInt(L.mainY + 4.0f * sc + L.bandH + 8.0f * sc);
    const int ctrlBot = juce::roundToInt(L.stripY - 3.0f * sc);
    const int ctrlH   = juce::jmax(80, ctrlBot - ctrlTop);
    const int colW    = juce::roundToInt(L.colW);
    const int topBarH = juce::jmax(19, juce::roundToInt(21.0f * sc));
    const int gapX    = juce::roundToInt(4.0f * sc);

    // --- Column 1: 1. SPACE CORE (mode + PDLY sync moved here) ---
    {
        auto col = juce::Rectangle<int>(juce::roundToInt(L.ox) + padX, ctrlTop, colW, ctrlH)
                       .reduced(juce::roundToInt(5.0f * sc), 0);
        auto topBar = col.removeFromTop(topBarH);
        const int modeW = juce::roundToInt(static_cast<float>(topBar.getWidth() - gapX) * 0.56f);
        modeBox.setBounds(topBar.removeFromLeft(modeW));
        topBar.removeFromLeft(gapX);
        pdlySyncButton.setBounds(topBar);
        col.removeFromTop(juce::roundToInt(3.0f * sc));

        const int numRows = 2 + (hasModeRow ? 1 : 0) + (isFdn ? 1 : 0);
        const int rowH = col.getHeight() / numRows;
        const int halfW = col.getWidth() / 2;

        auto row1 = col.removeFromTop(rowH);
        placeKnob(sizeKnob,  row1.removeFromLeft(halfW));
        placeKnob(decayKnob, row1);

        auto row2 = col.removeFromTop(rowH);
        auto pdlyCell = row2.removeFromLeft(halfW);
        placeKnob(predelayKnob,     pdlyCell);
        placeKnob(predelayRateKnob, pdlyCell);
        placeKnob(dampingKnob,      row2);

        if (hasModeRow)
        {
            auto row3 = isFdn ? col.removeFromTop(rowH) : col;
            auto row3L = row3.removeFromLeft(halfW);
            auto row3R = row3;
            placeKnob(modDepthKnob,     row3L);
            placeKnob(modRateKnob,      row3R);
            placeKnob(shimAmountKnob,   row3L);
            placeKnob(shimIntervalKnob, row3R);

            const int lblH = juce::jmax(12, juce::roundToInt(12.0f * sc));
            const int boxH = juce::jmax(19, juce::roundToInt(21.0f * sc));
            const int bGap = juce::roundToInt(3.0f * sc);
            irSelectLabel.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
            auto irL = row3L;
            irL.removeFromTop(juce::jmax(0, (irL.getHeight() - (lblH + boxH)) / 2));
            irSelectLabel.setBounds(irL.removeFromTop(lblH));
            irSelectBox.setBounds(irL.removeFromTop(boxH).reduced(2, 0));

            auto irR = row3R;
            irR.removeFromTop(juce::jmax(0, (irR.getHeight() - (boxH * 2 + bGap)) / 2));
            irLoadButton.setBounds(irR.removeFromTop(boxH).reduced(2, 0));
            irR.removeFromTop(bGap);
            irReverseButton.setBounds(irR.removeFromTop(boxH).reduced(2, 0));
        }

        if (isFdn)
        {
            auto rowDiff = col;
            placeKnob(diffusionKnob,  rowDiff.removeFromLeft(halfW));
            placeKnob(nonlinHoldKnob, rowDiff);
        }
    }

    // --- Column 2: 2. GATE & DUCKING ---
    {
        auto col = juce::Rectangle<int>(juce::roundToInt(L.ox) + padX + colW, ctrlTop, colW, ctrlH)
                       .reduced(juce::roundToInt(5.0f * sc), 0);
        auto topBar = col.removeFromTop(topBarH);
        const int halfBtnW = (topBar.getWidth() - gapX) / 2;
        gateActiveButton.setBounds(topBar.removeFromLeft(halfBtnW));
        topBar.removeFromLeft(gapX);
        holdSyncButton.setBounds(topBar);
        col.removeFromTop(juce::roundToInt(3.0f * sc));

        auto bottomCombos = col.removeFromBottom(topBarH);
        const int tailW = juce::roundToInt(static_cast<float>(bottomCombos.getWidth() - gapX) * 0.56f);
        tailModeBox.setBounds(bottomCombos.removeFromLeft(tailW));
        bottomCombos.removeFromLeft(gapX);
        trigSourceBox.setBounds(bottomCombos);
        col.removeFromBottom(juce::roundToInt(3.0f * sc));

        const int rowH = col.getHeight() / 3;
        const int halfW = col.getWidth() / 2;
        auto row1 = col.removeFromTop(rowH);
        placeKnob(gateThreshKnob, row1.removeFromLeft(halfW));
        placeKnob(gateHoldKnob,   row1);
        placeKnob(gateRateKnob,   row1);

        auto row2 = col.removeFromTop(rowH);
        placeKnob(gateRelKnob, row2.removeFromLeft(halfW));
        placeKnob(duckingKnob, row2);

        auto row3 = col;
        const int thirdW = row3.getWidth() / 3;
        placeKnob(duckThreshKnob,  row3.removeFromLeft(thirdW));
        placeKnob(duckRatioKnob,   row3.removeFromLeft(thirdW));
        placeKnob(duckReleaseKnob, row3);
    }

    // --- Column 3: 3. TONE & MIX ---
    {
        auto col = juce::Rectangle<int>(juce::roundToInt(L.ox) + padX + colW * 2, ctrlTop, colW, ctrlH)
                       .reduced(juce::roundToInt(5.0f * sc), 0);
        auto topBar = col.removeFromTop(topBarH);
        const int halfBtnW = (topBar.getWidth() - gapX) / 2;
        lofiButton.setBounds(topBar.removeFromLeft(halfBtnW));
        topBar.removeFromLeft(gapX);
        outLimitButton.setBounds(topBar);
        col.removeFromTop(juce::roundToInt(3.0f * sc));

        const int numRows = isFdn ? 4 : 3;
        const int rowH = col.getHeight() / numRows;
        const int halfW = col.getWidth() / 2;

        auto row1 = col.removeFromTop(rowH);
        placeKnob(lowCutKnob,  row1.removeFromLeft(halfW));
        placeKnob(highCutKnob, row1);

        auto row2 = col.removeFromTop(rowH);
        placeKnob(widthKnob, row2.removeFromLeft(halfW));
        placeKnob(mixKnob,   row2);

        auto row3 = isFdn ? col.removeFromTop(rowH) : col;
        placeKnob(outGainKnob,   row3.removeFromLeft(halfW));
        placeKnob(erBalanceKnob, row3);

        if (isFdn)
        {
            auto row4 = col;
            const int thirdW = row4.getWidth() / 3;
            placeKnob(decayLowKnob,  row4.removeFromLeft(thirdW));
            placeKnob(decayMidKnob,  row4.removeFromLeft(thirdW));
            placeKnob(decayHighKnob, row4);
        }
    }

    // --- Bottom Strip: 4. WET EQ, EARLY REFLECTIONS & SYNC ---
    {
        const int sPadX = juce::roundToInt(10.0f * sc);
        const int btnY  = juce::roundToInt(L.stripY + L.bandH + 4.0f * sc);
        const int btnH  = juce::jmax(17, juce::roundToInt(18.0f * sc));
        auto btnRow = juce::Rectangle<int>(juce::roundToInt(L.ox) + sPadX, btnY,
                                           juce::roundToInt(L.W) - sPadX * 2, btnH);
        const int rw = btnRow.getWidth() - gapX * 5;
        freezeButton.setBounds(btnRow.removeFromLeft(juce::roundToInt(rw * 0.15f)));
        btnRow.removeFromLeft(gapX);
        decaySyncButton.setBounds(btnRow.removeFromLeft(juce::roundToInt(rw * 0.15f)));
        btnRow.removeFromLeft(gapX);
        decayRateBox.setBounds(btnRow.removeFromLeft(juce::roundToInt(rw * 0.16f)));
        btnRow.removeFromLeft(gapX);
        bpmHostButton.setBounds(btnRow.removeFromLeft(juce::roundToInt(rw * 0.16f)));
        btnRow.removeFromLeft(gapX);
        duckModeBox.setBounds(btnRow.removeFromLeft(juce::roundToInt(rw * 0.21f)));
        btnRow.removeFromLeft(gapX);
        mixLawButton.setBounds(btnRow);

        const int grpTop = juce::roundToInt(L.stripY + L.bandH + 25.0f * sc) + 10;
        const int grpBot = juce::roundToInt(L.oy + L.H - 5.0f * sc);
        const int grpH = juce::jmax(34, grpBot - grpTop);
        const int grpGap = juce::roundToInt(5.0f * sc);
        const int innerW = juce::roundToInt(L.W) - sPadX * 2 - grpGap * 2;
        const int wTempo = innerW / 8;
        const int wWet   = innerW / 2;
        const int wEr    = innerW - wTempo - wWet;

        auto gTempo = juce::Rectangle<int>(juce::roundToInt(L.ox) + sPadX, grpTop, wTempo, grpH);
        auto gWet   = juce::Rectangle<int>(gTempo.getRight() + grpGap, grpTop, wWet, grpH);
        auto gEr    = juce::Rectangle<int>(gWet.getRight() + grpGap, grpTop, wEr, grpH);

        placeKnob(bpmManualKnob, gTempo);

        const int wetW = gWet.getWidth() / 4;
        placeKnob(wetHpfKnob,     gWet.removeFromLeft(wetW));
        placeKnob(wetLpfKnob,     gWet.removeFromLeft(wetW));
        placeKnob(wetMidKnob,     gWet.removeFromLeft(wetW));
        placeKnob(wetMidFreqKnob, gWet);

        const int erW = gEr.getWidth() / 3;
        placeKnob(erAmountKnob, gEr.removeFromLeft(erW));
        placeKnob(erSizeKnob,   gEr.removeFromLeft(erW));
        placeKnob(lrDelayKnob,  gEr);
    }
}
