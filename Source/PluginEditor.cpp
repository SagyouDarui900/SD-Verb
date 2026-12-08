#include "PluginEditor.h"
#include "dsp/RateTables.h"
#include <cmath>

namespace
{
constexpr int kBaseWidth  = 720;
constexpr int kBaseHeight = 560;
// v1.5.0: visualizer 172 -> 152 px. The freed 20 px pay for the 4th
// knob row in the columns (band Decay / Diffusion / Tail Mode) without
// growing the 720x560 window.
constexpr int kVisHeight  = 152;

void addHexagonToPath(juce::Path& path, float cx, float cy, float radius)
{
    constexpr float kDeg60 = 1.0471975511965977f; // pi / 3 (flat-top hexagon)
    for (int i = 0; i < 6; ++i)
    {
        const float angle = static_cast<float>(i) * kDeg60;
        const float px = cx + radius * std::cos(angle);
        const float py = cy + radius * std::sin(angle);
        if (i == 0)
            path.startNewSubPath(px, py);
        else
            path.lineTo(px, py);
    }
    path.closeSubPath();
}

double parseStandardUnitValue(const juce::String& text)
{
    return text.trim().getDoubleValue();
}

double parseFreqUnitValue(const juce::String& text)
{
    const auto trimmed = text.trim();
    const double val = trimmed.getDoubleValue();
    if (trimmed.containsIgnoreCase("k"))
        return val * 1000.0;
    return val;
}
} // namespace

