#pragma once

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <functional>

namespace minidaw {

namespace te = tracktion;
class Session;

class MidiLearnMouseListener : public juce::MouseListener {
public:
    explicit MidiLearnMouseListener(std::function<te::AutomatableParameter::Ptr()> paramGetter,
                                    std::function<void(const juce::String&)> onStatus = {});
    void mouseDown(const juce::MouseEvent& e) override;

private:
    std::function<te::AutomatableParameter::Ptr()> getParam;
    std::function<void(const juce::String&)> statusCb;
};

class MidiMappingsPanel : public juce::Component,
                          private juce::ListBoxModel,
                          private te::MidiLearnState::Listener {
public:
    MidiMappingsPanel(Session& session, std::function<void()> onChanged = {});
    ~MidiMappingsPanel() override;

    void refresh();
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    Session& s;
    std::function<void()> changed;
    juce::TextButton learnBtn { "MIDI Learn" };
    juce::TextButton removeBtn { "Remove" };
    juce::TextButton clearAllBtn { "Clear all" };
    juce::Label hintLabel;
    juce::ListBox list { "midiMappings", this };

    int getNumRows() override;
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override;
    void midiLearnStatusChanged(bool isActive) override;
    void midiLearnAssignmentChanged(te::MidiLearnState::ChangeType) override;
};

} // namespace minidaw
