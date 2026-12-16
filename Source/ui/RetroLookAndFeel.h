#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <BinaryData.h>

#include "SDCommonUI.h"

namespace sdverb
{

// The palette, pixel snapping, decoration geometry helpers and knob
// drawing shared by all five SD-Series plug-ins live in SDCommonUI.h
// (namespace sd::ui, synced from the SDCommonUI.h master copy; do
// not edit the copy in this repository). This file keeps only the
// SD-Verb-specific parts: the embedded typefaces and the button /
// combo / popup drawing.

/**
 * Y2K high-contrast opaque vector LookAndFeel, same drawing rules as
 * the other SD-Series plug-ins:
 *  - Fixed Light / Orange palette (sd::ui::kPalette), no theme switching
 *  - Display font Audiowide, mono font Share Tech Mono
 *  - Rotary: sd::ui::drawKnob (9 outer dots, 270-degree sweep,
 *    centre snapped to a pixel centre, all small dimensions scale
 *    with the limiting knob dimension)
 *  - Buttons: rounded corners, ON = accent fill + textMain text
 *    (white on the orange accent is only 2.33:1), OFF = base fill +
 *    accent outline; darkStyle buttons use textMain as the accent
 *    and keep inverted text on the dark fill. Single-shot action
 *    buttons (component property "singleShot") are always base fill
 *    + accent outline with a triangle marker in the top-right
 *    corner, so they read differently from state toggles
 *  - Combo boxes: 4.5-ish rounded corners (0.28 * height), textMain
 *    outline, triangle arrow
 */
class RetroLookAndFeel : public juce::LookAndFeel_V4
{
public:
    RetroLookAndFeel()
    {
        displayTypeface = juce::Typeface::createSystemTypefaceFor(
            BinaryData::AudiowideRegular_ttf, BinaryData::AudiowideRegular_ttfSize);
        monoTypeface = juce::Typeface::createSystemTypefaceFor(
            BinaryData::ShareTechMonoRegular_ttf, BinaryData::ShareTechMonoRegular_ttfSize);

        setColour(juce::ComboBox::backgroundColourId, sd::ui::kPalette.baseBg);
        setColour(juce::ComboBox::textColourId, sd::ui::kPalette.textMain);
        setColour(juce::ComboBox::outlineColourId, sd::ui::kPalette.textMain);
        setColour(juce::ComboBox::arrowColourId, sd::ui::kPalette.textMain);

        setColour(juce::PopupMenu::backgroundColourId, sd::ui::kPalette.baseBg);
        setColour(juce::PopupMenu::textColourId, sd::ui::kPalette.textMain);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, sd::ui::kPalette.mainAccent);
        // textMain, not white: white on mainAccent is 2.33:1.
        setColour(juce::PopupMenu::highlightedTextColourId, sd::ui::kPalette.textMain);
    }

    const sd::ui::ThemePalette& palette() const noexcept { return sd::ui::kPalette; }
    // Kept for the existing call sites in the editor / visualizer.
    const sd::ui::ThemePalette& getCurrentPalette() const noexcept { return sd::ui::kPalette; }

    // Uniform editor scale (720x560 canvas = 1.0), set from resized().
    // Component heights alone cannot tell the base size from the scale,
    // and the text-size / corner-radius caps below are defined at
    // scale 1.
    void setUiScale(float sc) noexcept { uiScale = juce::jmax(0.1f, sc); }

    juce::Font displayFont(float height) const
    {
        return juce::Font(juce::FontOptions(displayTypeface).withHeight(height));
    }

    juce::Font monoFont(float height) const
    {
        return juce::Font(juce::FontOptions(monoTypeface).withHeight(height));
    }

    juce::Font getLabelFont(juce::Label& label) override
    {
        if (dynamic_cast<juce::Slider*>(label.getParentComponent()) != nullptr)
        {
            const float h = juce::jmax(12.5f, static_cast<float>(label.getHeight()) * 0.85f);
            return monoFont(h);
        }
        return juce::LookAndFeel_V4::getLabelFont(label);
    }

    juce::Font getComboBoxFont(juce::ComboBox& cb) override
    {
        // Capped like button text: at height 24 the uncapped 0.68 factor
        // gave 16.3 pt, which ellipsized "DUCK: SINGLE" in the bottom
        // strip combo.
        return monoFont(juce::jlimit(10.5f, 14.0f * uiScale, cb.getHeight() * 0.68f));
    }