SDVerbAudioProcessorEditor::SDVerbAudioProcessorEditor(SDVerbAudioProcessor& p)
    : AudioProcessorEditor(&p),
      audioProcessor(p),
      visualizer(p, lookAndFeel)
{
    setLookAndFeel(&lookAndFeel);

    // Restore saved theme state
    const int savedTheme = juce::jlimit(0, 3, audioProcessor.getSavedThemeId());
    isDarkTheme = (savedTheme & 1) != 0;
    isCyanTheme = (savedTheme & 2) != 0;

    // Aspect-ratio locked resizing (540x353 .. 1440x940)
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

    // v1.4.0: A/B slots (SD-Blast pattern: recalling A first saves the
    // current state into B, and vice versa) and Mix lock.
    abAButton.setToggleState(true, juce::dontSendNotification);
    abAButton.setClickingTogglesState(true);
    abAButton.onClick = [this]
    {
        audioProcessor.storeAbSlot(1);
        audioProcessor.recallAbSlot(0);
        lastAbSlot = 0;
    };
    addAndMakeVisible(abAButton);

    abBButton.setClickingTogglesState(true);
    abBButton.onClick = [this]
    {
        audioProcessor.storeAbSlot(0);
        audioProcessor.recallAbSlot(1);
        lastAbSlot = 1;
    };
    addAndMakeVisible(abBButton);

    mixLockButton.setClickingTogglesState(true);
    mixLockButton.onClick = [this]
    {
        audioProcessor.setMixLock(mixLockButton.getToggleState());
        lastMixLock = mixLockButton.getToggleState();
    };
    addAndMakeVisible(mixLockButton);

    // Theme toggle buttons
    addAndMakeVisible(lightDarkButton);
    lightDarkButton.onClick = [this]
    {
        isDarkTheme = !isDarkTheme;
        applyTheme();
    };

    addAndMakeVisible(colorThemeButton);
    colorThemeButton.onClick = [this]
    {
        isCyanTheme = !isCyanTheme;
        applyTheme();
    };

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
              parseStandardUnitValue);
    setupKnob(decayKnob, "decay", "DECAY",
              [](double v) { return juce::String(v, 2) + " s"; },
              parseStandardUnitValue);
    setupKnob(predelayKnob, "predelay", "PRE-DLY",
              [](double v) { return juce::String(v, 1) + " ms"; },
              parseStandardUnitValue);
    setupKnob(predelayRateKnob, "pdly_rate", "PD-RATE",
              [](double v)
              {
                  static const char* kPdlyRates[10] = { "1/64", "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4", "1/2", "1/8D", "1/4D" };
                  const int idx = juce::jlimit(0, 9, static_cast<int>(std::round(v)));
                  return juce::String(kPdlyRates[idx]);
              },
              [](const juce::String& text) -> double
              {
                  static const char* kPdlyRates[10] = { "1/64", "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4", "1/2", "1/8D", "1/4D" };
                  const auto trimmed = text.trim();
                  for (int i = 0; i < 10; ++i)
                  {
                      if (trimmed.equalsIgnoreCase(kPdlyRates[i]))
                          return static_cast<double>(i);
                  }
                  return trimmed.getDoubleValue();
              });
    setupKnob(dampingKnob, "damping", "DAMPING",
              [](double v) { return juce::String(v, 1) + " %"; },
              parseStandardUnitValue);

    // Mode-specific row 3 (only one mode's controls are visible at a time)
    setupKnob(modDepthKnob, "mod_depth", "MOD",
              [](double v) { return juce::String(v, 1) + " %"; },
              parseStandardUnitValue);
    // v1.5.0 MOD Rate (MOD row 3, right cell): 0.05-10 Hz, 0.3 Hz is the
    // fixed rate used before v1.5.0
    setupKnob(modRateKnob, "mod_rate", "MOD RATE",
              [](double v) { return juce::String(v, 2) + " Hz"; },
              parseStandardUnitValue);
    setupKnob(shimAmountKnob, "shim_amount", "SHIMMER",
              [](double v) { return juce::String(v, 1) + " %"; },
              parseStandardUnitValue);
    setupKnob(shimIntervalKnob, "shim_interval", "SHIM INT",
              [](double v)
              {
                  static const char* kIntervals[3] = { "+12", "+7", "+19" };
                  const int idx = juce::jlimit(0, 2, static_cast<int>(std::round(v)));
                  return juce::String(kIntervals[idx]);
              },
              [](const juce::String& text) -> double
              {
                  static const char* kIntervals[3] = { "+12", "+7", "+19" };
                  const auto trimmed = text.trim();
                  for (int i = 0; i < 3; ++i)
                  {
                      if (trimmed.equalsIgnoreCase(kIntervals[i]))
                          return static_cast<double>(i);
                  }
                  return trimmed.getDoubleValue();
              });

    // CONV: IR selector + file load + reverse toggle
    irSelectLabel.setText("IR", juce::dontSendNotification);
    irSelectLabel.setJustificationType(juce::Justification::centred);
    irSelectLabel.setFont(lookAndFeel.getNumericFontOptions(11.5f));
    addAndMakeVisible(irSelectLabel);

    addAndMakeVisible(irSelectBox);
    irSelectBox.addItem("Room", 1);
    irSelectBox.addItem("Plate", 2);
    irSelectBox.addItem("Hall", 3);
    irSelectBox.addItem("User File", 4);
    irSelectAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.getAPVTS(), "ir_select", irSelectBox);

    addAndMakeVisible(irLoadButton);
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
              parseStandardUnitValue);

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
              [](double v) { return juce::String(v, 1) + " dB"; },
              parseStandardUnitValue);
    setupKnob(gateHoldKnob, "gate_hold", "HOLD",
              [](double v) { return juce::String(static_cast<int>(std::round(v))) + " ms"; },
              parseStandardUnitValue);
    setupKnob(gateRateKnob, "gate_rate", "HOLD",
              [](double v)
              {
                  static const char* kRates[6] = { "1/32", "1/16", "1/8", "1/4", "1/16T", "1/8D" };
                  const int idx = juce::jlimit(0, 5, static_cast<int>(std::round(v)));
                  return juce::String(kRates[idx]);
              },
              [](const juce::String& text) -> double
              {
                  static const char* kRates[6] = { "1/32", "1/16", "1/8", "1/4", "1/16T", "1/8D" };
                  const auto trimmed = text.trim();
                  for (int i = 0; i < 6; ++i)
                  {
                      if (trimmed.equalsIgnoreCase(kRates[i]))
                          return static_cast<double>(i);
                  }
                  return trimmed.getDoubleValue();
              });
    setupKnob(gateRelKnob, "gate_rel", "RELEASE",
              [](double v) { return juce::String(v, 1) + " ms"; },
              parseStandardUnitValue);
    setupKnob(duckingKnob, "duck_amount", "DUCKING",
              [](double v) { return juce::String(v, 1) + " %"; },
              parseStandardUnitValue);

    // v1.4.0 ducking parameters (row 3 of GATE & DUCKING, three across,
    // so the text boxes are narrower than the usual 78 px)
    setupKnob(duckThreshKnob, "duck_thresh", "D-THRESH",
              [](double v) { return juce::String(v, 1) + " dB"; },
              parseStandardUnitValue, 60);
    setupKnob(duckRatioKnob, "duck_ratio", "D-RATIO",
              [](double v) { return juce::String(v, 1) + " :1"; },
              parseStandardUnitValue, 60);
    setupKnob(duckReleaseKnob, "duck_release", "D-REL",
              [](double v) { return juce::String(v, 1) + " ms"; },
              parseStandardUnitValue, 60);

    // v1.5.0 Tail Mode (column 2, row 4, full-width combo). Reverse and
    // Nonlin are wet-envelope shapes, not a lookahead: latency stays 0.
    addAndMakeVisible(tailModeBox);
    tailModeBox.addItem("TAIL: NORMAL", 1);
    tailModeBox.addItem("TAIL: REVERSE", 2);
    tailModeBox.addItem("TAIL: NONLIN", 3);
    tailModeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        audioProcessor.getAPVTS(), "tail_mode", tailModeBox);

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
              parseFreqUnitValue);
    setupKnob(highCutKnob, "in_lpf", "HIGH CUT",
              [](double v)
              {
                  if (v >= 1000.0)
                      return juce::String(v / 1000.0, 1) + " kHz";
                  return juce::String(static_cast<int>(std::round(v))) + " Hz";
              },
              parseFreqUnitValue);
    setupKnob(widthKnob, "width", "WIDTH",
              [](double v) { return juce::String(static_cast<int>(std::round(v))) + " %"; },
              parseStandardUnitValue);
    setupKnob(mixKnob, "mix", "MIX",
              [](double v) { return juce::String(v, 1) + " %"; },
              parseStandardUnitValue);

    // v1.4.0 output / ER parameters (row 3 of TONE & MIX)
    setupKnob(outGainKnob, "out_gain", "OUT GAIN",
              [](double v) { return juce::String(v, 1) + " dB"; },
              parseStandardUnitValue);
    setupKnob(erBalanceKnob, "er_balance", "ER BAL",
              [](double v) { return juce::String(v, 1) + " %"; },
              parseStandardUnitValue);

    // v1.5.0 Band Decay (column 3, row 4, three across; FDN cores only).
    // Low doubles as the "low Decay multiplier" of item 2, so no
    // duplicate parameter is created.
    setupKnob(decayLowKnob, "decay_low", "D-LOW",
              [](double v) { return juce::String(v, 2) + " x"; },
              parseStandardUnitValue, 60);
    setupKnob(decayMidKnob, "decay_mid", "D-MID",
              [](double v) { return juce::String(v, 2) + " x"; },
              parseStandardUnitValue, 60);
    setupKnob(decayHighKnob, "decay_high", "D-HIGH",
              [](double v) { return juce::String(v, 2) + " x"; },
              parseStandardUnitValue, 60);

    // v1.3.0 bottom strip: WET & SYNC
    addAndMakeVisible(freezeButton);
    freezeButton.setClickingTogglesState(true);
    freezeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "freeze", freezeButton);

    addAndMakeVisible(decaySyncButton);
    decaySyncButton.setClickingTogglesState(true);
    decaySyncAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "decay_sync", decaySyncButton);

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
              parseStandardUnitValue);
    setupKnob(wetHpfKnob, "wet_hpf", "WET LOW",
              [](double v) { return juce::String(static_cast<int>(std::round(v))) + " Hz"; },
              parseFreqUnitValue);
    setupKnob(wetLpfKnob, "wet_lpf", "WET HIGH",
              [](double v)
              {
                  if (v >= 1000.0)
                      return juce::String(v / 1000.0, 1) + " kHz";
                  return juce::String(static_cast<int>(std::round(v))) + " Hz";
              },
              parseFreqUnitValue);
    setupKnob(wetMidKnob, "wet_mid", "WET 500Hz",
              [](double v) { return juce::String(v, 1) + " dB"; },
              parseStandardUnitValue);
    setupKnob(erAmountKnob, "er_amount", "EARLY",
              [](double v) { return juce::String(v, 1) + " %"; },
              parseStandardUnitValue);
    setupKnob(lrDelayKnob, "lr_delay", "L/R DLY",
              [](double v) { return juce::String(v, 1) + " ms"; },
              parseStandardUnitValue);
    setupKnob(erSizeKnob, "er_size", "ER SIZE",
              [](double v) { return juce::String(v, 2) + " x"; },
              parseStandardUnitValue);

    // v1.4.0 output limiter toggle (bottom strip button row)
    addAndMakeVisible(outLimitButton);
    outLimitButton.setClickingTogglesState(true);
    outLimitAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), "out_limit", outLimitButton);

    // Listen to parameter changes for Shape Guide & Toggle labels
    for (const auto* id : { "algo", "pdly_sync", "predelay", "pdly_rate", "decay",
                            "gate_enabled", "gate_thresh", "gate_sync", "gate_hold", "gate_rate", "gate_rel",
                            "lofi_enabled", "width", "mod_depth", "shim_amount", "shim_interval",
                            "ir_select", "ir_reverse",
                            "bpm_manual", "bpm_host", "decay_sync", "wet_hpf", "wet_lpf", "wet_mid",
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

    for (auto* sl : { &sizeKnob.slider, &decayKnob.slider, &predelayKnob.slider, &predelayRateKnob.slider, &dampingKnob.slider,
                      &modDepthKnob.slider, &modRateKnob.slider, &shimAmountKnob.slider, &shimIntervalKnob.slider, &diffusionKnob.slider,
                      &gateThreshKnob.slider, &gateHoldKnob.slider, &gateRateKnob.slider, &gateRelKnob.slider, &duckingKnob.slider,
                      &duckThreshKnob.slider, &duckRatioKnob.slider, &duckReleaseKnob.slider,
                      &lowCutKnob.slider, &highCutKnob.slider, &widthKnob.slider, &mixKnob.slider,
                      &outGainKnob.slider, &erBalanceKnob.slider,
                      &decayLowKnob.slider, &decayMidKnob.slider, &decayHighKnob.slider,
                      &bpmManualKnob.slider, &wetHpfKnob.slider, &wetLpfKnob.slider, &wetMidKnob.slider,
                      &erAmountKnob.slider, &lrDelayKnob.slider, &erSizeKnob.slider })
    {
        sl->removeMouseListener(this);
    }

    for (const auto* id : { "algo", "pdly_sync", "predelay", "pdly_rate", "decay",
                            "gate_enabled", "gate_thresh", "gate_sync", "gate_hold", "gate_rate", "gate_rel",
                            "lofi_enabled", "width", "mod_depth", "shim_amount", "shim_interval",
                            "ir_select", "ir_reverse",
                            "bpm_manual", "bpm_host", "decay_sync", "wet_hpf", "wet_lpf", "wet_mid",
                            "er_amount", "freeze", "duck_mode", "lr_delay", "out_limit" })
    {
        audioProcessor.getAPVTS().removeParameterListener(id, this);
    }
    setLookAndFeel(nullptr);
}

void SDVerbAudioProcessorEditor::setupKnob(LabeledKnob& knob, const juce::String& paramId, const juce::String& name,
                                           std::function<juce::String(double)> textFormatter,
                                           std::function<double(const juce::String&)> textParser,
                                           int textBoxWidth)
{
    knob.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    knob.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, textBoxWidth, 17);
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
    knob.label.setFont(lookAndFeel.getNumericFontOptions(11.5f));
    addAndMakeVisible(knob.label);
}

