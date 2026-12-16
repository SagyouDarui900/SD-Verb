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

        // Crisp solid divider between Scope and Shape Guide: the
        // width is the main line width rounded to whole pixels and
        // the centre is snapped for that width, so both edges land
        // on pixel boundaries and it does not smear over two columns.
        // v1.5.0: auxiliary divider, so it uses the neutral grey
        g.setColour(pal.borderLine);
        const float dividerW = juce::jmax(1.0f, std::round(sd::ui::kLineMain * decorScale));
        const float dividerCx = sd::ui::snapForWidth(guideBounds.getX() - 6.0f, dividerW);
        g.fillRect(dividerCx - dividerW * 0.5f, 0.0f, dividerW, bounds.getHeight());

        paintScope(g, scopeBounds, pal);
        paintShapeGuide(g, guideBounds, pal);

        // Zone C (scope/guide divider ends) + Zone D (four corners):
        // cached 45-degree links / corner ticks (borderLine) and vias
        // (subDecor emphasis).
        g.setColour(pal.borderLine);
        g.strokePath(scopeGuideDecorPath, sd::ui::strokeType(sd::ui::kLineSub, decorScale));
        g.strokePath(cornerDecorPath, sd::ui::strokeType(sd::ui::kLineSub, decorScale));
        g.setColour(pal.subDecor);
        for (const auto& v : { dividerViaTop, dividerViaBottom })
            g.fillEllipse(v.x - 1.8f * decorScale, v.y - 1.8f * decorScale, 3.6f * decorScale, 3.6f * decorScale);
        for (const auto& v : cornerVias)
            g.fillEllipse(v.x - 1.8f * decorScale, v.y - 1.8f * decorScale, 3.6f * decorScale, 3.6f * decorScale);
    }

