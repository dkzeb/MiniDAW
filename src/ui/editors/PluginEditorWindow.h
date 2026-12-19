#pragma once

#include "ui/panels/MidiMappingsPanel.h"
#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <memory>

namespace minidaw {

namespace te = tracktion;

// Owns the editor before the plugin reference is released.
class PluginEditorWindow : public juce::DocumentWindow {
public:
    te::Plugin::Ptr plugin;

    PluginEditorWindow(te::Plugin::Ptr p, std::unique_ptr<juce::Component> editor);
    ~PluginEditorWindow() override;

    void closeButtonPressed() override;
};

class ParameterPanel : public juce::Component {
public:
    explicit ParameterPanel(te::Plugin::Ptr p);
    void resized() override;

private:
    te::Plugin::Ptr plugin;
    juce::OwnedArray<MidiLearnMouseListener> midiLearnListeners;
    juce::OwnedArray<juce::Label> labels;
    juce::OwnedArray<juce::Slider> sliders;
};

class PluginEditorFactory {
public:
    static std::unique_ptr<juce::Component> createEditor(te::Plugin::Ptr plugin);
};

} // namespace minidaw
