#pragma once

#include "ui/panels/MidiMappingsPanel.h"
#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <functional>

namespace minidaw {

namespace te = tracktion;
class Session;

class ChannelStrip : public juce::Component {
public:
    struct SendSlot {
        juce::ReferenceCountedObjectPtr<te::AuxSendPlugin> plugin;
        juce::String label;
    };

    ChannelStrip(te::AudioTrack* t, te::VolumeAndPanPlugin::Ptr v,
                 juce::ReferenceCountedObjectPtr<te::LevelMeterPlugin> m,
                 juce::Colour colour,
                 const juce::String& groupName,
                 const juce::String& routeBadge,
                 int insertCount,
                 bool isSelected,
                 bool isCatchingMidi,
                 const juce::String& midiDeviceName,
                 std::vector<SendSlot> sends,
                 std::function<void()> selected,
                 std::function<void(juce::Component*)> menu = {},
                 std::function<void(bool)> toggleCatchMidi = {},
                 std::function<void(juce::Component*)> catchMidiMenu = {});
    ~ChannelStrip() override;

    void updateMeter(float master);
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    te::AudioTrack* track = nullptr;
    te::VolumeAndPanPlugin::Ptr volume;
    juce::ReferenceCountedObjectPtr<te::LevelMeterPlugin> meter;
    te::LevelMeasurer::Client meterClient;
    juce::OwnedArray<MidiLearnMouseListener> midiLearnListeners;
    juce::Label name;
    juce::Label routeLabel;
    juce::Slider fader { juce::Slider::LinearVertical, juce::Slider::TextBoxBelow };
    juce::Slider pan { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    juce::TextButton select { "Inserts" }, options { "..." };
    struct MidiCatchButton : juce::ToggleButton {
        std::function<void()> onRightClick;
        MidiCatchButton() : ToggleButton("MIDI") {}
        void mouseDown(const juce::MouseEvent& e) override {
            if (e.mods.isPopupMenu() && onRightClick) { onRightClick(); return; }
            ToggleButton::mouseDown(e);
        }
    };
    juce::ToggleButton mute { "M" }, solo { "S" };
    MidiCatchButton catchMidi;
    std::vector<SendSlot> sendSlots;
    juce::OwnedArray<juce::Slider> sendKnobs;
    float level = -100.0f;
    juce::Colour stripColour;
    juce::String groupText;
    bool selectedStrip = false;
    std::function<void()> onSelected;
    std::function<void(juce::Component*)> onMenu;
    std::function<void(bool)> onToggleCatchMidi;
    std::function<void(juce::Component*)> onCatchMidiMenu;
};

class Mixer : public juce::Component {
public:
    std::function<void()> selected;
    std::function<void()> contextMenu;
    std::function<void()> onChanged;

    explicit Mixer(Session& session);
    void clear();
    void rebuild();
    void updateMeters(float master);
    void paint(juce::Graphics& g) override;
    void resized() override;

    static juce::Colour groupColour(const juce::String& groupName);

private:
    Session& s;
    juce::TextButton addChannelBtn { "+ Channel" };
    juce::TextButton addSendBtn { "+ Send" };
    juce::ToggleButton showSourcesBtn { "Show Sources" };
    juce::Label infoLabel;

    juce::Viewport centerView;
    juce::Component centerChannels;
    juce::OwnedArray<ChannelStrip> leftStrips;
    juce::OwnedArray<ChannelStrip> centerStrips;
    juce::OwnedArray<ChannelStrip> rightStrips;

    int leftZoneWidth = 0;
    int rightZoneWidth = 0;

    ChannelStrip* createStripFor(te::AudioTrack* t, int trackIndex);
    void showCatchMidiMenu(te::AudioTrack& track, juce::Rectangle<int> anchorScreenArea);
    void showStripMenu(te::AudioTrack& track, int trackIndex, juce::Rectangle<int> anchorScreenArea);
    void renameTrackDialog(te::AudioTrack& track);
    void customGroupDialog(te::AudioTrack& track);
};

} // namespace minidaw
