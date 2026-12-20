#pragma once

#include <JuceHeader.h>
#include <functional>

namespace minidaw {

class Session;

class SourceRack : public juce::Component, private juce::ListBoxModel {
public:
    std::function<void(int)> selected, editInstrument;
    std::function<void()> changed;

    explicit SourceRack(Session& session);
    ~SourceRack() override;

    void refresh();
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    Session& s;
    juce::ListBox list { "Sources", this };
    juce::TextButton instrument { "+ Instrument" }, audio { "+ Audio source" }, bus { "+ Mixer bus" };

    int getNumRows() override;
    void paintListBoxItem(int index, juce::Graphics& g, int width, int height, bool highlighted) override;
    void listBoxItemClicked(int index, const juce::MouseEvent& e) override;
    void selectedRowsChanged(int index) override;
    void listBoxItemDoubleClicked(int index, const juce::MouseEvent&) override;
    static juce::Rectangle<int> catchMidiRect(int width, int height);
    void showCatchMidiMenu(int index, const juce::MouseEvent& e);
};

} // namespace minidaw
