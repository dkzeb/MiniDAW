#pragma once

#include "ui/theme/Widgets.h"

#include <JuceHeader.h>
#include <functional>
#include <utility>
#include <vector>

namespace minidaw {

class Session;

class AutomationEditor : public juce::Component, private juce::ValueTree::Listener {
public:
    std::function<void()> toolChanged;

    AutomationEditor(Session& session, juce::ValueTree c);
    ~AutomationEditor() override;

    void resized() override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& k) override;

private:
    Session& s;
    juce::ValueTree clip, dragging;
    juce::Array<juce::ValueTree> sel;
    std::vector<std::pair<double, double>> origin;
    juce::Point<int> down;
    juce::Rectangle<int> box;
    int mode = 0; // 1 move, 2 box select, 3 brush
    int lastBrushX = -999;
    ToolSwitch tools;
    juce::ToggleButton stepped { "Step / hold" };

    juce::Rectangle<int> area() const;
    double localTime(int x) const;
    double sourceTime(int x) const;
    double value(int y) const;
    juce::Point<float> point(juce::ValueTree p) const;
    void update();
    void prune();
    void brushAt(juce::Point<int> p);

    void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier&) override { repaint(); }
    void valueTreeChildAdded(juce::ValueTree&, juce::ValueTree&) override { repaint(); }
    void valueTreeChildRemoved(juce::ValueTree&, juce::ValueTree&, int) override { repaint(); }
};

} // namespace minidaw
