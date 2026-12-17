#pragma once
#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include "engine/Session.h"
#include <cmath>

namespace minidaw {

class WaveEditor : public juce::Component,
                   private juce::ChangeListener,
                   private juce::ValueTree::Listener,
                   private juce::AsyncUpdater,
                   private juce::Timer {
public:
    WaveEditor(Session& session, te::WaveAudioClip& audioClip)
        : s(session), clip(&audioClip) {
        formats.registerBasicFormats();
        thumbnail = std::make_unique<juce::AudioThumbnail>(512, formats, thumbCache);
        thumbnail->addChangeListener(this);
        auto sourceFile = clip->getSourceFileReference().getFile();
        if (sourceFile.existsAsFile())
            thumbnail->setSource(new juce::FileInputSource(sourceFile));

        clip->state.addListener(this);

        addAndMakeVisible(modeLabel);
        modeLabel.setJustificationType(juce::Justification::centredRight);
        modeLabel.setColour(juce::Label::textColourId, juce::Colour(0xff9bb0b8));

        auto modes = te::TimeStretcher::getPossibleModes(s.engine, true);
        for (int i = 0; i < modes.size(); ++i)
            modeBox.addItem(modes[i], i + 1);
        modeBox.onChange = [this] {
            if (syncing || !clip) return;
            auto chosen = te::TimeStretcher::getModeFromName(s.engine, modeBox.getText());
            s.edit->getUndoManager().beginNewTransaction("Change time-stretch mode");
            clip->setTimeStretchMode(chosen);
            if (chosen == te::TimeStretcher::disabled && clip->getWarpTime())
                clip->setWarpTime(false);
            syncControls();
            if (changed) changed();
        };
        addAndMakeVisible(modeBox);

        warpBtn.setTooltip("Enable warp markers on this audio clip");
        warpBtn.onClick = [this] {
            if (syncing || !clip) return;
            s.edit->getUndoManager().beginNewTransaction("Toggle warp markers");
            bool on = warpBtn.getToggleState();
            clip->setWarpTime(on);
            if (on && clip->getTimeStretchMode() == te::TimeStretcher::disabled)
                clip->setTimeStretchMode(te::TimeStretcher::soundtouchBetter);
            syncControls();
            repaint();
            if (changed) changed();
        };
        addAndMakeVisible(warpBtn);

        addAndMakeVisible(pitchLabel);
        pitchLabel.setJustificationType(juce::Justification::centredRight);
        pitchLabel.setColour(juce::Label::textColourId, juce::Colour(0xff9bb0b8));
        pitchSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        pitchSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 22);
        pitchSlider.setRange(-12, 12, 1);
        pitchSlider.setTextValueSuffix(" st");
        pitchSlider.onDragStart = [this] { s.edit->getUndoManager().beginNewTransaction("Transpose audio clip"); };
        pitchSlider.onValueChange = [this] {
            if (syncing || !clip) return;
            clip->setTranspose((int)std::round(pitchSlider.getValue()));
            if (clip->getTransposeSemiTones(false) != 0 && clip->getTimeStretchMode() == te::TimeStretcher::disabled)
                clip->setTimeStretchMode(te::TimeStretcher::soundtouchBetter);
            syncControls();
            if (changed) changed();
        };
        addAndMakeVisible(pitchSlider);

        transientBtn.setTooltip("Insert warp markers at detected transients");
        transientBtn.onClick = [this] { insertTransientMarkers(); };
        addAndMakeVisible(transientBtn);

        clearBtn.setTooltip("Remove all warp markers");
        clearBtn.onClick = [this] {
            if (!clip) return;
            s.edit->getUndoManager().beginNewTransaction("Clear warp markers");
            clip->getWarpTimeManager().removeAllMarkers();
            selectedMarker = -1;
            repaint();
            if (changed) changed();
        };
        addAndMakeVisible(clearBtn);

        resetBtn.setTooltip("Reset stretch ratio, pitch and warp markers");
        resetBtn.onClick = [this] {
            if (!clip) return;
            s.edit->getUndoManager().beginNewTransaction("Reset audio stretch");
            double oldSpeed = clip->getSpeedRatio();
            clip->setSpeedRatio(1.0);
            clip->setLength(te::TimeDuration::fromSeconds(clip->getPosition().getLength().inSeconds() * oldSpeed), true);
            clip->setTranspose(0);
            clip->setWarpTime(false);
            clip->getWarpTimeManager().removeAllMarkers();
            selectedMarker = -1;
            syncControls();
            repaint();
            if (changed) changed();
        };
        addAndMakeVisible(resetBtn);

        playBtn.onClick = [this] {
            if (!clip) return;
            auto& t = s.edit->getTransport();
            if (t.isPlaying()) {
                t.stop(false, false);
            } else {
                t.setPosition(clip->getPosition().getStart());
                t.play(false);
            }
            updateTimerState();
            repaint();
        };
        addAndMakeVisible(playBtn);

        zoomInBtn.onClick  = [this] { setZoom(zoom * 1.5); };
        zoomOutBtn.onClick = [this] { setZoom(zoom / 1.5); };
        addAndMakeVisible(zoomInBtn);
        addAndMakeVisible(zoomOutBtn);

        setWantsKeyboardFocus(true);
        setSize(960, 420);
        syncControls();
        updateTimerState();
    }

