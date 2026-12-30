#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <cmath>
#include "../PluginProcessor.h"
#include "RetroLookAndFeel.h"

namespace sdverb
{

/**
 * Plan B Monitor Deck (opaque Y2K flat vector style, no blur / gradients / alpha):
 *  - Left:  Effective Reverb Shape (Pre-Delay, Tail Mode NORMAL/SWELL/NONLIN,
 *           4 ER taps, Gate cut overlay, Ducking Single/2-Stage overlay,
 *           summary readout, and stereo Width bar)
 *  - Right: Live DRY / WET / GR numeric meters, Gate OPEN/HOLD/SHUT lamps,
 *           LIM pill, and high-contrast IR MISSING warning pill.
 */
class VerbVisualizer : public juce::Component, public juce::SettableTooltipClient
{
public:
    VerbVisualizer(SDVerbAudioProcessor& proc, RetroLookAndFeel& laf)
        : processor(proc), lookAndFeel(laf)
    {
        setOpaque(true);
    }

    void pushNewAudioData()
    {
        bool receivedAny = false;
        float blockDry = 0.0f;
        float blockWet = 0.0f;
        float minDuck = 1.0f;

        processor.getScopeFifo().drain([&](const ScopePoint& pt)
        {
            blockDry = std::max(blockDry, pt.dryPeak);
            blockWet = std::max(blockWet, pt.wetPeak);
            minDuck = std::min(minDuck, pt.duckGain);
            receivedAny = true;
        });

        const float liveDuck = juce::jlimit(0.0f, 1.0f, processor.getDuckGainAtomic());
        const float curDuck = receivedAny ? std::min(minDuck, liveDuck) : liveDuck;
        const float targetGrDb = (curDuck < 0.9999f)
            ? std::abs(20.0f * std::log10(std::max(curDuck, 1.0e-3f)))
            : 0.0f;

        const float nextDry = (blockDry > meterDryLin) ? blockDry : (meterDryLin * 0.80f + blockDry * 0.20f);
        const float nextWet = (blockWet > meterWetLin) ? blockWet : (meterWetLin * 0.82f + blockWet * 0.18f);
        const float nextGr  = (targetGrDb > meterGrDb) ? targetGrDb : (meterGrDb * 0.78f + targetGrDb * 0.22f);

        const int nextGate = processor.getGateStateAtomic();
        const bool nextLimActive = processor.isLimiterActive();
        const bool changed = receivedAny
            || std::abs(nextDry - meterDryLin) > 1.0e-4f
            || std::abs(nextWet - meterWetLin) > 1.0e-4f
            || std::abs(nextGr - meterGrDb) > 0.05f
            || nextGate != cachedGateState
            || nextLimActive != cachedLimActive;

        meterDryLin = (nextDry < 1.0e-4f) ? 0.0f : nextDry;
        meterWetLin = (nextWet < 1.0e-4f) ? 0.0f : nextWet;
        meterGrDb   = (nextGr < 0.05f) ? 0.0f : nextGr;
        cachedGateState = nextGate;
        cachedLimActive = nextLimActive;

        if (changed)
            repaint();
    }

