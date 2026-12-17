#pragma once
#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <cmath>
#include "engine/Session.h"
#include "ui/theme/Theme.h"
#include <vector>

namespace minidaw {

class ChannelRack : public juce::Component,
                    private juce::ValueTree::Listener,
                    private juce::AsyncUpdater,
                    private juce::Timer {
public:
    std::function<void()> changed, openPianoRoll;

    explicit ChannelRack(Session& session) : s(session) {
        for (auto* b : {&newPatternBtn, &clonePatternBtn, &addSampleBtn, &clearBtn, &pianoBtn})
            addAndMakeVisible(b);

        patternBox.onChange = [this] {
            if (syncingUI || !sampler) return;
            int idx = patternBox.getSelectedItemIndex();
            auto clips = patternClipsFor(sampler);
            if (juce::isPositiveAndBelow(idx, clips.size())) {
                s.selectedClip = clips[idx];
                syncFromSession();
                if (changed) changed();
            }
        };
        addAndMakeVisible(patternBox);

        stepsBox.addItem("16 steps (1 bar)", 16);
        stepsBox.addItem("32 steps (2 bars)", 32);
        stepsBox.setSelectedId(16, juce::dontSendNotification);
        stepsBox.onChange = [this] {
            if (syncingUI) return;
            numSteps = stepsBox.getSelectedId() == 32 ? 32 : 16;
            if (clip) {
                auto startBeat = s.edit->tempoSequence.toBeats(clip->getPosition().getStart());
                auto endTime = s.edit->tempoSequence.toTime(startBeat + te::BeatDuration::fromBeats(numSteps * 0.25));
                s.edit->getUndoManager().beginNewTransaction("Resize pattern");
                clip->setEnd(endTime, true);
                if (changed) changed();
            }
            repaint();
        };
        addAndMakeVisible(stepsBox);

        swingLabel.setJustificationType(juce::Justification::centredRight);
        swingLabel.setColour(juce::Label::textColourId, juce::Colour(0xff9bb0b8));
        addAndMakeVisible(swingLabel);

        swingSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        swingSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 22);
        swingSlider.setRange(0.0, 75.0, 1.0);
        swingSlider.setTextValueSuffix("%");
        swingSlider.onDragStart = [this] { s.edit->getUndoManager().beginNewTransaction("Pattern swing"); };
        swingSlider.onValueChange = [this] {
            if (syncingUI) return;
            applySwingToClip();
        };
        addAndMakeVisible(swingSlider);

        newPatternBtn.onClick   = [this] { createOrSelectPattern(true, false); };
        clonePatternBtn.onClick = [this] { createOrSelectPattern(true, true); };
        addSampleBtn.onClick    = [this] { chooseAndAddSample(-1); };
        clearBtn.onClick = [this] {
            if (!clip) return;
            s.edit->getUndoManager().beginNewTransaction("Clear pattern");
            clip->getSequence().clear(&s.edit->getUndoManager());
            repaint();
            if (changed) changed();
        };
        pianoBtn.onClick = [this] {
            if (clip) {
                s.selectedClip = clip;
                if (openPianoRoll) openPianoRoll();
            }
        };

        setSize(920, 420);
        syncFromSession();
    }

    ~ChannelRack() override {
        stopTimer();
        cancelPendingUpdate();
        detachListeners();
    }

