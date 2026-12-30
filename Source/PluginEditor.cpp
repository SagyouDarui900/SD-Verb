#include "PluginEditor.h"
#include "StrictParse.h"
#include "dsp/RateTables.h"
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 720;
constexpr int kBaseHeight = 560;

// One layout source for paint() and resized(): all positions are virtual
// coordinates on a 720x560 canvas, scaled by sc and shifted by ox/oy.
// The fixed aspect-ratio constrainer keeps sc uniform, so ox/oy are 0
// at every reachable size; they are kept for correctness.
struct Layout
{
    float sc = 1.0f, ox = 0.0f, oy = 0.0f;
    float sidebarW = sd::ui::kSidebarW, mainX = sd::ui::kSidebarW, mainW = 556.0f;
    float visH = 152.0f, stripH = 94.0f, stripY = 456.0f;
    float ctrlX = sd::ui::kSidebarW, ctrlW = 556.0f, colW = 0.0f;
    float bandY = 0.0f, bandH = sd::ui::kHeaderBandH;
};

inline Layout computeLayout(int width, int height)
{
    Layout l;
    l.sc = std::min(width / 720.0f, height / 560.0f);
    l.ox = (width - 720.0f * l.sc) * 0.5f;
    l.oy = (height - 560.0f * l.sc) * 0.5f;
    l.sidebarW *= l.sc; l.mainX = l.ox + l.sidebarW; l.mainW *= l.sc;
    l.visH *= l.sc; l.stripH *= l.sc;
    l.stripY = l.oy + 560.0f * l.sc - l.stripH - 10.0f * l.sc;
    l.ctrlX = l.mainX; l.ctrlW = l.mainW; l.colW = l.ctrlW / 3.0f;
    l.bandY = l.oy + l.visH + 3.0f * l.sc; l.bandH *= l.sc;
    return l;
}

// dB value text with negative-zero suppression: a small negative value
// (e.g. -0.04 dB) must not render as "-0.0 dB".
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
} // namespace

