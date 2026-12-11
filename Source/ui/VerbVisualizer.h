#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include "../PluginProcessor.h"
#include "RetroLookAndFeel.h"

namespace sdverb
{

/**
 * Top-Right Visualizer (Y2K high-contrast opaque vector style):
 *  - Left:  160-point Realtime Envelope Scope + capsule header badge + spec string
 *  - Right: Cached Theoretical Reverb Shape Guide + capsule header badge + 45-deg parallel lines + 4 vertical dot rings
 */
class VerbVisualizer : public juce::Component
{
public:
    static constexpr int kScopePoints = 160;

    VerbVisualizer(SDVerbAudioProcessor& proc, RetroLookAndFeel& laf)
        : processor(proc), lookAndFeel(laf)
    {
        history.fill({ 0.0f, 0.0f, 1.0f });
        setOpaque(false);
    }

    void pushNewAudioData()
    {
        bool receivedAny = false;
        processor.getScopeFifo().drain([this, &receivedAny](const ScopePoint& pt)
        {
            history[static_cast<size_t>(writeIdx)] = pt;
            writeIdx = (writeIdx + 1) % kScopePoints;
            receivedAny = true;
        });

        if (receivedAny)
            repaint();
    }

    void updateShapeParameters(float preDelayMs, float decaySec, bool gateActive,
                               float gateThreshDb, float holdMs, float gateRelMs, float widthPercent)
    {
        cachedPreDelayMs   = preDelayMs;
        cachedDecaySec     = decaySec;
        cachedGateActive   = gateActive;
        cachedGateThreshDb = gateThreshDb;
        cachedHoldMs       = holdMs;
        cachedGateRelMs    = gateRelMs;
        cachedWidthPercent = widthPercent;

        rebuildShapePath();
        repaint();
    }

    void resized() override
    {
        rebuildShapePath();
        rebuildDecorPaths();
    }

