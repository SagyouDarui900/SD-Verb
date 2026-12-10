#include "PluginEditor.h"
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
    float sidebarW = 164.0f, mainX = 164.0f, mainW = 556.0f;
    float visH = 152.0f, stripH = 100.0f, stripY = 448.0f;
    float ctrlX = 164.0f, ctrlW = 556.0f, colW = 0.0f;
    float bandY = 0.0f, bandH = 18.0f;
};

inline Layout computeLayout(int width, int height)
{
    Layout l;
    l.sc = std::min(width / 720.0f, height / 560.0f);
    l.ox = (width - 720.0f * l.sc) * 0.5f;
    l.oy = (height - 560.0f * l.sc) * 0.5f;
    l.sidebarW *= l.sc; l.mainX = l.ox + l.sidebarW; l.mainW *= l.sc;
    l.visH *= l.sc; l.stripH *= l.sc;
    l.stripY = l.oy + 560.0f * l.sc - l.stripH - 12.0f * l.sc;
    l.ctrlX = l.mainX; l.ctrlW = l.mainW; l.colW = l.ctrlW / 3.0f;
    l.bandY = l.oy + l.visH + 3.0f * l.sc; l.bandH *= l.sc;
    return l;
}

// Chamfered rectangle: top-right corner cut at 45 degrees (Y2K header shape,
// same as SD-EQ v1.1.3).
inline void drawChamferedRect(juce::Graphics& g, float x, float y, float w, float h, float ch)
{
    juce::Path p;
    p.startNewSubPath(x, y);
    p.lineTo(x + w - ch, y);
    p.lineTo(x + w, y + ch);
    p.lineTo(x + w, y + h);
    p.lineTo(x, y + h);
    p.closeSubPath();
    g.fillPath(p);
}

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
    setupKnob(wetMidKnob, "wet_mid", "WET 500 Hz",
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
    knob.label.setFont(lookAndFeel.monoFont(11.5f));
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
    // Fixed Light / Orange palette (same values as SD-EQ v1.1.3): this
    // only applies the palette colours to the labels, sliders and
    // combos. There is no theme switching any more.
    const auto& pal = lookAndFeel.palette();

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

    const Layout L = computeLayout(getWidth(), getHeight());
    const float sc = L.sc;
    const float ox = L.ox, oy = L.oy;

    auto addChamferedLoop = [](juce::Path& path, float x, float y, float w, float h, float ch)
    {
        path.startNewSubPath(x, y);
        path.lineTo(x + w - ch, y);
        path.lineTo(x + w, y + ch);
        path.lineTo(x + w, y + h - ch);
        path.lineTo(x + w - ch, y + h);
        path.lineTo(x + ch, y + h);
        path.lineTo(x, y + h - ch);
        path.lineTo(x, y + ch);
        path.closeSubPath();
    };
    auto addVia = [](juce::Path& path, float cx, float cy, float r)
    {
        path.addEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
    };

    // --- Zone A: small chamfered feedback loop, top-right of the sidebar.
    // The title ("SD-Verb", ~112 px wide from x12 at 20 pt) and the
    // subtitle end well left of x134, so the loop stays clear of the text.
    {
        const float lx = ox + 134.0f * sc, ly = oy + 10.0f * sc;
        const float lw = 26.0f * sc, lh = 26.0f * sc;
        addChamferedLoop(sidebarDecorStrokePath, lx, ly, lw, lh, 6.0f * sc);
        // Tap: short vertical drop from the loop with a terminal via.
        const float tx = lx + lw * 0.5f;
        sidebarDecorStrokePath.startNewSubPath(tx, ly + lh);
        sidebarDecorStrokePath.lineTo(tx, ly + lh + 8.0f * sc);
        addVia(sidebarDecorFillPath, tx, ly + lh + 8.0f * sc, 1.8f * sc);
    }

    // --- Zone B: FDN feedback loop (chamfered rectangle, y240..544) with
    // three 45-degree taps, enclosing the diffusion honeycomb cluster.
    // The loop runs from the output side (bottom) back to the input side
    // (top): output -> 45-degree fold -> return.
    {
        const float lx = ox + 10.0f * sc, ly = oy + 240.0f * sc;
        const float lw = 144.0f * sc, lh = 304.0f * sc;
        addChamferedLoop(sidebarDecorStrokePath, lx, ly, lw, lh, 10.0f * sc);

        // Tap 1: top edge, 45 degrees up-left.
        sidebarDecorStrokePath.startNewSubPath(ox + 56.0f * sc, ly);
        sidebarDecorStrokePath.lineTo(ox + 48.0f * sc, ly - 8.0f * sc);
        addVia(sidebarDecorFillPath, ox + 48.0f * sc, ly - 8.0f * sc, 1.8f * sc);
        // Tap 2: right edge, 45 degrees up-left (inward).
        sidebarDecorStrokePath.startNewSubPath(lx + lw, oy + 400.0f * sc);
        sidebarDecorStrokePath.lineTo(lx + lw - 8.0f * sc, oy + 392.0f * sc);
        addVia(sidebarDecorFillPath, lx + lw - 8.0f * sc, oy + 392.0f * sc, 1.8f * sc);
        // Tap 3: bottom edge, 45 degrees up-right (inward).
        sidebarDecorStrokePath.startNewSubPath(ox + 108.0f * sc, ly + lh);
        sidebarDecorStrokePath.lineTo(ox + 116.0f * sc, ly + lh - 8.0f * sc);
        addVia(sidebarDecorFillPath, ox + 116.0f * sc, ly + lh - 8.0f * sc, 1.8f * sc);
    }

    // --- Zone B honeycomb: radial cluster from the large filled hexagon
    // at the lower left, shrinking 16 -> 12 -> 9 -> 6 px towards the
    // upper right and moving from filled to thin outline.
    struct HexSpec { float x; float y; float r; bool filled; };
    const HexSpec cluster[] = {
        {  30.0f, 516.0f, 16.0f, true  },
        {  60.0f, 484.0f, 12.0f, true  },
        {  88.0f, 454.0f,  9.0f, false },
        { 114.0f, 426.0f,  6.0f, false },
        {  62.0f, 520.0f,  9.0f, false },
        {  94.0f, 492.0f,  6.0f, false },
        {  32.0f, 470.0f,  9.0f, false },
    };

    for (const auto& h : cluster)
    {
        const float cx = ox + h.x * sc;
        const float cy = oy + h.y * sc;
        const float r  = h.r * sc;
        if (h.filled)
            addHexagonToPath(sidebarDecorFillPath, cx, cy, r * 0.82f);
        else
            addHexagonToPath(sidebarDecorStrokePath, cx, cy, r);
    }
}