SDVerbAudioProcessorEditor::SDVerbAudioProcessorEditor(SDVerbAudioProcessor& p)
    : AudioProcessorEditor(&p),
      audioProcessor(p),
      visualizer(p, lookAndFeel)
{
    setLookAndFeel(&lookAndFeel);

    // Aspect-ratio locked resizing (540x420 .. 1440x1120)
    setResizable(true, true);
    if (auto* boundsConstrainer = getConstrainer())
    {
        boundsConstrainer->setFixedAspectRatio(static_cast<double>(kBaseWidth) / static_cast<double>(kBaseHeight));
        boundsConstrainer->setMinimumSize(540, 420);
        boundsConstrainer->setMaximumSize(1440, 1120);
    }
    setSize(kBaseWidth, kBaseHeight);

    addAndMakeVisible(visualizer);

    // Preset selector in top visualizer bar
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
            // v1.4.0: route through the Mix-lock aware path so a locked
            // Mix survives a preset change.
            audioProcessor.applyProgramWithMixLock(idx);
            audioProcessor.updateHostDisplay(juce::AudioProcessor::ChangeDetails().withProgramChanged(true));
        }
    };

    // v1.4.0: A/B slots (SD-Blast pattern: recalling the other slot
    // first saves the current state into the active slot) and Mix lock.
    abAButton.setRadioGroupId(1001, juce::dontSendNotification);
    abAButton.setToggleState(true, juce::dontSendNotification);
    abAButton.setClickingTogglesState(true);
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
    mixLockButton.onClick = [this]
    {
        audioProcessor.setMixLock(mixLockButton.getToggleState());
        lastMixLock = mixLockButton.getToggleState();
    };
    addAndMakeVisible(mixLockButton);

    // Column 1: SPACE CORE (9-mode selector)
    addAndMakeVisible(modeBox);
    for (int i = 0; i < 9; ++i)
    {
        static const char* kModeNames[9] = { "DENSE", "METAL", "PLATE", "MOD", "SHIMMER", "SPRING", "CONV", "CHAMBER", "ROOM" };
        modeBox.addItem(kModeNames[i], i + 1);
    }
    modeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.getAPVTS(), "algo", modeBox);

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
                  {
                      if (trimmed.equalsIgnoreCase(kPdlyRates[i]))
                          return static_cast<double>(i);
                  }
                  if (auto v = sdverb::tryParseDouble(trimmed.toStdString()); v && *v >= 0.0 && *v <= 9.0)
                      return *v;
                  return predelayRateKnob.slider.getValue();
              });
    setupKnob(dampingKnob, "damping", "DAMPING",
              [](double v) { return juce::String(v, 1) + " %"; },
              makeStrictStandardParser(dampingKnob.slider, "%"));

    // Mode-specific row 3 (only one mode's controls are visible at a time)
    setupKnob(modDepthKnob, "mod_depth", "MOD",
              [](double v) { return juce::String(v, 1) + " %"; },
              makeStrictStandardParser(modDepthKnob.slider, "%"));
    // v1.5.0 MOD Rate (MOD row 3, right cell): 0.05-10 Hz, 0.3 Hz is the
    // fixed rate used before v1.5.0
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
                  {
                      if (trimmed.equalsIgnoreCase(kIntervals[i]))
                          return static_cast<double>(i);
                  }
                  if (auto v = sdverb::tryParseDouble(trimmed.toStdString()); v && *v >= 0.0 && *v <= 2.0)
                      return *v;
                  return shimIntervalKnob.slider.getValue();
              });

    // CONV: IR selector + file load + reverse toggle
    irSelectLabel.setText("IR", juce::dontSendNotification);
    irSelectLabel.setJustificationType(juce::Justification::centred);
    irSelectLabel.setFont(lookAndFeel.monoFont(11.5f));
    addAndMakeVisible(irSelectLabel);

    addAndMakeVisible(irSelectBox);
    irSelectBox.addItem("Room", 1);
    irSelectBox.addItem("Plate", 2);
    irSelectBox.addItem("Hall", 3);
    irSelectBox.addItem("User File", 4);
    irSelectAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.getAPVTS(), "ir_select", irSelectBox);

    addAndMakeVisible(irLoadButton);
    // The only single-shot action button: RetroLookAndFeel draws
    // it white + accent outline + corner triangle instead of the
    // toggle ON/OFF fills.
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
                    safeThis->audioProcessor.loadUserIrFile(file);
                    safeThis->updateSidebarReadouts();
                }
            });
    };

    addAndMakeVisible(irReverseButton);
    irReverseButton.setClickingTogglesState(true);
    irReverseAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "ir_reverse", irReverseButton);

    // v1.5.0 Diffusion (column 1, row 4; FDN cores only): 0-100%,
    // 100% is the full Hadamard mixing used before v1.5.0
    setupKnob(diffusionKnob, "diffusion", "DIFFUSE",
              [](double v) { return juce::String(v, 1) + " %"; },
              makeStrictStandardParser(diffusionKnob.slider, "%"));

    // v1.6.2 (S-2): Nonlin Hold (column 1, Diffusion row right
    // half; FDN cores only, shown only when tail mode is NONLIN):
    // 50-2000 ms, 320 ms is 40% of the default Decay (0.8 s)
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
    setupKnob(gateRateKnob, "gate_rate", "HOLD",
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
                  {
                      if (trimmed.equalsIgnoreCase(kRates[i]))
                          return static_cast<double>(i);
                  }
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

    // v1.4.0 ducking parameters (row 3 of GATE & DUCKING, three
    // across; the value text boxes are capped by the cell width in
    // resized())
    setupKnob(duckThreshKnob, "duck_thresh", "D-THRESH",
              formatDbValue,
              makeStrictStandardParser(duckThreshKnob.slider, "dB"));
    setupKnob(duckRatioKnob, "duck_ratio", "D-RATIO",
              [](double v) { return juce::String(v, 1) + " :1"; },
              makeStrictStandardParser(duckRatioKnob.slider, ":1"));
    setupKnob(duckReleaseKnob, "duck_release", "D-REL",
              [](double v) { return juce::String(v, 1) + " ms"; },
              makeStrictStandardParser(duckReleaseKnob.slider, "ms"));

    // v1.5.0 Tail Mode (column 2, row 4, combo: NORMAL / SWELL / NONLIN)
    addAndMakeVisible(tailModeBox);
    tailModeBox.addItem("TAIL: NORMAL", 1);
    tailModeBox.addItem("TAIL: SWELL", 2);
    tailModeBox.addItem("TAIL: NONLIN", 3);
    tailModeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.getAPVTS(), "tail_mode", tailModeBox);

    // Audit fix (P1): gate/ducker trigger source (column 2, row 4,
    // next to Tail Mode). Internal is the dry input, as before;
    // External takes the detection signal from the sidechain bus
    // (channels 3/4). With no sidechain connected, External falls
    // back to the dry input.
    addAndMakeVisible(trigSourceBox);
    trigSourceBox.addItem("TRIG: INT", 1);
    trigSourceBox.addItem("TRIG: EXT", 2);
    trigSourceAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.getAPVTS(), "trig_source", trigSourceBox);

    // Column 3: TONE & MIX
    addAndMakeVisible(pdlySyncButton);
    pdlySyncButton.setClickingTogglesState(true);
    pdlySyncAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "pdly_sync", pdlySyncButton);

    addAndMakeVisible(lofiButton);
    lofiButton.setClickingTogglesState(true);
    lofiAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "lofi_enabled", lofiButton);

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

    // v1.4.0 output / ER parameters (row 3 of TONE & MIX)
    setupKnob(outGainKnob, "out_gain", "OUT GAIN",
              formatDbValue,
              makeStrictStandardParser(outGainKnob.slider, "dB"));
    setupKnob(erBalanceKnob, "er_balance", "ER BAL",
              [](double v) { return juce::String(v, 1) + " %"; },
              makeStrictStandardParser(erBalanceKnob.slider, "%"));

    // v1.5.0 Band Decay (column 3, row 4, three across; FDN cores only).
    // Low doubles as the "low Decay multiplier" of item 2, so no
    // duplicate parameter is created.
    setupKnob(decayLowKnob, "decay_low", "D-LOW",
              [](double v) { return juce::String(v, 2) + " x"; },
              makeStrictStandardParser(decayLowKnob.slider, "x"));
    setupKnob(decayMidKnob, "decay_mid", "D-MID",
              [](double v) { return juce::String(v, 2) + " x"; },
              makeStrictStandardParser(decayMidKnob.slider, "x"));
    setupKnob(decayHighKnob, "decay_high", "D-HIGH",
              [](double v) { return juce::String(v, 2) + " x"; },
              makeStrictStandardParser(decayHighKnob.slider, "x"));

    // v1.3.0 bottom strip: WET & SYNC
    addAndMakeVisible(freezeButton);
    freezeButton.setClickingTogglesState(true);
    freezeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "freeze", freezeButton);

    addAndMakeVisible(decaySyncButton);
    decaySyncButton.setClickingTogglesState(true);
    decaySyncAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "decay_sync", decaySyncButton);

    // v1.6.2 (S-C1): Decay Rate combo in the bottom-strip button
    // row, next to the Decay Sync button. The item texts match the
    // decay_rate parameter choices exactly (ComboBoxAttachment
    // shows the parameter's own choice strings).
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

    setupKnob(bpmManualKnob, "bpm_manual", "BPM",
              [](double v) { return juce::String(v, 1) + " BPM"; },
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
    // Audit fix (P1): Wet Mid frequency (was a fixed 500 Hz).
    // Default 500 Hz = the old fixed value.
    setupKnob(wetMidFreqKnob, "wet_mid_freq", "WET FREQ",
              [](double v)
              {
                  if (v >= 1000.0)
                      return juce::String(v / 1000.0, 1) + " kHz";
                  return juce::String(static_cast<int>(std::round(v))) + " Hz";
              },
              makeStrictFreqParser(wetMidFreqKnob.slider));
    setupKnob(erAmountKnob, "er_amount", "EARLY",
              [](double v) { return juce::String(v, 1) + " %"; },
              makeStrictStandardParser(erAmountKnob.slider, "%"));
    setupKnob(lrDelayKnob, "lr_delay", "L/R DLY",
              [](double v) { return juce::String(v, 1) + " ms"; },
              makeStrictStandardParser(lrDelayKnob.slider, "ms"));
    setupKnob(erSizeKnob, "er_size", "ER SIZE",
              [](double v) { return juce::String(v, 2) + " x"; },
              makeStrictStandardParser(erSizeKnob.slider, "x"));

    // v1.4.0 output limiter toggle (bottom strip button row)
    addAndMakeVisible(outLimitButton);
    outLimitButton.setClickingTogglesState(true);
    outLimitAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "out_limit", outLimitButton);

    // Listen to parameter changes for Shape Guide & Toggle labels
    // ("tail_mode" is here so the Nonlin Hold knob visibility in
    // updateSidebarReadouts follows the Tail Mode combo)
    for (const auto* id : { "algo", "tail_mode", "pdly_sync", "predelay", "pdly_rate", "decay",
                            "gate_enabled", "gate_thresh", "gate_sync", "gate_hold", "gate_rate", "gate_rel",
                            "lofi_enabled", "width", "mod_depth", "shim_amount", "shim_interval",
                            "ir_select", "ir_reverse",
                            "bpm_manual", "bpm_host", "decay_sync", "decay_rate", "wet_hpf", "wet_lpf", "wet_mid",
                            "er_amount", "freeze", "duck_mode", "lr_delay", "out_limit" })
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

    // Close any open popup menu (host parameter context menu shown
    // via showMenuAsync in mouseUp, combo box popups) before the
    // LookAndFeel member is destroyed, so no menu window can
    // outlive the lookAndFeel it references.
    juce::PopupMenu::dismissAllActiveMenus();

    for (auto* sl : { &sizeKnob.slider, &decayKnob.slider, &predelayKnob.slider, &predelayRateKnob.slider, &dampingKnob.slider,
                      &modDepthKnob.slider, &modRateKnob.slider, &shimAmountKnob.slider, &shimIntervalKnob.slider, &diffusionKnob.slider, &nonlinHoldKnob.slider,
                      &gateThreshKnob.slider, &gateHoldKnob.slider, &gateRateKnob.slider, &gateRelKnob.slider, &duckingKnob.slider,
                      &duckThreshKnob.slider, &duckRatioKnob.slider, &duckReleaseKnob.slider,
                      &lowCutKnob.slider, &highCutKnob.slider, &widthKnob.slider, &mixKnob.slider,
                      &outGainKnob.slider, &erBalanceKnob.slider,
                      &decayLowKnob.slider, &decayMidKnob.slider, &decayHighKnob.slider,
                      &bpmManualKnob.slider, &wetHpfKnob.slider, &wetLpfKnob.slider, &wetMidKnob.slider,
                      &wetMidFreqKnob.slider,
                      &erAmountKnob.slider, &lrDelayKnob.slider, &erSizeKnob.slider })
    {
        sl->removeMouseListener(this);
    }

    for (const auto* id : { "algo", "tail_mode", "pdly_sync", "predelay", "pdly_rate", "decay",
                            "gate_enabled", "gate_thresh", "gate_sync", "gate_hold", "gate_rate", "gate_rel",
                            "lofi_enabled", "width", "mod_depth", "shim_amount", "shim_interval",
                            "ir_select", "ir_reverse",
                            "bpm_manual", "bpm_host", "decay_sync", "decay_rate", "wet_hpf", "wet_lpf", "wet_mid",
                            "er_amount", "freeze", "duck_mode", "lr_delay", "out_limit" })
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
    // 270-degree sweep, matching sd::ui::drawKnob (the JUCE default
    // is 288 degrees). RetroSlider maps drag pixels to value
    // directly (250 px per full range), so the value sensitivity
    // is unchanged; the pointer simply sweeps 270 degrees instead
    // of 288.
    knob.slider.setRotaryParameters(sd::ui::kKnobStartAngle, sd::ui::kKnobEndAngle, true);
    // Value text box 74x16 at scale 1 (SD-Series common size); the
    // size is rescaled in resized(). The rotary area is the slider
    // height minus the text box.
    knob.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 74, 16);
    knob.slider.setComponentID(paramId);
    knob.slider.addMouseListener(this, true);

    addAndMakeVisible(knob.slider);

    if (auto* param = audioProcessor.getAPVTS().getParameter(paramId))
    {
        const float defNorm = param->getDefaultValue();
        knob.slider.setDoubleClickReturnValue(true, param->convertFrom0to1(defNorm));
    }

    // Create SliderAttachment first, then apply custom text formatters so attachment doesn't overwrite them
    knob.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        audioProcessor.getAPVTS(), paramId, knob.slider);

    if (textFormatter)
        knob.slider.textFromValueFunction = std::move(textFormatter);
    if (textParser)
        knob.slider.valueFromTextFunction = std::move(textParser);

    knob.slider.updateText();

    knob.label.setText(name, juce::dontSendNotification);
    knob.label.setJustificationType(juce::Justification::centred);
    // Narrow cells (three-across rows, bottom strip) shrink the
    // label horizontally instead of ellipsizing it; the font
    // height itself keeps the 10.5 pt floor set in resized().
    knob.label.setMinimumHorizontalScale(0.55f);
    knob.label.setFont(lookAndFeel.monoFont(11.5f));
    addAndMakeVisible(knob.label);
}

void SDVerbAudioProcessorEditor::mouseUp(const juce::MouseEvent& event)
{
    // The mouse listener is registered with child components included
    // (setupKnob), so right-clicks on a slider's value text box (a
    // juce::Label child) also arrive here. Those belong to text
    // editing, not to the host parameter menu: skip them. Right-click
    // on the knob itself still opens the menu.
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
    // APVTS listeners are notified synchronously on the thread that
    // changed the parameter, which during host automation playback
    // is the audio thread. This callback must therefore do nothing
    // but set an atomic flag: the previous implementation posted a
    // MessageManager::callAsync from here while silent-idle, which
    // allocates and locks the message queue on the audio thread
    // (and queued duplicates until the callback ran).
    //
    // Polling only: timerCallback() checks paramsDirty before the
    // silence check, and the timer never fully stops (2 Hz while
    // silent-idle), so readouts still refresh during silence. The
    // trade-off is latency: a parameter change made while
    // silent-idle reaches the sidebar up to 0.5 s later instead of
    // immediately. The knob positions themselves are unaffected
    // (SliderAttachment has its own message-thread delivery), and
    // the timer returns to 60 Hz as soon as audio is non-silent.
    paramsDirty.store(true, std::memory_order_release);
}