    void syncFromSession() {
        te::SamplerPlugin* nextSampler = findActiveSampler();
        te::MidiClip* nextClip = findActivePatternClip(nextSampler);

        if (sampler.get() != nextSampler || clip.get() != nextClip) {
            detachListeners();
            sampler = nextSampler;
            clip = nextClip;
            if (sampler) sampler->state.addListener(this);
            if (clip) {
                clip->state.addListener(this);
                auto lenBeats = s.edit->tempoSequence.toBeats(clip->getPosition().getEnd()).inBeats()
                              - s.edit->tempoSequence.toBeats(clip->getPosition().getStart()).inBeats();
                numSteps = lenBeats > 5.0 ? 32 : 16;
                syncingUI = true;
                stepsBox.setSelectedId(numSteps, juce::dontSendNotification);
                syncingUI = false;
            }
        }
        refreshPatternBox();
        if (sampler) {
            int maxScroll = juce::jmax(0, sampler->getNumSounds() * rowH - (gridArea().getHeight() - 12));
            scrollY = juce::jlimit(0, maxScroll, scrollY);
        } else {
            scrollY = 0;
        }
        updateTimerState();
        repaint();
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(Palette::bg);
        auto area = gridArea();
        g.setColour(Palette::panel);
        g.fillRoundedRectangle(area.toFloat(), 6.0f);
        g.setColour(Palette::border);
        g.drawRoundedRectangle(area.toFloat(), 6.0f, 1.0f);

        if (!sampler || sampler->getNumSounds() == 0) {
            g.setColour(Palette::ink.withAlpha(0.7f));
            g.setFont(13.0f);
            g.drawText("No drum/sample channels yet. Click '+ New pattern' for a starter kit or '+ Add sample' to load WAVs.",
                       area.reduced(20), juce::Justification::centred, true);
            return;
        }

        const int rows = sampler->getNumSounds();
        const int playStep = currentPlayStep();

        g.saveState();
        g.reduceClipRegion(area.reduced(2));

        for (int row = 0; row < rows; ++row) {
            auto r = rowBounds(row, area);
            if (r.getBottom() < area.getY() || r.getY() > area.getBottom()) continue;

            // Left channel strip
            auto strip = r.removeFromLeft(labelWidth);
            auto colour = Palette::channelColour(row);
            g.setColour(Palette::raised);
            g.fillRoundedRectangle(strip.reduced(3, 2).toFloat(), 4.0f);
            g.setColour(colour);
            g.fillRoundedRectangle((float)strip.getX() + 4.0f, (float)strip.getY() + 5.0f, 4.0f, (float)strip.getHeight() - 10.0f, 2.0f);

            g.setColour(Palette::ink);
            g.setFont(12.5f);
            g.drawText(sampler->getSoundName(row), strip.getX() + 14, strip.getY(), strip.getWidth() - 102, strip.getHeight(),
                       juce::Justification::centredLeft, true);

            // Mute, Gain, Replace & Remove controls
            auto mRect  = muteButtonRect(row, area);
            auto gRect  = gainBarRect(row, area);
            auto ldRect = loadButtonRect(row, area);
            auto rmRect = removeButtonRect(row, area);

            bool isMuted = isChannelMuted(row);
            g.setColour(isMuted ? juce::Colour(0xff9a4444) : Palette::recessed);
            g.fillRoundedRectangle(mRect.toFloat(), 3.0f);
            g.setColour(isMuted ? juce::Colours::white : Palette::ink.withAlpha(0.75f));
            g.setFont(10.5f);
            g.drawText("M", mRect, juce::Justification::centred, false);

            float gainDb = sampler->getSoundGainDb(row);
            float gNorm = isMuted ? 0.0f : juce::jlimit(0.0f, 1.0f, (gainDb + 24.0f) / 30.0f);
            g.setColour(Palette::recessed);
            g.fillRoundedRectangle(gRect.toFloat(), 3.0f);
            g.setColour(colour.withAlpha(0.75f));
            auto gFill = gRect.toFloat();
            gFill.setWidth(gFill.getWidth() * gNorm);
            g.fillRoundedRectangle(gFill, 3.0f);

            g.setColour(Palette::recessed);
            g.fillRoundedRectangle(ldRect.toFloat(), 3.0f);
            g.fillRoundedRectangle(rmRect.toFloat(), 3.0f);
            g.setColour(Palette::ink.withAlpha(0.75f));
            g.setFont(11.0f);
            g.drawText("...", ldRect, juce::Justification::centred, false);
            g.drawText("x", rmRect, juce::Justification::centred, false);

            // Step pads (with velocity bar height)
            const int note = sampler->getKeyNote(row);
            for (int step = 0; step < numSteps; ++step) {
                auto pad = stepRect(row, step, area);
                bool groupAlt = ((step / 4) % 2) == 1;
                int vel = hitVelocity(note, step);
                bool active = vel > 0;
                bool isPlay = (step == playStep);

                g.setColour(juce::Colour(groupAlt ? 0xff222b32 : 0xff2b363e));
                g.fillRoundedRectangle(pad.toFloat(), 4.0f);
                if (active) {
                    float vNorm = juce::jlimit(0.15f, 1.0f, vel / 127.0f);
                    auto fillR = pad.toFloat();
                    float h = fillR.getHeight() * vNorm;
                    fillR.setY(fillR.getBottom() - h);
                    fillR.setHeight(h);
                    g.setColour(isMuted ? colour.withAlpha(0.35f) : colour);
                    g.fillRoundedRectangle(fillR, 3.5f);
                }
                g.setColour(isPlay ? juce::Colours::white : (active ? colour.brighter(0.25f) : Palette::border));
                g.drawRoundedRectangle(pad.toFloat(), 4.0f, isPlay ? 1.6f : 1.0f);
            }
        }
        g.restoreState();
    }

