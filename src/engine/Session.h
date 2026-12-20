#pragma once

#include "core/MusicTheory.h"
#include "engine/PlaylistModel.h"
#include "engine/PresetManager.h"

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <cstdint>
#include <functional>
#include <memory>

namespace minidaw {

namespace te = tracktion;

struct MidiActivitySnapshot {
    uint32_t eventCount = 0;
    uint32_t lastEventMs = 0;
    int channel = 0; // 1..16
    int type = 0;    // 0=none, 1=noteOn, 2=noteOff, 3=cc, 4=pitchBend, 5=other
    int data1 = 0;   // note number or CC number
    int data2 = 0;   // velocity or CC value

    juce::String summary() const;
};

class Session {
public:
    te::Engine engine;
    std::unique_ptr<te::Edit> edit;
    std::unique_ptr<PlaylistModel> playlist;
    juce::File file;
    int selectedTrack = 0;
    int selectedLane = 0;
    bool masterSelected = false;
    int tool = 0;
    te::Clip::Ptr selectedClip;
    juce::ValueTree selectedAutomation;
    juce::String message;

    explicit Session(bool offline = false);
    ~Session();

    te::AudioTrack* track() const;
    void replaceEdit(std::unique_ptr<te::Edit> next);
    bool open(const juce::File& f);
    bool save();
    bool saveAs(const juce::File& targetFile);
    bool isUntitled() const;
    void setBpm(double newBpm);
    te::Edit::CountIn countInMode() const;
    void setCountInMode(te::Edit::CountIn mode);
    bool punchInOut() const;
    void setPunchInOut(bool enabled);
    int unpackClipTakesToSubTracks(te::WaveAudioClip& clip);
    void setClipStretchMode(te::AudioClipBase& clip, te::TimeStretcher::Mode mode, bool enableAutoTempo = true);
    void fitClipToBars(te::AudioClipBase& clip, double targetBars, bool useLoopRegion = true);
    void scaleClipStretch(te::AudioClipBase& clip, double lengthMultiplier);
    void resetClipStretch(te::AudioClipBase& clip);
    int setAllClipsStretchMode(bool enable, te::TimeStretcher::Mode mode = te::TimeStretcher::defaultMode);
    int resetAllClipsStretch();

    bool monoAudioInputs() const;
    void setMonoAudioInputs(bool mono);
    void enableInputs();

    static bool isMidiInput(const te::InputDeviceInstance& in);
    juce::Array<te::InputDeviceInstance*> midiInputDevices() const;
    bool isCatchingMidi(const te::AudioTrack& track) const;
    juce::String catchMidiDeviceName(const te::AudioTrack& track) const;
    bool setCatchMidi(te::AudioTrack& track, bool enabled, const juce::String& preferredDeviceID = {});
    bool toggleCatchMidi(te::AudioTrack& track);

    void addTrack(bool midi);
    void addBus();
    static bool isMixerChannel(const te::AudioTrack* t);
    static bool isSendChannel(const te::AudioTrack* t);
    static juce::String mixerDock(const te::AudioTrack& t);
    static void setMixerDock(te::AudioTrack& t, const juce::String& dock, juce::UndoManager* um = nullptr);
    static juce::String mixerGroup(const te::AudioTrack& t);
    static void setMixerGroup(te::AudioTrack& t, const juce::String& group, juce::UndoManager* um = nullptr);
    juce::Array<te::AudioTrack*> mixerChannels() const;
    te::AudioTrack* addMixerChannel(const juce::String& name = {}, const juce::String& dock = "center");
    te::AudioTrack* addSendChannel(const juce::String& name = {});
    bool routeSend(te::AudioTrack& source, te::AudioTrack& sendChannel, float gainDb = -12.0f);
    void assignToMixerChannel(te::AudioTrack& source, te::AudioTrack* mixerChannel);
    int assignedSourceCount(const te::AudioTrack& mixerChannel) const;
    void ensureDefaultMixerChannels(int count = 4);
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

    // MIDI Learn & Controller Mappings
    bool isMidiLearnActive() const;
    void setMidiLearnActive(bool active);
    void startMidiLearnForParameter(te::AutomatableParameter::Ptr param);
    void clearMidiMapping(te::AutomatableParameter& param);
    void clearAllMidiMappings();
    juce::String midiMappingLabel(te::AutomatableParameter& param) const;

    // Live MIDI input activity monitor (lock-free from MIDI thread)
    std::function<void()> onMidiActivity;
    void recordMidiActivity(const juce::MidiMessage& msg);
    MidiActivitySnapshot midiActivity() const;
    void attachMidiActivityListeners();

private:
    struct MidiActivityMonitor;
    std::unique_ptr<MidiActivityMonitor> midiActivityMonitor;
};

} // namespace minidaw