    void updateShapeParameters(float preDelayMs, float decaySec, bool gateActive,
                               float gateThreshDb, float holdMs, float gateRelMs, float widthPercent,
                               int tailMode = 0, float nonlinHoldMs = 320.0f,
                               float erAmountPct = 0.0f, float erSize = 1.0f,
                               float duckAmountPct = 0.0f, int duckMode = 0,
                               bool outLimitOn = true,
                               bool irMissing = false, const juce::String& missingIrFile = {},
                               float duckRatio = 1.0f)
    {
        const bool dirty = cachedPreDelayMs != preDelayMs
            || cachedDecaySec != decaySec
            || cachedGateActive != gateActive
            || cachedGateThreshDb != gateThreshDb
            || cachedHoldMs != holdMs
            || cachedGateRelMs != gateRelMs
            || cachedWidthPercent != widthPercent
            || cachedTailMode != tailMode
            || cachedNonlinHoldMs != nonlinHoldMs
            || cachedErAmountPct != erAmountPct
            || cachedErSize != erSize
            || cachedDuckAmountPct != duckAmountPct
            || cachedDuckMode != duckMode
            || cachedDuckRatio != duckRatio
            || cachedOutLimitOn != outLimitOn
            || cachedIrMissing != irMissing
            || cachedMissingIrFile != missingIrFile;

        if (!dirty)
            return;

        cachedPreDelayMs    = preDelayMs;
        cachedDecaySec      = decaySec;
        cachedGateActive    = gateActive;
        cachedGateThreshDb  = gateThreshDb;
        cachedHoldMs        = holdMs;
        cachedGateRelMs     = gateRelMs;
        cachedWidthPercent  = widthPercent;
        cachedTailMode      = juce::jlimit(0, 2, tailMode);
        cachedNonlinHoldMs  = nonlinHoldMs;
        cachedErAmountPct   = erAmountPct;
        cachedErSize        = erSize;
        cachedDuckAmountPct = duckAmountPct;
        cachedDuckMode      = juce::jlimit(0, 1, duckMode);
        cachedDuckRatio     = juce::jlimit(1.0f, 10.0f, duckRatio);
        cachedOutLimitOn    = outLimitOn;
        cachedIrMissing     = irMissing;
        cachedMissingIrFile = missingIrFile;

        setTooltip(cachedIrMissing
            ? ("Missing IR file: " + cachedMissingIrFile + " (built-in Hall IR used)")
            : juce::String());

        repaint();
    }

    void resized() override
    {
        const float w = static_cast<float>(getWidth());
        const float h = static_cast<float>(getHeight());
        if (w > 4.0f && h > 4.0f)
            uiScale = juce::jmin(w / 800.0f, h / 94.0f);
    }