void SDVerbAudioProcessorEditor::updateSidebarReadouts()
{
    auto& apvts = audioProcessor.getAPVTS();

    const int algoIdx = static_cast<int>(apvts.getRawParameterValue("algo")->load());
    const bool algoChanged = (algoIdx != lastAlgoIdx);
    lastAlgoIdx = algoIdx;

    // Mode-specific row 3: only the active mode's controls are shown
    const bool isMod = (algoIdx == 3);
    const bool isShimmer = (algoIdx == 4);
    const bool isConv = (algoIdx == 6);
    modDepthKnob.slider.setVisible(isMod);
    modDepthKnob.label.setVisible(isMod);
    modRateKnob.slider.setVisible(isMod);
    modRateKnob.label.setVisible(isMod);
    shimAmountKnob.slider.setVisible(isShimmer);
    shimAmountKnob.label.setVisible(isShimmer);
    shimIntervalKnob.slider.setVisible(isShimmer);
    shimIntervalKnob.label.setVisible(isShimmer);

    // v1.6.2 (F2): while the stability cap has squeezed the
    // effective shimmer gain below audibility, the knob reads
    // "SHIMMER OFF" so the silence has a visible reason.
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

    // v1.5.0: Diffusion and Band Decay only affect the FDN cores
    // (DENSE / PLATE / MOD / SHIMMER / CHAMBER / ROOM); METAL / SPRING
    // / CONV hide them instead of showing a dead control
    const bool isFdn = (algoIdx == 0 || algoIdx == 2 || algoIdx == 3 ||
                        algoIdx == 4 || algoIdx == 7 || algoIdx == 8);
    diffusionKnob.slider.setVisible(isFdn);
    diffusionKnob.label.setVisible(isFdn);
    // v1.6.2 (S-2): the Nonlin Hold knob lives in the Diffusion
    // row's right half, so it only exists in FDN cores; in CONV
    // the hold time stays host / automation only (see README).
    // The row layout itself does not change with the tail mode,
    // so no resized() re-run is needed here.
    const bool isNonlin = (static_cast<int>(apvts.getRawParameterValue("tail_mode")->load()) == 2);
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

    if (isConv)
        lastIrName = audioProcessor.getCurrentIrDisplayName();
    else
        lastIrName.clear();

    // Audit fix (P0): the saved user IR file is missing. The paint()
    // IR line shows the warning instead of the fallback name.
    lastUserIrMissing = audioProcessor.isUserIrMissing();
    lastMissingIrPath = audioProcessor.getMissingUserIrPath();

    const bool gateOn = apvts.getRawParameterValue("gate_enabled")->load() >= 0.5f;
    gateActiveButton.setButtonText(gateOn ? "GATE ON" : "GATE OFF");

    // v1.6.2 (F5): External with no sidechain connected falls back
    // to the dry input; say so on the trigger combo instead of
    // leaving the fallback silent (same idea as the SHIMMER OFF
    // label above). changeItemText only relabels the item, so the
    // attachment and the selection are untouched.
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

    const bool lofiOn = apvts.getRawParameterValue("lofi_enabled")->load() >= 0.5f;
    lofiButton.setButtonText(lofiOn ? "LO-FI: ON" : "LO-FI: OFF");

    const bool freezeOn = apvts.getRawParameterValue("freeze")->load() >= 0.5f;
    freezeButton.setButtonText(freezeOn ? "FREEZE: ON" : "FREEZE: OFF");

    const bool decaySyncOn = apvts.getRawParameterValue("decay_sync")->load() >= 0.5f;
    decaySyncButton.setButtonText(decaySyncOn ? "D-SYNC: ON" : "D-SYNC: OFF");

    const bool bpmHostOn = apvts.getRawParameterValue("bpm_host")->load() >= 0.5f;
    bpmHostButton.setButtonText(bpmHostOn ? "BPM: HOST" : "BPM: MANUAL");

    const bool outLimitOn = apvts.getRawParameterValue("out_limit")->load() >= 0.5f;
    outLimitButton.setButtonText(outLimitOn ? "LIMIT: ON" : "LIMIT: OFF");

    lastDecayVal    = decaySyncOn
        ? sdverb::decaySyncSeconds(audioProcessor.getLastKnownBpm(),
                                   static_cast<int>(apvts.getRawParameterValue("decay_rate")->load()))
        : apvts.getRawParameterValue("decay")->load();
    lastHoldVal     = apvts.getRawParameterValue("gate_hold")->load();
    lastHoldRateIdx = static_cast<int>(apvts.getRawParameterValue("gate_rate")->load());
    lastHoldSync    = syncOn;

    // Column 1 / 3 row counts depend on the mode (see resized()):
    // re-run the layout so blank rows are packed away instead of
    // only hiding their controls.
    if (algoChanged)
        resized();

    repaint();
}

void SDVerbAudioProcessorEditor::updateVisualizerShape()
{
    auto& apvts = audioProcessor.getAPVTS();
    const bool  pdlySyncOn  = apvts.getRawParameterValue("pdly_sync")->load() >= 0.5f;
    float predelay          = apvts.getRawParameterValue("predelay")->load();
    const bool  decaySyncOn = apvts.getRawParameterValue("decay_sync")->load() >= 0.5f;
    const double bpm        = audioProcessor.getLastKnownBpm();
    const float decay       = decaySyncOn
        ? sdverb::decaySyncSeconds(bpm,
                                   static_cast<int>(apvts.getRawParameterValue("decay_rate")->load()))
        : apvts.getRawParameterValue("decay")->load();
    const bool  gateOn      = apvts.getRawParameterValue("gate_enabled")->load() >= 0.5f;
    const float gateThresh  = apvts.getRawParameterValue("gate_thresh")->load();
    const bool  syncOn      = apvts.getRawParameterValue("gate_sync")->load() >= 0.5f;
    float holdMs            = apvts.getRawParameterValue("gate_hold")->load();
    const float gateRel     = apvts.getRawParameterValue("gate_rel")->load();
    const float width       = apvts.getRawParameterValue("width")->load();
    if (pdlySyncOn)
    {
        const int rateIdx = static_cast<int>(apvts.getRawParameterValue("pdly_rate")->load());
        // v1.3.2 (L1 fix): same cap as the DSP (FdnReverb::kMaxPreDelayMs)
        predelay = juce::jlimit(0.0f, 2000.0f, static_cast<float>((60.0 / bpm) * sdverb::getPreDelayRateBeats(rateIdx) * 1000.0));
    }

    if (syncOn)
    {
        const int rateIdx = static_cast<int>(apvts.getRawParameterValue("gate_rate")->load());
        holdMs = static_cast<float>((60.0 / bpm) * sdverb::getRateBeats(rateIdx) * 1000.0);
    }

    visualizer.updateShapeParameters(predelay, decay, gateOn, gateThresh, holdMs, gateRel, width);
}

void SDVerbAudioProcessorEditor::applyTheme()
{
    // Fixed Light / Orange palette (same values as SD-EQ v1.1.3): this
    // only applies the palette colours to the labels, sliders and
    // combos. There is no theme switching any more.
    const auto& pal = lookAndFeel.palette();

    for (auto* lbl : { &sizeKnob.label, &decayKnob.label, &predelayKnob.label, &predelayRateKnob.label, &dampingKnob.label,
                       &modDepthKnob.label, &modRateKnob.label, &shimAmountKnob.label, &shimIntervalKnob.label, &diffusionKnob.label, &nonlinHoldKnob.label, &irSelectLabel,
                       &gateThreshKnob.label, &gateHoldKnob.label, &gateRateKnob.label, &gateRelKnob.label, &duckingKnob.label,
                       &duckThreshKnob.label, &duckRatioKnob.label, &duckReleaseKnob.label,
                       &lowCutKnob.label, &highCutKnob.label, &widthKnob.label, &mixKnob.label,
                       &outGainKnob.label, &erBalanceKnob.label,
                       &decayLowKnob.label, &decayMidKnob.label, &decayHighKnob.label,
                       &bpmManualKnob.label, &wetHpfKnob.label, &wetLpfKnob.label, &wetMidKnob.label,
                       &wetMidFreqKnob.label,
                       &erAmountKnob.label, &lrDelayKnob.label, &erSizeKnob.label })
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
                      &wetMidFreqKnob.slider,
                      &erAmountKnob.slider, &lrDelayKnob.slider, &erSizeKnob.slider })
    {
        sl->setColour(juce::Slider::textBoxTextColourId, pal.textMain);
        sl->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }

    sendLookAndFeelChange();
    presetBox.setColour(juce::ComboBox::textColourId, pal.textMain);
    presetBox.setColour(juce::ComboBox::backgroundColourId, pal.baseBg);
    presetBox.setColour(juce::ComboBox::outlineColourId, pal.borderLine);
    modeBox.setColour(juce::ComboBox::textColourId, pal.textMain);
    modeBox.setColour(juce::ComboBox::backgroundColourId, pal.baseBg);
    modeBox.setColour(juce::ComboBox::outlineColourId, pal.borderLine);
    irSelectBox.setColour(juce::ComboBox::textColourId, pal.textMain);
    irSelectBox.setColour(juce::ComboBox::backgroundColourId, pal.baseBg);
    irSelectBox.setColour(juce::ComboBox::outlineColourId, pal.borderLine);
    duckModeBox.setColour(juce::ComboBox::textColourId, pal.textMain);
    duckModeBox.setColour(juce::ComboBox::backgroundColourId, pal.baseBg);
    duckModeBox.setColour(juce::ComboBox::outlineColourId, pal.borderLine);
    decayRateBox.setColour(juce::ComboBox::textColourId, pal.textMain);
    decayRateBox.setColour(juce::ComboBox::backgroundColourId, pal.baseBg);
    decayRateBox.setColour(juce::ComboBox::outlineColourId, pal.borderLine);
    // v1.5.0: Tail Mode combo, same colours as the other combos
    tailModeBox.setColour(juce::ComboBox::textColourId, pal.textMain);
    tailModeBox.setColour(juce::ComboBox::backgroundColourId, pal.baseBg);
    tailModeBox.setColour(juce::ComboBox::outlineColourId, pal.borderLine);
    // Audit fix (P1): trigger source combo, same colours
    trigSourceBox.setColour(juce::ComboBox::textColourId, pal.textMain);
    trigSourceBox.setColour(juce::ComboBox::backgroundColourId, pal.baseBg);
    trigSourceBox.setColour(juce::ComboBox::outlineColourId, pal.borderLine);
    repaint();
}