    void resized() override {
        auto r = getLocalBounds().reduced(10);
        auto bar = r.removeFromTop(30);
        patternBox.setBounds(bar.getX(), bar.getY(), 128, 26);
        newPatternBtn.setBounds(patternBox.getRight() + 5, bar.getY(), 58, 26);
        clonePatternBtn.setBounds(newPatternBtn.getRight() + 5, bar.getY(), 56, 26);
        addSampleBtn.setBounds(clonePatternBtn.getRight() + 5, bar.getY(), 96, 26);
        stepsBox.setBounds(addSampleBtn.getRight() + 5, bar.getY(), 132, 26);
        swingLabel.setBounds(stepsBox.getRight() + 4, bar.getY() + 2, 42, 22);
        swingSlider.setBounds(swingLabel.getRight() + 2, bar.getY() + 2, 118, 22);
        pianoBtn.setBounds(bar.getRight() - 82, bar.getY(), 82, 26);
        clearBtn.setBounds(pianoBtn.getX() - 62, bar.getY(), 58, 26);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        auto area = gridArea();
        if (!area.contains(e.getPosition()) || !sampler) return;
        dragRow = -1; dragStep = -1; dragGainRow = -1;

        const int rows = sampler->getNumSounds();
        for (int row = 0; row < rows; ++row) {
            if (muteButtonRect(row, area).contains(e.getPosition())) {
                toggleChannelMute(row);
                return;
            }
            if (gainBarRect(row, area).contains(e.getPosition())) {
                dragGainRow = row;
                s.edit->getUndoManager().beginNewTransaction("Channel volume");
                updateChannelGainFromX(row, e.position.x, area);
                return;
            }
            if (removeButtonRect(row, area).contains(e.getPosition())) {
                s.edit->getUndoManager().beginNewTransaction("Remove channel sample");
                sampler->removeSound(row);
                if (row < (int)savedGainDb.size())
                    savedGainDb.erase(savedGainDb.begin() + row);
                repaint();
                if (changed) changed();
                return;
            }
            if (loadButtonRect(row, area).contains(e.getPosition())) {
                chooseAndAddSample(row);
                return;
            }
            auto strip = rowBounds(row, area).removeFromLeft(labelWidth);
            if (strip.contains(e.getPosition())) {
                juce::BigInteger keys;
                keys.setBit(sampler->getKeyNote(row));
                sampler->playNotes(keys);
                return;
            }
            for (int step = 0; step < numSteps; ++step) {
                if (stepRect(row, step, area).contains(e.getPosition())) {
                    bool existed = hitVelocity(sampler->getKeyNote(row), step) > 0;
                    toggleStep(row, step, e.mods.isPopupMenu());
                    if (!existed && !e.mods.isPopupMenu()) {
                        dragRow = row;
                        dragStep = step;
                        dragStartY = e.position.y;
                        dragStartVel = 100;
                    } else if (existed && !e.mods.isPopupMenu()) {
                        // Also allow dragging existing step if user holds Shift
                    }
                    return;
                }
            }
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        auto area = gridArea();
        if (dragGainRow >= 0 && sampler) {
            updateChannelGainFromX(dragGainRow, e.position.x, area);
            return;
        }
        if (dragRow >= 0 && dragStep >= 0 && sampler && clip) {
            int vel = juce::jlimit(15, 127, dragStartVel + juce::roundToInt((dragStartY - e.position.y) * 1.5f));
            setStepVelocity(sampler->getKeyNote(dragRow), dragStep, vel);
        }
    }

    void mouseUp(const juce::MouseEvent&) override {
        dragRow = -1; dragStep = -1; dragGainRow = -1;
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
        if (!sampler || !gridArea().contains(e.getPosition())) return;
        int maxScroll = juce::jmax(0, sampler->getNumSounds() * rowH - (gridArea().getHeight() - 12));
        scrollY = juce::jlimit(0, maxScroll, scrollY - juce::roundToInt(w.deltaY * 40.0f));
        repaint();
    }

private:
    Session& s;
    juce::ReferenceCountedObjectPtr<te::SamplerPlugin> sampler;
    te::MidiClip::Ptr clip;
    juce::TextButton newPatternBtn {"+ New"}, clonePatternBtn {"Clone"}, addSampleBtn {"+ Add sample"},
                     clearBtn {"Clear"}, pianoBtn {"Piano roll"};
    juce::ComboBox patternBox, stepsBox;
    juce::Label swingLabel {"", "Swing"};
    juce::Slider swingSlider;
    std::unique_ptr<juce::FileChooser> chooser;
    bool syncingUI = false;
    int numSteps = 16;
    int scrollY = 0;
    int dragRow = -1, dragStep = -1, dragGainRow = -1, dragStartVel = 100;
    float dragStartY = 0.0f;
    std::vector<float> savedGainDb;
    static constexpr int labelWidth = 248, rowH = 38;

    juce::Rectangle<int> gridArea() const {
        auto r = getLocalBounds().reduced(10);
        r.removeFromTop(38);
        return r;
    }

    juce::Rectangle<int> rowBounds(int row, juce::Rectangle<int> area) const {
        return {area.getX() + 4, area.getY() + 6 + row * rowH - scrollY, area.getWidth() - 8, rowH - 2};
    }

    juce::Rectangle<int> muteButtonRect(int row, juce::Rectangle<int> area) const {
        auto strip = rowBounds(row, area).removeFromLeft(labelWidth);
        return {strip.getRight() - 96, strip.getY() + 7, 20, 22};
    }

    juce::Rectangle<int> gainBarRect(int row, juce::Rectangle<int> area) const {
        auto strip = rowBounds(row, area).removeFromLeft(labelWidth);
        return {strip.getRight() - 73, strip.getY() + 11, 24, 14};
    }

    juce::Rectangle<int> loadButtonRect(int row, juce::Rectangle<int> area) const {
        auto strip = rowBounds(row, area).removeFromLeft(labelWidth);
        return {strip.getRight() - 46, strip.getY() + 7, 20, 22};
    }

    juce::Rectangle<int> removeButtonRect(int row, juce::Rectangle<int> area) const {
        auto strip = rowBounds(row, area).removeFromLeft(labelWidth);
        return {strip.getRight() - 23, strip.getY() + 7, 18, 22};
    }

    bool isChannelMuted(int row) const {
        return sampler && sampler->getSoundGainDb(row) <= -90.0f;
    }

    void toggleChannelMute(int row) {
        if (!sampler) return;
        if ((int)savedGainDb.size() <= row) savedGainDb.resize((size_t)row + 1, 0.0f);
        s.edit->getUndoManager().beginNewTransaction("Toggle channel mute");
        if (isChannelMuted(row)) {
            sampler->setSoundGains(row, savedGainDb[(size_t)row], sampler->getSoundPan(row));
        } else {
            savedGainDb[(size_t)row] = sampler->getSoundGainDb(row);
            sampler->setSoundGains(row, -100.0f, sampler->getSoundPan(row));
        }
        repaint();
    }

    void updateChannelGainFromX(int row, float x, juce::Rectangle<int> area) {
        if (!sampler) return;
        auto gRect = gainBarRect(row, area);
        float norm = juce::jlimit(0.0f, 1.0f, (x - (float)gRect.getX()) / juce::jmax(1.0f, (float)gRect.getWidth()));
        float db = -24.0f + norm * 30.0f;
        if ((int)savedGainDb.size() <= row) savedGainDb.resize((size_t)row + 1, 0.0f);
        savedGainDb[(size_t)row] = db;
        sampler->setSoundGains(row, db, sampler->getSoundPan(row));
        repaint();
    }

    double stepBeatPosition(int step) const {
        double swingOffset = (step % 2 == 1) ? (swingSlider.getValue() / 100.0) * 0.125 : 0.0;
        return step * 0.25 + swingOffset;
    }

    te::MidiNote* findStepNote(int note, int step) const {
        if (!clip) return nullptr;
        const double baseBeat = step * 0.25;
        for (auto* n : clip->getSequence().getNotes())
            if (n->getNoteNumber() == note && std::abs(n->getStartBeat().inBeats() - baseBeat) < 0.11)
                return n;
        return nullptr;
    }

    void setStepVelocity(int note, int step, int velocity) {
        if (auto* n = findStepNote(note, step)) {
            n->setVelocity(velocity, &s.edit->getUndoManager());
            repaint();
            if (changed) changed();
        }
    }

    void applySwingToClip() {
        if (!clip) return;
        auto* um = &s.edit->getUndoManager();
        auto notes = clip->getSequence().getNotes();
        for (int step = 1; step < numSteps; step += 2) {
            double newBeat = stepBeatPosition(step);
            for (auto* n : notes) {
                if (std::abs(n->getStartBeat().inBeats() - step * 0.25) < 0.11)
                    n->setStartAndLength(te::BeatPosition::fromBeats(newBeat), n->getLengthBeats(), um);
            }
        }
        repaint();
        if (changed) changed();
    }

    juce::Rectangle<int> stepRect(int row, int step, juce::Rectangle<int> area) const {
        auto r = rowBounds(row, area);
        r.removeFromLeft(labelWidth + 4);
        int padW = juce::jmax(10, r.getWidth() / numSteps);
        return {r.getX() + step * padW + 2, r.getY() + 4, padW - 4, r.getHeight() - 8};
    }

    te::SamplerPlugin* findActiveSampler() const {
        if (auto* t = s.track())
            for (auto* p : t->pluginList.getPlugins())
                if (auto* sp = dynamic_cast<te::SamplerPlugin*>(p)) return sp;
        for (auto* t : te::getAudioTracks(*s.edit))
            for (auto* p : t->pluginList.getPlugins())
                if (auto* sp = dynamic_cast<te::SamplerPlugin*>(p)) return sp;
        return nullptr;
    }

    te::MidiClip* findActivePatternClip(te::SamplerPlugin* sp) const {
        if (auto* mc = dynamic_cast<te::MidiClip*>(s.selectedClip.get()))
            if (!sp || mc->getTrack() == sp->getOwnerTrack()) return mc;
        if (sp)
            if (auto* t = dynamic_cast<te::AudioTrack*>(sp->getOwnerTrack()))
                for (auto* c : t->getClips())
                    if (auto* mc = dynamic_cast<te::MidiClip*>(c)) return mc;
        return nullptr;
    }

    juce::Array<te::MidiClip*> patternClipsFor(te::SamplerPlugin* sp) const {
        juce::Array<te::MidiClip*> out;
        if (!sp) return out;
        if (auto* t = dynamic_cast<te::AudioTrack*>(sp->getOwnerTrack()))
            for (auto* c : t->getClips())
                if (auto* mc = dynamic_cast<te::MidiClip*>(c)) out.add(mc);
        return out;
    }

    void refreshPatternBox() {
        syncingUI = true;
        patternBox.clear(juce::dontSendNotification);
        auto clips = patternClipsFor(sampler);
        int selIdx = -1;
        for (int i = 0; i < clips.size(); ++i) {
            patternBox.addItem(clips[i]->getName(), i + 1);
            if (clips[i] == clip.get()) selIdx = i;
        }
        if (selIdx >= 0) patternBox.setSelectedItemIndex(selIdx, juce::dontSendNotification);
        clonePatternBtn.setEnabled(clip != nullptr);
        syncingUI = false;
    }

    static juce::File factorySoundsFolder() {
        auto factory = juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                           .getParentDirectory().getChildFile("../share/minidaw/Sounds");
        if (!factory.isDirectory()) factory = juce::File(MINIDAW_BUILD_SOUNDS);
        return factory;
    }

    void ensurePatternExists() {
        if (!sampler) createOrSelectPattern(false, false);
        if (!clip && sampler) {
            if (auto* t = dynamic_cast<te::AudioTrack*>(sampler->getOwnerTrack())) {
                auto pos = s.edit->getTransport().getPosition();
                auto startBeat = s.edit->tempoSequence.toBeats(pos);
                auto endTime = s.edit->tempoSequence.toTime(startBeat + te::BeatDuration::fromBeats(numSteps * 0.25));
                auto name = "Pattern " + juce::String(patternClipsFor(sampler).size() + 1);
                if (auto created = t->insertMIDIClip(name, {pos, endTime}, nullptr)) {
                    s.playlist->assign(*created, s.selectedLane, &s.edit->getUndoManager());
                    s.selectedClip = created.get();
                    clip = created.get();
                    clip->state.addListener(this);
                }
            }
        }
    }

    void createOrSelectPattern(bool forceNewClip, bool cloneCurrent) {
        s.edit->getUndoManager().beginNewTransaction(cloneCurrent ? "Clone sequence pattern" : "New sequence pattern");
        te::AudioTrack* targetTrack = sampler ? dynamic_cast<te::AudioTrack*>(sampler->getOwnerTrack()) : nullptr;
        if (!targetTrack) {
            s.addTrack(false);
            targetTrack = s.track();
            if (!targetTrack) return;
            targetTrack->setName("Drum Rack");
            if (auto plug = s.edit->getPluginCache().createNewPlugin(te::SamplerPlugin::xmlTypeName, {})) {
                targetTrack->pluginList.insertPlugin(plug, 0, nullptr);
                sampler = dynamic_cast<te::SamplerPlugin*>(plug.get());
                if (sampler) loadStarterKit(*sampler);
            }
        }
        if (forceNewClip || !clip) {
            te::MidiClip* sourceClip = cloneCurrent ? clip.get() : nullptr;
            auto pos = sourceClip ? sourceClip->getPosition().getEnd() : s.edit->getTransport().getPosition();
            auto startBeat = s.edit->tempoSequence.toBeats(pos);
            auto endTime = s.edit->tempoSequence.toTime(startBeat + te::BeatDuration::fromBeats(numSteps * 0.25));
            int idx = patternClipsFor(sampler).size() + 1;
            auto name = sourceClip ? sourceClip->getName() + " (var)" : "Pattern " + juce::String(idx);
            if (auto created = targetTrack->insertMIDIClip(name, {pos, endTime}, nullptr)) {
                if (sourceClip) {
                    auto& dst = created->getSequence();
                    for (auto* n : sourceClip->getSequence().getNotes())
                        dst.addNote(n->getNoteNumber(), n->getStartBeat(), n->getLengthBeats(),
                                    n->getVelocity(), n->getColour(), &s.edit->getUndoManager());
                }
                s.playlist->assign(*created, s.selectedLane, &s.edit->getUndoManager());
                s.selectedClip = created.get();
            }
        }
        syncFromSession();
        if (changed) changed();
    }

    void loadStarterKit(te::SamplerPlugin& sp) {
        const std::pair<const char*, int> defaults[] {
            {"Drums/Deep Kick.wav", 36},
            {"Drums/Dry Snare.wav", 38},
            {"Drums/Closed Hat.wav", 42}
        };
        auto soundsDir = factorySoundsFolder();
        for (const auto& [rel, note] : defaults) {
            auto f = soundsDir.getChildFile(rel);
            if (!f.existsAsFile()) continue;
            te::AudioFile af(s.engine, f);
            if (!af.isValid()) continue;
            int idx = sp.getNumSounds();
            if (sp.addSound(f.getFullPathName(), f.getFileNameWithoutExtension(), 0.0, af.getLength(), 0.0f).isEmpty()) {
                sp.setSoundParams(idx, note, note, note);
                sp.setSoundOpenEnded(idx, true);
            }
        }
    }

    void chooseAndAddSample(int replaceIndex) {
        if (!sampler) createOrSelectPattern(false, false);
        if (!sampler) return;
        chooser = std::make_unique<juce::FileChooser>("Load drum/channel sample", factorySoundsFolder(), "*.wav;*.flac;*.aif;*.ogg");
        auto state = s.edit->state;
        juce::ReferenceCountedObjectPtr<te::SamplerPlugin> targetSampler = sampler;
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<ChannelRack>(this), targetSampler, replaceIndex, state](const juce::FileChooser& fc) {
                if (!safe || fc.getResult() == juce::File() || safe->s.edit->state != state || !targetSampler) return;
                auto src = fc.getResult();
                auto dest = src;
                if (safe->s.file.existsAsFile() && !src.isAChildOf(factorySoundsFolder())) {
                    auto media = safe->s.file.getSiblingFile("Media");
                    media.createDirectory();
                    dest = media.getNonexistentChildFile(src.getFileNameWithoutExtension(), src.getFileExtension());
                    if (!src.copyFileTo(dest)) dest = src;
                }
                te::AudioFile af(safe->s.engine, dest);
                if (!af.isValid()) return;
                safe->s.edit->getUndoManager().beginNewTransaction("Load channel sample");
                if (replaceIndex >= 0 && replaceIndex < targetSampler->getNumSounds()) {
                    targetSampler->setSoundMedia(replaceIndex, dest.getFullPathName());
                    targetSampler->setSoundName(replaceIndex, dest.getFileNameWithoutExtension());
                    targetSampler->setSoundExcerpt(replaceIndex, 0.0, af.getLength());
                    targetSampler->setSoundOpenEnded(replaceIndex, true);
                } else {
                    int idx = targetSampler->getNumSounds();
                    int note = 36 + idx;
                    if (targetSampler->addSound(dest.getFullPathName(), dest.getFileNameWithoutExtension(), 0.0, af.getLength(), 0.0f).isEmpty()) {
                        targetSampler->setSoundParams(idx, note, note, note);
                        targetSampler->setSoundOpenEnded(idx, true);
                    }
                }
                safe->syncFromSession();
                if (safe->changed) safe->changed();
            });
    }

    int hitVelocity(int note, int step) const {
        if (auto* n = findStepNote(note, step)) return n->getVelocity();
        return 0;
    }

    void toggleStep(int row, int step, bool softOrRemove) {
        ensurePatternExists();
        if (!clip || !sampler) return;
        const int note = sampler->getKeyNote(row);
        const double targetBeat = stepBeatPosition(step);
        auto* um = &s.edit->getUndoManager();
        um->beginNewTransaction("Edit pattern step");
        auto& seq = clip->getSequence();
        if (auto* existing = findStepNote(note, step)) {
            seq.removeNote(*existing, um);
            repaint();
            if (changed) changed();
            return;
        }
        if (!softOrRemove) {
            seq.addNote(note, te::BeatPosition::fromBeats(targetBeat), te::BeatDuration::fromBeats(0.22), 100, 0, um);
            juce::BigInteger keys;
            keys.setBit(note);
            sampler->playNotes(keys);
        } else {
            seq.addNote(note, te::BeatPosition::fromBeats(targetBeat), te::BeatDuration::fromBeats(0.22), 65, 0, um);
        }
        repaint();
        if (changed) changed();
    }

    int currentPlayStep() const {
        if (!clip || !s.edit->getTransport().isPlaying()) return -1;
        auto pos = s.edit->getTransport().getPosition();
        if (pos < clip->getPosition().getStart() || pos >= clip->getPosition().getEnd()) return -1;
        auto relBeats = s.edit->tempoSequence.toBeats(pos).inBeats()
                      - s.edit->tempoSequence.toBeats(clip->getPosition().getStart()).inBeats();
        int step = (int)std::floor(relBeats * 4.0);
        return juce::isPositiveAndBelow(step, numSteps) ? step : -1;
    }

    void updateTimerState() {
        if (isShowing() && s.edit->getTransport().isPlaying()) {
            if (!isTimerRunning()) startTimerHz(25);
        } else {
            stopTimer();
        }
    }

    void timerCallback() override {
        if (!s.edit->getTransport().isPlaying()) stopTimer();
        repaint();
    }

    void visibilityChanged() override { updateTimerState(); }

    void detachListeners() {
        if (sampler) sampler->state.removeListener(this);
        if (clip) clip->state.removeListener(this);
        sampler = nullptr;
        clip = nullptr;
    }

    void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier&) override { triggerAsyncUpdate(); }
    void valueTreeChildAdded(juce::ValueTree&, juce::ValueTree&) override { triggerAsyncUpdate(); }
    void valueTreeChildRemoved(juce::ValueTree&, juce::ValueTree&, int) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { repaint(); }
};

} // namespace minidaw
