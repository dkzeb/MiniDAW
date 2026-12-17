#pragma once

#include "ui/theme/Theme.h"

#include <JuceHeader.h>
#include <functional>

namespace minidaw {

// Compact interactive waveform preview for the Audio Clip Inspector.
// Displays cached waveform peaks with draggable Start (S), End (E),
// and optional Loop In (L) / Loop Out (R) markers. No idle timers.
class ClipWaveformPreview : public juce::Component, private juce::ChangeListener {
public:
    std::function<void(const juce::String&)> onBeginTransaction;
    std::function<void(double startFrac)> onStartFracChanged;
    std::function<void(double endFrac)> onEndFracChanged;
    std::function<void(double loopStartFrac, double loopEndFrac)> onLoopRangeFracChanged;

    ClipWaveformPreview() {
        formats.registerBasicFormats();
        thumbnail.addChangeListener(this);
    }

    ~ClipWaveformPreview() override {
        thumbnail.removeChangeListener(this);
    }

    void setClipData(const juce::File& file,
                     double newStartFrac,
                     double newEndFrac,
                     bool newLoopEnabled,
                     double newLoopStartFrac,
                     double newLoopEndFrac) {
        if (file != currentFile) {
            currentFile = file;
            if (file.existsAsFile())
                thumbnail.setSource(new juce::FileInputSource(file));
            else
                thumbnail.clear();
        }
        startFrac = juce::jlimit(0.0, 0.99, newStartFrac);
        endFrac = juce::jlimit(startFrac + 0.005, 1.0, newEndFrac);
        loopEnabled = newLoopEnabled;
        loopStartFrac = juce::jlimit(0.0, 0.99, newLoopStartFrac);
        loopEndFrac = juce::jlimit(loopStartFrac + 0.005, 1.0, newLoopEndFrac);
        repaint();
    }

    void clear() {
        currentFile = juce::File();
        thumbnail.clear();
        repaint();
    }

    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(Palette::recessed);
        g.fillRoundedRectangle(r, 4.0f);

        auto waveArea = getLocalBounds().reduced(2, 11);
        if (waveArea.getWidth() < 8 || waveArea.getHeight() < 8) return;

        // Center zero line
        g.setColour(Palette::border.withAlpha(0.55f));
        g.drawHorizontalLine(waveArea.getCentreY(), (float)waveArea.getX(), (float)waveArea.getRight());

        // Waveform
        if (thumbnail.getTotalLength() > 0.0) {
            g.setColour(Palette::accent.withAlpha(0.75f));
            thumbnail.drawChannels(g, waveArea, 0.0, thumbnail.getTotalLength(), 0.92f);
        } else {
            g.setColour(Palette::ink.withAlpha(0.35f));
            g.setFont(juce::FontOptions(10.0f));
            g.drawText("No audio waveform", waveArea, juce::Justification::centred);
        }

        const int x0 = waveArea.getX();
        const int w = waveArea.getWidth();
        const int sx = x0 + juce::roundToInt(startFrac * w);
        const int ex = x0 + juce::roundToInt(endFrac * w);

        // Shade inactive regions outside clip [Start, End]
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        if (sx > x0)
            g.fillRect(x0, waveArea.getY(), sx - x0, waveArea.getHeight());
        if (ex < waveArea.getRight())
            g.fillRect(ex, waveArea.getY(), waveArea.getRight() - ex, waveArea.getHeight());

        // Loop region highlight + bottom handles
        if (loopEnabled) {
            const int lx = x0 + juce::roundToInt(loopStartFrac * w);
            const int rx = x0 + juce::roundToInt(loopEndFrac * w);
            const auto loopCol = juce::Colour(0xffe0a040);
            g.setColour(loopCol.withAlpha(0.22f));
            g.fillRect(lx, waveArea.getY(), juce::jmax(2, rx - lx), waveArea.getHeight());
            g.setColour(loopCol.withAlpha(0.9f));
            g.drawVerticalLine(lx, (float)waveArea.getY(), (float)getHeight() - 1.0f);
            g.drawVerticalLine(rx, (float)waveArea.getY(), (float)getHeight() - 1.0f);

            // Bottom flags for Loop In / Loop Out
            juce::Path lFlag, rFlag;
            const float by = (float)getHeight() - 1.0f;
            lFlag.addTriangle((float)lx, by, (float)(lx + 8), by, (float)lx, by - 9.0f);
            rFlag.addTriangle((float)rx, by, (float)(rx - 8), by, (float)rx, by - 9.0f);
            g.fillPath(lFlag);
            g.fillPath(rFlag);
        }