    void paint(juce::Graphics& g) override
    {
        const auto& pal = lookAndFeel.palette();
        auto bounds = getLocalBounds().toFloat();

        const float guideWidth = juce::jmin(bounds.getWidth() * 0.30f, bounds.getHeight() * 0.92f);
        const auto scopeBounds = bounds.withTrimmedRight(guideWidth + 2.0f).reduced(6.0f, 6.0f);
        const auto guideBounds = bounds.removeFromRight(guideWidth).reduced(6.0f, 6.0f);

        // Crisp 2 px solid divider between Scope and Shape Guide,
        // pixel-snapped so it does not smear over two columns.
        // v1.5.0: auxiliary divider, so it uses the neutral grey
        g.setColour(pal.borderLine);
        g.fillRect(decor::snapEven(guideBounds.getX() - 7.0f), 0.0f, 2.0f, bounds.getHeight());

        paintScope(g, scopeBounds, pal);
        paintShapeGuide(g, guideBounds, pal);

        // Zone C (scope/guide divider ends) + Zone D (four corners):
        // cached 45-degree links / corner ticks (borderLine) and vias
        // (subDecor emphasis).
        g.setColour(pal.borderLine);
        g.strokePath(scopeGuideDecorPath, decor::strokeType(1.0f, decorScale));
        g.strokePath(cornerDecorPath, decor::strokeType(1.0f, decorScale));
        g.setColour(pal.subDecor);
        for (const auto& v : { dividerViaTop, dividerViaBottom })
            g.fillEllipse(v.x - 1.8f * decorScale, v.y - 1.8f * decorScale, 3.6f * decorScale, 3.6f * decorScale);
        for (const auto& v : cornerVias)
            g.fillEllipse(v.x - 1.8f * decorScale, v.y - 1.8f * decorScale, 3.6f * decorScale, 3.6f * decorScale);
    }

private:
    void paintScope(juce::Graphics& g, const juce::Rectangle<float>& area, const ColorPalette& pal)
    {
        if (area.getWidth() <= 4.0f || area.getHeight() <= 4.0f)
            return;

        // Top capsule header badge: ENVELOPE SCOPE
        // v1.5.0: narrowed from 182 px to 120 px (the "(1.28s)" window
        // length moved to a tiny caption inside the plot, top right),
        // so the badge no longer collides with MIX LOCK / A / B /
        // preset in the editor's header row. Below 120 px the badge
        // shrinks proportionally (the editor's layout uses the same
        // formula) and the font scales with it.
        const float badgeH = 17.0f;
        const float badgeW = juce::jmin(120.0f, area.getWidth() * 0.32f);
        const auto badgeRect = juce::Rectangle<float>(area.getX(), area.getY(), badgeW, badgeH);
        g.setColour(pal.mainAccent);
        g.fillRoundedRectangle(badgeRect, badgeH * 0.5f);

        g.setColour(pal.textInverted);
        g.setFont(lookAndFeel.displayFont(9.8f * juce::jmin(1.0f, badgeW / 120.0f)));
        g.drawFittedText("ENVELOPE SCOPE", badgeRect.reduced(6.0f, 0.0f).toNearestInt(),
                         juce::Justification::centred, 1, 0.85f);

        // Reserve left gutter for dB scale labels and top padding below
        // header badge. 44 px (was 34): "-24 dB" / "-48 dB" at mono
        // 10.5 pt are ~38 px wide and clipped to "-24 d" in 30 px.
        const float labelW = 44.0f;
        const auto plotArea = area.withTrimmedLeft(labelW).withTrimmedTop(24.0f);
        if (plotArea.getWidth() <= 4.0f || plotArea.getHeight() <= 4.0f)
            return;

        // Solid grid lines (0 dB, -24 dB, -48 dB)
        // v1.5.0: auxiliary scale lines use the neutral grey; the
        // accent is reserved for the waveform and the duck bar
        g.setColour(pal.borderLine);
        const float y0db  = plotArea.getY();
        const float y24db = plotArea.getY() + plotArea.getHeight() * 0.4f;
        const float y48db = plotArea.getY() + plotArea.getHeight() * 0.8f;
        g.drawHorizontalLine(static_cast<int>(y0db),  plotArea.getX(), plotArea.getRight());
        g.drawHorizontalLine(static_cast<int>(y24db), plotArea.getX(), plotArea.getRight());
        g.drawHorizontalLine(static_cast<int>(y48db), plotArea.getX(), plotArea.getRight());

        // dB scale labels on the left
        g.setColour(pal.textMain);
        g.setFont(lookAndFeel.monoFont(10.5f));
        g.drawText("0 dB",   juce::Rectangle<float>(area.getX(), y0db - 6.0f,  labelW - 4.0f, 12.0f), juce::Justification::centredRight, false);
        g.drawText("-24 dB", juce::Rectangle<float>(area.getX(), y24db - 6.0f, labelW - 4.0f, 12.0f), juce::Justification::centredRight, false);
        g.drawText("-48 dB", juce::Rectangle<float>(area.getX(), y48db - 6.0f, labelW - 4.0f, 12.0f), juce::Justification::centredRight, false);

        auto ampToY = [&plotArea](float amp) -> float
        {
            const float db = 20.0f * std::log10(std::max(amp, 1.0e-3f)); // -60 dB .. 0 dB
            const float norm = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
            return plotArea.getBottom() - norm * plotArea.getHeight();
        };

        juce::Path dryPath;
        juce::Path wetFillPath;
        juce::Path wetStrokePath;

        const float stepX = plotArea.getWidth() / static_cast<float>(kScopePoints - 1);

        dryPath.startNewSubPath(plotArea.getX(), plotArea.getBottom());
        wetFillPath.startNewSubPath(plotArea.getX(), plotArea.getBottom());

        for (int i = 0; i < kScopePoints; ++i)
        {
            const int idx = (writeIdx + i) % kScopePoints;
            const auto& pt = history[static_cast<size_t>(idx)];
            const float x = plotArea.getX() + static_cast<float>(i) * stepX;
            const float yDry = ampToY(pt.dryPeak);
            const float yWet = ampToY(pt.wetPeak);

            dryPath.lineTo(x, yDry);
            wetFillPath.lineTo(x, yWet);

            if (i == 0)
                wetStrokePath.startNewSubPath(x, yWet);
            else
                wetStrokePath.lineTo(x, yWet);
        }

        dryPath.lineTo(plotArea.getRight(), plotArea.getBottom());
        dryPath.closeSubPath();

        wetFillPath.lineTo(plotArea.getRight(), plotArea.getBottom());
        wetFillPath.closeSubPath();

        // Layer 1: Dry input (opaque subDecor)
        g.setColour(pal.subDecor);
        g.fillPath(dryPath);

        // Layer 2: Wet reverb (opaque mainAccent + crisp 1.5px dark/inverted contour)
        g.setColour(pal.mainAccent);
        g.fillPath(wetFillPath);
        g.setColour(pal.textMain);
        g.strokePath(wetStrokePath, juce::PathStrokeType(1.5f));

        // Baseline crisp border
        g.setColour(pal.textMain);
        g.drawLine(plotArea.getX(), plotArea.getBottom(), plotArea.getRight(), plotArea.getBottom(), 1.5f);

        // Top Ducking Gain Bar (opaque high-contrast drop-down bar)
        const float duckGain = juce::jlimit(0.0f, 1.0f, processor.getDuckGainAtomic());
        const float duckReduction = 1.0f - duckGain;
        if (duckReduction > 0.005f)
        {
            const float barHeight = juce::jmax(3.0f, duckReduction * (plotArea.getHeight() * 0.25f));
            g.setColour(pal.headerBandBg);
            g.fillRect(plotArea.getX(), plotArea.getY(), plotArea.getWidth(), barHeight);
        }

        // Layer 3: Gate Threshold dashed line (when Gate Active = On)
        if (cachedGateActive)
        {
            const float normThresh = juce::jlimit(0.0f, 1.0f, (cachedGateThreshDb + 60.0f) / 60.0f);
            const float threshY = plotArea.getBottom() - normThresh * plotArea.getHeight();
            const float dashes[2] = { 4.0f, 3.0f };
            g.setColour(pal.textMain);
            g.drawDashedLine(juce::Line<float>(plotArea.getX(), threshY, plotArea.getRight(), threshY), dashes, 2, 1.2f);
        }

        // v1.5.0: scope window length, moved out of the header badge.
        // Tiny neutral-grey caption at the top right inside the plot,
        // drawn last so it stays readable over the waveform.
        g.setColour(pal.borderLine);
        g.setFont(lookAndFeel.monoFont(8.5f));
        g.drawText("(1.28 s)", juce::Rectangle<float>(plotArea.getRight() - 44.0f, plotArea.getY() + 1.0f, 42.0f, 10.0f),
                   juce::Justification::centredRight, false);
    }

