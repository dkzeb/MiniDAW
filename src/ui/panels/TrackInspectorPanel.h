#pragma once

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <functional>

namespace minidaw {

namespace te = tracktion;
class Session;

class TrackInspectorPanel : public juce::Component {
public:
    std::function<void(const juce::String&)> onTransaction;
    std::function<void()> onSyncNeeded;
    std::function<void()> onRefreshNeeded;
    std::function<void()> onCloseEditors;
    std::function<void(te::Plugin::Ptr)> onOpenPlugin;
    std::function<void(te::Plugin&)> onSaveLocalPreset;
    std::function<void(juce::Component*)> onShowPluginMenu;
    std::function<void(juce::Component*)> onShowTrackMenu;

    explicit TrackInspectorPanel(Session& session);

    void sync();
    void clearPlugins();
    void syncQuickEffects();

    juce::ComboBox& inputBox() { return inputs; }
    juce::Component* insertButtonAnchor() { return &addPluginBtn; }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    Session& s;
    bool syncing = false;

    juce::Label trackTitle;
    juce::Label gainLabel { {}, "GAIN dB" };
    juce::Label panLabel { {}, "PAN" };
    juce::Slider gain { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Slider pan { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::ToggleButton arm { "Arm" }, monitor { "Monitor" }, mute { "Mute" }, solo { "Solo" };
    juce::ComboBox inputs, sourceSelector;
    juce::TextEditor trackName;
    juce::TextButton trackTools { "..." };
    juce::TextButton eqBtn { "EQ" }, compBtn { "Compressor" }, delayBtn { "Delay" }, reverbBtn { "Reverb" };
    juce::TextButton addPluginBtn { "+ Insert / instrument" };

    juce::Viewport pluginViewport;
    juce::Component pluginContainer;
    juce::OwnedArray<juce::TextButton> pluginButtons;
    juce::OwnedArray<juce::ToggleButton> bypassButtons;
    juce::OwnedArray<juce::TextButton> removeButtons;

    te::Plugin* quickEffect(const juce::String& type);
    void toggleQuickEffect(const juce::String& type);
    void assignInput();
    void beginTransaction(const juce::String& name);
};

} // namespace minidaw
