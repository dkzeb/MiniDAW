#pragma once

#include <JuceHeader.h>
#include <functional>

namespace minidaw {

// A live view of the Edit's existing UndoManager. No second command stack.
class HistoryPanel : public juce::Component, private juce::ListBoxModel, private juce::ChangeListener {
public:
    HistoryPanel(juce::UndoManager& um, std::function<void(int, bool)> callback);
    ~HistoryPanel() override;

    void resized() override;

private:
    juce::UndoManager& manager;
    std::function<void(int, bool)> travel;
    juce::ListBox list { "Project history", this };
    juce::Label hint { {}, "Double-click an entry to undo/redo through it. History lasts for this open session." };
    juce::StringArray undoNames, redoNames;

    int getNumRows() override;
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void reload();
};

class HistoryWindow : public juce::DocumentWindow {
public:
    explicit HistoryWindow(HistoryPanel* content);
    void closeButtonPressed() override;
};

} // namespace minidaw
