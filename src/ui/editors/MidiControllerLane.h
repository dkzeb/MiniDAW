#pragma once

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>

namespace minidaw {

namespace te = tracktion;

class MidiControllerLane : public juce::Component, private juce::ValueTree::Listener {
public:
    explicit MidiControllerLane(te::MidiClip& midi);
    ~MidiControllerLane() override;

    void resized() override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;

private:
    te::MidiClip& clip;
    juce::ComboBox controller;
    juce::Label instructions { {}, "Click to set a value. Right-click a point to remove it." };

    juce::Rectangle<int> graph() const;
    int type() const { return controller.getSelectedId() - 1; }
    double start() const;
    double span() const;

    void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier&) override { repaint(); }
    void valueTreeChildAdded(juce::ValueTree&, juce::ValueTree&) override { repaint(); }
    void valueTreeChildRemoved(juce::ValueTree&, juce::ValueTree&, int) override { repaint(); }
};

} // namespace minidaw