void SDVerbAudioProcessorEditor::rebuildMainDecorPath()
{
    mainDecorStrokePath.clear();

    const Layout L = computeLayout(getWidth(), getHeight());
    const float sc = L.sc;
    const float yTop = L.bandY + L.bandH + 4.0f * sc;
    const float yBot = L.stripY - 4.0f * sc;

    // Zone C: loop-like auxiliary wiring in the left/right gutters of the
    // main area, from below the column headers down to the "4. WET &
    // SYNC" strip boundary. 45-degree jogs at both ends, 1.0 px stroke.
    // Each gutter is 6 px wide (sidebar boundary .. column content),
    // so the wires stay clear of every control, label and graph.
    auto addGutterWire = [&](float xCentre)
    {
        const float jog = 2.0f * sc;
        mainDecorStrokePath.startNewSubPath(xCentre - jog, yTop);
        mainDecorStrokePath.lineTo(xCentre + jog, yTop + 4.0f * sc);
        mainDecorStrokePath.lineTo(xCentre + jog, yBot - 4.0f * sc);
        mainDecorStrokePath.lineTo(xCentre - jog, yBot);
    };
    addGutterWire(L.mainX + 3.0f * sc);
    addGutterWire(L.ox + 720.0f * sc - 3.0f * sc);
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

    // Cached FDN feedback-loop + honeycomb decor (subDecor strokes and
    // textInverted fills only; no other colours in the sidebar).
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(sidebarRect.toNearestInt());

        g.setColour(pal.textInverted);
        g.fillPath(sidebarDecorFillPath);
        g.setColour(pal.subDecor);
        g.strokePath(sidebarDecorStrokePath, juce::PathStrokeType(juce::jmax(1.0f, 1.2f * sc)));
    }

    // Sidebar boundary, SD-EQ style: textMain 2 px line with a
    // mainAccent via at each end.
    g.setColour(pal.textMain);
    g.fillRect(mainX - 2.0f * sc, oy, 2.0f * sc, 560.0f * sc);
    g.setColour(pal.mainAccent);
    g.fillEllipse(mainX - 2.8f * sc, oy + 2.2f * sc, 3.6f * sc, 3.6f * sc);
    g.fillEllipse(mainX - 2.8f * sc, oy + 554.2f * sc, 3.6f * sc, 3.6f * sc);

    // Sidebar text: Title & Subtitle
    g.setColour(pal.textInverted);
    g.setFont(lookAndFeel.displayFont(20.0f * sc));
    g.drawFittedText("SD-Verb", juce::Rectangle<int>(juce::roundToInt(ox + 12.0f * sc), juce::roundToInt(oy + 11.0f * sc),
                                                     juce::roundToInt(sbW - 36.0f * sc), juce::roundToInt(30.0f * sc)),
                     juce::Justification::centredLeft, 1);

    g.setFont(lookAndFeel.monoFont(10.5f * sc));
    g.drawFittedText("VERB & GATE", juce::Rectangle<int>(juce::roundToInt(ox + 12.0f * sc), juce::roundToInt(oy + 41.0f * sc),
                                                          juce::roundToInt(sbW - 24.0f * sc), juce::roundToInt(14.0f * sc)),
                     juce::Justification::centredLeft, 1);

    // Micro spec tag: headerBandBg band, mono 10.5 pt
    g.setColour(pal.headerBandBg);
    g.fillRect(ox + 12.0f * sc, oy + 57.0f * sc, sbW - 26.0f * sc, 14.0f * sc);
    g.setColour(pal.textInverted);
    g.setFont(lookAndFeel.monoFont(10.5f * sc));
    g.drawFittedText("9 MODES // ZERO LATENCY",
                     juce::Rectangle<int>(juce::roundToInt(ox + 15.0f * sc), juce::roundToInt(oy + 57.0f * sc),
                                          juce::roundToInt(sbW - 32.0f * sc), juce::roundToInt(14.0f * sc)),
                     juce::Justification::centredLeft, 1, 0.85f);

    // Sidebar readouts: DECAY & HOLD (heading mono 10.5 pt, value display 18 pt)
    g.setColour(pal.textInverted);
    g.setFont(lookAndFeel.monoFont(10.5f * sc));
    g.drawText("DECAY", juce::Rectangle<float>(ox + 12.0f * sc, oy + 82.0f * sc, sbW - 24.0f * sc, 15.0f * sc),
               juce::Justification::centredLeft, false);

    g.setFont(lookAndFeel.displayFont(18.0f * sc));
    g.drawFittedText(juce::String(lastDecayVal, 2) + " s",
                     juce::Rectangle<int>(juce::roundToInt(ox + 12.0f * sc), juce::roundToInt(oy + 97.0f * sc),
                                          juce::roundToInt(sbW - 24.0f * sc), juce::roundToInt(27.0f * sc)),
                     juce::Justification::centredLeft, 1);

    g.setFont(lookAndFeel.monoFont(10.5f * sc));
    g.drawText("HOLD", juce::Rectangle<float>(ox + 12.0f * sc, oy + 136.0f * sc, sbW - 24.0f * sc, 15.0f * sc),
               juce::Justification::centredLeft, false);

    static const char* kRateNames[6] = { "1/32", "1/16", "1/8", "1/4", "1/16T", "1/8D" };
    const juce::String holdText = lastHoldSync
        ? juce::String(kRateNames[juce::jlimit(0, 5, lastHoldRateIdx)])
        : (juce::String(static_cast<int>(std::round(lastHoldVal))) + " ms");

    g.setFont(lookAndFeel.displayFont(18.0f * sc));
    g.drawFittedText(holdText,
                     juce::Rectangle<int>(juce::roundToInt(ox + 12.0f * sc), juce::roundToInt(oy + 151.0f * sc),
                                          juce::roundToInt(sbW - 24.0f * sc), juce::roundToInt(27.0f * sc)),
                     juce::Justification::centredLeft, 1);

    // IR name readout (CONV mode only, single line between HOLD and the GATE badge)
    if (lastAlgoIdx == 6 && lastIrName.isNotEmpty())
    {
        g.setColour(pal.textInverted);
        g.setFont(lookAndFeel.monoFont(10.5f * sc));
        g.drawFittedText("IR: " + lastIrName,
                         juce::Rectangle<int>(juce::roundToInt(ox + 12.0f * sc), juce::roundToInt(oy + 180.0f * sc),
                                              juce::roundToInt(sbW - 24.0f * sc), juce::roundToInt(15.0f * sc)),
                         juce::Justification::centredLeft, 1, 0.80f);
    }

    // 3-State Gate Indicator Badge (opaque high contrast)
    const auto badgeRect = juce::Rectangle<float>(ox + 12.0f * sc, oy + 198.0f * sc, sbW - 26.0f * sc, 26.0f * sc);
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

    g.setFont(lookAndFeel.displayFont(10.5f * sc));
    g.drawFittedText(badgeText, badgeRect.reduced(5.0f * sc, 0.0f).toNearestInt(), juce::Justification::centred, 1);

    // 3. Area Divider Lines (solid opaque 1.5px, auxiliary neutral grey)
    // The column dividers stop at the bottom-strip divider instead of
    // running through the strip and crossing the button row.
    const float stripY = L.stripY;
    g.setColour(pal.borderLine);
    g.fillRect(mainX, oy + visH - 1.0f, L.mainW, 1.5f);

    const float ctrlX = L.ctrlX;
    const float colW  = L.colW;

    g.fillRect(ctrlX + colW - 0.75f, oy + visH, 1.5f, stripY - 2.0f * sc - (oy + visH));
    g.fillRect(ctrlX + colW * 2.0f - 0.75f, oy + visH, 1.5f, stripY - 2.0f * sc - (oy + visH));

    // Zone C: auxiliary loop wiring in the left/right gutters.
    g.setColour(pal.borderLine);
    g.strokePath(mainDecorStrokePath, juce::PathStrokeType(juce::jmax(0.8f, 1.0f * sc)));

    // v1.3.0 bottom strip: divider line + "4. WET & SYNC" section header
    // band (chamfered, same style as the column headers).
    {
        g.fillRect(mainX, stripY - 2.0f * sc, L.mainW, 1.5f);
        const auto bandRect = juce::Rectangle<float>(mainX + 10.0f * sc, stripY,
                                                     L.mainW - 20.0f * sc,
                                                     18.0f * sc);
        g.setColour(pal.headerBandBg);
        drawChamferedRect(g, bandRect.getX(), bandRect.getY(), bandRect.getWidth(), bandRect.getHeight(), 6.0f * sc);
        g.setColour(pal.textInverted);
        g.setFont(lookAndFeel.displayFont(10.5f * sc));
        g.drawFittedText("4. WET & SYNC", bandRect.reduced(6.0f * sc, 0.0f).toNearestInt(),
                         juce::Justification::centredLeft, 1, 0.80f);
    }

    // 4. Y2K chamfered Section Headers (height 18px scaled + white display text)
    const float bandH = L.bandH;
    const float bandY = L.bandY;
    const char* colTitles[3] = { "1. SPACE CORE", "2. GATE & DUCKING", "3. TONE & MIX" };
    for (int i = 0; i < 3; ++i)
    {
        const auto bandRect = juce::Rectangle<float>(ctrlX + colW * static_cast<float>(i) + 4.0f * sc,
                                                     bandY,
                                                     colW - 8.0f * sc,
                                                     bandH);
        g.setColour(pal.headerBandBg);
        drawChamferedRect(g, bandRect.getX(), bandRect.getY(), bandRect.getWidth(), bandRect.getHeight(), 6.0f * sc);

        g.setColour(pal.textInverted);
        g.setFont(lookAndFeel.displayFont(10.5f * sc));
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

    // Bottom-right 3 Columns, 4 equal rows each (v1.5.0), shortened
    // for the v1.3.0 bottom strip (100 px, 12 px bottom margin).
    // The sidebar bottom is decor / whitespace now (no theme buttons).
    const int stripH = juce::roundToInt(L.stripH);
    const int ctrlX = sidebarW;
    const int ctrlY = visH + juce::roundToInt(25.0f * scaleY);
    const int ctrlW = getWidth() - sidebarW;
    const int ctrlH = getHeight() - ctrlY - stripH - juce::roundToInt(24.0f * scaleY);
    const int colW  = ctrlW / 3;

    auto placeKnob = [this, scaleY](LabeledKnob& k, juce::Rectangle<int> cell)
    {
        const int lblH = juce::roundToInt(13.0f * scaleY);
        k.label.setFont(lookAndFeel.monoFont(juce::jmax(10.0f, 11.5f * scaleY)));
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
            irSelectLabel.setFont(lookAndFeel.monoFont(juce::jmax(10.0f, 11.5f * scaleY)));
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
