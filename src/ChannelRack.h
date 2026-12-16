#pragma once
#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <cmath>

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

        if (sampler != nextSampler || clip.get() != nextClip) {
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
        updateTimerState();
        repaint();
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(bg);
        auto area = gridArea();
        g.setColour(panel);
        g.fillRoundedRectangle(area.toFloat(), 6.0f);
        g.setColour(border);
        g.drawRoundedRectangle(area.toFloat(), 6.0f, 1.0f);

        if (!sampler || sampler->getNumSounds() == 0) {
            g.setColour(ink.withAlpha(0.7f));
            g.setFont(13.0f);
            g.drawText("No drum/sample channels yet. Click '+ New pattern' for a starter kit or '+ Add sample' to load WAVs.",
                       area.reduced(20), juce::Justification::centred, true);
            return;
        }

        const int rows = sampler->getNumSounds();
        const int playStep = currentPlayStep();

        for (int row = 0; row < rows; ++row) {
            auto r = rowBounds(row, area);
            if (r.getBottom() > area.getBottom()) break;

            // Left channel strip
            auto strip = r.removeFromLeft(labelWidth);
            auto colour = channelColour(row);
            g.setColour(raised);
            g.fillRoundedRectangle(strip.reduced(3, 2).toFloat(), 4.0f);
            g.setColour(colour);
            g.fillRoundedRectangle((float)strip.getX() + 4.0f, (float)strip.getY() + 5.0f, 4.0f, (float)strip.getHeight() - 10.0f, 2.0f);

            g.setColour(ink);
            g.setFont(12.5f);
            g.drawText(sampler->getSoundName(row), strip.getX() + 14, strip.getY(), strip.getWidth() - 56, strip.getHeight(),
                       juce::Justification::centredLeft, true);

            // Replace & remove mini badges
            auto rmRect = removeButtonRect(row, area);
            auto ldRect = loadButtonRect(row, area);
            g.setColour(recessed);
            g.fillRoundedRectangle(ldRect.toFloat(), 3.0f);
            g.fillRoundedRectangle(rmRect.toFloat(), 3.0f);
            g.setColour(ink.withAlpha(0.75f));
            g.setFont(11.0f);
            g.drawText("...", ldRect, juce::Justification::centred, false);
            g.drawText("x", rmRect, juce::Justification::centred, false);

            // Step pads
            const int note = sampler->getKeyNote(row);
            for (int step = 0; step < numSteps; ++step) {
                auto pad = stepRect(row, step, area);
                bool groupAlt = ((step / 4) % 2) == 1;
                int vel = hitVelocity(note, step);
                bool active = vel > 0;
                bool isPlay = (step == playStep);

                juce::Colour fill = active
                    ? colour.withMultipliedBrightness(vel < 80 ? 0.72f : 1.0f)
                    : juce::Colour(groupAlt ? 0xff222b32 : 0xff2b363e);

                g.setColour(fill);
                g.fillRoundedRectangle(pad.toFloat(), 4.0f);
                g.setColour(isPlay ? juce::Colours::white : (active ? colour.brighter(0.25f) : border));
                g.drawRoundedRectangle(pad.toFloat(), 4.0f, isPlay ? 1.6f : 1.0f);
            }
        }
    }

    void resized() override {
        auto r = getLocalBounds().reduced(10);
        auto bar = r.removeFromTop(30);
        patternBox.setBounds(bar.getX(), bar.getY(), 140, 26);
        newPatternBtn.setBounds(patternBox.getRight() + 6, bar.getY(), 64, 26);
        clonePatternBtn.setBounds(newPatternBtn.getRight() + 6, bar.getY(), 62, 26);
        addSampleBtn.setBounds(clonePatternBtn.getRight() + 6, bar.getY(), 100, 26);
        stepsBox.setBounds(addSampleBtn.getRight() + 6, bar.getY(), 140, 26);
        pianoBtn.setBounds(bar.getRight() - 86, bar.getY(), 86, 26);
        clearBtn.setBounds(pianoBtn.getX() - 68, bar.getY(), 62, 26);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        auto area = gridArea();
        if (!area.contains(e.getPosition()) || !sampler) return;

        const int rows = sampler->getNumSounds();
        for (int row = 0; row < rows; ++row) {
            if (removeButtonRect(row, area).contains(e.getPosition())) {
                s.edit->getUndoManager().beginNewTransaction("Remove channel sample");
                sampler->removeSound(row);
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
                    toggleStep(row, step, e.mods.isPopupMenu());
                    return;
                }
            }
        }
    }

private:
    Session& s;
    te::SamplerPlugin* sampler = nullptr;
    te::MidiClip::Ptr clip;
    juce::TextButton newPatternBtn {"+ New"}, clonePatternBtn {"Clone"}, addSampleBtn {"+ Add sample"},
                     clearBtn {"Clear"}, pianoBtn {"Piano roll"};
    juce::ComboBox patternBox, stepsBox;
    std::unique_ptr<juce::FileChooser> chooser;
    bool syncingUI = false;
    int numSteps = 16;
    static constexpr int labelWidth = 216, rowH = 38;

    juce::Rectangle<int> gridArea() const {
        auto r = getLocalBounds().reduced(10);
        r.removeFromTop(38);
        return r;
    }

    juce::Rectangle<int> rowBounds(int row, juce::Rectangle<int> area) const {
        return {area.getX() + 4, area.getY() + 6 + row * rowH, area.getWidth() - 8, rowH - 2};
    }

    juce::Rectangle<int> loadButtonRect(int row, juce::Rectangle<int> area) const {
        auto strip = rowBounds(row, area).removeFromLeft(labelWidth);
        return {strip.getRight() - 46, strip.getY() + 7, 20, 22};
    }

    juce::Rectangle<int> removeButtonRect(int row, juce::Rectangle<int> area) const {
        auto strip = rowBounds(row, area).removeFromLeft(labelWidth);
        return {strip.getRight() - 23, strip.getY() + 7, 18, 22};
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
        te::SamplerPlugin* targetSampler = sampler;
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
        if (!clip) return 0;
        const double targetBeat = step * 0.25;
        for (auto* n : clip->getSequence().getNotes())
            if (n->getNoteNumber() == note && std::abs(n->getStartBeat().inBeats() - targetBeat) < 0.05)
                return n->getVelocity();
        return 0;
    }

    void toggleStep(int row, int step, bool softOrRemove) {
        ensurePatternExists();
        if (!clip || !sampler) return;
        const int note = sampler->getKeyNote(row);
        const double targetBeat = step * 0.25;
        auto* um = &s.edit->getUndoManager();
        um->beginNewTransaction("Edit pattern step");
        auto& seq = clip->getSequence();
        for (auto* n : seq.getNotes()) {
            if (n->getNoteNumber() == note && std::abs(n->getStartBeat().inBeats() - targetBeat) < 0.05) {
                seq.removeNote(*n, um);
                repaint();
                if (changed) changed();
                return;
            }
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