private:
    void paintScope(juce::Graphics& g, const juce::Rectangle<float>& area, const sd::ui::ThemePalette& pal)
    {
        if (area.getWidth() <= 4.0f || area.getHeight() <= 4.0f)
            return;

        // Top capsule header badge: ENVELOPE SCOPE
        // v1.5.0: narrowed from 182 px to 120 px (the "(1.28s)" window
        // length moved to a tiny caption inside the plot, top right),
        // so the badge no longer collides with MIX LOCK / A / B /
        // preset in the editor's header row. The badge height, the
        // 120 px width cap and the text inset all scale with
        // decorScale (the editor's layout reserves the same width
        // formula), and the width also follows the scope frame
        // width (0.32 of it). Text is textMain on the orange fill
        // (white is 2.33:1) in mono at 10.5 pt or above: Audiowide
        // at this size loses its counters. At the minimum size
        // (decorScale 0.75) the badge is 90 x 12.75 px and the
        // 14-character text at mono 10.5 pt needs a 0.92 horizontal
        // fit scale, inside the 0.85 floor below.
        const float ds = decorScale;
        const float badgeH = 17.0f * ds;
        const float badgeW = juce::jmin(120.0f * ds, area.getWidth() * 0.32f);
        const auto badgeRect = juce::Rectangle<float>(area.getX(), area.getY(), badgeW, badgeH);
        g.setColour(pal.mainAccent);
        g.fillRoundedRectangle(badgeRect, badgeH * 0.5f);

        g.setColour(pal.textMain);
        g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 11.0f * ds)));
        g.drawFittedText("ENVELOPE SCOPE", badgeRect.reduced(6.0f * ds, 0.0f).toNearestInt(),
                         juce::Justification::centred, 1, 0.85f);

        // Reserve left gutter for dB scale labels and top padding below
        // header badge. 44 px at scale 1 (was 34): "-24 dB" / "-48 dB"
        // at mono 10.5 pt are ~38 px wide and clipped to "-24 d" in
        // 30 px. The label font now has a 10.5 pt floor, so below
        // scale 1 the gutter and the label height stop shrinking at
        // their scale-1 values (44 / 12 px) instead of following
        // decorScale down; the top trim is the scaled badge height
        // plus half the label height so the "0 dB" label never
        // overlaps the badge.
        const float labelW = juce::jmax(44.0f * decorScale, 44.0f);
        const float labelH = juce::jmax(12.0f * decorScale, 12.0f);
        const auto plotArea = area.withTrimmedLeft(labelW).withTrimmedTop(badgeH + 7.0f * decorScale);
        if (plotArea.getWidth() <= 4.0f || plotArea.getHeight() <= 4.0f)
            return;

        // Solid grid lines (0 dB, -24 dB, -48 dB)
        // v1.5.0: auxiliary scale lines use the neutral grey; the
        // accent is reserved for the waveform and the duck bar.
        // Hairlines are drawn as exactly 1 physical pixel (not a
        // hierarchy line width): width 1.0f / renderScale, centred
        // on a physical pixel centre via snapForWidthScaled, so
        // they stay crisp and do not thicken with decorScale or
        // the display scale.
        g.setColour(pal.borderLine);
        const float renderScale = juce::Component::getApproximateScaleFactorForComponent(this);
        const float hairW = 1.0f / renderScale;
        const float y0db  = plotArea.getY();
        const float y24db = plotArea.getY() + plotArea.getHeight() * 0.4f;
        const float y48db = plotArea.getY() + plotArea.getHeight() * 0.8f;
        g.drawLine(plotArea.getX(), sd::ui::snapForWidthScaled(y0db,  hairW, renderScale), plotArea.getRight(), sd::ui::snapForWidthScaled(y0db,  hairW, renderScale), hairW);
        g.drawLine(plotArea.getX(), sd::ui::snapForWidthScaled(y24db, hairW, renderScale), plotArea.getRight(), sd::ui::snapForWidthScaled(y24db, hairW, renderScale), hairW);
        g.drawLine(plotArea.getX(), sd::ui::snapForWidthScaled(y48db, hairW, renderScale), plotArea.getRight(), sd::ui::snapForWidthScaled(y48db, hairW, renderScale), hairW);

        // dB scale labels on the left
        g.setColour(pal.textMain);
        g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * decorScale)));
        g.drawText("0 dB",   juce::Rectangle<float>(area.getX(), y0db - labelH * 0.5f,  labelW - 4.0f * decorScale, labelH), juce::Justification::centredRight, false);
        g.drawText("-24 dB", juce::Rectangle<float>(area.getX(), y24db - labelH * 0.5f, labelW - 4.0f * decorScale, labelH), juce::Justification::centredRight, false);
        g.drawText("-48 dB", juce::Rectangle<float>(area.getX(), y48db - labelH * 0.5f, labelW - 4.0f * decorScale, labelH), juce::Justification::centredRight, false);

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

        // Layer 2: Wet reverb (opaque mainAccent + crisp dark contour)
        g.setColour(pal.mainAccent);
        g.fillPath(wetFillPath);
        g.setColour(pal.textMain);
        g.strokePath(wetStrokePath, sd::ui::strokeType(sd::ui::kLineMid, decorScale));

        // Baseline crisp border. As the plot rectangle's bottom
        // edge it is inset by half its width before snapping, so
        // the stroke sits fully inside the plot rect with its
        // bottom edge flush with the plot bottom (frame-edge
        // treatment shared with SD-Duck), instead of straddling
        // the edge with half the stroke below it.
        const float baseW = sd::ui::strokeWidth(sd::ui::kLineMid, decorScale);
        const float baseY = sd::ui::snapForWidth(plotArea.getBottom() - baseW * 0.5f, baseW);
        g.setColour(pal.textMain);
        g.drawLine(plotArea.getX(), baseY, plotArea.getRight(), baseY, baseW);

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
            const float dashW = sd::ui::strokeWidth(sd::ui::kLineSub, decorScale);
            const float threshY = sd::ui::snapForWidth(plotArea.getBottom() - normThresh * plotArea.getHeight(), dashW);
            const float dashes[2] = { 4.0f, 3.0f };
            g.setColour(pal.textMain);
            g.drawDashedLine(juce::Line<float>(plotArea.getX(), threshY, plotArea.getRight(), threshY), dashes, 2, dashW);
        }

        // v1.5.0: scope window length, moved out of the header badge.
        // Caption at the top right inside the plot, drawn last so
        // it stays readable over the waveform. Mono 10.5 pt or
        // above in textDisabled (the former 8.5 pt in borderLine
        // was 1.46:1 on white); the rectangle keeps its scale-1
        // size (58 x 12 px) below scale 1 so the 8-character text
        // (~50 px at 10.5 pt) still fits at the minimum size.
        const float captionW = juce::jmax(58.0f * decorScale, 58.0f);
        const float captionH = juce::jmax(12.0f * decorScale, 12.0f);
        g.setColour(pal.textDisabled);
        g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * decorScale)));
        g.drawText("(1.28 s)", juce::Rectangle<float>(plotArea.getRight() - captionW, plotArea.getY() + 1.0f * decorScale, captionW, captionH),
                   juce::Justification::centredRight, false);
    }

    void paintShapeGuide(juce::Graphics& g, const juce::Rectangle<float>& area, const sd::ui::ThemePalette& pal)
    {
        if (area.getWidth() <= 4.0f || area.getHeight() <= 4.0f)
            return;

        const float ds = decorScale;

        // Top capsule header badge: SHAPE GUIDE. The badge geometry
        // scales with decorScale like its font; rebuildShapePath
        // reserves the matching top trim for the shape plot.
        const float badgeH = 17.0f * ds;
        const float badgeW = juce::jmin(112.0f * ds, area.getWidth() - 16.0f * ds);
        const auto badgeRect = juce::Rectangle<float>(area.getX(), area.getY(), badgeW, badgeH);
        g.setColour(pal.headerBandBg);
        g.fillRoundedRectangle(badgeRect, badgeH * 0.5f);

        // White text stays on the dark headerBandBg fill; the font
        // is mono at 10.5 pt or above (Audiowide at 9.8 pt loses
        // its counters), matching the scope badge.
        g.setColour(pal.textInverted);
        g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 11.0f * ds)));
        g.drawFittedText("SHAPE GUIDE", badgeRect.reduced(6.0f * ds, 0.0f).toNearestInt(),
                         juce::Justification::centred, 1, 0.85f);

        // Y2K vector decor on right edge: cached double parallel
        // 45-degree bent lines (main + auxiliary, borderLine) and a
        // stepped fade via array (mainAccent).
        {
            g.setColour(pal.borderLine);
            g.strokePath(guideDecorMainPath, sd::ui::strokeType(sd::ui::kLineMain, ds));
            g.strokePath(guideDecorAuxPath, sd::ui::strokeType(sd::ui::kLineSub, ds));

            const float viaCx = area.getRight() - 8.0f * ds;
            const float viaFirstCy = area.getY() + 62.0f * ds;
            if (viaFirstCy + 33.0f * ds < area.getBottom() - 20.0f * ds)
                sd::ui::drawFadeVias(g, viaCx, viaFirstCy, 11.0f, ds, pal.mainAccent);
        }

        // Cached opaque envelope shape
        g.setColour(pal.subDecor);
        g.fillPath(cachedShapeFill);
        g.setColour(pal.mainAccent);
        g.strokePath(cachedShapeStroke, sd::ui::strokeType(sd::ui::kLineMain, ds));

        // Stereo Width Bar at bottom: L --- C --- R
        const auto widthBarArea = area.toNearestInt().removeFromBottom(juce::roundToInt(20.0f * ds)).toFloat();
        const float midX = widthBarArea.getCentreX();
        const float midY = widthBarArea.getCentreY();
        const float maxHalfW = (widthBarArea.getWidth() - 28.0f * ds) * 0.5f;
        const float curHalfW = maxHalfW * juce::jlimit(0.0f, 1.0f, cachedWidthPercent / 200.0f);

        const float barW = sd::ui::strokeWidth(sd::ui::kLineMain, ds);
        const float barY = sd::ui::snapForWidth(midY, barW);
        g.setColour(pal.borderLine);
        g.drawLine(midX - maxHalfW, barY, midX + maxHalfW, barY, barW);

        g.setColour(pal.mainAccent);
        g.drawLine(midX - curHalfW, barY, midX + curHalfW, barY, barW * 1.5f);
        g.setColour(pal.textMain);
        g.fillEllipse(midX - 2.8f * ds, barY - 2.8f * ds, 5.6f * ds, 5.6f * ds);

        g.setColour(pal.textMain);
        g.setFont(lookAndFeel.monoFont(juce::jmax(10.5f, 11.0f * ds)));
        const float lrSize = juce::jmax(14.0f * ds, 14.0f);
        g.drawText("L", juce::Rectangle<float>(widthBarArea.getX(), midY - lrSize * 0.5f, lrSize, lrSize), juce::Justification::centredLeft, false);
        g.drawText("R", juce::Rectangle<float>(widthBarArea.getRight() - lrSize, midY - lrSize * 0.5f, lrSize, lrSize), juce::Justification::centredRight, false);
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
        const float mainW = sd::ui::strokeWidth(sd::ui::kLineMain, vs);
        const float auxW  = sd::ui::strokeWidth(sd::ui::kLineSub, vs);

        // Guide right-edge double parallel 45-degree bent lines. The
        // auxiliary line is offset exactly 3.5 px (perpendicular) from
        // the main line through both bends: bend vertices shift by
        // tan(22.5 deg) * off along the axis-aligned runs, and the
        // diagonal runs shift by off / sqrt(2) on each axis, so the
        // spacing is identical on horizontal, diagonal and vertical
        // sections. (The previous offsets made the diagonals run at
        // dx=12, dy=16 and dx=7, dy=12 -- not 45 degrees at all.)
        // Each line's axis-aligned runs are snapped with snapForWidth
        // for its own width, and the 45-degree endpoints are derived
        // from the snapped runs so dx == dy holds; the perpendicular
        // spacing between the two lines can therefore vary by up to
        // 1 px from 3.5*vs at non-integer scales.
        const auto area = guideArea();
        {
            const float rx = area.getRight() - 3.0f * vs;
            const float topY = area.getY() + 3.0f * vs;
            const float botY = area.getBottom() - 28.0f * vs;
            const float off = sd::ui::kFrameGap * vs;
            const float shift = sd::ui::kTan22_5 * off;      // bend vertex shift
            const float startX = sd::ui::snapEven(area.getRight() - 26.0f * vs);
            const float endY = sd::ui::snapEven(botY);

            // Main line.
            const float mTopY = sd::ui::snapForWidth(topY, mainW);
            const float mRx = sd::ui::snapForWidth(rx, mainW);
            const float mBendY = mTopY + 26.0f * vs;
            guideDecorMainPath.startNewSubPath(startX, mTopY);
            guideDecorMainPath.lineTo(mRx - 12.0f * vs, mTopY);
            guideDecorMainPath.lineTo(mRx, mTopY + 12.0f * vs);
            guideDecorMainPath.lineTo(mRx, mBendY);
            guideDecorMainPath.lineTo(mRx - 12.0f * vs, mBendY + 12.0f * vs);
            guideDecorMainPath.lineTo(mRx - 12.0f * vs, endY);

            // Auxiliary line, 3.5 px inside the main line. The first
            // diagonal runs 12*vs + shift - off per axis, the second
            // 12*vs per axis (the bend vertex shifts differ because
            // the second bend turns the other way).
            const float aTopY = sd::ui::snapForWidth(topY + off, auxW);
            const float aRx = sd::ui::snapForWidth(rx - off, auxW);
            const float d1 = 12.0f * vs + shift - off;
            const float aBendY = aTopY + 26.0f * vs - shift - off;
            guideDecorAuxPath.startNewSubPath(startX, aTopY);
            guideDecorAuxPath.lineTo(aRx - d1, aTopY);
            guideDecorAuxPath.lineTo(aRx, aTopY + d1);
            guideDecorAuxPath.lineTo(aRx, aBendY);
            guideDecorAuxPath.lineTo(aRx - 12.0f * vs, aBendY + 12.0f * vs);
            guideDecorAuxPath.lineTo(aRx - 12.0f * vs, endY);
        }

        // Zone C: 45-degree links + vias at the top/bottom ends of the
        // scope/guide divider. The divider sits in the 14 px gap
        // between the scope plot and the guide panel. Each link's
        // start point is snapped to whole pixels and the 45-degree
        // end is derived from it (8*vs on both axes).
        {
            const float divX = area.getX() - 6.5f;
            const float run = 8.0f * vs;
            const float tx = sd::ui::snapEven(divX - 4.0f * vs);
            const float ty = sd::ui::snapEven(8.0f * vs);
            scopeGuideDecorPath.startNewSubPath(tx, ty);
            scopeGuideDecorPath.lineTo(tx + run, ty + run);
            const float bx = sd::ui::snapEven(divX + 4.0f * vs);
            const float by = sd::ui::snapEven(H - 16.0f * vs);
            scopeGuideDecorPath.startNewSubPath(bx, by);
            scopeGuideDecorPath.lineTo(bx - run, by + run);
            dividerViaTop = { tx, ty };
            dividerViaBottom = { bx - run, by + run };
        }

        // Zone D: 45-degree corner ticks + vias at the four corners of
        // the visualizer, in the free margins clear of badges, labels
        // and plots. Start points are snapped to whole pixels; the
        // tick ends are derived (4*vs on both axes).
        auto addCorner = [&](int i, float x1, float y1, float dx, float dy, bool viaAtStart)
        {
            const float sx = sd::ui::snapEven(x1);
            const float sy = sd::ui::snapEven(y1);
            cornerDecorPath.startNewSubPath(sx, sy);
            cornerDecorPath.lineTo(sx + dx, sy + dy);
            cornerVias[static_cast<size_t>(i)] = viaAtStart ? juce::Point<float>(sx, sy)
                                                            : juce::Point<float>(sx + dx, sy + dy);
        };
        const float tick = 4.0f * vs;
        addCorner(0, 2.0f * vs, 6.0f * vs, tick, -tick, true);        // top-left
        addCorner(1, W - 6.0f * vs, 2.0f * vs, tick, tick, false);    // top-right
        addCorner(2, 2.0f * vs, H - 6.0f * vs, tick, tick, false);    // bottom-left
        addCorner(3, W - 6.0f * vs, H - 6.0f * vs, tick, tick, true); // bottom-right
    }

    void rebuildShapePath()
    {
        cachedShapeStroke.clear();
        cachedShapeFill.clear();

        const auto bounds = getLocalBounds().toFloat();
        const float guideWidth = juce::jmin(bounds.getWidth() * 0.30f, bounds.getHeight() * 0.92f);
        // Same uniform scale as the decor paths, so the plot trims
        // grow with the scaled badge and width bar.
        const float ds = juce::jmin(bounds.getWidth() / 556.0f, bounds.getHeight() / 152.0f);
        const auto area = bounds.withWidth(guideWidth).withX(bounds.getRight() - guideWidth)
                                .reduced(8.0f * ds, 24.0f * ds)
                                .withTrimmedTop(2.0f * ds)
                                // v1.5.0: 16 px (was 6 px) between the graph
                                // area and the L/R bar, so the vertical
                                // axis bottom no longer crowds the bar
                                .withTrimmedBottom(16.0f * ds)
                                .withTrimmedRight(16.0f * ds);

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
            const float holdEndX = juce::jmin(area.getRight() - 4.0f * ds, startX + holdFrac * w);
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