void SDVerbAudioProcessorEditor::timerCallback()
{
    // Sync preset selector if host changed current program externally
    const int curProg = audioProcessor.getCurrentProgram();
    if (curProg != lastPresetIdx)
    {
        lastPresetIdx = curProg;
        presetBox.setSelectedItemIndex(curProg, juce::dontSendNotification);
    }

    // v1.4.0: keep the A/B and Mix-lock buttons in sync with the processor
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

    // Audit fix (P0): a project can load while the editor is open
    // (setStateInformation does not set paramsDirty), so the missing
    // IR flag is polled here and the sidebar refreshes when it flips.
    if (audioProcessor.isUserIrMissing() != lastUserIrMissing)
        updateSidebarReadouts();

    const bool silent = audioProcessor.isAudioSilent();
    if (silent)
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

    visualizer.pushNewAudioData();

    const int gateState = audioProcessor.getGateStateAtomic();
    if (gateState != lastGateState)
    {
        lastGateState = gateState;
        const Layout L = computeLayout(getWidth(), getHeight());
        const auto badgeRect = juce::Rectangle<float>(L.ox + 10.0f * L.sc, L.oy + 196.0f * L.sc,
                                                      L.sidebarW - 22.0f * L.sc, 30.0f * L.sc);
        repaint(badgeRect.getSmallestIntegerContainer().expanded(2));
    }
}

void SDVerbAudioProcessorEditor::rebuildSidebarDecorPath()
{
    decorMainFramePath.clear();
    decorAuxFramePath.clear();
    decorTapPath.clear();
    decorViaFillPath.clear();
    decorGussetPath.clear();
    decorAccentCellFillPath.clear();
    decorLightCellFillPath.clear();
    decorAccentCellOutlinePath.clear();
    decorLightCellOutlinePath.clear();
    decorCellInnerPath.clear();

    const Layout L = computeLayout(getWidth(), getHeight());
    const float sc = L.sc;
    const float ox = L.ox, oy = L.oy;

    auto vx = [&](float x) { return ox + x * sc; };
    auto vy = [&](float y) { return oy + y * sc; };
    // Via at an already-computed device position (snapped line ends).
    auto addViaPx = [&](float px, float py, float r)
    {
        decorViaFillPath.addEllipse(px - r * sc, py - r * sc, r * 2.0f * sc, r * 2.0f * sc);
    };

    const float mainW = sd::ui::strokeWidth(sd::ui::kLineMain, sc);
    const float auxW  = sd::ui::strokeWidth(sd::ui::kLineSub, sc);
    const float tapW  = sd::ui::strokeWidth(sd::ui::kLineMid, sc);

    // Double parallel chamfered frame: main line with an auxiliary
    // line 3.5 px inside it. Frame edges are pixel-snapped with the
    // parity chosen from each line's scaled width (snapForWidth);
    // at scale 1 the 3.5 px offset makes both snaps land exactly.
    auto addFramePair = [&](juce::Rectangle<float> virt, float chamfer)
    {
        const float off = sd::ui::kFrameGap * sc;
        const float ox0 = sd::ui::snapForWidth(vx(virt.getX()), mainW);
        const float oy0 = sd::ui::snapForWidth(vy(virt.getY()), mainW);
        const float ox1 = sd::ui::snapForWidth(vx(virt.getRight()), mainW);
        const float oy1 = sd::ui::snapForWidth(vy(virt.getBottom()), mainW);
        const juce::Rectangle<float> outer(ox0, oy0, ox1 - ox0, oy1 - oy0);
        const float ix0 = sd::ui::snapForWidth(outer.getX() + off, auxW);
        const float iy0 = sd::ui::snapForWidth(outer.getY() + off, auxW);
        const float ix1 = sd::ui::snapForWidth(outer.getRight() - off, auxW);
        const float iy1 = sd::ui::snapForWidth(outer.getBottom() - off, auxW);
        const juce::Rectangle<float> inner(ix0, iy0, ix1 - ix0, iy1 - iy0);
        sd::ui::addChamferedFrame(decorMainFramePath, outer, chamfer * sc);
        sd::ui::addChamferedFrame(decorAuxFramePath, inner, sd::ui::offsetChamfer(chamfer * sc, off));
    };

    // --- Zone A: small double-frame feedback loop, top-right of the
    // sidebar. The title ("SD-Verb", ~112 px wide from x12 at 20 pt)
    // and the subtitle end well left of x134, so the loop stays clear
    // of the text.
    {
        addFramePair({ 134.0f, 10.0f, 26.0f, 26.0f }, 6.0f);
        // Tap: short vertical drop from the loop with a terminal via.
        // The drop starts on the frame's snapped bottom edge; its x
        // is snapped for the tap width.
        const float tx = sd::ui::snapForWidth(vx(147.0f), tapW);
        const float ty0 = sd::ui::snapForWidth(vy(36.0f), mainW);
        decorTapPath.startNewSubPath(tx, ty0);
        decorTapPath.lineTo(tx, vy(44.0f));
        addViaPx(tx, vy(44.0f), 1.8f);
    }

    // --- Zone B: double parallel FDN feedback loop enclosing the
    // rosette. The top edge sits at y250 (lowered 10 px from the
    // previous y240) so the top tap via clears the GATE badge
    // (badge bottom y224, via top y240).
    addFramePair({ 10.0f, 250.0f, 144.0f, 294.0f }, 12.0f);

    // Snapped Zone B frame edges, for the taps below.
    const float frameTopY   = sd::ui::snapForWidth(vy(250.0f), mainW);
    const float frameBotY   = sd::ui::snapForWidth(vy(544.0f), mainW);
    const float frameRightX = sd::ui::snapForWidth(vx(154.0f), mainW);

    // Partial inner frame (auxiliary line): left / top / right sides
    // inset 14 px from the loop, ending in vias at y505, level
    // with the lowest honeycomb cell centre. The verticals run
    // the full height of the cell column (the former y430 ends
    // left the frame interior empty and a 10 px gap above the
    // cells); at x24 the bottom-left gusset hypotenuse is at
    // y520 and at x140 the bottom-right one is at y514, so the
    // y505 ends stay clear of both gussets. The axis-aligned
    // runs are snapped for the auxiliary width and the 45-degree
    // corners are derived from the snapped runs, so dx == dy
    // holds exactly.
    {
        const float xL = sd::ui::snapForWidth(vx(24.0f), auxW);
        const float xR = sd::ui::snapForWidth(vx(140.0f), auxW);
        const float yT = sd::ui::snapForWidth(vy(264.0f), auxW);
        const float diag = 10.0f * sc;
        decorAuxFramePath.startNewSubPath(xL, vy(505.0f));
        decorAuxFramePath.lineTo(xL, yT + diag);
        decorAuxFramePath.lineTo(xL + diag, yT);
        decorAuxFramePath.lineTo(xR - diag, yT);
        decorAuxFramePath.lineTo(xR, yT + diag);
        decorAuxFramePath.lineTo(xR, vy(505.0f));
        addViaPx(xL, vy(505.0f), 1.8f);
        addViaPx(xR, vy(505.0f), 1.8f);
    }

    // Corner gussets (double triangles, inner triangle inset 3.0 px
    // from every edge) in the bottom-left and bottom-right pockets
    // of the loop. The outer triangle goes to the textInverted
    // gusset path and the inner one to the subDecor auxiliary path,
    // so they are added as two single triangles; the inner leg
    // keeps the perpendicular distance to the outer hypotenuse at
    // 3*sc (leg - 3*sc*(2 + sqrt(2))).
    {
        const float leg = 20.0f * sc;
        const float innerLeg = leg - 3.0f * sc * (2.0f + std::sqrt(2.0f));
        // Bottom-left: right angle at (17, 527), legs right and up.
        sd::ui::addCornerGusset(decorGussetPath, sd::ui::snapForWidth(vx(17.0f), auxW), sd::ui::snapForWidth(vy(527.0f), auxW), 1.0f, -1.0f, leg);
        sd::ui::addCornerGusset(decorAuxFramePath, sd::ui::snapForWidth(vx(20.0f), auxW), sd::ui::snapForWidth(vy(524.0f), auxW), 1.0f, -1.0f, innerLeg);
        // Bottom-right: right angle at (147, 527), legs left and up.
        sd::ui::addCornerGusset(decorGussetPath, sd::ui::snapForWidth(vx(147.0f), auxW), sd::ui::snapForWidth(vy(527.0f), auxW), -1.0f, -1.0f, leg);
        sd::ui::addCornerGusset(decorAuxFramePath, sd::ui::snapForWidth(vx(144.0f), auxW), sd::ui::snapForWidth(vy(524.0f), auxW), -1.0f, -1.0f, innerLeg);
    }

    // Three 45-degree taps branching off the loop, each ending in a
    // via. Each tap starts on the frame's snapped edge and runs
    // exactly 8*sc on both axes.
    {
        const float run = 8.0f * sc;
        auto addTap = [&](float x1, float y1, float dx, float dy)
        {
            decorTapPath.startNewSubPath(x1, y1);
            decorTapPath.lineTo(x1 + dx, y1 + dy);
            addViaPx(x1 + dx, y1 + dy, 1.8f);
        };
        addTap(vx(56.0f), frameTopY, -run, -run);    // top edge, up-left
        addTap(frameRightX, vy(400.0f), -run, -run); // right edge, inward
        addTap(vx(108.0f), frameBotY, run, -run);    // bottom edge, inward
    }

    // --- Zone B honeycomb: 5 cells of one radius (R = 12 px)
    // spread vertically in a zigzag column inside the partial
    // inner frame, instead of the former lower-left staircase
    // that left the frame interior (y264..430) empty. Centres
    // (virtual px): (60,289), (104,343), (60,397), (104,451),
    // (60,505) -- 54 px vertical pitch, symmetric about the
    // Zone B centre y397. The top cell's top edge (y278.6) is
    // 14.6 px below the inner frame top, the bottom cell's
    // bottom edge (y515.4) is 28.6 px above the loop bottom,
    // and successive cell bounding boxes are 33.2 px apart, so
    // no empty band remains. Neighbour centres are 69.6 px
    // apart (edge-to-edge groove about 45.9 px), and the side
    // grooves to the frame verticals are 24 px. The two lower
    // cells are the accent cells (subDecor fill, as the former
    // dark cells); the other three are textInverted-filled.
    // Every cell gets a textInverted outline and a mainAccent
    // inner frame. Cell outlines are centred kLineMid/2 inside
    // R (fill radius 11.1*sc) so the stroke's outer edge is
    // exactly R, as before.
    {
        const float radius = 12.0f;
        const float fillR = (radius - sd::ui::kLineMid * 0.5f) * sc;
        const float innerR = (radius - 4.25f) * sc;
        const float centres[5][2] = {
            { 60.0f, 289.0f }, { 104.0f, 343.0f }, { 60.0f, 397.0f },
            { 104.0f, 451.0f }, { 60.0f, 505.0f }
        };

        for (int i = 0; i < 5; ++i)
        {
            const float cx = vx(centres[i][0]);
            const float cy = vy(centres[i][1]);
            if (i >= 3)
            {
                sd::ui::addHexagon(decorAccentCellFillPath, cx, cy, fillR);
                sd::ui::addHexagon(decorAccentCellOutlinePath, cx, cy, fillR);
            }
            else
            {
                sd::ui::addHexagon(decorLightCellFillPath, cx, cy, fillR);
                sd::ui::addHexagon(decorLightCellOutlinePath, cx, cy, fillR);
            }
            sd::ui::addHexagon(decorCellInnerPath, cx, cy, innerR);
        }
    }

    // Stepped fade vias inside the loop's right side, clear of the
    // honeycomb cells (right edge x116) and the bottom-right
    // gusset (y508+).
    // Spacing is in base pixels; sd::ui::drawFadeVias scales it.
    decorFadeViaFirst = { vx(146.0f), vy(452.0f) };
    decorFadeViaSpacing = 11.0f;
}

