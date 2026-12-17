#pragma once

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <functional>

namespace minidaw {

namespace te = tracktion;
class Session;

enum class InspectedKind {
    Track,
    Lane,
    AudioClip,
    MidiClip,
    AutomationClip,
    MultiSelection
};

struct InspectorSelection {
    juce::Array<te::Clip*> clips;
    juce::Array<juce::ValueTree> autos;
    int selectedLane = 0;
};

class InspectorPanel : public juce::Component {
public:
    bool dockLeft = false; // Default: docked on the right side

    std::function<void()> onToggleDock;
    std::function<void()> onToggleFloat;
    std::function<void()> onHide;

    std::function<void(const juce::String&)> onTransaction;
    std::function<void()> onSyncNeeded;
    std::function<void()> onRefreshNeeded;
    std::function<void()> onCloseEditors;
    std::function<void(te::Plugin::Ptr)> onOpenPlugin;
    std::function<void(te::Plugin&)> onSaveLocalPreset;
    std::function<void(juce::Component*)> onShowPluginMenu;
    std::function<void(juce::Component*)> onShowTrackMenu;

    // Context object action callbacks
    std::function<void()> onOpenPiano;
    std::function<void()> onOpenMidiTools;
    std::function<void()> onOpenWave;
    std::function<void()> onOpenAutomation;
    std::function<void()> onRetargetAutomation;
    std::function<void()> onRouteSource;
    std::function<void()> onDuplicateSelection;
    std::function<void()> onCopySelection;
    std::function<void()> onLoopSelection;
    std::function<void()> onApplyShortFades;
    std::function<void()> onDeleteSelection;
    std::function<void(te::ClipEffect::EffectType)> onToggleClipEffect;

    explicit InspectorPanel(Session& session);

    static InspectedKind classifySelection(const InspectorSelection& sel, bool hasValidLane);
    static juce::String kindLabel(InspectedKind kind);

    void sync(const InspectorSelection& sel);
    void clearPlugins();
    void syncQuickEffects();
    void updateDockButtons(bool floating);

    InspectedKind currentKind() const noexcept { return activeKind; }
    juce::Component* insertButtonAnchor() { return &addPluginBtn; }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    struct ContentCanvas : juce::Component {
        explicit ContentCanvas(InspectorPanel& o) : owner(o) {}
        void paint(juce::Graphics& g) override { owner.paintBody(g); }
        InspectorPanel& owner;
    };

    Session& s;
    InspectorSelection currentSelection;
    InspectedKind activeKind = InspectedKind::Track;
    bool syncing = false;

    // Fixed header controls
    juce::TextButton dockButton { "<- L" };
    juce::TextButton floatButton { "[]" };
    juce::TextButton hideButton { "x" };

    // Scrollable body
    juce::Viewport bodyViewport;
    ContentCanvas body { *this };
    int contextCardHeight = 0;
    int trackSectionY = 0;

    // Generic Context Object controls
    juce::Label objSummary;
    juce::TextEditor objNameEditor;
    juce::Label clipGainLabel { {}, "GAIN" };
    juce::Slider clipGainSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Label clipPitchLabel { {}, "PITCH" };
    juce::Slider clipPitchSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Label clipFadeInLabel { {}, "FADE IN" };
    juce::Slider clipFadeInSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Label clipFadeOutLabel { {}, "FADE OUT" };
    juce::Slider clipFadeOutSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::ComboBox stretchModeBox;
    juce::ToggleButton objMuteBtn { "Mute" };
    juce::ToggleButton objSoloBtn { "Solo" };
    juce::ToggleButton objNormBtn { "Norm" };
    juce::ToggleButton objRevBtn { "Rev" };
    juce::ToggleButton objStepBtn { "Stepped" };
    juce::TextButton objPrimaryBtn { "Open Editor" };
    juce::TextButton objSecondaryBtn { "Route" };
    juce::TextButton objLoopBtn { "Loop" };
    juce::TextButton objDupBtn { "Dup" };
    juce::TextButton objCopyBtn { "Copy" };
    juce::TextButton objFadesBtn { "Fades" };
    juce::TextButton objDeleteBtn { "Delete" };

    // Track / Channel controls
    juce::Label trackTitle;
    juce::Label gainLabel { {}, "GAIN" };
    juce::Label panLabel { {}, "PAN" };
    juce::Slider gain { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Slider pan { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::ToggleButton arm { "Arm" }, monitor { "Mon" }, mute { "Mute" }, solo { "Solo" };
    juce::ComboBox inputs, sourceSelector;
    juce::TextEditor trackName;
    juce::TextButton trackTools { "..." };
    juce::TextButton eqBtn { "EQ" }, compBtn { "Comp" }, delayBtn { "Delay" }, reverbBtn { "Reverb" };
    juce::TextButton addPluginBtn { "+ Insert / instrument" };

    juce::OwnedArray<juce::TextButton> pluginButtons;
    juce::OwnedArray<juce::ToggleButton> bypassButtons;
    juce::OwnedArray<juce::TextButton> removeButtons;

    void layoutBody();
    void paintBody(juce::Graphics& g);
    void hideAllContextControls();

    te::Plugin* quickEffect(const juce::String& type);
    void toggleQuickEffect(const juce::String& type);
    void assignInput();
    void beginTransaction(const juce::String& name);
    static juce::ValueTree findClipEffect(te::AudioClipBase& clip, te::ClipEffect::EffectType effect);
};

} // namespace minidaw
