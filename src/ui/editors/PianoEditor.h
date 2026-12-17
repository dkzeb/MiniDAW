#pragma once

#include "ui/editors/AutomationEditor.h"
#include "ui/editors/MidiControllerLane.h"
#include "ui/editors/PianoRoll.h"
#include "ui/theme/Widgets.h"

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <functional>
#include <memory>
#include <vector>

namespace minidaw {

namespace te = tracktion;
class Session;

class PianoEditor : public juce::Component, private juce::ValueTree::Listener {
public:
    std::function<void()> toolChanged;

    PianoEditor(Session& s, te::MidiClip::Ptr clip);
    ~PianoEditor() override;

    void showNoteActions();
    void refreshScale();
    bool editsClip(const te::MidiClip* clip) const { return midiClip.get() == clip; }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    struct PianoViewport : juce::Viewport {
        std::function<void()> changed;
        void visibleAreaChanged(const juce::Rectangle<int>&) override { if (changed) changed(); }
    };
    struct VelocityLane : juce::Component {
        explicit VelocityLane(PianoEditor& editor) : owner(editor) {}
        void paint(juce::Graphics& g) override;
        PianoEditor& owner;
    };

    Session& session;
    te::MidiClip::Ptr midiClip;
    juce::TextButton automationTab { "Automation" };
    juce::ComboBox automationClips;
    juce::TextButton addBinding { "Add binding" };
    MidiControllerLane controllers;
    std::vector<juce::ValueTree> automationChoices;
    std::unique_ptr<AutomationEditor> automation;
    bool showAutomation = false;

    PianoViewport view;
    VelocityLane velocity { *this };
    juce::ValueTree clipState;
    ToolSwitch tools;
    juce::TextButton quantizeBtn { "MIDI tools" }, scaleBtn { "Scale lock" };
    ZoomScrollBar hScroll { false }, vScroll { true };
    PianoRoll* roll = nullptr;
    bool syncing = false;
    juce::Label hint { {}, "V/P/B/C tools  Shift+drag dup  Ctrl+C/V/D/A  Del delete  Alt+wheel vel" };

    void addParameterBinding();
    void selectAutomation();
    void toggleAutomation();
    void syncScrollbars();

    void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier&) override { velocity.repaint(); }
    void valueTreeChildAdded(juce::ValueTree&, juce::ValueTree&) override { velocity.repaint(); }
    void valueTreeChildRemoved(juce::ValueTree&, juce::ValueTree&, int) override { velocity.repaint(); }
};

} // namespace minidaw