    void paint(juce::Graphics& g) override
    {
        const auto& pal = lookAndFeel.palette();
        const auto bounds = getLocalBounds().toFloat();
        const float sc = uiScale;

        g.fillAll(pal.baseBg);

        const float metersW = juce::jmin(226.0f * sc, bounds.getWidth() * 0.34f);
        const auto shapeArea = bounds.withTrimmedRight(metersW);
        const auto meterArea = bounds.withLeft(shapeArea.getRight());

        // Vertical divider between Shape & Meters
        const float divW = sd::ui::strokeWidth(sd::ui::kLineMid, sc);
        const float divX = sd::ui::snapForWidth(shapeArea.getRight(), divW);
        g.setColour(pal.borderLine);
        g.drawLine(divX, 0.0f, divX, bounds.getHeight(), divW);

        // Bottom hairline divider
        const float subW = sd::ui::strokeWidth(sd::ui::kLineSub, sc);
        const float botY = sd::ui::snapForWidth(bounds.getBottom() - subW * 0.5f, subW);
        g.drawLine(0.0f, botY, bounds.getRight(), botY, subW);

        paintEffectiveShape(g, shapeArea, pal, sc, subW);
        paintMetersPanel(g, meterArea, pal, sc, subW);
    }

private:
    void paintEffectiveShape(juce::Graphics& g, const juce::Rectangle<float>& area,
                             const sd::ui::ThemePalette& pal, float sc, float subW)
    {
        if (area.getWidth() <= 20.0f || area.getHeight() <= 20.0f)
            return;

        // L-shaped corner target brackets (SD-EQ style)
        const float bx0 = sd::ui::snapForWidth(area.getX() + 4.0f * sc, subW);
        const float by0 = sd::ui::snapForWidth(area.getY() + 4.0f * sc, subW);
        const float bx1 = sd::ui::snapForWidth(area.getRight() - 4.0f * sc, subW);
        const float by1 = sd::ui::snapForWidth(area.getBottom() - 4.0f * sc, subW);
        const float arm = 7.0f * sc;
        g.setColour(pal.textMain);
        g.drawLine(bx0, by0, bx0 + arm, by0, subW);
        g.drawLine(bx0, by0, bx0, by0 + arm, subW);
        g.drawLine(bx1 - arm, by0, bx1, by0, subW);
        g.drawLine(bx1, by0, bx1, by0 + arm, subW);
        g.drawLine(bx0, by1, bx0 + arm, by1, subW);
        g.drawLine(bx0, by1 - arm, bx0, by1, subW);
        g.drawLine(bx1 - arm, by1, bx1, by1, subW);
        g.drawLine(bx1, by1 - arm, bx1, by1, subW);

        const auto inner = area.reduced(12.0f * sc, 7.0f * sc);
        const float fontSmall = juce::jmax(10.5f, 10.5f * sc);
        const auto monoSmall = lookAndFeel.monoFont(fontSmall);
        auto textWidth = [&](const juce::String& s)
        {
            juce::GlyphArrangement ga;
            ga.addLineOfText(monoSmall, s, 0.0f, 0.0f);
            return ga.getBoundingBox(0, -1, true).getWidth();
        };

        // --- Header row: capsule badge + legend + mode tag ---
        const float hdrH = juce::jmax(15.0f, 16.0f * sc);
        const float badgeW = juce::jmin(126.0f * sc, inner.getWidth() * 0.30f);
        const auto badgeRect = juce::Rectangle<float>(inner.getX(), inner.getY(), badgeW, hdrH);
        g.setColour(pal.headerBandBg);
        g.fillRoundedRectangle(badgeRect, hdrH * 0.5f);
        g.setColour(pal.textInverted);
        g.setFont(monoSmall);
        g.drawFittedText("EFFECTIVE SHAPE", badgeRect.reduced(6.0f * sc, 0.0f).toNearestInt(),
                         juce::Justification::centred, 1, 0.85f);

        static const char* kTailNames[3] = { "NORMAL", "SWELL", "NONLIN" };
        const juce::String modeLabel = juce::String(kTailNames[cachedTailMode])
                                     + (cachedGateActive ? " + GATE" : "");
        float rx = inner.getRight();
        const float modeW = textWidth(modeLabel) + 6.0f * sc;
        g.setColour(pal.textMain);
        g.drawText(modeLabel, juce::Rectangle<float>(rx - modeW, inner.getY(), modeW, hdrH),
                   juce::Justification::centredRight, false);
        rx -= modeW + 8.0f * sc;

        auto drawSwatchItem = [&](const char* txt, juce::Colour swatchCol)
        {
            const float tw = textWidth(txt) + 4.0f * sc;
            const float sw = 8.0f * sc;
            const float total = sw + 3.0f * sc + tw;
            if (rx - total < badgeRect.getRight() + 8.0f * sc)
                return;
            rx -= total;
            g.setColour(swatchCol);
            g.fillRect(rx, inner.getY() + (hdrH - 6.0f * sc) * 0.5f, sw, 6.0f * sc);
            g.setColour(pal.textMain);
            g.drawRect(rx, inner.getY() + (hdrH - 6.0f * sc) * 0.5f, sw, 6.0f * sc, 1.0f);
            g.setColour(pal.textDisabled);
            g.drawText(txt, juce::Rectangle<float>(rx + sw + 3.0f * sc, inner.getY(), tw, hdrH),
                       juce::Justification::centredLeft, false);
            rx -= 6.0f * sc;
        };
        drawSwatchItem("OUT", pal.mainAccent);
        drawSwatchItem("TAIL", pal.subDecor);
        drawSwatchItem("ER", pal.textMain);

        // --- Footer row: summary text + stereo WIDTH bar ---
        const float footH = juce::jmax(13.0f, 14.0f * sc);
        const float footY = inner.getBottom() - footH;
        const float widthBarW = juce::jmin(160.0f * sc, inner.getWidth() * 0.30f);

        juce::String summary;
        summary << "PDLY " << juce::String(std::round(cachedPreDelayMs), 0) << "ms | ";
        if (cachedTailMode == 2)
            summary << "NL " << juce::String(std::round(cachedNonlinHoldMs), 0) << "ms | ";
        else
            summary << "DECAY " << juce::String(cachedDecaySec, 2) << "s | ";
        summary << "ER " << juce::String(std::round(cachedErAmountPct), 0) << "% | ";
        summary << (cachedGateActive ? "GATE ON | " : "GATE OFF | ");
        summary << "DUCK " << juce::String(std::round(cachedDuckAmountPct), 0) << "%";
        if (cachedDuckMode == 1)
            summary << " (2-STG)";

        g.setColour(pal.textDisabled);
        g.setFont(monoSmall);
        g.drawFittedText(summary,
                         juce::Rectangle<float>(inner.getX(), footY,
                                                inner.getWidth() - widthBarW - 8.0f * sc, footH).toNearestInt(),
                         juce::Justification::centredLeft, 1, 0.72f);

        // Stereo Width bar
        {
            const float wx = inner.getRight() - widthBarW;
            const float wy = footY;
            const float pctW = juce::jmax(34.0f, 36.0f * sc);
            const float lrW = 12.0f * sc;
            const float trackX = wx + lrW;
            const float trackW = juce::jmax(20.0f, widthBarW - pctW - lrW * 2.0f - 4.0f * sc);
            const float trackCy = wy + footH * 0.5f;

            g.setColour(pal.textMain);
            g.drawText("L", juce::Rectangle<float>(wx, wy, lrW, footH), juce::Justification::centredLeft, false);
            g.drawText("R", juce::Rectangle<float>(trackX + trackW + 2.0f * sc, wy, lrW, footH), juce::Justification::centredLeft, false);
            g.drawText(juce::String(static_cast<int>(std::round(cachedWidthPercent))) + "%",
                       juce::Rectangle<float>(inner.getRight() - pctW, wy, pctW, footH),
                       juce::Justification::centredRight, false);

            g.setColour(pal.borderLine);
            g.fillRect(trackX, trackCy - 1.5f * sc, trackW, 3.0f * sc);
            const float frac = juce::jlimit(0.0f, 1.0f, cachedWidthPercent / 200.0f);
            const float fillW = frac * trackW;
            g.setColour(pal.mainAccent);
            g.fillRect(trackX + (trackW - fillW) * 0.5f, trackCy - 2.5f * sc, fillW, 5.0f * sc);
            g.setColour(pal.textMain);
            g.fillEllipse(trackX + trackW * 0.5f - 2.5f * sc, trackCy - 2.5f * sc, 5.0f * sc, 5.0f * sc);
        }

        // --- Effective Shape Plot ---
        const float plotTop = inner.getY() + hdrH + 4.0f * sc;
        const float plotBot = footY - 4.0f * sc;
        if (plotBot - plotTop <= 14.0f)
            return;

        const float padL = inner.getX() + 4.0f * sc;
        const float padR = inner.getRight() - 4.0f * sc;
        const float pw = padR - padL;
        const float topY = plotTop + 2.0f * sc;
        const float botY = plotBot - 2.0f * sc;
        const float midY = sd::ui::snapForWidth((topY + botY) * 0.5f, 1.0f);

        const float decayMs = cachedDecaySec * 1000.0f;
        const float tailDurMs = (cachedTailMode == 2) ? cachedNonlinHoldMs : decayMs;
        const float totalMs = std::max(250.0f,
            cachedPreDelayMs + (cachedGateActive
                ? (cachedHoldMs + cachedGateRelMs + 120.0f)
                : (cachedTailMode == 2 ? (cachedNonlinHoldMs + 150.0f) : (decayMs * 1.15f))));
        auto xOf = [&](float ms) { return padL + juce::jlimit(0.0f, 1.0f, ms / totalMs) * pw; };

        const float startX = xOf(cachedPreDelayMs);
        const float endX   = xOf(cachedPreDelayMs + tailDurMs);

        // Grid midline + baseline
        g.setColour(pal.borderLine);
        g.drawLine(padL, midY, padR, midY, 1.0f);
        g.setColour(pal.textMain);
        g.drawLine(padL, sd::ui::snapForWidth(botY, subW), padR, sd::ui::snapForWidth(botY, subW), subW);

        // Pre-delay dashed marker
        if (cachedPreDelayMs > 0.5f)
        {
            const float dashes[2] = { 2.0f, 2.0f };
            g.setColour(pal.textDisabled);
            g.drawDashedLine({ startX, topY, startX, botY }, dashes, 2, 1.0f);
        }

        // Tail curve path
        juce::Path tailStroke;
        if (cachedTailMode == 0) // NORMAL
        {
            tailStroke.startNewSubPath(startX, botY);
            tailStroke.lineTo(startX, topY);
            tailStroke.quadraticTo(startX + (endX - startX) * 0.26f,
                                   botY - (botY - topY) * 0.30f,
                                   endX, botY);
        }
        else if (cachedTailMode == 1) // SWELL
        {
            const float peakX = startX + (endX - startX) * 0.42f;
            tailStroke.startNewSubPath(startX, botY);
            tailStroke.quadraticTo(startX + (peakX - startX) * 0.65f, botY - 5.0f * sc,
                                   peakX, topY);
            tailStroke.quadraticTo(peakX + (endX - peakX) * 0.45f, topY + (botY - topY) * 0.38f,
                                   endX, botY);
        }
        else // NONLIN
        {
            const float dropEndX = std::min(padR, endX + 14.0f * sc);
            tailStroke.startNewSubPath(startX, botY);
            tailStroke.lineTo(startX, topY + 2.0f * sc);
            tailStroke.lineTo(endX, topY + 2.0f * sc);
            tailStroke.lineTo(dropEndX, botY);
        }

        juce::Path tailFill = tailStroke;
        tailFill.closeSubPath();
        g.setColour(pal.subDecor);
        g.fillPath(tailFill);
        g.setColour(pal.mainAccent);
        g.strokePath(tailStroke, sd::ui::strokeType(sd::ui::kLineMain, sc));

        // Gate overlay
        if (cachedGateActive)
        {
            const float gx = xOf(cachedPreDelayMs + cachedHoldMs);
            const float grx = std::min(padR, xOf(cachedPreDelayMs + cachedHoldMs + cachedGateRelMs));
            const float dashes[2] = { 3.0f, 2.0f };
            g.setColour(pal.textMain);
            const float threshY = botY - juce::jlimit(0.1f, 0.9f, (cachedGateThreshDb + 60.0f) / 60.0f) * (botY - topY);
            g.drawDashedLine({ gx, topY, gx, threshY }, dashes, 2, subW);
            g.drawDashedLine({ gx, threshY, grx, botY }, dashes, 2, subW);
            g.setFont(lookAndFeel.monoFont(10.5f));
            const float labelX = juce::jmin(padR - 58.0f, gx + 3.0f * sc);
            g.drawText("GATE CUT", juce::Rectangle<float>(labelX, topY, 58.0f, 12.0f),
                       juce::Justification::centredLeft, false);
        }

        // Ducking overlay (SINGLE or 2-STAGE; Ratio 1.0 gives 0 dB reduction)
        if (cachedDuckAmountPct > 0.5f && cachedDuckRatio > 1.01f)
        {
            const float ratioFactor = 1.0f - (1.0f / cachedDuckRatio);
            const float dip = std::min((botY - topY) * 0.72f,
                                       (cachedDuckAmountPct / 100.0f) * ratioFactor * (botY - topY) * 0.85f);
            const float dx1 = startX;
            const float dx2 = std::min(padR, startX + (cachedDuckMode == 1 ? 88.0f : 44.0f) * sc);
            const float dxMid = startX + (dx2 - startX) * 0.28f;
            juce::Path dPath;
            dPath.startNewSubPath(dx1, topY);
            dPath.lineTo(dxMid, topY + dip);
            if (cachedDuckMode == 1)
                dPath.lineTo(dxMid + (dx2 - dxMid) * 0.36f, topY + dip * 0.55f);
            dPath.lineTo(dx2, topY + 3.0f * sc);

            const float dashes[2] = { 2.0f, 2.0f };
            juce::Path dashed;
            juce::PathStrokeType(1.4f * sc).createDashedStroke(dashed, dPath, dashes, 2);
            g.setColour(pal.textMain);
            g.strokePath(dashed, sd::ui::strokeType(sd::ui::kLineSub, sc));
            g.setFont(lookAndFeel.monoFont(10.5f));
            const juce::String dTxt = (cachedDuckMode == 1) ? "2-STG" : "DUCK";
            g.drawText(dTxt, juce::Rectangle<float>(dxMid - 20.0f, std::min(botY - 12.0f, topY + dip + 1.0f), 40.0f, 12.0f),
                       juce::Justification::centred, false);
        }

        // 4 Early Reflection taps (5 / 11 / 19 / 29 ms * erSize)
        if (cachedErAmountPct > 1.0f)
        {
            static const float kTapMs[4] = { 5.0f, 11.0f, 19.0f, 29.0f };
            const float hScale = (cachedErAmountPct / 100.0f) * (botY - topY) * 0.80f;
            const float tapW = sd::ui::strokeWidth(sd::ui::kLineMain, sc);
            for (int i = 0; i < 4; ++i)
            {
                const float tx = padL + std::min(0.45f, (kTapMs[i] * cachedErSize) / totalMs) * pw;
                const float th = hScale * (1.0f - static_cast<float>(i) * 0.17f);
                const float ty = botY - th;
                g.setColour(pal.textMain);
                g.drawLine(tx, botY, tx, ty, tapW);
                g.setColour(pal.mainAccent);
                g.fillEllipse(tx - 2.0f * sc, ty - 2.0f * sc, 4.0f * sc, 4.0f * sc);
            }
        }

        // Dry impulse marker at left edge
        g.setColour(pal.textMain);
        g.fillRect(padL, topY, juce::jmax(2.0f, 2.5f * sc), botY - topY);
    }