void SDVerbAudioProcessorEditor::rebuildMainDecorPath()
{
    mainDecorStrokePath.clear();

    const Layout L = computeLayout(getWidth(), getHeight());
    const float sc = L.sc;
    const float yTop = L.bandY + L.bandH + 4.0f * sc;
    const float yBot = L.stripY - 4.0f * sc;

    // Zone C: loop-like auxiliary wiring in the left/right gutters of
    // the main area, from below the column headers down to the "4. WET &
    // SYNC" strip boundary. 45-degree jogs at both ends (dx == dy),
    // auxiliary-width stroke. Each gutter is 6 px wide, so the wires
    // stay clear of every control and label. The long vertical run
    // is snapped for the auxiliary width; the jog endpoint x is
    // derived from it so the jogs keep dx == dy.
    const float auxW = sd::ui::strokeWidth(sd::ui::kLineSub, sc);
    const float jog = 3.0f * sc;
    {
        const float x2 = sd::ui::snapForWidth(L.mainX + 4.5f * sc, auxW);
        const float x1 = x2 - jog;
        mainDecorStrokePath.startNewSubPath(x1, yTop);
        mainDecorStrokePath.lineTo(x2, yTop + jog);
        mainDecorStrokePath.lineTo(x2, yBot - jog);
        mainDecorStrokePath.lineTo(x1, yBot);
    }
    {
        const float right = L.ox + 720.0f * sc;
        const float x1 = sd::ui::snapForWidth(right - 4.5f * sc, auxW);
        const float x2 = x1 + jog;
        mainDecorStrokePath.startNewSubPath(x2, yTop);
        mainDecorStrokePath.lineTo(x1, yTop + jog);
        mainDecorStrokePath.lineTo(x1, yBot - jog);
        mainDecorStrokePath.lineTo(x2, yBot);
    }
}

