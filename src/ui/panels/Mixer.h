#pragma once

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <functional>

namespace minidaw {

namespace te = tracktion;
class Session;

class ChannelStrip : public juce::Component {
public:
    ChannelStrip(te::Track::Ptr t, te::VolumeAndPanPlugin::Ptr v,
                 juce::ReferenceCountedObjectPtr<te::LevelMeterPlugin> m,
                 juce::Colour colour, std::function<void()> selected,
                 std::function<void()> menu = {});
    ~ChannelStrip() override;

    void updateMeter(float master);
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    te::Track::Ptr track;
    te::VolumeAndPanPlugin::Ptr volume;
    juce::ReferenceCountedObjectPtr<te::LevelMeterPlugin> meter;
    te::LevelMeasurer::Client meterClient;
    juce::Label name;
    juce::Slider fader { juce::Slider::LinearVertical, juce::Slider::TextBoxBelow };
    juce::Slider pan { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    juce::TextButton select { "Inserts" }, options { "..." };
    juce::ToggleButton mute { "M" }, solo { "S" };
    float level = -100;
    juce::Colour stripColour;
};

class Mixer : public juce::Component {
public:
    std::function<void()> selected;
    std::function<void()> contextMenu;

    explicit Mixer(Session& session);
    void clear();
    void rebuild();
    void updateMeters(float master);
    void resized() override;

private:
    Session& s;
    juce::Viewport view;
    juce::Component channels;
    juce::OwnedArray<ChannelStrip> strips;
};

} // namespace minidaw