    void paintMetersPanel(juce::Graphics& g, const juce::Rectangle<float>& area,
                          const sd::ui::ThemePalette& pal, float sc, float subW)
    {
        if (area.getWidth() <= 40.0f || area.getHeight() <= 30.0f)
            return;

        const auto inner = area.reduced(9.0f * sc, 5.0f * sc);
        const auto monoSmall = lookAndFeel.monoFont(juce::jmax(10.5f, 10.5f * sc));
        g.setFont(monoSmall);

        // Header row: LEVEL / GR + high-contrast IR MISSING warning pill
        const float hdrH = juce::jmax(15.0f, 16.0f * sc);
        g.setColour(pal.textDisabled);
        g.drawText("LEVEL / GR", juce::Rectangle<float>(inner.getX(), inner.getY(), 76.0f * sc, hdrH),
                   juce::Justification::centredLeft, false);

        if (cachedIrMissing)
        {
            juce::GlyphArrangement ga;
            const juce::String shortName = juce::File(cachedMissingIrFile).getFileName();
            const juce::String alertTxt = shortName.isNotEmpty()
                ? ("IR MISS: " + shortName)
                : "IR MISSING";
            ga.addLineOfText(monoSmall, alertTxt, 0.0f, 0.0f);
            const float aw = juce::jmin(inner.getWidth() - 72.0f * sc,
                                        ga.getBoundingBox(0, -1, true).getWidth() + 8.0f * sc);
            const auto alertRect = juce::Rectangle<float>(inner.getRight() - aw, inner.getY(), aw, hdrH);
            // High contrast: white text on solid grHigh (#D9483B)
            g.setColour(pal.grHigh);
            g.fillRect(alertRect);
            g.setColour(pal.textInverted);
            g.drawFittedText(alertTxt, alertRect.reduced(3.0f, 0.0f).toNearestInt(),
                             juce::Justification::centred, 1, 0.72f);
        }

        // Bottom status row: OPEN / HOLD / SHUT lamps + LIM pill
        const float footH = juce::jmax(15.0f, 16.0f * sc);
        const float footY = inner.getBottom() - footH;
        const auto gState = static_cast<GateDucker::GateState>(cachedGateState < 0 ? 0 : cachedGateState);

        auto drawLamp = [&](float x, float w, const char* txt, bool active, juce::Colour bg, juce::Colour fg, juce::Colour border)
        {
            const juce::Rectangle<float> r(x, footY, w, footH);
            g.setColour(active ? bg : pal.baseBg);
            g.fillRect(r);
            g.setColour(active ? border : pal.borderLine);
            g.drawRect(r, 1.0f);
            g.setColour(active ? fg : pal.textDisabled);
            g.drawFittedText(txt, r.toNearestInt(), juce::Justification::centred, 1, 0.75f);
        };

        const float lampGap = 3.0f * sc;
        const float limW = 34.0f * sc;
        const float availLamps = inner.getWidth() - limW - lampGap * 3.0f;
        const float lw = availLamps / 3.0f;
        drawLamp(inner.getX(), lw, "OPEN", gState == GateDucker::GateState::Open, pal.mainAccent, pal.textMain, pal.textMain);
        drawLamp(inner.getX() + lw + lampGap, lw, "HOLD", gState == GateDucker::GateState::Hold, pal.subDecor, pal.textMain, pal.textMain);
        drawLamp(inner.getX() + (lw + lampGap) * 2.0f, lw, "SHUT", gState == GateDucker::GateState::Shut, pal.headerBandBg, pal.textInverted, pal.headerBandBg);

        // LIM pill (white = OFF, subDecor = ON/armed, mainAccent = actively limiting)
        const auto limRect = juce::Rectangle<float>(inner.getRight() - limW, footY, limW, footH);
        const juce::Colour limBg = !cachedOutLimitOn ? pal.baseBg
                                 : cachedLimActive   ? pal.mainAccent
                                                     : pal.subDecor;
        g.setColour(limBg);
        g.fillRect(limRect);
        g.setColour(cachedOutLimitOn ? pal.textMain : pal.borderLine);
        g.drawRect(limRect, 1.0f);
        g.setColour(cachedOutLimitOn ? pal.textMain : pal.textDisabled);
        g.drawFittedText("LIM", limRect.toNearestInt(), juce::Justification::centred, 1, 0.85f);

        // 3 Horizontal Meter Bars: DRY / WET / GR
        const float barAreaTop = inner.getY() + hdrH + 4.0f * sc;
        const float barAreaBot = footY - 4.0f * sc;
        const float rowStep = (barAreaBot - barAreaTop) / 3.0f;
        const float barH = juce::jmax(8.0f, rowStep - 4.0f * sc);
        const float lblW = 28.0f * sc;
        const float valW = 54.0f * sc;
        const float trackX = inner.getX() + lblW + 3.0f * sc;
        const float trackW = juce::jmax(20.0f, inner.getRight() - valW - 3.0f * sc - trackX);

        auto formatMeterDb = [](float lin) -> juce::String
        {
            if (lin <= 1.0e-4f) return "-inf dB";
            const float db = 20.0f * std::log10(lin);
            if (db <= -60.0f) return "-inf dB";
            return juce::String(db, 1) + " dB";
        };

        auto drawMeterRow = [&](int rowIdx, const char* tag, float norm, juce::Colour fillCol,
                                const juce::String& valTxt, bool rightAlignedFill)
        {
            const float ry = barAreaTop + rowStep * static_cast<float>(rowIdx) + (rowStep - barH) * 0.5f;
            g.setColour(pal.textMain);
            g.drawText(tag, juce::Rectangle<float>(inner.getX(), ry - 1.0f, lblW, barH + 2.0f),
                       juce::Justification::centredLeft, false);

            const juce::Rectangle<float> tr(trackX, ry, trackW, barH);
            g.setColour(pal.baseBg);
            g.fillRect(tr);
            const float fw = juce::jlimit(0.0f, 1.0f, norm) * (tr.getWidth() - 2.0f);
            if (fw > 0.5f)
            {
                g.setColour(fillCol);
                const float fx = rightAlignedFill ? (tr.getRight() - 1.0f - fw) : (tr.getX() + 1.0f);
                g.fillRect(fx, tr.getY() + 1.0f, fw, tr.getHeight() - 2.0f);
            }
            g.setColour(pal.textMain);
            g.drawRect(tr, subW > 1.2f ? 1.2f : subW);

            g.setColour(pal.textMain);
            g.drawFittedText(valTxt,
                             juce::Rectangle<float>(inner.getRight() - valW, ry - 1.0f, valW, barH + 2.0f).toNearestInt(),
                             juce::Justification::centredRight, 1, 0.78f);
        };

        const float dryDb = (meterDryLin > 1.0e-4f) ? 20.0f * std::log10(meterDryLin) : -60.0f;
        const float wetDb = (meterWetLin > 1.0e-4f) ? 20.0f * std::log10(meterWetLin) : -60.0f;
        const float dryNorm = juce::jlimit(0.0f, 1.0f, (dryDb + 60.0f) / 60.0f);
        const float wetNorm = juce::jlimit(0.0f, 1.0f, (wetDb + 60.0f) / 60.0f);
        const float grNorm  = juce::jlimit(0.0f, 1.0f, meterGrDb / 18.0f);
        const juce::Colour grCol = (meterGrDb > 12.0f) ? pal.grHigh
                                 : (meterGrDb > 0.5f)  ? pal.grMid
                                 : pal.headerBandBg;
        const juce::String grTxt = (meterGrDb < 0.05f) ? "0.0 dB" : ("-" + juce::String(meterGrDb, 1) + " dB");

        drawMeterRow(0, "DRY", dryNorm, pal.subDecor, formatMeterDb(meterDryLin), false);
        drawMeterRow(1, "WET", wetNorm, pal.mainAccent, formatMeterDb(meterWetLin), false);
        drawMeterRow(2, "GR",  grNorm,  grCol, grTxt, true);
    }

    SDVerbAudioProcessor& processor;
    RetroLookAndFeel& lookAndFeel;

    float uiScale = 1.0f;

    float meterDryLin = 0.0f;
    float meterWetLin = 0.0f;
    float meterGrDb   = 0.0f;
    int cachedGateState = 0;
    bool cachedLimActive = false;

    float cachedPreDelayMs    = 10.0f;
    float cachedDecaySec      = 0.80f;
    bool  cachedGateActive    = false;
    float cachedGateThreshDb  = -24.0f;
    float cachedHoldMs        = 80.0f;
    float cachedGateRelMs     = 30.0f;
    float cachedWidthPercent  = 100.0f;
    int   cachedTailMode      = 0;
    float cachedNonlinHoldMs  = 320.0f;
    float cachedErAmountPct   = 0.0f;
    float cachedErSize        = 1.0f;
    float cachedDuckAmountPct = 0.0f;
    float cachedDuckRatio     = 1.0f;
    int   cachedDuckMode      = 0;
    bool  cachedOutLimitOn    = true;
    bool  cachedIrMissing     = false;
    juce::String cachedMissingIrFile;
};

} // namespace sdverb