void SDVerbAudioProcessorEditor::paint(juce::Graphics& g)
{
    const auto& pal = lookAndFeel.palette();
    const Layout L = computeLayout(getWidth(), getHeight());
    const float sc = L.sc;
    const float ox = L.ox, oy = L.oy;
    const float sbW = L.sidebarW, mainX = L.mainX;
    const float visH = L.visH;

    // 1. Main background (solid opaque baseBg)
    g.fillAll(pal.baseBg);

    // 2. Left Sidebar (solid opaque sidebarBg)
    const juce::Rectangle<float> sidebarRect(ox, oy, sbW, 560.0f * sc);
    g.setColour(pal.sidebarBg);
    g.fillRect(sidebarRect);

    // Cached sidebar decor, drawn right after the background fill and
    // before any text: double parallel FDN loop (main / auxiliary
    // widths), partial inner frame, corner gussets, taps, the 5-cell
    // honeycomb column and the stepped fade vias.
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(sidebarRect.toNearestInt());

        g.setColour(pal.subDecor);
        g.strokePath(decorAuxFramePath, sd::ui::strokeType(sd::ui::kLineSub, sc));
        g.setColour(pal.textInverted);
        g.strokePath(decorMainFramePath, sd::ui::strokeType(sd::ui::kLineMain, sc));
        g.strokePath(decorGussetPath, sd::ui::strokeType(sd::ui::kLineSub, sc));
        g.strokePath(decorTapPath, sd::ui::strokeType(sd::ui::kLineMid, sc));
        g.fillPath(decorViaFillPath);

        // Honeycomb: subDecor accent cells and white cells, all
        // with white outlines and mainAccent inner frames (no
        // dark fills).
        g.setColour(pal.subDecor);
        g.fillPath(decorAccentCellFillPath);
        g.setColour(pal.textInverted);
        g.fillPath(decorLightCellFillPath);
        g.strokePath(decorAccentCellOutlinePath, sd::ui::strokeType(sd::ui::kLineMid, sc));
        g.strokePath(decorLightCellOutlinePath, sd::ui::strokeType(sd::ui::kLineMid, sc));
        g.setColour(pal.mainAccent);
        g.strokePath(decorCellInnerPath, sd::ui::strokeType(sd::ui::kLineSub, sc));

        sd::ui::drawFadeVias(g, decorFadeViaFirst.x, decorFadeViaFirst.y,
                             decorFadeViaSpacing, sc, pal.textInverted);
    }

    // Sidebar boundary, SD-EQ style: textMain main-width line with a
    // mainAccent via at each end.
    g.setColour(pal.textMain);
    const float boundaryW = sd::ui::kLineMain * sc;
    g.fillRect(mainX - boundaryW, oy, boundaryW, 560.0f * sc);
    g.setColour(pal.mainAccent);
    g.fillEllipse(mainX - boundaryW * 0.5f - 1.8f * sc, oy + 2.2f * sc, 3.6f * sc, 3.6f * sc);
    g.fillEllipse(mainX - boundaryW * 0.5f - 1.8f * sc, oy + 554.2f * sc, 3.6f * sc, 3.6f * sc);

    // Sidebar text: Title & Subtitle. Text on the orange sidebar
    // is textMain (white is 2.16:1 there); every hand-drawn size
    // keeps a 10.5 pt floor.
    g.setColour(pal.textMain);
    g.setFont(lookAndFeel.displayFont(juce::jmax(10.5f, 20.0f * sc)));
    g.drawFittedText("SD-Verb", juce::Rectangle<int>(juce::roundToInt(ox + 12.0f * sc), juce::roundToInt(oy + 11.0f * sc),
                                                     juce::roundToInt(sbW - 36.0f * sc), juce::roundToInt(30.0f * sc)),
                     juce::Justification::centredLeft, 1);

    g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
    g.drawFittedText("VERB & GATE", juce::Rectangle<int>(juce::roundToInt(ox + 12.0f * sc), juce::roundToInt(oy + 41.0f * sc),
                                                          juce::roundToInt(sbW - 24.0f * sc), juce::roundToInt(14.0f * sc)),
                     juce::Justification::centredLeft, 1);

    // Micro spec tag: headerBandBg band (white text stays on the
    // dark band), mono 10.5 pt or above. The 23-character text
    // needs a 0.68 horizontal fit scale at the minimum size, so
    // the fitted-text floor is 0.60 instead of 0.85; the glyph
    // height stays 10.5 pt.
    g.setColour(pal.headerBandBg);
    g.fillRect(ox + 12.0f * sc, oy + 57.0f * sc, sbW - 26.0f * sc, 14.0f * sc);
    g.setColour(pal.textInverted);
    g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
    g.drawFittedText("9 MODES // ZERO LATENCY",
                     juce::Rectangle<int>(juce::roundToInt(ox + 15.0f * sc), juce::roundToInt(oy + 57.0f * sc),
                                          juce::roundToInt(sbW - 32.0f * sc), juce::roundToInt(14.0f * sc)),
                     juce::Justification::centredLeft, 1, 0.60f);

    // Sidebar readouts: DECAY & HOLD (heading mono 10.5 pt, value display 18 pt)
    g.setColour(pal.textMain);
    g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
    g.drawText("DECAY", juce::Rectangle<float>(ox + 12.0f * sc, oy + 82.0f * sc, sbW - 24.0f * sc, 15.0f * sc),
               juce::Justification::centredLeft, false);

    g.setFont(lookAndFeel.displayFont(juce::jmax(10.5f, 18.0f * sc)));
    g.drawFittedText(juce::String(lastDecayVal, 2) + " s",
                     juce::Rectangle<int>(juce::roundToInt(ox + 12.0f * sc), juce::roundToInt(oy + 97.0f * sc),
                                          juce::roundToInt(sbW - 24.0f * sc), juce::roundToInt(27.0f * sc)),
                     juce::Justification::centredLeft, 1);

    g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
    g.drawText("HOLD", juce::Rectangle<float>(ox + 12.0f * sc, oy + 136.0f * sc, sbW - 24.0f * sc, 15.0f * sc),
               juce::Justification::centredLeft, false);

    static const char* kRateNames[6] = { "1/32", "1/16", "1/8", "1/4", "1/16T", "1/8D" };
    const juce::String holdText = lastHoldSync
        ? juce::String(kRateNames[juce::jlimit(0, 5, lastHoldRateIdx)])
        : (juce::String(static_cast<int>(std::round(lastHoldVal))) + " ms");

    g.setFont(lookAndFeel.displayFont(juce::jmax(10.5f, 18.0f * sc)));
    g.drawFittedText(holdText,
                     juce::Rectangle<int>(juce::roundToInt(ox + 12.0f * sc), juce::roundToInt(oy + 151.0f * sc),
                                          juce::roundToInt(sbW - 24.0f * sc), juce::roundToInt(27.0f * sc)),
                     juce::Justification::centredLeft, 1);

    // IR name readout (CONV mode only, single line between HOLD and the GATE badge)
    if (lastAlgoIdx == 6 && lastIrName.isNotEmpty())
    {
        // Audit fix (P0): when the saved user IR file is missing,
        // the line names the missing file and the Hall fallback
        // instead of showing the fallback name alone, so the silent
        // fallback is visible in the UI.
        if (lastUserIrMissing)
        {
            g.setColour(pal.mainAccent);
            g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
            g.drawFittedText("IR MISSING: " + juce::File(lastMissingIrPath).getFileName() + " - HALL USED",
                             juce::Rectangle<int>(juce::roundToInt(ox + 12.0f * sc), juce::roundToInt(oy + 180.0f * sc),
                                                  juce::roundToInt(sbW - 24.0f * sc), juce::roundToInt(15.0f * sc)),
                             juce::Justification::centredLeft, 1, 0.80f);
        }
        else
        {
            g.setColour(pal.textMain);
            g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
            g.drawFittedText("IR: " + lastIrName,
                             juce::Rectangle<int>(juce::roundToInt(ox + 12.0f * sc), juce::roundToInt(oy + 180.0f * sc),
                                                  juce::roundToInt(sbW - 24.0f * sc), juce::roundToInt(15.0f * sc)),
                             juce::Justification::centredLeft, 1, 0.80f);
        }
    }

    // 3-State Gate Indicator Badge (opaque high contrast)
    const auto badgeRect = juce::Rectangle<float>(ox + 12.0f * sc, oy + 198.0f * sc, sbW - 26.0f * sc, 26.0f * sc);
    const float badgeCorner = badgeRect.getHeight() * 0.5f;
    const auto gState = static_cast<sdverb::GateDucker::GateState>(lastGateState < 0 ? 0 : lastGateState);

    // Badge text is textMain on the light fills (OPEN white,
    // HOLD orange, SHUT subDecor) and white only on the dark
    // BYPASS fill; the state is told by the fill, as before.
    juce::String badgeText = "GATE: BYPASS";
    if (gState == sdverb::GateDucker::GateState::Open)
    {
        badgeText = "GATE: OPEN";
        g.setColour(pal.textInverted);
        g.fillRoundedRectangle(badgeRect, badgeCorner);
        g.setColour(pal.textMain);
    }
    else if (gState == sdverb::GateDucker::GateState::Hold)
    {
        badgeText = "GATE: HOLD";
        g.setColour(pal.sidebarBg);
        g.fillRoundedRectangle(badgeRect, badgeCorner);
        g.setColour(pal.textMain);
        g.drawRoundedRectangle(badgeRect, badgeCorner, sd::ui::strokeWidth(sd::ui::kLineMain, sc));
    }
    else if (gState == sdverb::GateDucker::GateState::Shut)
    {
        badgeText = "GATE: SHUT";
        g.setColour(pal.subDecor);
        g.fillRoundedRectangle(badgeRect, badgeCorner);
        g.setColour(pal.textMain);
        g.drawRoundedRectangle(badgeRect, badgeCorner, sd::ui::strokeWidth(sd::ui::kLineMid, sc));
    }
    else
    {
        // BYPASS: opaque dark band fill + pure white text
        g.setColour(pal.headerBandBg);
        g.fillRoundedRectangle(badgeRect, badgeCorner);
        g.setColour(pal.textInverted);
    }

    g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
    g.drawFittedText(badgeText, badgeRect.reduced(5.0f * sc, 0.0f).toNearestInt(), juce::Justification::centred, 1);

    // 3. Area Divider Lines (solid opaque, mid width, auxiliary
    // neutral grey). The column dividers stop at the bottom-strip
    // divider instead of running through the strip and crossing the
    // button row.
    const float stripY = L.stripY;
    const float divW = sd::ui::kLineMid * sc;
    g.setColour(pal.borderLine);
    g.fillRect(mainX, oy + visH - divW * 0.5f, L.mainW, divW);

    const float ctrlX = L.ctrlX;
    const float colW  = L.colW;

    g.fillRect(ctrlX + colW - divW * 0.5f, oy + visH, divW, stripY - 2.0f * sc - (oy + visH));
    g.fillRect(ctrlX + colW * 2.0f - divW * 0.5f, oy + visH, divW, stripY - 2.0f * sc - (oy + visH));

    // Zone C: auxiliary loop wiring in the left/right gutters.
    g.setColour(pal.borderLine);
    g.strokePath(mainDecorStrokePath, sd::ui::strokeType(sd::ui::kLineSub, sc));

    // v1.3.0 bottom strip: divider line + "4. WET & SYNC" section header
    // band (chamfered, same style as the column headers).
    {
        g.fillRect(mainX, stripY - 2.0f * sc, L.mainW, divW);
        const auto bandRect = juce::Rectangle<float>(mainX + 8.0f * sc, stripY,
                                                     L.mainW - 16.0f * sc,
                                                     sd::ui::kHeaderBandH * sc);
        g.setColour(pal.headerBandBg);
        sd::ui::drawChamferedRect(g, bandRect, sd::ui::kChamfer * sc);
        g.setColour(pal.textInverted);
        g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
        g.drawFittedText("4. WET & SYNC", bandRect.reduced(6.0f * sc, 0.0f).toNearestInt(),
                         juce::Justification::centredLeft, 1, 0.80f);
    }

    // 4. Y2K chamfered Section Headers (height 18px scaled, white
    // mono text at 10.5 pt or above on the dark band; Audiowide
    // at this size loses its counters)
    const float bandH = L.bandH;
    const float bandY = L.bandY;
    const char* colTitles[3] = { "1. SPACE CORE", "2. GATE & DUCKING", "3. TONE & MIX" };
    for (int i = 0; i < 3; ++i)
    {
        // Outer bands end on the shared 8*sc content frame (same left/
        // right lines as the bottom strip); inner edges keep the 4*sc
        // gap to the column dividers.
        const float bandX = ctrlX + colW * static_cast<float>(i)
                          + (i == 0 ? 8.0f : 4.0f) * sc;
        const float bandW = colW - (i == 1 ? 8.0f : 12.0f) * sc;
        const auto bandRect = juce::Rectangle<float>(bandX, bandY, bandW, bandH);
        g.setColour(pal.headerBandBg);
        sd::ui::drawChamferedRect(g, bandRect, sd::ui::kChamfer * sc);

        g.setColour(pal.textInverted);
        g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc)));
        g.drawFittedText(colTitles[i], bandRect.reduced(6.0f * sc, 0.0f).toNearestInt(),
                         juce::Justification::centredLeft, 1, 0.80f);
    }
}

