#pragma once

#include <JuceHeader.h>
#include <functional>
#include <utility>

namespace minidaw {

class ToolSwitch : public juce::Component {
public:
    std::function<void()> changed;

    explicit ToolSwitch(int& shared);
    void sync();
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;

private:
    int& tool;
    juce::OwnedArray<juce::TextButton> buttons;
};

// Scrollbar whose thumb ends act as draggable zoom handles.
class ZoomScrollBar : public juce::Component {
public:
    std::function<void(double start, double span)> onChange;
    std::function<void()> onReset;

    explicit ZoomScrollBar(bool isVertical);
    void setRange(double total, double start, double span, double minVisible);

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;

private:
    bool vertical;
    double viewStart = 0, viewSpan = 1, totalSpan = 1, minSpan = 0.1;
    int dragMode = 0, downPos = 0; // 1 pan, 2 start handle, 3 end handle
    double origStart = 0, origSpan = 1;
    bool hovered = false;

    std::pair<int, int> thumbBounds() const;
    int hitZone(int pos) const;
};

// Reusable native-titlebar floating window with an "On Top" pin bar
// for both owned and non-owned content.
class PanelWindow : public juce::DocumentWindow {
public:
    std::function<void()> closing;

    PanelWindow(const juce::String& name, juce::Component& nonOwnedContent,
                int width, int height, int minWidth, int minHeight,
                int maxWidth = 1800, int maxHeight = 1400,
                int buttons = juce::DocumentWindow::allButtons, bool addNow = true);

    PanelWindow(const juce::String& name, std::unique_ptr<juce::Component> ownedContent,
                int width, int height, int minWidth, int minHeight,
                int maxWidth = 2000, int maxHeight = 1200,
                int buttons = juce::DocumentWindow::closeButton);

    juce::Component* panelContent() const noexcept;
    void setPinned(bool pinned);
    bool isPinned() const noexcept;

    void closeButtonPressed() override;

private:
    class Host;
    Host* host = nullptr;
};

} // namespace minidaw