void SDVerbAudioProcessorEditor::mouseUp(const juce::MouseEvent& event)
{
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

    if (isSilentIdleAtomic.load(std::memory_order_acquire))
    {
        juce::MessageManager::callAsync([safeThis = juce::Component::SafePointer<SDVerbAudioProcessorEditor>(this)]
        {
            if (safeThis != nullptr)
            {
                if (safeThis->isSilentIdle)
                {
                    safeThis->isSilentIdle = false;
                    safeThis->isSilentIdleAtomic.store(false, std::memory_order_release);
                    safeThis->startTimerHz(60);
                }
                if (safeThis->paramsDirty.exchange(false, std::memory_order_acq_rel))
                {
                    safeThis->updateSidebarReadouts();
                    safeThis->updateVisualizerShape();
                }
            }
        });
    }
}

void SDVerbAudioProcessorEditor::updateSidebarReadouts()
{
    auto& apvts = audioProcessor.getAPVTS();

    const int algoIdx = static_cast<int>(apvts.getRawParameterValue("algo")->load());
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

    const bool gateOn = apvts.getRawParameterValue("gate_enabled")->load() >= 0.5f;
    gateActiveButton.setButtonText(gateOn ? "GATE ON" : "GATE OFF");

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
    decaySyncButton.setButtonText(decaySyncOn ? "DECAY: SYNC ON" : "DECAY: SYNC OFF");

    const bool bpmHostOn = apvts.getRawParameterValue("bpm_host")->load() >= 0.5f;
    bpmHostButton.setButtonText(bpmHostOn ? "BPM: HOST" : "BPM: MANUAL");

    const bool outLimitOn = apvts.getRawParameterValue("out_limit")->load() >= 0.5f;
    outLimitButton.setButtonText(outLimitOn ? "LIMIT: ON" : "LIMIT: OFF");

    lastDecayVal    = apvts.getRawParameterValue("decay")->load();
    lastHoldVal     = apvts.getRawParameterValue("gate_hold")->load();
    lastHoldRateIdx = static_cast<int>(apvts.getRawParameterValue("gate_rate")->load());
    lastHoldSync    = syncOn;

    repaint();
}