void SDVerbAudioProcessorEditor::resized()
{
    rebuildSidebarDecorPath();
    rebuildMainDecorPath();

    // Shared anchors from the common Layout; the fixed aspect-ratio
    // constrainer keeps scaleX == scaleY == Layout::sc.
    const Layout L = computeLayout(getWidth(), getHeight());
    const float scaleX = L.sc;
    const float scaleY = L.sc;
    lookAndFeel.setUiScale(L.sc);

    const int sidebarW = juce::roundToInt(L.sidebarW);
    const int visH     = juce::roundToInt(L.visH);

    // Top-right Visualizer & Preset Selector (right side of scope header bar)
    visualizer.setBounds(sidebarW, 0, getWidth() - sidebarW, visH);
    {
        const float visW = static_cast<float>(getWidth() - sidebarW);
        const float visHf = static_cast<float>(visH);
        const float guideW = juce::jmin(visW * 0.30f, visHf * 0.92f);
        const int scopeRight = sidebarW + juce::roundToInt(visW - guideW - 2.0f) - 6;
        // v1.5.0: the scope badge is 120 px (was 182 px) and shrinks
        // proportionally below that at small widths, so the badge never
        // collides with MIX LOCK / A / B / preset. The 120 px cap
        // scales with the editor, matching the badge width painted
        // by VerbVisualizer::paintScope.
        const float badgeWf = juce::jmin(120.0f * scaleX, (visW - guideW - 14.0f) * 0.32f);
        const int scopeBadgeEnd = sidebarW + 6 + juce::roundToInt(badgeWf);
        // v1.4.0: reserve room for MIX LOCK (72px) + A/B (26px each) +
        // gaps to the left of the preset selector. v1.5.0: 6 px gaps
        // (was 4 px); at the minimum size the combo shrinks first and
        // then the gaps shrink to 4 px, so every element keeps a gap.
        const int abW = juce::roundToInt(26.0f * scaleX);
        const int lockW = juce::roundToInt(72.0f * scaleX);
        int gap = juce::roundToInt(6.0f * scaleX);
        int reserveW = lockW + gap + abW + gap + abW + gap;
        const int avail = scopeRight - scopeBadgeEnd - 7; // 7 px nominal gap (rounding slack -> >= 6 px)
        int comboW = juce::jlimit(110, 194, avail - reserveW);
        if (comboW + reserveW > avail)
        {
            gap = juce::roundToInt(4.0f * scaleX);
            reserveW = lockW + gap + abW + gap + abW + gap;
            comboW = juce::jmax(80, avail - reserveW);
        }
        const int comboH = juce::roundToInt(18.0f * scaleY);
        const int comboY = juce::roundToInt(5.5f * scaleY);
        int bx = scopeRight - comboW - reserveW;
        mixLockButton.setBounds(bx, comboY, lockW, comboH);
        bx += lockW + gap;
        abAButton.setBounds(bx, comboY, abW, comboH);
        bx += abW + gap;
        abBButton.setBounds(bx, comboY, abW, comboH);
        presetBox.setBounds(scopeRight - comboW, comboY, comboW, comboH);
    }

    // Bottom-right 3 Columns (visible rows share the height;
    // see the mode-dependent packing below), shortened for the
    // v1.3.0 bottom strip (94 px, 10 px bottom margin, 16 px
    // gap above the strip; the reclaimed pixels go to rowH).
    // The sidebar bottom is decor / whitespace now (no theme buttons).
    const int stripH = juce::roundToInt(L.stripH);
    const int ctrlX = sidebarW;
    const int ctrlY = visH + juce::roundToInt(22.0f * scaleY);
    const int ctrlW = getWidth() - sidebarW;
    const int ctrlH = getHeight() - ctrlY - stripH - juce::roundToInt(26.0f * scaleY); // 16 gap + 10 bottom
    const int colW  = ctrlW / 3;

    auto placeKnob = [this, scaleX, scaleY](LabeledKnob& k, juce::Rectangle<int> cell)
    {
        // Label 12 px (was 13) and no vertical inset: every pixel taken
        // from the label/text box goes to the rotary area, which is
        // what limits the knob diameter in these short cells. The
        // label height stops at 12 px below scale 1 so the 10.5 pt
        // font floor still fits vertically.
        const int lblH = juce::jmax(juce::roundToInt(12.0f * scaleY), 12);
        k.label.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 11.0f * scaleY)));
        k.label.setBounds(cell.removeFromTop(lblH));
        // Common 74x16 value text box, capped by the cell width so
        // the three-across rows do not overflow their cells.
        k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false,
                                 juce::jmin(cell.getWidth(), juce::roundToInt(74.0f * scaleX)),
                                 juce::roundToInt(16.0f * scaleY));
        k.slider.setBounds(cell);
    };

    // Mode-dependent row packing (columns 1 and 3): the visible
    // rows share the column height, so no mode leaves a blank
    // row. Column 1 rows: SIZE/DECAY, PRE-DLY/DAMPING, the
    // mode row (MOD / SHIMMER / CONV only), DIFFUSE (FDN cores
    // only: DENSE / PLATE / MOD / SHIMMER / CHAMBER / ROOM).
    // That gives 4 rows in MOD/SHIMMER, 3 in DENSE/PLATE/
    // CHAMBER/ROOM (DIFFUSE in row 3) and CONV (IR row), and 2
    // in METAL/SPRING. Column 3 drops its Band Decay row in
    // non-FDN modes (3 rows). Knob positions and sizes therefore
    // change with the mode; updateSidebarReadouts() re-runs
    // resized() when the mode changes.
    const int algoIdx = static_cast<int>(audioProcessor.getAPVTS().getRawParameterValue("algo")->load());
    const bool isFdn = (algoIdx == 0 || algoIdx == 2 || algoIdx == 3 ||
                        algoIdx == 4 || algoIdx == 7 || algoIdx == 8);
    const bool hasModeRow = (algoIdx == 3 || algoIdx == 4 || algoIdx == 6);

    // Column 1: SPACE CORE (9-mode selector + 2x2 knobs + packed
    // mode / Diffusion rows). Visible rows share one height.
    {
        auto col = juce::Rectangle<int>(ctrlX, ctrlY, colW, ctrlH).reduced(juce::roundToInt(8.0f * scaleX), 0);
        auto topBar = col.removeFromTop(juce::roundToInt(22.0f * scaleY));
        modeBox.setBounds(topBar.reduced(juce::roundToInt(2.0f * scaleX), 0));
        col.removeFromTop(juce::roundToInt(4.0f * scaleY));

        const int numRows = 2 + (hasModeRow ? 1 : 0) + (isFdn ? 1 : 0);
        const int rowH = col.getHeight() / numRows;
        const int halfW = col.getWidth() / 2;
        auto row1 = col.removeFromTop(rowH);
        placeKnob(sizeKnob,         row1.removeFromLeft(halfW));
        placeKnob(decayKnob,        row1);
        auto row2 = col.removeFromTop(rowH);
        auto pdlyCell = row2.removeFromLeft(halfW);
        placeKnob(predelayKnob,     pdlyCell);
        placeKnob(predelayRateKnob, pdlyCell);
        placeKnob(dampingKnob,      row2);

        if (hasModeRow)
        {
            // Mode row: one mode's controls at a time (visibility
            // in updateSidebarReadouts). Last row in CONV, so it
            // takes the remaining height there.
            auto row3 = isFdn ? col.removeFromTop(rowH) : col;
            auto row3Left = row3.removeFromLeft(halfW);
            auto row3Right = row3;
            placeKnob(modDepthKnob,     row3Left);
            placeKnob(modRateKnob,      row3Right);
            placeKnob(shimAmountKnob,   row3Left);
            placeKnob(shimIntervalKnob, row3Right);
            // CONV: IR selector (left cell) + LOAD / REVERSE
            // buttons (right cell), centred vertically in the
            // taller 3-row layout.
            {
                const int lblH = juce::jmax(juce::roundToInt(13.0f * scaleY), 13);
                const int boxH = juce::roundToInt(22.0f * scaleY);
                const int btnGap = juce::roundToInt(4.0f * scaleY);
                irSelectLabel.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 11.5f * scaleY)));
                row3Left.removeFromTop(juce::jmax(0, (row3Left.getHeight() - (lblH + boxH)) / 2));
                irSelectLabel.setBounds(row3Left.removeFromTop(lblH));
                irSelectBox.setBounds(row3Left.removeFromTop(boxH).reduced(juce::roundToInt(2.0f * scaleX), 0));

                row3Right.removeFromTop(juce::jmax(0, (row3Right.getHeight() - (boxH * 2 + btnGap)) / 2));
                auto btnTop = row3Right.removeFromTop(boxH);
                irLoadButton.setBounds(btnTop.reduced(juce::roundToInt(2.0f * scaleX), 0));
                row3Right.removeFromTop(btnGap);
                auto btnBottom = row3Right.removeFromTop(boxH);
                irReverseButton.setBounds(btnBottom.reduced(juce::roundToInt(2.0f * scaleX), 0));
            }
        }

        if (isFdn)
        {
            // Diffusion (v1.5.0), FDN cores only: row 3 when the
            // mode row is absent, row 4 in MOD/SHIMMER. The right
            // half of the row is otherwise empty, so the Nonlin
            // Hold knob (v1.6.2, S-2) takes it; it is only shown
            // when tail mode is NONLIN (see updateSidebarReadouts).
            auto rowDiffuse = col;
            placeKnob(diffusionKnob, rowDiffuse.removeFromLeft(halfW));
            placeKnob(nonlinHoldKnob, rowDiffuse);
        }
    }

    // Column 2: GATE & DUCKING (2 toggle buttons + 4 rows of knobs).
    // All rows share one height; v1.5.0 row 4 is the Tail Mode combo.
    {
        auto col = juce::Rectangle<int>(ctrlX + colW, ctrlY, colW, ctrlH).reduced(juce::roundToInt(8.0f * scaleX), 0);
        auto topBar = col.removeFromTop(juce::roundToInt(22.0f * scaleY));
        const int halfBtnW = topBar.getWidth() / 2;
        gateActiveButton.setBounds(topBar.removeFromLeft(halfBtnW).reduced(juce::roundToInt(2.0f * scaleX), 0));
        holdSyncButton.setBounds(topBar.reduced(juce::roundToInt(2.0f * scaleX), 0));
        col.removeFromTop(juce::roundToInt(4.0f * scaleY));

        const int rowH = col.getHeight() / 4;
        const int halfW = col.getWidth() / 2;
        auto row1 = col.removeFromTop(rowH);
        placeKnob(gateThreshKnob, row1.removeFromLeft(halfW));
        placeKnob(gateHoldKnob,   row1);
        placeKnob(gateRateKnob,   row1);
        auto row2 = col.removeFromTop(rowH);
        placeKnob(gateRelKnob,    row2.removeFromLeft(halfW));
        placeKnob(duckingKnob,    row2);
        // Row 3 (v1.4.0): ducking threshold / ratio / release, three across
        auto row3 = col.removeFromTop(rowH);
        const int thirdW = row3.getWidth() / 3;
        placeKnob(duckThreshKnob, row3.removeFromLeft(thirdW));
        placeKnob(duckRatioKnob,  row3.removeFromLeft(thirdW));
        placeKnob(duckReleaseKnob, row3);
        // Row 4 (v1.5.0): Tail Mode combo, vertically centred.
        // Audit fix (P1): the row is shared with the trigger source
        // combo (60/40 split; the trigger items are the shorter
        // texts). At the minimum window size the tail item may
        // ellipsize; the full text stays readable in the popup.
        auto row4 = col;
        const int comboH = juce::roundToInt(22.0f * scaleY);
        row4.removeFromTop((row4.getHeight() - comboH) / 2);
        auto comboRow = row4.removeFromTop(comboH);
        const int tailW = juce::roundToInt(static_cast<float>(comboRow.getWidth()) * 0.60f);
        tailModeBox.setBounds(comboRow.removeFromLeft(tailW).reduced(juce::roundToInt(2.0f * scaleX), 0));
        trigSourceBox.setBounds(comboRow.reduced(juce::roundToInt(2.0f * scaleX), 0));
    }

    // Column 3: TONE & MIX (2 toggle buttons + rows of knobs).
    // Visible rows share one height; v1.5.0 Band Decay (three
    // across) is FDN-only, so non-FDN modes pack to 3 rows
    // instead of leaving row 4 blank.
    {
        auto col = juce::Rectangle<int>(ctrlX + colW * 2, ctrlY, ctrlW - colW * 2, ctrlH).reduced(juce::roundToInt(8.0f * scaleX), 0);
        auto topBar = col.removeFromTop(juce::roundToInt(22.0f * scaleY));
        const int halfBtnW = topBar.getWidth() / 2;
        pdlySyncButton.setBounds(topBar.removeFromLeft(halfBtnW).reduced(juce::roundToInt(2.0f * scaleX), 0));
        lofiButton.setBounds(topBar.reduced(juce::roundToInt(2.0f * scaleX), 0));
        col.removeFromTop(juce::roundToInt(4.0f * scaleY));

        const int numRows = isFdn ? 4 : 3;
        const int rowH = col.getHeight() / numRows;
        const int halfW = col.getWidth() / 2;
        auto row1 = col.removeFromTop(rowH);
        placeKnob(lowCutKnob,  row1.removeFromLeft(halfW));
        placeKnob(highCutKnob, row1);
        auto row2 = col.removeFromTop(rowH);
        placeKnob(widthKnob,   row2.removeFromLeft(halfW));
        placeKnob(mixKnob,     row2);
        // Row 3 (v1.4.0): output gain + ER balance (last row in
        // non-FDN modes, so it takes the remaining height there)
        auto row3 = isFdn ? col.removeFromTop(rowH) : col;
        placeKnob(outGainKnob,   row3.removeFromLeft(halfW));
        placeKnob(erBalanceKnob, row3);
        if (isFdn)
        {
            // Row 4 (v1.5.0): band Decay, three across
            auto row4 = col;
            const int thirdW = row4.getWidth() / 3;
            placeKnob(decayLowKnob,  row4.removeFromLeft(thirdW));
            placeKnob(decayMidKnob,  row4.removeFromLeft(thirdW));
            placeKnob(decayHighKnob, row4);
        }
    }

    // v1.3.0 bottom strip: "4. WET & SYNC" section header (painted) +
    // buttons row + knobs. 94 px high, 10 px bottom margin, 8 px side
    // margins matching the middle columns' outer frame, so SIZE/FREEZE
    // and D-HIGH/LIMIT share the same left/right lines (element inset
    // 2*sc included).
    {
        const int stripY = getHeight() - stripH - juce::roundToInt(10.0f * scaleY);
        auto strip = juce::Rectangle<int>(sidebarW, stripY, getWidth() - sidebarW, stripH)
                         .reduced(juce::roundToInt(8.0f * scaleX), 0);
        strip.removeFromTop(juce::roundToInt(sd::ui::kHeaderBandH * scaleY)); // header band (painted in paint())
        auto btnRow = strip.removeFromTop(juce::roundToInt(22.0f * scaleY));
        // Unequal shares: the DUCK combo ("DUCK: 2-STAGE") and the
        // Decay Rate combo ("10 Beats" is its longest item) have the
        // longest texts. The SYNC button was shortened from
        // "DECAY: SYNC ON" (v1.6.2 S-C1) so the rate combo fits
        // beside it, then given the "D-SYNC" prefix (v1.6.2 S-C1a)
        // so it is not confused with the Gate Hold sync button
        // ("SYNC: ON"/"SYNC: OFF") shown at the same time. The two
        // extra characters cost 2% of the row, taken 1% each from
        // FREEZE and BPM (both still fit their 11-character texts
        // at the minimum size: 40.5 px needed at the 0.65 floor
        // against 47 px of text area). At the minimum size the
        // buttons shrink their text (0.65 floor) while both combos
        // still fit their longest items.
        const int rowW = btnRow.getWidth();
        freezeButton.setBounds(btnRow.removeFromLeft(juce::roundToInt(rowW * 0.14f)).reduced(juce::roundToInt(2.0f * scaleX), 0));
        decaySyncButton.setBounds(btnRow.removeFromLeft(juce::roundToInt(rowW * 0.14f)).reduced(juce::roundToInt(2.0f * scaleX), 0));
        decayRateBox.setBounds(btnRow.removeFromLeft(juce::roundToInt(rowW * 0.18f)).reduced(juce::roundToInt(2.0f * scaleX), 0));
        bpmHostButton.setBounds(btnRow.removeFromLeft(juce::roundToInt(rowW * 0.14f)).reduced(juce::roundToInt(2.0f * scaleX), 0));
        duckModeBox.setBounds(btnRow.removeFromLeft(juce::roundToInt(rowW * 0.26f)).reduced(juce::roundToInt(2.0f * scaleX), 0));
        outLimitButton.setBounds(btnRow.reduced(juce::roundToInt(2.0f * scaleX), 0));
        strip.removeFromTop(juce::roundToInt(4.0f * scaleY));

        const int knobW = strip.getWidth() / 8;
        placeKnob(bpmManualKnob, strip.removeFromLeft(knobW));
        placeKnob(wetHpfKnob,    strip.removeFromLeft(knobW));
        placeKnob(wetLpfKnob,    strip.removeFromLeft(knobW));
        placeKnob(wetMidKnob,    strip.removeFromLeft(knobW));
        placeKnob(wetMidFreqKnob, strip.removeFromLeft(knobW));
        placeKnob(erAmountKnob,  strip.removeFromLeft(knobW));
        placeKnob(lrDelayKnob,   strip.removeFromLeft(knobW));
        placeKnob(erSizeKnob,    strip);
    }
}