    void paintShapeGuide(juce::Graphics& g, const juce::Rectangle<float>& area, const ColorPalette& pal)
    {
        if (area.getWidth() <= 4.0f || area.getHeight() <= 4.0f)
            return;

        // Top capsule header badge: SHAPE GUIDE
        const float badgeH = 17.0f;
        const float badgeW = juce::jmin(112.0f, area.getWidth() - 16.0f);
        const auto badgeRect = juce::Rectangle<float>(area.getX(), area.getY(), badgeW, badgeH);
        g.setColour(pal.headerBandBg);
        g.fillRoundedRectangle(badgeRect, badgeH * 0.5f);

        g.setColour(pal.textInverted);
        g.setFont(lookAndFeel.displayFont(9.8f));
        g.drawFittedText("SHAPE GUIDE", badgeRect.reduced(6.0f, 0.0f).toNearestInt(),
                         juce::Justification::centred, 1, 0.85f);

        // Y2K vector decor on right edge: cached double parallel
        // 45-degree bent lines (2.0 px main + 1.0 px auxiliary,
        // borderLine) and a stepped fade via array (mainAccent).
        {
            g.setColour(pal.borderLine);
            g.strokePath(guideDecorMainPath, decor::strokeType(2.0f, decorScale));
            g.strokePath(guideDecorAuxPath, decor::strokeType(1.0f, decorScale));

            const float viaCx = area.getRight() - 8.0f * decorScale;
            const float viaFirstCy = area.getY() + 62.0f * decorScale;
            if (viaFirstCy + 33.0f * decorScale < area.getBottom() - 20.0f * decorScale)
                decor::drawFadeVias(g, viaCx, viaFirstCy, 11.0f * decorScale,
                                    3.25f * decorScale, decor::strokeWidth(1.5f, decorScale),
                                    pal.mainAccent);
        }

        // Cached opaque envelope shape
        g.setColour(pal.subDecor);
        g.fillPath(cachedShapeFill);
        g.setColour(pal.mainAccent);
        g.strokePath(cachedShapeStroke, juce::PathStrokeType(2.0f));

        // Stereo Width Bar at bottom: L --- C --- R
        const auto widthBarArea = area.toNearestInt().removeFromBottom(20).toFloat();
        const float midX = widthBarArea.getCentreX();
        const float midY = widthBarArea.getCentreY();
        const float maxHalfW = (widthBarArea.getWidth() - 28.0f) * 0.5f;
        const float curHalfW = maxHalfW * juce::jlimit(0.0f, 1.0f, cachedWidthPercent / 200.0f);

        g.setColour(pal.borderLine);
        g.drawLine(midX - maxHalfW, midY, midX + maxHalfW, midY, 2.0f);

        g.setColour(pal.mainAccent);
        g.drawLine(midX - curHalfW, midY, midX + curHalfW, midY, 3.0f);
        g.setColour(pal.textMain);
        g.fillEllipse(midX - 2.8f, midY - 2.8f, 5.6f, 5.6f);

        g.setColour(pal.textMain);
        g.setFont(lookAndFeel.monoFont(11.0f));
        g.drawText("L", juce::Rectangle<float>(widthBarArea.getX(), midY - 7.0f, 14.0f, 14.0f), juce::Justification::centredLeft, false);
        g.drawText("R", juce::Rectangle<float>(widthBarArea.getRight() - 14.0f, midY - 7.0f, 14.0f, 14.0f), juce::Justification::centredRight, false);
    }

