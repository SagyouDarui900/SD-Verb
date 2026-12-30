#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <functional>
#include "PluginProcessor.h"
#include "ui/RetroLookAndFeel.h"
#include "ui/VerbVisualizer.h"

namespace sdverb
{

/**
 * Custom rotary slider, same drag handling as SD-Tune / SD-Duck.
 * The value is tracked incrementally (accumulatedNorm + per-event
 * delta) instead of through juce::Slider's drag-start mapping, so
 * pressing or releasing Shift mid-drag changes only the sensitivity
 * of the following movement and never makes the value jump.
 *  - Left drag: normal sensitivity (250 px sweep)
 *  - Shift + Drag: fine adjustment (2500 px sweep, 10x finer)
 *  - Double-click / Ctrl + Click: reset to default value
 *  - Shift + Double-click / Alt + Click: inline text entry without resetting value
 *  - Right-click: suppresses accidental knob drag so host context menu opens cleanly
 *    (the editor opens the menu in mouseUp; right-clicks on the value
 *    text box are skipped there and stay with text editing)
 */
class RetroSlider : public juce::Slider
{
public:
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isAltDown())
        {
            showTextBox();
            return;
        }
        if (e.mods.isPopupMenu())
            return;

        if (e.mods.isCtrlDown() && isDoubleClickReturnEnabled())
        {
            startedDragging();
            setValue(getDoubleClickReturnValue(), juce::sendNotificationSync);
            stoppedDragging();
            wasCtrlReset = true;
            return;
        }

        wasCtrlReset = false;
        accumulatedNorm = valueToProportionOfLength(getValue());
        lastDragPos = e.position;
        juce::Slider::mouseDown(e);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!isEnabled() || e.mods.isPopupMenu() || e.mods.isAltDown() || e.mods.isCtrlDown())
        {
            lastDragPos = e.position;
            return;
        }

        const float dx = e.position.x - lastDragPos.x;
        const float dy = lastDragPos.y - e.position.y;
        lastDragPos = e.position;

        // Shift = 10x finer drag (250 -> 2500 px per full range), the
        // same sensitivities as before; only the increment changes.
        const double pixelsPerFullSweep = e.mods.isShiftDown() ? 2500.0 : 250.0;
        const double deltaNorm = static_cast<double>(dx + dy) / pixelsPerFullSweep;
        accumulatedNorm = juce::jlimit(0.0, 1.0, accumulatedNorm + deltaNorm);
        setValue(snapValue(proportionOfLengthToValue(accumulatedNorm), notDragging),
                 juce::sendNotificationSync);
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (e.mods.isShiftDown())
        {
            showTextBox();
            return;
        }
        juce::Slider::mouseDoubleClick(e);
        accumulatedNorm = valueToProportionOfLength(getValue());
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            // Ensure JUCE closes any active drag/change gesture even if a
            // popup button is released during a left drag.
            juce::Slider::mouseUp(e);
            return;
        }

        if (wasCtrlReset)
        {
            wasCtrlReset = false;
            return;
        }

        juce::Slider::mouseUp(e);
    }

private:
    juce::Point<float> lastDragPos {};
    double accumulatedNorm = 0.0;
    bool wasCtrlReset = false;
};

} // namespace sdverb

class SDVerbAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer,
                                   private juce::AudioProcessorValueTreeState::Listener
{
public:
    explicit SDVerbAudioProcessorEditor(SDVerbAudioProcessor&);
    ~SDVerbAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct LabeledKnob
    {
        sdverb::RetroSlider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void timerCallback() override;
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void mouseUp(const juce::MouseEvent& event) override;

    void setupKnob(LabeledKnob& knob, const juce::String& paramId, const juce::String& name,
                   std::function<juce::String(double)> textFormatter = nullptr,
                   std::function<double(const juce::String&)> textParser = nullptr);
    void updateSidebarReadouts();
    void updateVisualizerShape();
    void applyTheme();
    void rebuildSidebarDecorPath();
    void rebuildMainDecorPath();

    SDVerbAudioProcessor& audioProcessor;
    sdverb::RetroLookAndFeel lookAndFeel;
    sdverb::VerbVisualizer visualizer;
    juce::ComboBox presetBox;
    int lastPresetIdx = -1;

    // Mix lock (in the visualizer header, left of the preset selector).
    // The slots live in the processor; the buttons only call
    // store/recall, mirroring SD-Blast. Fixed Light / Orange palette:
    // there are no theme buttons any more.
    juce::TextButton abAButton { "A" };
    juce::TextButton abBButton { "B" };
    juce::TextButton mixLockButton { "MIX LOCK" };
    int lastAbSlot = 0;
    bool lastMixLock = false;

    // Column 1: SPACE CORE (9-mode selector + 2x2 knobs + packed
    // mode / diffusion rows; row count depends on the mode)
    juce::ComboBox modeBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAttachment;
    LabeledKnob sizeKnob, decayKnob, predelayKnob, predelayRateKnob, dampingKnob;
    // Mode-specific row (shown only in their mode)
    LabeledKnob modDepthKnob, modRateKnob, shimAmountKnob, shimIntervalKnob;
    // v1.5.0 Diffusion (FDN cores only: DENSE / PLATE / MOD /
    // SHIMMER / CHAMBER / ROOM; packed into row 3 or 4)
    LabeledKnob diffusionKnob;
    // v1.6.2 (S-2): Nonlin Hold (column 1, Diffusion row right
    // half; FDN cores only, shown only when tail mode is NONLIN)
    LabeledKnob nonlinHoldKnob;
    juce::Label irSelectLabel;
    juce::ComboBox irSelectBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> irSelectAttachment;
    juce::TextButton irLoadButton { "LOAD IR" };
    juce::TextButton irReverseButton { "REVERSE: OFF" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> irReverseAttachment;
    std::unique_ptr<juce::FileChooser> irFileChooser;

    // Column 2: GATE & DUCKING
    juce::TextButton gateActiveButton { "GATE OFF" };
    juce::TextButton holdSyncButton   { "SYNC: OFF" };
    LabeledKnob gateThreshKnob, gateHoldKnob, gateRateKnob, gateRelKnob, duckingKnob;
    // v1.4.0 ducking parameters (row 3, three across)
    LabeledKnob duckThreshKnob, duckRatioKnob, duckReleaseKnob;
    // v1.5.0 Tail Mode (row 4, combo: NORMAL / SWELL / NONLIN)
    // Audit fix (P1): the row is shared with the trigger source
    // combo (Internal = dry input, External = sidechain bus 3/4).
    juce::ComboBox tailModeBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> tailModeAttachment;
    juce::ComboBox trigSourceBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> trigSourceAttachment;

    // Column 3: TONE & MIX
    juce::TextButton pdlySyncButton   { "PDLY: OFF" };
    juce::TextButton lofiButton       { "LO-FI: OFF" };
    LabeledKnob lowCutKnob, highCutKnob, widthKnob, mixKnob;
    // v1.4.0 output / ER parameters (row 3)
    LabeledKnob outGainKnob, erBalanceKnob;
    // v1.5.0 Band Decay (three across; FDN cores only, packed row)
    LabeledKnob decayLowKnob, decayMidKnob, decayHighKnob;

    // v1.3.0 bottom strip: WET & SYNC
    juce::TextButton freezeButton    { "FREEZE: OFF" };
    // v1.6.2 (S-C1a): "D-SYNC: OFF" so it is not confused with the
    // Gate Hold sync button ("SYNC: OFF") shown at the same time.
    // Shortened from "DECAY: SYNC OFF" (v1.6.2 S-C1) so the Decay
    // Rate combo fits beside it in the button row.
    juce::TextButton decaySyncButton { "D-SYNC: OFF" };
    juce::TextButton bpmHostButton   { "BPM: HOST" };
    juce::ComboBox duckModeBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> duckModeAttachment;
    // v1.6.2 (S-C1): Decay Rate combo, in the button row next to the
    // Decay Sync button (the rate the sync follows).
    juce::ComboBox decayRateBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> decayRateAttachment;
    LabeledKnob bpmManualKnob, wetHpfKnob, wetLpfKnob, wetMidKnob, wetMidFreqKnob, erAmountKnob, lrDelayKnob;
    // v1.4.0: ER size (bottom strip) and output limiter toggle (button row)
    LabeledKnob erSizeKnob;
    juce::TextButton outLimitButton { "LIMIT: ON" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> outLimitAttachment;

    // Button attachments
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> gateActiveAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> holdSyncAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> pdlySyncAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> lofiAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> freezeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> decaySyncAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bpmHostAttachment;

    // Cached decor paths (rebuilt in resized() only, never in paint()),
    // grouped by stroke width / colour layer (widths are the
    // sd::ui::kLineMain / kLineMid / kLineSub hierarchy):
    //  - main frame: main-width textInverted (Zone A/B outer FDN loop)
    //  - aux frame: auxiliary-width subDecor (parallel inner frames,
    //    gusset inner triangles, partial inner frame)
    //  - taps: mid-width textInverted branch lines, vias filled
    //  - gussets: auxiliary-width textInverted outer triangles
    //  - honeycomb cells: subDecor accent / textInverted fills,
    //    textInverted outlines and mainAccent inner frames on
    //    every cell (no dark fills)
    //  - main area Zone C gutter wiring: auxiliary-width borderLine
    juce::Path decorMainFramePath;
    juce::Path decorAuxFramePath;
    juce::Path decorTapPath;
    juce::Path decorViaFillPath;
    juce::Path decorGussetPath;
    juce::Path decorAccentCellFillPath;
    juce::Path decorLightCellFillPath;
    juce::Path decorAccentCellOutlinePath;
    juce::Path decorLightCellOutlinePath;
    juce::Path decorCellInnerPath;
    juce::Path mainDecorStrokePath;
    // Stepped fade vias in the sidebar loop (first centre cached
    // here in device coordinates; spacing is in base pixels and
    // sd::ui::drawFadeVias applies the scale and alpha steps).
    juce::Point<float> decorFadeViaFirst;
    float decorFadeViaSpacing = 11.0f;

    // Cached state for sidebar redraw optimization
    int lastGateState = -1;
    float lastDecayVal = -1.0f;
    float lastHoldVal = -1.0f;
    int lastHoldRateIdx = -1;
    bool lastHoldSync = false;
    int lastAlgoIdx = -1;
    juce::String lastIrName;
    bool isSilentIdle = false;
    // Audit fix (P0): the saved user IR file is missing (see
    // updateSidebarReadouts / paint). The path is the missing file.
    bool lastUserIrMissing = false;
    juce::String lastMissingIrPath;
    // v1.6.2 (F2): the SHIMMER knob label reads "SHIMMER OFF" while
    // the stability cap has squeezed the effective gain below
    // audibility (see updateSidebarReadouts).
    bool lastShimSkipped = false;
    // v1.6.2 (F5): the trigger combo reads "TRIG: EXT (INT)" while
    // External falls back to the dry input (no sidechain connected).
    bool lastExtTrigFallback = false;

    // Set from parameterChanged() (possibly the audio thread during
    // automation playback), consumed by timerCallback(). Atomic flag
    // only: no message posting from the parameter callback.
    std::atomic<bool> paramsDirty { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SDVerbAudioProcessorEditor)
};
