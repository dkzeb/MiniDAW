#pragma once

#include "core/MusicTheory.h"
#include "engine/PlaylistModel.h"
#include "engine/PresetManager.h"

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <memory>

namespace minidaw {

namespace te = tracktion;

class Session {
public:
    te::Engine engine;
    std::unique_ptr<te::Edit> edit;
    std::unique_ptr<PlaylistModel> playlist;
    juce::File file;
    int selectedTrack = 0;
    int selectedLane = 0;
    int tool = 0;
    te::Clip::Ptr selectedClip;
    juce::ValueTree selectedAutomation;
    juce::String message;

    explicit Session(bool offline = false);

    te::AudioTrack* track() const;
    bool open(const juce::File& f);
    bool save();
    bool saveAs(const juce::File& targetFile);
    bool isUntitled() const;
    void setBpm(double newBpm);
    void setClipStretchMode(te::AudioClipBase& clip, te::TimeStretcher::Mode mode, bool enableAutoTempo = true);
    void fitClipToBars(te::AudioClipBase& clip, double targetBars, bool useLoopRegion = true);
    void scaleClipStretch(te::AudioClipBase& clip, double lengthMultiplier);
    void resetClipStretch(te::AudioClipBase& clip);
    int setAllClipsStretchMode(bool enable, te::TimeStretcher::Mode mode = te::TimeStretcher::defaultMode);
    int resetAllClipsStretch();

    bool monoAudioInputs() const;
    void setMonoAudioInputs(bool mono);
    void enableInputs();

    void addTrack(bool midi);
    void addBus();
    void setMeterAt(te::BeatPosition beat, const juce::String& signature);

    static bool supportsLocalPreset(const juce::String& type) { return PresetManager::supportsLocalPreset(type); }
    bool loadLocalPreset(const juce::File& presetFile);

    int scaleKey() const;
    static juce::String scaleName(int selection) { return MusicTheory::scaleName(selection); }
    static bool inScale(int selection, int pitch) { return MusicTheory::inScale(selection, pitch); }

    void addPlugin(const juce::String& type, const juce::PluginDescription& desc = {});
    double projectLength() const;

    bool importFile(const juce::File& source);
    void ensureMidiSource();
    void ensureAudioSource();
    te::MidiClip* newMidiClip();
    void undo(bool redo);
};

} // namespace minidaw