    juce::Rectangle<float> guideArea() const
    {
        auto bounds = getLocalBounds().toFloat();
        const float guideWidth = juce::jmin(bounds.getWidth() * 0.30f, bounds.getHeight() * 0.92f);
        return bounds.removeFromRight(guideWidth).reduced(6.0f, 6.0f);
    }

    // Rebuilds the cached decor paths (resized() only, never paint()).
    void rebuildDecorPaths()
    {
        guideDecorMainPath.clear();
        guideDecorAuxPath.clear();
        scopeGuideDecorPath.clear();
        cornerDecorPath.clear();

        const auto bounds = getLocalBounds().toFloat();
        const float W = bounds.getWidth(), H = bounds.getHeight();
        if (W <= 4.0f || H <= 4.0f)
            return;
        // Uniform scale only, so 45-degree angles and hexagon ratios
        // survive resizing.
        decorScale = juce::jmin(W / 556.0f, H / 152.0f);
        const float vs = decorScale;

        // Guide right-edge double parallel 45-degree bent lines. The
        // auxiliary line is offset exactly 3.5 px (perpendicular) from
        // the main line through both bends: bend vertices shift by
        // tan(22.5 deg) * off along the axis-aligned runs, and the
        // diagonal runs shift by off / sqrt(2) on each axis, so the
        // spacing is identical on horizontal, diagonal and vertical
        // sections. (The previous offsets made the diagonals run at
        // dx=12, dy=16 and dx=7, dy=12 -- not 45 degrees at all.)
        const auto area = guideArea();
        {
            const float rx = area.getRight() - 3.0f * vs;
            const float topY = area.getY() + 3.0f * vs;
            const float bendY1 = topY + 26.0f * vs;
            const float botY = area.getBottom() - 28.0f * vs;
            const float off = 3.5f * vs;
            const float shift = decor::kTan22_5 * off;      // bend vertex shift

            // Main line (2.0 px).
            guideDecorMainPath.startNewSubPath(area.getRight() - 26.0f * vs, topY);
            guideDecorMainPath.lineTo(rx - 12.0f * vs, topY);
            guideDecorMainPath.lineTo(rx, topY + 12.0f * vs);
            guideDecorMainPath.lineTo(rx, bendY1);
            guideDecorMainPath.lineTo(rx - 12.0f * vs, bendY1 + 12.0f * vs);
            guideDecorMainPath.lineTo(rx - 12.0f * vs, botY);

            // Auxiliary line (1.0 px), 3.5 px inside the main line.
            guideDecorAuxPath.startNewSubPath(area.getRight() - 26.0f * vs, topY + off);
            guideDecorAuxPath.lineTo(rx - 12.0f * vs - shift, topY + off);
            guideDecorAuxPath.lineTo(rx - off, topY + 12.0f * vs + shift);
            guideDecorAuxPath.lineTo(rx - off, bendY1 - shift);
            guideDecorAuxPath.lineTo(rx - 12.0f * vs - off, bendY1 + 12.0f * vs - shift);
            guideDecorAuxPath.lineTo(rx - 12.0f * vs - off, botY);
        }

        // Zone C: 45-degree links + vias at the top/bottom ends of the
        // scope/guide divider. The divider sits in the 14 px gap
        // between the scope plot and the guide panel.
        {
            const float divX = area.getX() - 6.5f;
            scopeGuideDecorPath.startNewSubPath(divX - 4.0f * vs, 8.0f * vs);
            scopeGuideDecorPath.lineTo(divX + 4.0f * vs, 16.0f * vs);
            scopeGuideDecorPath.startNewSubPath(divX + 4.0f * vs, H - 16.0f * vs);
            scopeGuideDecorPath.lineTo(divX - 4.0f * vs, H - 8.0f * vs);
            dividerViaTop = { divX - 4.0f * vs, 8.0f * vs };
            dividerViaBottom = { divX - 4.0f * vs, H - 8.0f * vs };
        }

        // Zone D: 45-degree corner ticks + vias at the four corners of
        // the visualizer, in the free margins clear of badges, labels
        // and plots.
        auto addCorner = [&](int i, float x1, float y1, float x2, float y2, float vx, float vy)
        {
            cornerDecorPath.startNewSubPath(x1, y1);
            cornerDecorPath.lineTo(x2, y2);
            cornerVias[static_cast<size_t>(i)] = { vx, vy };
        };
        addCorner(0, 2.0f * vs, 6.0f * vs, 6.0f * vs, 2.0f * vs, 2.0f * vs, 6.0f * vs);                       // top-left
        addCorner(1, W - 6.0f * vs, 2.0f * vs, W - 2.0f * vs, 6.0f * vs, W - 2.0f * vs, 6.0f * vs);          // top-right
        addCorner(2, 2.0f * vs, H - 6.0f * vs, 6.0f * vs, H - 2.0f * vs, 6.0f * vs, H - 2.0f * vs);          // bottom-left
        addCorner(3, W - 6.0f * vs, H - 6.0f * vs, W - 2.0f * vs, H - 2.0f * vs, W - 6.0f * vs, H - 6.0f * vs); // bottom-right
    }