    juce::Font getPopupMenuFont() override
    {
        // Follows the editor scale like the combo/button text caps
        // above (the monoFont() getter itself still takes the size
        // as given; only this call site applies uiScale).
        return monoFont(juce::jmax(10.5f, 13.0f * uiScale));
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override
    {
        // Height-proportional insets instead of the JUCE default
        // fixed 30 px right margin: drawComboBox() places the
        // arrow centre at w - 0.625*h with half-width 0.19*h, so
        // the arrow's left edge is at w - 0.815*h. Reserving
        // 0.95*h on the right keeps a 0.135*h gap between the text
        // and the arrow at every height, and the 0.27*h left inset
        // matches the former 6 px at height 22.
        const int h = box.getHeight();
        const int left = juce::roundToInt(static_cast<float>(h) * 0.27f);
        const int rightMargin = juce::roundToInt(static_cast<float>(h) * 0.95f);
        label.setBounds(left, 1, juce::jmax(10, box.getWidth() - left - rightMargin), h - 2);
        label.setFont(getComboBoxFont(box));
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h,
                          float sliderPos, float, float, juce::Slider& s) override
    {
        // Shared knob drawing (SDCommonUI.h). The sweep is fixed at
        // 270 degrees there; setupKnob() sets the same range on the
        // sliders via setRotaryParameters so the host-reported
        // position matches the drawn angle. SD-Verb knobs are all
        // unipolar (no "bipolar" property is set anywhere).
        const bool bipolar = static_cast<bool>(s.getProperties().getWithDefault("bipolar", false));
        const float center = juce::jlimit(0.0f, 1.0f,
            static_cast<float>(static_cast<double>(s.getProperties().getWithDefault("bipolarCenter", 0.5))));
        sd::ui::drawKnob(g, juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                   static_cast<float>(w), static_cast<float>(h)),
                         sliderPos, s.isMouseOverOrDragging(), s.isMouseButtonDown(),
                         s.isEnabled(), bipolar, center,
                         juce::Component::getApproximateScaleFactorForComponent(&s));
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&,
                              bool, bool isDown) override
    {
        const auto& p = palette();
        auto bounds = b.getLocalBounds().toFloat().reduced(0.8f);
        // Cap the corner radius by width as well as height so tall,
        // narrow buttons keep a rounded-rectangle shape instead of
        // collapsing into an ellipse.
        const float rad = juce::jmin(5.0f * uiScale, bounds.getWidth() * 0.25f, bounds.getHeight() * 0.45f);
        const bool on = b.getToggleState();
        const bool isDark = b.getProperties().getWithDefault("darkStyle", false);
        // Single-shot actions (LOAD IR) never show the ON fill:
        // white fill + accent outline + corner triangle, with a
        // subDecor fill only while pressed.
        const bool singleShot = b.getProperties().getWithDefault("singleShot", false);
        const juce::Colour accent = isDark ? p.textMain : p.mainAccent;
        const juce::Colour border = b.isEnabled() ? accent : p.borderLine;

        if (singleShot)
            g.setColour(isDown && b.isEnabled() ? p.subDecor : p.baseBg);
        else
            g.setColour(on ? border : p.baseBg);
        g.fillRoundedRectangle(bounds, rad);
        if (singleShot || !on)
        {
            g.setColour(border);
            g.drawRoundedRectangle(bounds, rad, sd::ui::kFrameLine * uiScale);
        }
        if (singleShot)
        {
            const float marker = juce::jmin(7.0f * uiScale, bounds.getHeight() * 0.32f);
            juce::Path tri;
            tri.addTriangle(bounds.getRight() - 1.5f, bounds.getY() + 1.5f,
                            bounds.getRight() - 1.5f, bounds.getY() + 1.5f + marker,
                            bounds.getRight() - 1.5f - marker, bounds.getY() + 1.5f);
            g.setColour(border);
            g.fillPath(tri);
        }
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        const auto& p = palette();
        const bool on = b.getToggleState();
        const bool isDark = b.getProperties().getWithDefault("darkStyle", false);
        // ON text on the orange accent is textMain (white is only
        // 2.33:1 there); darkStyle ON buttons keep white text on
        // the dark fill.
        g.setColour(!b.isEnabled() ? p.textDisabled
                    : on ? (isDark ? p.textInverted : p.textMain)
                         : p.textMain);
        // Cap the font size: height-proportional sizing made tall
        // buttons' text huge and ellipsized narrow ones.
        const float fs = juce::jlimit(10.5f, 14.0f * uiScale, static_cast<float>(b.getHeight()) * 0.52f);
        g.setFont(monoFont(fs));
        g.drawFittedText(b.getButtonText(), b.getLocalBounds().reduced(3, 1), juce::Justification::centred, 1, 0.65f);
    }

    void drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&) override
    {
        const auto& p = palette();
        auto bounds = juce::Rectangle<float>(0.8f, 0.8f, w - 1.6f, h - 1.6f);
        const float rad = std::min(5.0f * uiScale, h * 0.28f);
        g.setColour(p.baseBg);
        g.fillRoundedRectangle(bounds, rad);
        g.setColour(p.textMain);
        // Same outline width as buttons (h * 0.08f gave 2.0 px at
        // height 25 and read heavier than the buttons next to it).
        g.drawRoundedRectangle(bounds, rad, sd::ui::kFrameLine * uiScale);

        juce::Path arrow;
        const float ax = w - h * 0.625f, ay = h * 0.5f;
        const float ahw = h * 0.19f;
        arrow.addTriangle(ax - ahw, ay - h * 0.125f, ax + ahw, ay - h * 0.125f, ax, ay + h * 0.156f);
        g.fillPath(arrow);
    }

private:
    juce::Typeface::Ptr displayTypeface, monoTypeface;
    float uiScale = 1.0f;
};

} // namespace sdverb