    ~WaveEditor() override {
        stopTimer();
        cancelPendingUpdate();
        if (clip) clip->state.removeListener(this);
        if (thumbnail) thumbnail->removeChangeListener(this);
    }

    bool editsClip(const te::WaveAudioClip* target) const { return clip.get() == target; }
    std::function<void()> changed;

    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff101518));
        if (!clip) return;

        auto area = canvasBounds();
        g.setColour(juce::Colour(0xff141b20));
        g.fillRoundedRectangle(area.toFloat(), 6.0f);
        g.setColour(juce::Colour(0xff2e3b43));
        g.drawRoundedRectangle(area.toFloat(), 6.0f, 1.0f);

        auto rulerArea = area.removeFromTop(24);
        g.setColour(juce::Colour(0xff192228));
        g.fillRect(rulerArea);
        g.setColour(juce::Colour(0xff2e3b43));
        g.drawHorizontalLine(rulerArea.getBottom(), (float)rulerArea.getX(), (float)rulerArea.getRight());

        double span = visibleDuration();
        double startT = viewStart;
        double endT = startT + span;
        double step = span > 20.0 ? 2.0 : (span > 8.0 ? 1.0 : (span > 2.5 ? 0.5 : 0.25));
        double firstTick = std::floor(startT / step) * step;
        for (double t = firstTick; t <= endT + 1e-4; t += step) {
            if (t < startT - 1e-4) continue;
            int x = timeToX(t, area);
            g.setColour(juce::Colour(0xff243038));
            g.drawVerticalLine(x, (float)area.getY(), (float)area.getBottom());
            g.setColour(juce::Colour(0xff8fa3ab));
            g.setFont(juce::FontOptions(11.0f));
            g.drawText(juce::String(t, step < 1.0 ? (step < 0.5 ? 2 : 1) : 0) + "s", x + 3, rulerArea.getY() + 4, 46, 16,
                       juce::Justification::left, false);
        }

        // Waveform
        g.saveState();
        g.reduceClipRegion(area.reduced(1));
        if (thumbnail && thumbnail->getTotalLength() > 0.0) {
            auto& wm = clip->getWarpTimeManager();
            const double srcLen = juce::jmax(0.01, wm.getSourceLength().inSeconds());
            g.setColour(juce::Colour(0xff2bd5ad).withAlpha(0.78f));
            if (!clip->getWarpTime() || wm.getMarkers().size() < 2) {
                const double clipDur = srcLen / juce::jmax(0.05, clip->getSpeedRatio());
                int leftX = timeToX(0.0, area);
                int rightX = timeToX(clipDur, area);
                auto wfRect = area;
                wfRect.setX(leftX);
                wfRect.setWidth(juce::jmax(1, rightX - leftX));
                thumbnail->drawChannels(g, wfRect, 0.0, srcLen, 1.0f);
            } else {
                // Draw warped segments piece-by-piece so markers visually stretch the waveform
                const auto& markers = wm.getMarkers();
                for (int i = 0; i + 1 < markers.size(); ++i) {
                    double s0 = markers[i]->sourceTime.inSeconds();
                    double s1 = markers[i + 1]->sourceTime.inSeconds();
                    double w0 = markers[i]->warpTime.inSeconds();
                    double w1 = markers[i + 1]->warpTime.inSeconds();
                    if (s1 <= s0 || w1 <= w0) continue;
                    int x0 = timeToX(w0, area), x1 = timeToX(w1, area);
                    if (x1 <= x0) continue;
                    auto seg = area;
                    seg.setX(x0);
                    seg.setWidth(x1 - x0);
                    thumbnail->drawChannels(g, seg, s0, s1, 1.0f);
                }
            }
        } else {
            g.setColour(juce::Colour(0xff6f848d));
            g.drawText("Loading waveform...", area, juce::Justification::centred, false);
        }

        // Detected transients
        auto& wm = clip->getWarpTimeManager();
        auto transients = wm.getTransientTimes();
        if (transients.first) {
            g.setColour(juce::Colour(0xffeeb259).withAlpha(0.45f));
            for (auto tp : transients.second) {
                double wt = clip->getWarpTime() ? wm.sourceTimeToWarpTime(tp).inSeconds() : tp.inSeconds();
                int tx = timeToX(wt, area);
                g.drawVerticalLine(tx, (float)area.getY(), (float)area.getY() + 12.0f);
            }
        }

        // Warp markers
        const auto& markers = wm.getMarkers();
        for (int i = 0; i < markers.size(); ++i) {
            double wt = markers[i]->warpTime.inSeconds();
            int mx = timeToX(wt, area);
            bool active = (i == selectedMarker || i == draggingMarker || i == hoveredMarker);
            juce::Colour mc = active ? juce::Colour(0xffffc857) : juce::Colour(0xff39c7aa);
            g.setColour(mc.withAlpha(active ? 0.95f : 0.75f));
            g.drawVerticalLine(mx, (float)area.getY(), (float)area.getBottom());

            juce::Path flag;
            flag.addTriangle((float)mx - 6.0f, (float)area.getY(),
                             (float)mx + 6.0f, (float)area.getY(),
                             (float)mx, (float)area.getY() + 10.0f);
            g.fillPath(flag);
        }

        // Live playhead inside clip
        if (s.edit->getTransport().isPlaying()) {
            auto pos = s.edit->getTransport().getPosition();
            if (pos >= clip->getPosition().getStart() && pos <= clip->getPosition().getEnd()) {
                double rel = (pos - clip->getPosition().getStart()).inSeconds() * clip->getSpeedRatio()
                           + clip->getPosition().getOffset().inSeconds();
                if (clip->getWarpTime())
                    rel = wm.sourceTimeToWarpTime(te::TimePosition::fromSeconds(rel)).inSeconds();
                int px = timeToX(rel, area);
                g.setColour(juce::Colours::white.withAlpha(0.9f));
                g.drawVerticalLine(px, (float)area.getY(), (float)area.getBottom());
            }
        }
        g.restoreState();

        // Hint footer
        g.setColour(juce::Colour(0xff8fa3ab));
        g.setFont(juce::FontOptions(11.5f));
        juce::String info = "Double-click waveform: add warp marker   |   Drag marker: warp time   |   Right-click / Del: remove marker";
        if (clip->getWarpTime())
            info << "   |   Markers: " << markers.size();
        g.drawText(info, area.getX(), getHeight() - 24, area.getWidth(), 18, juce::Justification::centredLeft, false);
    }

    void resized() override {
        auto r = getLocalBounds().reduced(10);
        auto bar = r.removeFromTop(30);
        int x = bar.getX();
        playBtn.setBounds(x, bar.getY() + 2, 54, 26); x += 58;
        modeLabel.setBounds(x, bar.getY() + 3, 46, 24); x += 48;
        modeBox.setBounds(x, bar.getY() + 2, 152, 26); x += 158;
        warpBtn.setBounds(x, bar.getY() + 2, 60, 26); x += 64;
        pitchLabel.setBounds(x, bar.getY() + 3, 36, 24); x += 38;
        pitchSlider.setBounds(x, bar.getY() + 2, 140, 26);

        resetBtn.setBounds(bar.getRight() - 56, bar.getY() + 2, 56, 26);
        clearBtn.setBounds(resetBtn.getX() - 90, bar.getY() + 2, 86, 26);
        transientBtn.setBounds(clearBtn.getX() - 106, bar.getY() + 2, 102, 26);
        zoomInBtn.setBounds(transientBtn.getX() - 28, bar.getY() + 2, 24, 26);
        zoomOutBtn.setBounds(zoomInBtn.getX() - 26, bar.getY() + 2, 24, 26);
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
        auto area = waveBounds();
        if (!area.contains(e.getPosition())) return;
        if (w.deltaY != 0.0f && !e.mods.isShiftDown() && std::abs(w.deltaX) < 0.01f) {
            double anchor = xToTime(e.position.x, area);
            setZoom(zoom * std::pow(1.25, w.deltaY * 2.0), anchor, e.position.x, area);
        } else {
            double delta = (w.deltaX != 0.0f ? -w.deltaX : -w.deltaY) * visibleDuration() * 0.15;
            viewStart = juce::jlimit(0.0, juce::jmax(0.0, totalDuration() - visibleDuration()), viewStart + delta);
            repaint();
        }
    }

    void mouseMove(const juce::MouseEvent& e) override {
        int hit = hitTestMarker(e.position);
        if (hit != hoveredMarker) {
            hoveredMarker = hit;
            setMouseCursor(hit >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        auto area = waveBounds();
        if (!area.contains(e.getPosition()) || !clip) return;

        int hit = hitTestMarker(e.position);
        if (e.mods.isPopupMenu() && hit >= 0) {
            removeMarkerAt(hit);
            return;
        }
        if (hit >= 0) {
            selectedMarker = hit;
            draggingMarker = hit;
            if (!clip->getWarpTime()) {
                s.edit->getUndoManager().beginNewTransaction("Enable warp markers");
                clip->setWarpTime(true);
                if (clip->getTimeStretchMode() == te::TimeStretcher::disabled)
                    clip->setTimeStretchMode(te::TimeStretcher::soundtouchBetter);
                syncControls();
            }
            s.edit->getUndoManager().beginNewTransaction("Move warp marker");
            repaint();
        } else {
            selectedMarker = -1;
            repaint();
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        if (draggingMarker < 0 || !clip) return;
        auto area = waveBounds();
        double targetTime = juce::jmax(0.0, xToTime(e.position.x, area));
        auto& wm = clip->getWarpTimeManager();
        if (juce::isPositiveAndBelow(draggingMarker, wm.getMarkers().size())) {
            wm.moveMarker(draggingMarker, te::TimePosition::fromSeconds(targetTime));
            repaint();
            if (changed) changed();
        }
    }

    void mouseUp(const juce::MouseEvent&) override {
        if (draggingMarker >= 0) {
            draggingMarker = -1;
            repaint();
        }
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override {
        auto area = waveBounds();
        if (!area.contains(e.getPosition()) || !clip) return;
        if (hitTestMarker(e.position) >= 0) return;

        double t = juce::jmax(0.0, xToTime(e.position.x, area));
        s.edit->getUndoManager().beginNewTransaction("Insert warp marker");
        if (!clip->getWarpTime()) {
            clip->setWarpTime(true);
            if (clip->getTimeStretchMode() == te::TimeStretcher::disabled)
                clip->setTimeStretchMode(te::TimeStretcher::soundtouchBetter);
            syncControls();
        }
        auto& wm = clip->getWarpTimeManager();
        auto src = wm.warpTimeToSourceTime(te::TimePosition::fromSeconds(t));
        selectedMarker = wm.insertMarker(te::WarpMarker(src, te::TimePosition::fromSeconds(t)));
        repaint();
        if (changed) changed();
    }

    bool keyPressed(const juce::KeyPress& k) override {
        if ((k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) && selectedMarker >= 0) {
            removeMarkerAt(selectedMarker);
            return true;
        }
        return false;
    }

private:
    Session& s;
    te::WaveAudioClip::Ptr clip;
    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache thumbCache {4};
    std::unique_ptr<juce::AudioThumbnail> thumbnail;

    juce::Label modeLabel {"", "Stretch"}, pitchLabel {"", "Pitch"};
    juce::ComboBox modeBox;
    juce::ToggleButton warpBtn {"Warp"};
    juce::Slider pitchSlider;
    juce::TextButton playBtn {"Play"}, transientBtn {"Auto transients"}, clearBtn {"Clear markers"}, resetBtn {"Reset"},
                     zoomInBtn {"+"}, zoomOutBtn {"-"};

    bool syncing = false;
    double zoom = 1.0, viewStart = 0.0;
    int selectedMarker = -1;
    int hoveredMarker = -1;
    int draggingMarker = -1;

    juce::Rectangle<int> canvasBounds() const {
        auto r = getLocalBounds().reduced(10);
        r.removeFromTop(38);
        r.removeFromBottom(26);
        return r;
    }

    juce::Rectangle<int> waveBounds() const {
        auto r = canvasBounds();
        r.removeFromTop(24);
        return r;
    }

    double totalDuration() const {
        double srcLen = clip ? clip->getWarpTimeManager().getSourceLength().inSeconds() : 4.0;
        double warpEnd = (clip && clip->getWarpTime()) ? clip->getWarpTimeManager().getWarpedEnd().inSeconds() : srcLen;
        return juce::jmax(1.0, juce::jmax(srcLen, warpEnd) * 1.05);
    }

    double visibleDuration() const {
        return totalDuration() / juce::jmax(1.0, zoom);
    }

    void setZoom(double nextZoom, double anchorTime = -1.0, float anchorX = -1.0f, juce::Rectangle<int> area = {}) {
        zoom = juce::jlimit(1.0, 32.0, nextZoom);
        double vis = visibleDuration();
        if (anchorTime >= 0.0 && area.getWidth() > 0) {
            double norm = (double)(anchorX - area.getX()) / (double)area.getWidth();
            viewStart = anchorTime - norm * vis;
        }
        viewStart = juce::jlimit(0.0, juce::jmax(0.0, totalDuration() - vis), viewStart);
        repaint();
    }

    int timeToX(double t, juce::Rectangle<int> area) const {
        return area.getX() + juce::roundToInt(((t - viewStart) / visibleDuration()) * area.getWidth());
    }

    double xToTime(float x, juce::Rectangle<int> area) const {
        return viewStart + ((double)(x - area.getX()) / juce::jmax(1, area.getWidth())) * visibleDuration();
    }

    void updateTimerState() {
        bool playing = isShowing() && s.edit->getTransport().isPlaying();
        playBtn.setButtonText(playing ? "Stop" : "Play");
        if (playing) {
            if (!isTimerRunning()) startTimerHz(25);
        } else {
            stopTimer();
        }
    }

    void timerCallback() override {
        if (!s.edit->getTransport().isPlaying()) {
            stopTimer();
            playBtn.setButtonText("Play");
        }
        repaint();
    }

    void visibilityChanged() override { updateTimerState(); }

    int hitTestMarker(juce::Point<float> p) const {
        if (!clip) return -1;
        auto area = waveBounds();
        const auto& markers = clip->getWarpTimeManager().getMarkers();
        int best = -1;
        float bestDist = 9.0f;
        for (int i = 0; i < markers.size(); ++i) {
            float mx = (float)timeToX(markers[i]->warpTime.inSeconds(), area);
            float d = std::abs(mx - p.x);
            if (d < bestDist) {
                bestDist = d;
                best = i;
            }
        }
        return best;
    }

    void removeMarkerAt(int idx) {
        if (!clip) return;
        auto& wm = clip->getWarpTimeManager();
        if (!juce::isPositiveAndBelow(idx, wm.getMarkers().size())) return;
        s.edit->getUndoManager().beginNewTransaction("Remove warp marker");
        wm.removeMarker(idx);
        selectedMarker = -1;
        hoveredMarker = -1;
        repaint();
        if (changed) changed();
    }

    void insertTransientMarkers() {
        if (!clip) return;
        auto& wm = clip->getWarpTimeManager();
        auto transients = wm.getTransientTimes();
        if (!transients.first || transients.second.isEmpty()) {
            s.message = "Transient detection in progress or no transients found";
            repaint();
            return;
        }
        s.edit->getUndoManager().beginNewTransaction("Add transient warp markers");
        if (!clip->getWarpTime()) {
            clip->setWarpTime(true);
            if (clip->getTimeStretchMode() == te::TimeStretcher::disabled)
                clip->setTimeStretchMode(te::TimeStretcher::soundtouchBetter);
        }
        for (auto tp : transients.second) {
            auto wt = wm.sourceTimeToWarpTime(tp);
            wm.insertMarker(te::WarpMarker(tp, wt));
        }
        syncControls();
        repaint();
        if (changed) changed();
    }

    void syncControls() {
        if (!clip) return;
        syncing = true;
        auto modeName = te::TimeStretcher::getNameOfMode(clip->getTimeStretchMode());
        for (int i = 0; i < modeBox.getNumItems(); ++i) {
            if (modeBox.getItemText(i) == modeName) {
                modeBox.setSelectedItemIndex(i, juce::dontSendNotification);
                break;
            }
        }
        warpBtn.setToggleState(clip->getWarpTime(), juce::dontSendNotification);
        pitchSlider.setValue(clip->getTransposeSemiTones(false), juce::dontSendNotification);
        syncing = false;
    }

    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }
    void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier&) override { triggerAsyncUpdate(); }
    void valueTreeChildAdded(juce::ValueTree&, juce::ValueTree&) override { triggerAsyncUpdate(); }
    void valueTreeChildRemoved(juce::ValueTree&, juce::ValueTree&, int) override { triggerAsyncUpdate(); }

    void handleAsyncUpdate() override {
        syncControls();
        repaint();
    }
};

} // namespace minidaw