        // Start / End vertical lines + top flags
        g.setColour(Palette::accent);
        g.drawVerticalLine(sx, 1.0f, (float)waveArea.getBottom());
        g.drawVerticalLine(ex, 1.0f, (float)waveArea.getBottom());
        juce::Path sFlag, eFlag;
        sFlag.addTriangle((float)sx, 1.0f, (float)(sx + 9), 1.0f, (float)sx, 10.0f);
        eFlag.addTriangle((float)ex, 1.0f, (float)(ex - 9), 1.0f, (float)ex, 10.0f);
        g.fillPath(sFlag);
        g.fillPath(eFlag);

        // Border
        g.setColour(Palette::border);
        g.drawRoundedRectangle(r, 4.0f, 1.0f);
    }

    void mouseMove(const juce::MouseEvent& e) override {
        setMouseCursor(hitHandle(e.getPosition()) != 0
            ? juce::MouseCursor::LeftRightResizeCursor
            : juce::MouseCursor::NormalCursor);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        activeHandle = hitHandle(e.getPosition());
        if (activeHandle == 0) {
            // Clicking directly on the top half drags nearest Start/End; bottom half with loop drags nearest Loop In/Out
            const double frac = xToFrac(e.x);
            if (loopEnabled && e.y > getHeight() / 2)
                activeHandle = (std::abs(frac - loopStartFrac) <= std::abs(frac - loopEndFrac)) ? 3 : 4;
            else
                activeHandle = (std::abs(frac - startFrac) <= std::abs(frac - endFrac)) ? 1 : 2;
        }
        if (onBeginTransaction) {
            if (activeHandle == 1 || activeHandle == 2) onBeginTransaction("Adjust clip start / end");
            else onBeginTransaction("Adjust clip loop points");
        }
        applyDrag(e.x);
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        if (activeHandle != 0) applyDrag(e.x);
    }

    void mouseUp(const juce::MouseEvent&) override {
        activeHandle = 0;
    }

private:
    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache cache { 4 };
    juce::AudioThumbnail thumbnail { 512, formats, cache };
    juce::File currentFile;

    double startFrac = 0.0;
    double endFrac = 1.0;
    bool loopEnabled = false;
    double loopStartFrac = 0.0;
    double loopEndFrac = 1.0;
    int activeHandle = 0; // 1=start, 2=end, 3=loopStart, 4=loopEnd

    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }

    double xToFrac(int x) const {
        const int x0 = 2;
        const int w = juce::jmax(1, getWidth() - 4);
        return juce::jlimit(0.0, 1.0, (double)(x - x0) / (double)w);
    }

    int hitHandle(juce::Point<int> p) const {
        const int x0 = 2;
        const int w = juce::jmax(1, getWidth() - 4);
        const int sx = x0 + juce::roundToInt(startFrac * w);
        const int ex = x0 + juce::roundToInt(endFrac * w);
        if (loopEnabled && p.y >= getHeight() - 18) {
            const int lx = x0 + juce::roundToInt(loopStartFrac * w);
            const int rx = x0 + juce::roundToInt(loopEndFrac * w);
            if (std::abs(p.x - lx) <= 8) return 3;
            if (std::abs(p.x - rx) <= 8) return 4;
        }
        if (std::abs(p.x - sx) <= 8) return 1;
        if (std::abs(p.x - ex) <= 8) return 2;
        if (loopEnabled) {
            const int lx = x0 + juce::roundToInt(loopStartFrac * w);
            const int rx = x0 + juce::roundToInt(loopEndFrac * w);
            if (std::abs(p.x - lx) <= 7) return 3;
            if (std::abs(p.x - rx) <= 7) return 4;
        }
        return 0;
    }

    void applyDrag(int x) {
        const double frac = xToFrac(x);
        if (activeHandle == 1) {
            startFrac = juce::jlimit(0.0, endFrac - 0.01, frac);
            if (onStartFracChanged) onStartFracChanged(startFrac);
        } else if (activeHandle == 2) {
            endFrac = juce::jlimit(startFrac + 0.01, 1.0, frac);
            if (onEndFracChanged) onEndFracChanged(endFrac);
        } else if (activeHandle == 3 && loopEnabled) {
            loopStartFrac = juce::jlimit(0.0, loopEndFrac - 0.01, frac);
            if (onLoopRangeFracChanged) onLoopRangeFracChanged(loopStartFrac, loopEndFrac);
        } else if (activeHandle == 4 && loopEnabled) {
            loopEndFrac = juce::jlimit(loopStartFrac + 0.01, 1.0, frac);
            if (onLoopRangeFracChanged) onLoopRangeFracChanged(loopStartFrac, loopEndFrac);
        }
        repaint();
    }
};

} // namespace minidaw
