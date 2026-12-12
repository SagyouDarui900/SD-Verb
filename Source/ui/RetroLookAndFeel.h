#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <BinaryData.h>

namespace sdverb
{

// Fixed Light / Orange palette, identical values to SD-EQ v1.1.3.
// headerBandBg is kept as its own field (same value as textMain) because
// the sidebar micro-tag and the section header bands use it directly.
struct ColorPalette
{
    juce::Colour baseBg;        // #FFFFFF
    juce::Colour sidebarBg;     // #FF9800
    juce::Colour mainAccent;    // #FF8C00
    juce::Colour subDecor;      // #FFCC80
    juce::Colour textMain;      // #3B2E25
    juce::Colour textInverted;  // #FFFFFF
    juce::Colour headerBandBg;  // #3B2E25
    juce::Colour borderLine;    // #D6D6D6
    juce::Colour textDisabled;  // #7A6A5E
};

inline const ColorPalette kPalette = {
    juce::Colour(0xFFFFFFFF), // baseBg
    juce::Colour(0xFFFF9800), // sidebarBg
    juce::Colour(0xFFFF8C00), // mainAccent
    juce::Colour(0xFFFFCC80), // subDecor
    juce::Colour(0xFF3B2E25), // textMain
    juce::Colour(0xFFFFFFFF), // textInverted
    juce::Colour(0xFF3B2E25), // headerBandBg
    juce::Colour(0xFFD6D6D6), // borderLine
    juce::Colour(0xFF7A6A5E)  // textDisabled
};

inline void drawHexagon(juce::Graphics& g, float cx, float cy, float r, bool filled, float strokeW = 1.4f,
                        float startAngle = 0.0f)
{
    juce::Path hex;
    for (int i = 0; i < 6; ++i)
    {
        const float a = startAngle + static_cast<float>(i) * juce::MathConstants<float>::pi / 3.0f;
        const float x = cx + std::cos(a) * r;
        const float y = cy + std::sin(a) * r;
        if (i == 0) hex.startNewSubPath(x, y);
        else        hex.lineTo(x, y);
    }
    hex.closeSubPath();
    if (filled) g.fillPath(hex);
    else        g.strokePath(hex, juce::PathStrokeType(strokeW));
}

// Shared decoration geometry helpers (SD-Series decoration spec):
// dense honeycomb rosettes, multi-parallel 45-degree circuit frames,
// corner gussets and stepped fade vias. All coordinates passed in are
// final (already scaled) device coordinates; callers build paths in
// resized() and cache them, never in paint().
namespace decor
{

// tan(22.5 deg) = sqrt(2) - 1. Vertex shift that keeps the perpendicular
// distance between parallel traces exact through a 45-degree bend
// (the 0.5 * off approximation makes diagonal spacing drift).
inline constexpr float kTan22_5 = 0.41421356f;

// Pixel snapping for axis-aligned lines: a 1 px line is centred on a
// pixel centre (x.5), a 2 px line on a pixel boundary (integer), so
// anti-aliasing does not spread over neighbouring pixels.
inline float snapOdd(float v)  { return std::floor(v) + 0.5f; }
inline float snapEven(float v) { return std::round(v); }

// Stroke width for a quantized base width (1.0 / 1.5 / 2.0 px at
// scale 1): scaled, but never thinner than 1 px.
inline float strokeWidth(float base, float sc) { return juce::jmax(1.0f, base * sc); }

inline juce::PathStrokeType strokeType(float base, float sc)
{
    return juce::PathStrokeType(strokeWidth(base, sc),
                                 juce::PathStrokeType::mitered,
                                 juce::PathStrokeType::butt);
}

// Flat-top regular hexagon (vertices at 0 deg, 60 deg, ...), appended
// as a closed sub-path.
inline void addHexagon(juce::Path& path, float cx, float cy, float r)
{
    for (int i = 0; i < 6; ++i)
    {
        const float a = static_cast<float>(i) * juce::MathConstants<float>::pi / 3.0f;
        const float x = cx + std::cos(a) * r;
        const float y = cy + std::sin(a) * r;
        if (i == 0) path.startNewSubPath(x, y);
        else        path.lineTo(x, y);
    }
    path.closeSubPath();
}

// Centre distance between neighbouring rosette cells for circumradius
// R and edge-to-edge gap: d = sqrt(3) * R + gap. Neighbour offsets are
// (0, +/-d) and (+/-d * 0.8660254, +/-d * 0.5).
inline float rosettePitch(float radius, float gap)
{
    return std::sqrt(3.0f) * radius + gap;
}

// Chamfered rectangle (all four corners cut at 45 degrees) as a closed
// sub-path. The rect edges are the stroke centreline; snap them with
// snapEven/snapOdd before calling, per stroke width.
inline void addChamferedFrame(juce::Path& path, juce::Rectangle<float> rect, float chamfer)
{
    const float x = rect.getX(), y = rect.getY();
    const float r = rect.getRight(), b = rect.getBottom();
    const float c = juce::jmin(chamfer, juce::jmin(rect.getWidth(), rect.getHeight()) * 0.5f);
    path.startNewSubPath(x + c, y);
    path.lineTo(r - c, y);
    path.lineTo(r, y + c);
    path.lineTo(r, b - c);
    path.lineTo(r - c, b);
    path.lineTo(x + c, b);
    path.lineTo(x, b - c);
    path.lineTo(x, y + c);
    path.closeSubPath();
}

// Chamfer for a frame parallel-offset inward by `off` from a frame with
// chamfer `chamfer`: the offset chamfer edge meets the offset top/side
// edges kTan22_5 * off before the outer chamfer endpoints, which works
// out to chamfer - (2 - sqrt(2)) * off.
inline float offsetChamfer(float chamfer, float off)
{
    return juce::jmax(0.0f, chamfer - (2.0f - std::sqrt(2.0f)) * off);
}

// Corner gusset: right-isosceles triangle (45-degree hypotenuse) as a
// closed sub-path. (x, y) is the right-angle corner; sx/sy give the
// leg directions (+1 / -1); leg is the leg length.
inline void addGusset(juce::Path& path, float x, float y, float leg, float sx, float sy)
{
    path.startNewSubPath(x, y);
    path.lineTo(x + sx * leg, y);
    path.lineTo(x, y + sy * leg);
    path.closeSubPath();
}

// Stepped fade via array: 4 ring vias in a vertical column, alpha
// 1.00 / 0.72 / 0.45 / 0.22 from the first centre downwards.
inline void drawFadeVias(juce::Graphics& g, float cx, float firstCy, float spacing,
                         float radius, float strokeW, juce::Colour colour)
{
    static constexpr float kAlphas[4] = { 1.00f, 0.72f, 0.45f, 0.22f };
    for (int i = 0; i < 4; ++i)
    {
        const float cy = firstCy + spacing * static_cast<float>(i);
        g.setColour(colour.withAlpha(kAlphas[i]));
        g.drawEllipse(cx - radius, cy - radius, radius * 2.0f, radius * 2.0f, strokeW);
    }
}

} // namespace decor

/**
 * Y2K high-contrast opaque vector LookAndFeel, same drawing rules as
 * SD-EQ v1.1.3 (RetroLookAndFeel):
 *  - Fixed Light / Orange palette, no theme switching
 *  - Display font Audiowide, mono font Share Tech Mono
 *  - Rotary: 9 outer dots, 2.8-unit butt-capped track/value arcs,
 *    centre circle with 1.5-unit outline and 1.8-unit centre dot,
 *    1.6-unit pointer line; all small dimensions scale with knob width
 *  - Buttons: rounded corners, ON = accent fill + inverted text,
 *    OFF = base fill + accent outline; darkStyle buttons use textMain
 *    as the accent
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

        setColour(juce::ComboBox::backgroundColourId, kPalette.baseBg);
        setColour(juce::ComboBox::textColourId, kPalette.textMain);
        setColour(juce::ComboBox::outlineColourId, kPalette.textMain);
        setColour(juce::ComboBox::arrowColourId, kPalette.textMain);

        setColour(juce::PopupMenu::backgroundColourId, kPalette.baseBg);
        setColour(juce::PopupMenu::textColourId, kPalette.textMain);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, kPalette.mainAccent);
        setColour(juce::PopupMenu::highlightedTextColourId, kPalette.textInverted);
    }

    const ColorPalette& palette() const noexcept { return kPalette; }
    // Kept for the existing call sites in the editor / visualizer.
    const ColorPalette& getCurrentPalette() const noexcept { return kPalette; }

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
        return monoFont(juce::jlimit(10.0f, 14.0f * uiScale, cb.getHeight() * 0.68f));
    }

    juce::Font getPopupMenuFont() override
    {
        return monoFont(13.0f);
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h,
                          float sliderPos, float startAngle, float endAngle, juce::Slider& s) override
    {
        const auto& p = palette();
        const bool enabled = s.isEnabled();
        const float cx = x + w * 0.5f;
        const float cy = y + h * 0.5f;
        const float r = std::min(w, h) * 0.36f;
        const float ang = startAngle + sliderPos * (endAngle - startAngle);
        // All small dimensions scale with the knob size so the dots and
        // arcs keep their proportions at any editor size. The reference
        // knob is a 44 px square (unit = w / 44 there); SD-Verb knob
        // cells are wider than they are tall, so the limiting dimension
        // sets the unit -- using w alone inflated the dot ring and arc
        // width until the dots fell inside the arc.
        const float unit = std::min(w, h) / 44.0f;
        // Dot ring radius: keep the dots inside the knob bounds.
        const float dotR = std::min(r + 4.8f * unit, std::min(w, h) * 0.5f - 2.5f * unit);
        const float dotRad = 1.5f * unit;

        for (int i = 0; i < 9; ++i)
        {
            const float da = startAngle + (endAngle - startAngle) * (i / 8.0f) - juce::MathConstants<float>::halfPi;
            const float dx = cx + std::cos(da) * dotR;
            const float dy = cy + std::sin(da) * dotR;
            g.setColour(enabled && da <= (ang - juce::MathConstants<float>::halfPi + 0.01f) ? p.mainAccent : p.borderLine);
            g.fillEllipse(dx - dotRad, dy - dotRad, dotRad * 2.0f, dotRad * 2.0f);
        }

        juce::Path bgArc, valArc;
        bgArc.addCentredArc(cx, cy, r, r, 0.0f, startAngle, endAngle, true);
        g.setColour(p.borderLine);
        g.strokePath(bgArc, juce::PathStrokeType(2.8f * unit, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));

        if (enabled && sliderPos > 0.005f)
        {
            valArc.addCentredArc(cx, cy, r, r, 0.0f, startAngle, ang, true);
            g.setColour(p.mainAccent);
            g.strokePath(valArc, juce::PathStrokeType(2.8f * unit, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
        }

        const float ir = r - 3.6f * unit;
        g.setColour(p.baseBg);
        g.fillEllipse(cx - ir, cy - ir, ir * 2.0f, ir * 2.0f);
        g.setColour(enabled ? (s.isMouseOverOrDragging() ? p.mainAccent : p.textMain) : p.borderLine);
        g.drawEllipse(cx - ir, cy - ir, ir * 2.0f, ir * 2.0f, 1.5f * unit);
        g.fillEllipse(cx - 1.8f * unit, cy - 1.8f * unit, 3.6f * unit, 3.6f * unit);

        const float pa = ang - juce::MathConstants<float>::halfPi;
        g.drawLine(cx, cy, cx + std::cos(pa) * (ir - 1.5f * unit), cy + std::sin(pa) * (ir - 1.5f * unit), 1.6f * unit);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&,
                              bool, bool) override
    {
        const auto& p = palette();
        auto bounds = b.getLocalBounds().toFloat().reduced(0.8f);
        // Cap the corner radius by width as well as height so tall,
        // narrow buttons keep a rounded-rectangle shape instead of
        // collapsing into an ellipse.
        const float rad = juce::jmin(5.0f * uiScale, bounds.getWidth() * 0.25f, bounds.getHeight() * 0.45f);
        const bool on = b.getToggleState();
        const bool isDark = b.getProperties().getWithDefault("darkStyle", false);
        const juce::Colour accent = isDark ? p.textMain : p.mainAccent;
        const juce::Colour border = b.isEnabled() ? accent : p.borderLine;

        g.setColour(on ? border : p.baseBg);
        g.fillRoundedRectangle(bounds, rad);
        if (!on)
        {
            g.setColour(border);
            g.drawRoundedRectangle(bounds, rad, 1.4f * uiScale);
        }
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        const auto& p = palette();
        const bool on = b.getToggleState();
        g.setColour(!b.isEnabled() ? p.textDisabled : on ? p.textInverted : p.textMain);
        // Cap the font size: height-proportional sizing made tall
        // buttons' text huge and ellipsized narrow ones.
        const float fs = juce::jlimit(10.0f, 14.0f * uiScale, static_cast<float>(b.getHeight()) * 0.52f);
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
        // Same 1.4 px outline as buttons (h * 0.08f gave 2.0 px at
        // height 25 and read heavier than the buttons next to it).
        g.drawRoundedRectangle(bounds, rad, 1.4f * uiScale);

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