void SDVerbAudioProcessorEditor::updateVisualizerShape()
{
    auto& apvts = audioProcessor.getAPVTS();
    const bool  pdlySyncOn = apvts.getRawParameterValue("pdly_sync")->load() >= 0.5f;
    float predelay         = apvts.getRawParameterValue("predelay")->load();
    const float decay      = apvts.getRawParameterValue("decay")->load();
    const bool  gateOn     = apvts.getRawParameterValue("gate_enabled")->load() >= 0.5f;
    const float gateThresh = apvts.getRawParameterValue("gate_thresh")->load();
    const bool  syncOn     = apvts.getRawParameterValue("gate_sync")->load() >= 0.5f;
    float holdMs           = apvts.getRawParameterValue("gate_hold")->load();
    const float gateRel    = apvts.getRawParameterValue("gate_rel")->load();
    const float width      = apvts.getRawParameterValue("width")->load();

    const double bpm = audioProcessor.getLastKnownBpm();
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
    int idx = 0;
    if (isDarkTheme) idx += 1;
    if (isCyanTheme) idx += 2;

    audioProcessor.setSavedThemeId(idx);
    lookAndFeel.setTheme(static_cast<sdverb::ThemeId>(idx));
    lightDarkButton.setButtonText(isDarkTheme ? "DARK" : "LIGHT");
    colorThemeButton.setButtonText(isCyanTheme ? "CYN" : "ORG");

    const auto& pal = lookAndFeel.getCurrentPalette();
    for (auto* lbl : { &sizeKnob.label, &decayKnob.label, &predelayKnob.label, &predelayRateKnob.label, &dampingKnob.label,
                       &modDepthKnob.label, &modRateKnob.label, &shimAmountKnob.label, &shimIntervalKnob.label, &diffusionKnob.label, &irSelectLabel,
                       &gateThreshKnob.label, &gateHoldKnob.label, &gateRateKnob.label, &gateRelKnob.label, &duckingKnob.label,
                       &duckThreshKnob.label, &duckRatioKnob.label, &duckReleaseKnob.label,
                       &lowCutKnob.label, &highCutKnob.label, &widthKnob.label, &mixKnob.label,
                       &outGainKnob.label, &erBalanceKnob.label,
                       &decayLowKnob.label, &decayMidKnob.label, &decayHighKnob.label,
                       &bpmManualKnob.label, &wetHpfKnob.label, &wetLpfKnob.label, &wetMidKnob.label,
                       &erAmountKnob.label, &lrDelayKnob.label, &erSizeKnob.label })
    {
        lbl->setColour(juce::Label::textColourId, pal.textMain);
    }

    for (auto* sl : { &sizeKnob.slider, &decayKnob.slider, &predelayKnob.slider, &predelayRateKnob.slider, &dampingKnob.slider,
                      &modDepthKnob.slider, &modRateKnob.slider, &shimAmountKnob.slider, &shimIntervalKnob.slider, &diffusionKnob.slider,
                      &gateThreshKnob.slider, &gateHoldKnob.slider, &gateRateKnob.slider, &gateRelKnob.slider, &duckingKnob.slider,
                      &duckThreshKnob.slider, &duckRatioKnob.slider, &duckReleaseKnob.slider,
                      &lowCutKnob.slider, &highCutKnob.slider, &widthKnob.slider, &mixKnob.slider,
                      &outGainKnob.slider, &erBalanceKnob.slider,
                      &decayLowKnob.slider, &decayMidKnob.slider, &decayHighKnob.slider,
                      &bpmManualKnob.slider, &wetHpfKnob.slider, &wetLpfKnob.slider, &wetMidKnob.slider,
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
    // v1.5.0: Tail Mode combo, same colours as the other combos
    tailModeBox.setColour(juce::ComboBox::textColourId, pal.textMain);
    tailModeBox.setColour(juce::ComboBox::backgroundColourId, pal.baseBg);
    tailModeBox.setColour(juce::ComboBox::outlineColourId, pal.borderLine);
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

    // Sync theme if processor state changed externally (e.g. preset load)
    const int curIdx = (isDarkTheme ? 1 : 0) + (isCyanTheme ? 2 : 0);
    const int savedIdx = juce::jlimit(0, 3, audioProcessor.getSavedThemeId());
    if (savedIdx != curIdx)
    {
        isDarkTheme = (savedIdx & 1) != 0;
        isCyanTheme = (savedIdx & 2) != 0;
        applyTheme();
    }

    if (paramsDirty.exchange(false, std::memory_order_acq_rel))
    {
        updateSidebarReadouts();
        updateVisualizerShape();
    }

    const bool silent = audioProcessor.isAudioSilent();
    if (silent)
    {
        if (!isSilentIdle)
        {
            isSilentIdle = true;
            isSilentIdleAtomic.store(true, std::memory_order_release);
            startTimerHz(2);
        }
        return;
    }

    if (isSilentIdle)
    {
        isSilentIdle = false;
        isSilentIdleAtomic.store(false, std::memory_order_release);
        startTimerHz(60);
    }

    visualizer.pushNewAudioData();

    const int gateState = audioProcessor.getGateStateAtomic();
    if (gateState != lastGateState)
    {
        lastGateState = gateState;
        repaint();
    }
}

void SDVerbAudioProcessorEditor::rebuildSidebarDecorPath()
{
    sidebarDecorStrokePath.clear();
    sidebarDecorFillPath.clear();
    sidebarDecorSubFillPath.clear();

    const float scaleX = static_cast<float>(getWidth()) / static_cast<float>(kBaseWidth);
    const float scaleY = static_cast<float>(getHeight()) / static_cast<float>(kBaseHeight);
    const float scale  = juce::jmin(scaleX, scaleY);

    const float sbW = static_cast<float>(getWidth()) * (164.0f / static_cast<float>(kBaseWidth));

    // --- 1. Upper-right accent honeycomb + 45-deg parallel lines (clear of SD-Verb text) ---
    // v1.5.0: the cluster centre moved down/right (cy1 22 -> 30,
    // cx1 sbW-14 -> sbW-12) and the 45-deg lines start lower (6 -> 14)
    // and end higher (125 -> 118), so the decoration no longer crowds
    // the SD-Verb logo text at the top of the sidebar.
    {
        const float rTop = 13.5f * scale;
        const float cx1 = sbW - 12.0f * scaleX;
        const float cy1 = 30.0f * scaleY;
        addHexagonToPath(sidebarDecorSubFillPath, cx1, cy1, rTop * 0.72f);
        addHexagonToPath(sidebarDecorStrokePath, cx1, cy1, rTop);
        addHexagonToPath(sidebarDecorStrokePath, cx1 - rTop * 1.55f, cy1 + rTop * 0.88f, rTop * 0.56f);

        // 2 parallel 45-degree circuit lines routing down from top cluster
        for (int k = 0; k < 2; ++k)
        {
            const float off = static_cast<float>(k) * 4.0f * scale;
            sidebarDecorStrokePath.startNewSubPath(cx1 - 36.0f * scaleX, 14.0f * scaleY + off);
            sidebarDecorStrokePath.lineTo(sbW - 22.0f * scaleX - off, 14.0f * scaleY + off);
            sidebarDecorStrokePath.lineTo(sbW - 8.0f * scaleX - off, 28.0f * scaleY + off * 1.6f);
            sidebarDecorStrokePath.lineTo(sbW - 8.0f * scaleX - off, 118.0f * scaleY);
        }
    }

    // --- 2. Main Y2K Honeycomb Cluster (y = 240..360 space below GATE badge) ---
    struct HexSpec { float x; float y; float r; int style; }; // 0: double-stroke, 1: solid white, 2: solid subDecor + stroke
    const HexSpec cluster[] = {
        {  38.0f, 276.0f, 20.0f, 0 },
        {  72.0f, 295.0f, 20.0f, 1 },
        {  38.0f, 315.0f, 19.0f, 2 },
        { 104.0f, 275.0f, 15.0f, 0 },
        { 105.0f, 313.0f, 16.0f, 0 },
        {  72.0f, 334.0f, 15.0f, 1 },
        {  14.0f, 297.0f, 12.0f, 1 },
        {  16.0f, 340.0f, 11.0f, 0 },
        { 128.0f, 338.0f, 12.0f, 2 },
        { 132.0f, 250.0f, 10.0f, 0 }
    };

    for (const auto& h : cluster)
    {
        const float cx = h.x * scaleX;
        const float cy = h.y * scaleY;
        const float r  = h.r * scale;

        if (h.style == 1)
        {
            addHexagonToPath(sidebarDecorFillPath, cx, cy, r * 0.82f);
        }
        else if (h.style == 2)
        {
            addHexagonToPath(sidebarDecorSubFillPath, cx, cy, r * 0.78f);
            addHexagonToPath(sidebarDecorStrokePath, cx, cy, r);
        }
        else
        {
            addHexagonToPath(sidebarDecorStrokePath, cx, cy, r);
            addHexagonToPath(sidebarDecorStrokePath, cx, cy, r * 0.64f);
        }
    }

    // --- 3. 2 parallel 45-degree bent vector lines around lower cluster ---
    for (int k = 0; k < 2; ++k)
    {
        const float off = static_cast<float>(k) * 4.0f * scale;
        sidebarDecorStrokePath.startNewSubPath(0.0f, 246.0f * scaleY + off);
        sidebarDecorStrokePath.lineTo(28.0f * scaleX - off * 0.5f, 246.0f * scaleY + off);
        sidebarDecorStrokePath.lineTo(48.0f * scaleX - off * 0.5f, 266.0f * scaleY + off);
        sidebarDecorStrokePath.lineTo(118.0f * scaleX, 266.0f * scaleY + off);
        sidebarDecorStrokePath.lineTo(138.0f * scaleX + off * 0.5f, 246.0f * scaleY + off);
        sidebarDecorStrokePath.lineTo(sbW - 6.0f * scaleX, 246.0f * scaleY + off);

        // Lower framing bracket
        sidebarDecorStrokePath.startNewSubPath(0.0f, 355.0f * scaleY - off);
        sidebarDecorStrokePath.lineTo(86.0f * scaleX, 355.0f * scaleY - off);
        sidebarDecorStrokePath.lineTo(106.0f * scaleX + off * 0.5f, 335.0f * scaleY - off);
        sidebarDecorStrokePath.lineTo(sbW - 6.0f * scaleX, 335.0f * scaleY - off);
    }
}

void SDVerbAudioProcessorEditor::paint(juce::Graphics& g)
{
    const auto& pal = lookAndFeel.getCurrentPalette();
    const float scaleX = static_cast<float>(getWidth()) / static_cast<float>(kBaseWidth);
    const float scaleY = static_cast<float>(getHeight()) / static_cast<float>(kBaseHeight);
    const float scale  = juce::jmin(scaleX, scaleY);

    const float sidebarW = 164.0f * scaleX;
    const float visH     = static_cast<float>(kVisHeight) * scaleY;

    // 1. Main background (solid opaque baseBg)
    g.fillAll(pal.baseBg);

    // 2. Left Sidebar (solid opaque sidebarBg)
    const juce::Rectangle<float> sidebarRect(0.0f, 0.0f, sidebarW, static_cast<float>(getHeight()));
    g.setColour(pal.sidebarBg);
    g.fillRect(sidebarRect);

    // Cached Y2K honeycomb clusters & parallel lines inside sidebar (all opaque)
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(sidebarRect.toNearestInt());

        g.setColour(pal.subDecor);
        g.fillPath(sidebarDecorSubFillPath);

        g.setColour(pal.textInverted);
        g.fillPath(sidebarDecorFillPath);
        g.strokePath(sidebarDecorStrokePath, juce::PathStrokeType(juce::jmax(1.1f, 1.35f * scale)));

        // 4 vertical circular dot rings (o o o o) at right side of lower cluster
        const float dotCx = sidebarW - 14.0f * scaleX;
        const float dotStartY = 264.0f * scaleY;
        const float dotDia = 6.0f * scale;
        const float dotStep = 10.5f * scaleY;
        for (int i = 0; i < 4; ++i)
        {
            const float cy = dotStartY + static_cast<float>(i) * dotStep;
            if (i == 0)
                g.fillEllipse(dotCx - dotDia * 0.5f, cy - dotDia * 0.5f, dotDia, dotDia);
            else
                g.drawEllipse(dotCx - dotDia * 0.5f, cy - dotDia * 0.5f, dotDia, dotDia, 1.4f * scale);
        }
    }

    // Solid 2px pure-white (dark: #1E1F22) divider line inside right edge of sidebar + crisp outer edge
    // v1.5.0: the outer edge is an auxiliary line (neutral grey)
    g.setColour(pal.baseBg);
    g.fillRect(sidebarW - 4.0f * scaleX, 0.0f, 2.0f, static_cast<float>(getHeight()));
    g.setColour(pal.borderLine);
    g.fillRect(sidebarW - 1.5f, 0.0f, 1.5f, static_cast<float>(getHeight()));

    // Sidebar text: Title & Spec micro-label
    g.setColour(pal.textInverted);
    g.setFont(lookAndFeel.getHeavyFontOptions(24.0f * scaleY));
    g.drawFittedText("SD-Verb", juce::Rectangle<int>(juce::roundToInt(12.0f * scaleX), juce::roundToInt(11.0f * scaleY),
                                                     juce::roundToInt(sidebarW - 30.0f * scaleX), juce::roundToInt(30.0f * scaleY)),
                     juce::Justification::centredLeft, 1);

    g.setFont(lookAndFeel.getNumericFontOptions(10.8f * scaleY));
    g.drawFittedText("VERB & GATE", juce::Rectangle<int>(juce::roundToInt(12.0f * scaleX), juce::roundToInt(41.0f * scaleY),
                                                          juce::roundToInt(sidebarW - 24.0f * scaleX), juce::roundToInt(14.0f * scaleY)),
                     juce::Justification::centredLeft, 1);

    // Micro spec graphic line below title
    g.setColour(pal.headerBandBg);
    g.fillRect(12.0f * scaleX, 57.0f * scaleY, sidebarW - 26.0f * scaleX, 13.0f * scaleY);
    g.setColour(pal.textInverted);
    g.setFont(lookAndFeel.getNumericFontOptions(8.0f * scaleY));
    g.drawFittedText("9 MODES // ZERO LATENCY // VST3",
                     juce::Rectangle<int>(juce::roundToInt(15.0f * scaleX), juce::roundToInt(57.0f * scaleY),
                                          juce::roundToInt(sidebarW - 32.0f * scaleX), juce::roundToInt(13.0f * scaleY)),
                     juce::Justification::centredLeft, 1, 0.80f);

    // Sidebar readouts: DECAY & HOLD
    g.setColour(pal.textInverted);
    g.setFont(lookAndFeel.getNumericFontOptions(11.5f * scaleY));
    g.drawText("DECAY", juce::Rectangle<float>(12.0f * scaleX, 82.0f * scaleY, sidebarW - 24.0f * scaleX, 15.0f * scaleY),
               juce::Justification::centredLeft, false);

    g.setFont(lookAndFeel.getHeavyFontOptions(22.5f * scaleY));
    g.drawFittedText(juce::String(lastDecayVal, 2) + " s",
                     juce::Rectangle<int>(juce::roundToInt(12.0f * scaleX), juce::roundToInt(97.0f * scaleY),
                                          juce::roundToInt(sidebarW - 24.0f * scaleX), juce::roundToInt(27.0f * scaleY)),
                     juce::Justification::centredLeft, 1);

    g.setFont(lookAndFeel.getNumericFontOptions(11.5f * scaleY));
    g.drawText("HOLD", juce::Rectangle<float>(12.0f * scaleX, 136.0f * scaleY, sidebarW - 24.0f * scaleX, 15.0f * scaleY),
               juce::Justification::centredLeft, false);

    static const char* kRateNames[6] = { "1/32", "1/16", "1/8", "1/4", "1/16T", "1/8D" };
    const juce::String holdText = lastHoldSync
        ? juce::String(kRateNames[juce::jlimit(0, 5, lastHoldRateIdx)])
        : (juce::String(static_cast<int>(std::round(lastHoldVal))) + " ms");

    g.setFont(lookAndFeel.getHeavyFontOptions(22.5f * scaleY));
    g.drawFittedText(holdText,
                     juce::Rectangle<int>(juce::roundToInt(12.0f * scaleX), juce::roundToInt(151.0f * scaleY),
                                          juce::roundToInt(sidebarW - 24.0f * scaleX), juce::roundToInt(27.0f * scaleY)),
                     juce::Justification::centredLeft, 1);

    // IR name readout (CONV mode only, single line between HOLD and the GATE badge)
    if (lastAlgoIdx == 6 && lastIrName.isNotEmpty())
    {
        g.setColour(pal.textInverted);
        g.setFont(lookAndFeel.getNumericFontOptions(11.5f * scaleY));
        g.drawFittedText("IR: " + lastIrName,
                         juce::Rectangle<int>(juce::roundToInt(12.0f * scaleX), juce::roundToInt(180.0f * scaleY),
                                              juce::roundToInt(sidebarW - 24.0f * scaleX), juce::roundToInt(15.0f * scaleY)),
                         juce::Justification::centredLeft, 1, 0.80f);
    }

    // 3-State Gate Indicator Badge (opaque high contrast)
    const auto badgeRect = juce::Rectangle<float>(12.0f * scaleX, 198.0f * scaleY, sidebarW - 26.0f * scaleX, 26.0f * scaleY);
    const float badgeCorner = badgeRect.getHeight() * 0.5f;
    const auto gState = static_cast<sdverb::GateDucker::GateState>(lastGateState < 0 ? 0 : lastGateState);

    juce::String badgeText = "GATE: BYPASS";
    if (gState == sdverb::GateDucker::GateState::Open)
    {
        badgeText = "GATE: OPEN";
        g.setColour(pal.textInverted);
        g.fillRoundedRectangle(badgeRect, badgeCorner);
        g.setColour(pal.sidebarBg);
    }
    else if (gState == sdverb::GateDucker::GateState::Hold)
    {
        badgeText = "GATE: HOLD";
        g.setColour(pal.sidebarBg);
        g.fillRoundedRectangle(badgeRect, badgeCorner);
        g.setColour(pal.textInverted);
        g.drawRoundedRectangle(badgeRect, badgeCorner, 2.0f);
    }
    else if (gState == sdverb::GateDucker::GateState::Shut)
    {
        badgeText = "GATE: SHUT";
        g.setColour(pal.subDecor);
        g.fillRoundedRectangle(badgeRect, badgeCorner);
        g.setColour(pal.textMain);
        g.drawRoundedRectangle(badgeRect, badgeCorner, 1.5f);
    }
    else
    {
        // BYPASS: opaque dark band fill + pure white text
        g.setColour(pal.headerBandBg);
        g.fillRoundedRectangle(badgeRect, badgeCorner);
        g.setColour(pal.textInverted);
    }

    g.setFont(lookAndFeel.getHeavyFontOptions(10.8f * scaleY));
    g.drawFittedText(badgeText, badgeRect.reduced(5.0f * scaleX, 0.0f).toNearestInt(), juce::Justification::centred, 1);

    // 3. Area Divider Lines (solid opaque 1.5px)
    // v1.5.0: auxiliary dividers use the neutral grey (borderLine).
    // The column dividers stop at the bottom-strip divider instead of
    // running through the strip and crossing the button row.
    const float stripH = 100.0f * scaleY;
    const float stripY = static_cast<float>(getHeight()) - stripH - 12.0f * scaleY;
    g.setColour(pal.borderLine);
    g.fillRect(sidebarW, visH - 1.0f, static_cast<float>(getWidth()) - sidebarW, 1.5f);

    const float ctrlX = sidebarW;
    const float ctrlW = static_cast<float>(getWidth()) - sidebarW;
    const float colW  = ctrlW / 3.0f;

    g.fillRect(ctrlX + colW - 0.75f, visH, 1.5f, stripY - 2.0f * scaleY - visH);
    g.fillRect(ctrlX + colW * 2.0f - 0.75f, visH, 1.5f, stripY - 2.0f * scaleY - visH);

    // v1.3.0 bottom strip: divider line + "4. WET & SYNC" section header
    // band (same style as the column headers, aligned with the strip
    // controls). The header makes the strip's function readable at a
    // glance instead of 5 buttons + 7 knobs in one anonymous row.
    {
        g.fillRect(sidebarW, stripY - 2.0f * scaleY, static_cast<float>(getWidth()) - sidebarW, 1.5f);
        const auto bandRect = juce::Rectangle<float>(sidebarW + 10.0f * scaleX, stripY,
                                                     static_cast<float>(getWidth()) - sidebarW - 20.0f * scaleX,
                                                     18.0f * scaleY);
        g.setColour(pal.headerBandBg);
        g.fillRect(bandRect);
        g.setColour(pal.textInverted);
        g.setFont(lookAndFeel.getHeavyFontOptions(10.2f * scaleY));
        g.drawFittedText("4. WET & SYNC", bandRect.reduced(6.0f * scaleX, 0.0f).toNearestInt(),
                         juce::Justification::centredLeft, 1, 0.80f);
    }

    // 4. Y2K Solid-band Section Headers (height 18px scaled + white heavy text)
    const float bandH = 18.0f * scaleY;
    const float bandY = visH + 3.0f * scaleY;
    const char* colTitles[3] = { "1. SPACE CORE", "2. GATE & DUCKING", "3. TONE & MIX" };
    for (int i = 0; i < 3; ++i)
    {
        const auto bandRect = juce::Rectangle<float>(ctrlX + colW * static_cast<float>(i) + 4.0f * scaleX,
                                                     bandY,
                                                     colW - 8.0f * scaleX,
                                                     bandH);
        g.setColour(pal.headerBandBg);
        g.fillRect(bandRect);

        g.setColour(pal.textInverted);
        g.setFont(lookAndFeel.getHeavyFontOptions(10.2f * scaleY));
        g.drawFittedText(colTitles[i], bandRect.reduced(6.0f * scaleX, 0.0f).toNearestInt(),
                         juce::Justification::centredLeft, 1, 0.80f);
    }
}

void SDVerbAudioProcessorEditor::resized()
{
    rebuildSidebarDecorPath();

    const float scaleX = static_cast<float>(getWidth()) / static_cast<float>(kBaseWidth);
    const float scaleY = static_cast<float>(getHeight()) / static_cast<float>(kBaseHeight);

    const int sidebarW = juce::roundToInt(164.0f * scaleX);
    const int visH     = juce::roundToInt(static_cast<float>(kVisHeight) * scaleY);

    // Top-right Visualizer & Preset Selector (right side of scope header bar)
    visualizer.setBounds(sidebarW, 0, getWidth() - sidebarW, visH);
    {
        const float visW = static_cast<float>(getWidth() - sidebarW);
        const float visHf = static_cast<float>(visH);
        const float guideW = juce::jmin(visW * 0.30f, visHf * 0.92f);
        const int scopeRight = sidebarW + juce::roundToInt(visW - guideW - 2.0f) - 6;
        // v1.5.0: the scope badge is 120 px (was 182 px) and shrinks
        // proportionally below that at small widths, so the badge never
        // collides with MIX LOCK / A / B / preset. The formula matches
        // the badge width painted by VerbVisualizer::paintScope.
        const float badgeWf = juce::jmin(120.0f, (visW - guideW - 14.0f) * 0.32f);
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

    // Sidebar Theme buttons at bottom
    const int btnW = juce::roundToInt(64.0f * scaleX);
    const int btnH = juce::roundToInt(24.0f * scaleY);
    const int btnY = getHeight() - btnH - juce::roundToInt(15.0f * scaleY);
    lightDarkButton.setBounds(juce::roundToInt(12.0f * scaleX), btnY, btnW, btnH);
    colorThemeButton.setBounds(sidebarW - btnW - juce::roundToInt(12.0f * scaleX), btnY, btnW, btnH);

    // Bottom-right 3 Columns, 4 equal rows each (v1.5.0), shortened
    // for the v1.3.0 bottom strip (100 px, 12 px bottom margin)
    const int stripH = juce::roundToInt(100.0f * scaleY);
    const int ctrlX = sidebarW;
    const int ctrlY = visH + juce::roundToInt(25.0f * scaleY);
    const int ctrlW = getWidth() - sidebarW;
    const int ctrlH = getHeight() - ctrlY - stripH - juce::roundToInt(24.0f * scaleY);
    const int colW  = ctrlW / 3;

    auto placeKnob = [this, scaleY](LabeledKnob& k, juce::Rectangle<int> cell)
    {
        const int lblH = juce::roundToInt(13.0f * scaleY);
        k.label.setFont(lookAndFeel.getNumericFontOptions(juce::jmax(10.0f, 11.5f * scaleY)));
        k.label.setBounds(cell.removeFromTop(lblH));
        k.slider.setBounds(cell.reduced(0, juce::roundToInt(1.0f * scaleY)));
    };

    // Column 1: SPACE CORE (9-mode selector + 2x2 knobs + mode-specific
    // row 3 + v1.5.0 Diffusion row 4). All rows share one height.
    {
        auto col = juce::Rectangle<int>(ctrlX, ctrlY, colW, ctrlH).reduced(juce::roundToInt(6.0f * scaleX), 0);
        auto topBar = col.removeFromTop(juce::roundToInt(24.0f * scaleY));
        modeBox.setBounds(topBar.reduced(2, 0));
        col.removeFromTop(juce::roundToInt(4.0f * scaleY));

        const int rowH = col.getHeight() / 4;
        const int halfW = col.getWidth() / 2;
        auto row1 = col.removeFromTop(rowH);
        placeKnob(sizeKnob,         row1.removeFromLeft(halfW));
        placeKnob(decayKnob,        row1);
        auto row2 = col.removeFromTop(rowH);
        auto pdlyCell = row2.removeFromLeft(halfW);
        placeKnob(predelayKnob,     pdlyCell);
        placeKnob(predelayRateKnob, pdlyCell);
        placeKnob(dampingKnob,      row2);

        // Row 3: one mode's controls at a time (visibility in updateSidebarReadouts)
        auto row3 = col.removeFromTop(rowH);
        auto row3Left = row3.removeFromLeft(halfW);
        auto row3Right = row3;
        placeKnob(modDepthKnob,     row3Left);
        placeKnob(modRateKnob,      row3Right);
        placeKnob(shimAmountKnob,   row3Left);
        placeKnob(shimIntervalKnob, row3Right);
        // CONV: IR selector (left cell) + LOAD / REVERSE buttons (right cell)
        {
            const int lblH = juce::roundToInt(13.0f * scaleY);
            irSelectLabel.setFont(lookAndFeel.getNumericFontOptions(juce::jmax(10.0f, 11.5f * scaleY)));
            irSelectLabel.setBounds(row3Left.removeFromTop(lblH));
            irSelectBox.setBounds(row3Left.removeFromTop(juce::roundToInt(24.0f * scaleY)).reduced(2, 0));

            auto btnTop = row3Right.removeFromTop(juce::roundToInt(24.0f * scaleY));
            irLoadButton.setBounds(btnTop.reduced(2, 0));
            row3Right.removeFromTop(juce::roundToInt(4.0f * scaleY));
            auto btnBottom = row3Right.removeFromTop(juce::roundToInt(24.0f * scaleY));
            irReverseButton.setBounds(btnBottom.reduced(2, 0));
        }

        // Row 4 (v1.5.0): Diffusion, FDN cores only (hidden otherwise)
        auto row4 = col;
        placeKnob(diffusionKnob, row4.removeFromLeft(halfW));
    }

    // Column 2: GATE & DUCKING (2 toggle buttons + 4 rows of knobs).
    // All rows share one height; v1.5.0 row 4 is the Tail Mode combo.
    {
        auto col = juce::Rectangle<int>(ctrlX + colW, ctrlY, colW, ctrlH).reduced(juce::roundToInt(6.0f * scaleX), 0);
        auto topBar = col.removeFromTop(juce::roundToInt(24.0f * scaleY));
        const int halfBtnW = topBar.getWidth() / 2;
        gateActiveButton.setBounds(topBar.removeFromLeft(halfBtnW).reduced(2, 0));
        holdSyncButton.setBounds(topBar.reduced(2, 0));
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
        // Row 4 (v1.5.0): Tail Mode, full-width combo, vertically centred
        auto row4 = col;
        const int comboH = juce::roundToInt(24.0f * scaleY);
        row4.removeFromTop((row4.getHeight() - comboH) / 2);
        tailModeBox.setBounds(row4.removeFromTop(comboH).reduced(2, 0));
    }

    // Column 3: TONE & MIX (2 toggle buttons + 4 rows of knobs).
    // All rows share one height; v1.5.0 row 4 is Band Decay, three across.
    {
        auto col = juce::Rectangle<int>(ctrlX + colW * 2, ctrlY, colW, ctrlH).reduced(juce::roundToInt(6.0f * scaleX), 0);
        auto topBar = col.removeFromTop(juce::roundToInt(24.0f * scaleY));
        const int halfBtnW = topBar.getWidth() / 2;
        pdlySyncButton.setBounds(topBar.removeFromLeft(halfBtnW).reduced(2, 0));
        lofiButton.setBounds(topBar.reduced(2, 0));
        col.removeFromTop(juce::roundToInt(4.0f * scaleY));

        const int rowH = col.getHeight() / 4;
        const int halfW = col.getWidth() / 2;
        auto row1 = col.removeFromTop(rowH);
        placeKnob(lowCutKnob,  row1.removeFromLeft(halfW));
        placeKnob(highCutKnob, row1);
        auto row2 = col.removeFromTop(rowH);
        placeKnob(widthKnob,   row2.removeFromLeft(halfW));
        placeKnob(mixKnob,     row2);
        // Row 3 (v1.4.0): output gain + ER balance
        auto row3 = col.removeFromTop(rowH);
        placeKnob(outGainKnob,   row3.removeFromLeft(halfW));
        placeKnob(erBalanceKnob, row3);
        // Row 4 (v1.5.0): band Decay, three across, FDN cores only
        auto row4 = col;
        const int thirdW = row4.getWidth() / 3;
        placeKnob(decayLowKnob,  row4.removeFromLeft(thirdW));
        placeKnob(decayMidKnob,  row4.removeFromLeft(thirdW));
        placeKnob(decayHighKnob, row4);
    }

    // v1.3.0 bottom strip: "4. WET & SYNC" section header (painted) +
    // buttons row + knobs. v1.5.0: 100 px high, 12 px bottom margin,
    // 10 px right margin (was 112 px / 6 px / 4 px: the LIMIT button
    // touched the frame and the knob values sat on the bottom edge).
    {
        const int stripY = getHeight() - stripH - juce::roundToInt(12.0f * scaleY);
        auto strip = juce::Rectangle<int>(sidebarW, stripY, getWidth() - sidebarW, stripH)
                         .reduced(juce::roundToInt(10.0f * scaleX), 0);
        strip.removeFromTop(juce::roundToInt(18.0f * scaleY)); // header band (painted in paint())
        auto btnRow = strip.removeFromTop(juce::roundToInt(24.0f * scaleY));
        const int fifthW = btnRow.getWidth() / 5;
        freezeButton.setBounds(btnRow.removeFromLeft(fifthW).reduced(2, 0));
        decaySyncButton.setBounds(btnRow.removeFromLeft(fifthW).reduced(2, 0));
        bpmHostButton.setBounds(btnRow.removeFromLeft(fifthW).reduced(2, 0));
        duckModeBox.setBounds(btnRow.removeFromLeft(fifthW).reduced(2, 0));
        outLimitButton.setBounds(btnRow.reduced(2, 0));
        strip.removeFromTop(juce::roundToInt(4.0f * scaleY));

        const int knobW = strip.getWidth() / 7;
        placeKnob(bpmManualKnob, strip.removeFromLeft(knobW));
        placeKnob(wetHpfKnob,    strip.removeFromLeft(knobW));
        placeKnob(wetLpfKnob,    strip.removeFromLeft(knobW));
        placeKnob(wetMidKnob,    strip.removeFromLeft(knobW));
        placeKnob(erAmountKnob,  strip.removeFromLeft(knobW));
        placeKnob(lrDelayKnob,   strip.removeFromLeft(knobW));
        placeKnob(erSizeKnob,    strip);
    }
}