    void rebuildShapePath()
    {
        cachedShapeStroke.clear();
        cachedShapeFill.clear();

        const auto bounds = getLocalBounds().toFloat();
        const float guideWidth = juce::jmin(bounds.getWidth() * 0.30f, bounds.getHeight() * 0.92f);
        const auto area = bounds.withWidth(guideWidth).withX(bounds.getRight() - guideWidth)
                                .reduced(8.0f, 24.0f)
                                .withTrimmedTop(2.0f)
                                // v1.5.0: 16 px (was 6 px) between the graph
                                // area and the L/R bar, so the vertical
                                // axis bottom no longer crowds the bar
                                .withTrimmedBottom(16.0f)
                                .withTrimmedRight(16.0f);

        if (area.getWidth() <= 4.0f || area.getHeight() <= 4.0f)
            return;

        // Auto-scale horizontal axis to fit total duration cleanly
        const float decayMs = cachedDecaySec * 1000.0f;
        float totalMs = 100.0f;
        if (cachedGateActive)
            totalMs = juce::jmax(80.0f, (cachedPreDelayMs + cachedHoldMs + cachedGateRelMs) * 1.12f);
        else
            totalMs = juce::jmax(100.0f, (cachedPreDelayMs + decayMs) * 1.12f);

        const float w = area.getWidth();
        const float preFrac = juce::jlimit(0.0f, 0.55f, cachedPreDelayMs / totalMs);
        const float startX = area.getX() + preFrac * w;
        const float topY = area.getY();
        const float botY = area.getBottom();

        cachedShapeStroke.startNewSubPath(area.getX(), botY);
        cachedShapeStroke.lineTo(startX, botY);
        cachedShapeStroke.lineTo(startX, topY);

        if (cachedGateActive)
        {
            const float holdFrac = juce::jlimit(0.02f, 0.85f, cachedHoldMs / totalMs);
            const float holdEndX = juce::jmin(area.getRight() - 4.0f, startX + holdFrac * w);
            const float decayRatio = juce::jlimit(0.04f, 0.65f, cachedHoldMs / juce::jmax(50.0f, decayMs));
            const float holdEndY = topY + (botY - topY) * decayRatio;

            const float relFrac = juce::jlimit(0.02f, 0.50f, cachedGateRelMs / totalMs);
            const float relEndX = juce::jmin(area.getRight(), holdEndX + relFrac * w);

            cachedShapeStroke.lineTo(holdEndX, holdEndY);
            cachedShapeStroke.lineTo(relEndX, botY);
            if (relEndX < area.getRight())
                cachedShapeStroke.lineTo(area.getRight(), botY);
        }
        else
        {
            const float decayFrac = juce::jlimit(0.08f, 0.95f, decayMs / totalMs);
            const float endX = juce::jmin(area.getRight(), startX + decayFrac * w);
            cachedShapeStroke.quadraticTo(startX + (endX - startX) * 0.30f, botY - (botY - topY) * 0.35f, endX, botY);
            if (endX < area.getRight())
                cachedShapeStroke.lineTo(area.getRight(), botY);
        }

        cachedShapeFill = cachedShapeStroke;
        cachedShapeFill.closeSubPath();
    }

    SDVerbAudioProcessor& processor;
    RetroLookAndFeel& lookAndFeel;

    std::array<ScopePoint, kScopePoints> history {};
    int writeIdx = 0;

    float cachedPreDelayMs   = 10.0f;
    float cachedDecaySec     = 0.80f;
    bool  cachedGateActive   = false;
    float cachedGateThreshDb = -24.0f;
    float cachedHoldMs       = 80.0f;
    float cachedGateRelMs    = 30.0f;
    float cachedWidthPercent = 100.0f;

    juce::Path cachedShapeStroke;
    juce::Path cachedShapeFill;

    // Cached decor paths (rebuilt in resized() only, never in paint()).
    juce::Path guideDecorMainPath;
    juce::Path guideDecorAuxPath;
    juce::Path scopeGuideDecorPath;
    juce::Path cornerDecorPath;
    juce::Point<float> dividerViaTop, dividerViaBottom;
    std::array<juce::Point<float>, 4> cornerVias {};
    float decorScale = 1.0f;
};

} // namespace sdverb
