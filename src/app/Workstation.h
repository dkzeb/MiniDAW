#pragma once

#include "engine/RenderService.h"
#include "engine/Session.h"
#include "platform/Updater.h"
#include "controllers/KompleteKontrolS49.h"
#include "ui/panels/BrowserPanel.h"
#include "ui/panels/InspectorPanel.h"
#include "ui/panels/Mixer.h"
#include "ui/panels/Timeline.h"
#include "ui/panels/TransportDisplay.h"
#include "ui/panels/WindowManager.h"
#include "ui/theme/Widgets.h"

#include <JuceHeader.h>
#include <functional>
#include <map>
#include <memory>

namespace minidaw {

class Workstation : public juce::Component,
                    private juce::KeyListener,
                    private juce::Timer,
                    private juce::ValueTree::Listener,
                    private juce::AsyncUpdater {
public:
    Session s;
    Timeline timeline { s };
    Mixer mixer { s };
    ToolSwitch tools { s.tool };
    BrowserPanel browser { s };

    explicit Workstation(juce::File initial = {});
    ~Workstation() override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& k, juce::Component*) override { return keyPressed(k); }
    bool keyPressed(const juce::KeyPress& k) override;

    void showArrangement(bool takeFocus = true);
    void setFullscreenMode(bool enabled);
    void captureSmoke(const juce::File& dir);
    void transaction(const juce::String& name);
    void refresh();

private:
    struct Arrangement : juce::Component, juce::DragAndDropContainer {
        explicit Arrangement(Workstation& workstation) : owner(workstation) { setWantsKeyboardFocus(true); }
        void resized() override { owner.layoutArrangement(); }
        void paint(juce::Graphics& g) override { owner.paintArrangement(g); }
        Workstation& owner;
    };
    struct BrowserHost : juce::Component, juce::DragAndDropContainer {
        explicit BrowserHost(BrowserPanel& content) : browser(content) {}
        void resized() override { if (browser.getParentComponent() == this) browser.setBounds(getLocalBounds()); }
        BrowserPanel& browser;
    };
    struct RecordButton : juce::TextButton {
        std::function<void()> onRightClick;
        RecordButton() : TextButton("REC") {}
        void mouseDown(const juce::MouseEvent& e) override {
            if (e.mods.isPopupMenu() && onRightClick) { onRightClick(); return; }
            TextButton::mouseDown(e);
        }
    };
    struct MidiActivityIndicator : juce::Component, juce::SettableTooltipClient, private juce::Timer {
        Session& session;
        std::function<void()> onLeftClick, onRightClick;
        float glow = 0.0f;
        uint32_t lastEventMs = 0;
        juce::String labelText { "MIDI IN" };

        explicit MidiActivityIndicator(Session& s);
        ~MidiActivityIndicator() override { stopTimer(); }
        void pulse();
        void paint(juce::Graphics& g) override;
        void mouseUp(const juce::MouseEvent& e) override;
    private:
        void timerCallback() override;
    };
    struct ActionEntry {
        juce::String label;
        std::function<void()> callback;
        std::function<bool()> isEnabled = [] { return true; };
    };

    static constexpr int arrangementTop = 10;
    static constexpr int inspectorWidth = 264;
    static constexpr int browserWidth = 230;

    Arrangement arrangement { *this };
    InspectorPanel inspector { s };
    BrowserHost browserHost { browser };
    WindowManager windowManager { *this, s };
    RenderService renderService;
    Updater updater;

    std::map<int, ActionEntry> commands;
    juce::OwnedArray<juce::TextButton> menus;

    juce::TextButton play { "Play" }, stop { "Stop" }, rewind { "|<" };
    RecordButton record;
    juce::TextButton addTrackMenu { "+ Add" }, clipTools { "Clip" }, mixerButton { "Mixer" }, pianoButton { "Piano roll" };
    juce::TextButton arrangementButton { "" }, rackButton { "" }, patternButton { "Step" };
    juce::TextButton timeSigBtn { "4/4" }, keySigBtn { "C Maj" }, gridBtn { "1/16" }, browserBtn { "Browser" }, inspectorBtn { "Insp" };
    juce::TextButton undoBtn { "" }, redoBtn { "" }, settingsBtn { "" }, linkBtn { "" };

    te::LevelMeasurer::Client masterClient;
    float masterL = -100.0f, masterR = -100.0f;
    TransportDisplay clock { s };
    MidiActivityIndicator midiActivity { s };
    juce::ToggleButton loop { "Loop" }, click { "Click" }, snap { "Snap" }, stretch { "Stretch" }, economy { "Eco" }, midiLearnBtn { "MIDI" };
    struct MidiLearnWatcher : te::MidiLearnState::Listener {
        Workstation& owner;
        MidiLearnWatcher(Workstation& w, te::MidiLearnState& st) : Listener(st), owner(w) {}
        void midiLearnStatusChanged(bool active) override;
        void midiLearnAssignmentChanged(te::MidiLearnState::ChangeType type) override;
    };
    std::unique_ptr<MidiLearnWatcher> midiLearnWatcher;
    std::unique_ptr<KompleteKontrolS49> niController;
    uint64_t niSnapshotRev = 0;
    bool niMixerMode = false;
    bool niBrowserMode = false;
    int niPluginIdx = 0;
    int niParamPage = 0;
    juce::Label title, status, bpmLabel { {}, "BPM" };
    juce::Slider bpm { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };

    bool syncing = false;
    bool dirty = false;
    bool browserVisible = true;
    bool inspectorVisible = true;
    juce::Time lastAutosave = juce::Time::getCurrentTime();
    juce::File chooserFolder;
    std::unique_ptr<juce::FileChooser> chooser;

    void registerCommands();
    void wireInspector();
    void wireBrowser();
    void wireTimeline();
    void wireTransport();

    void paintArrangement(juce::Graphics& g);
    void layoutArrangement();

    void addAction(int cmdId, const juce::String& label, std::function<void()> callback, std::function<bool()> enabledFn = {});
    void menuCommand(juce::PopupMenu& menu, int cmdId, const juce::String& name = {});
    void present(juce::PopupMenu menu, juce::Component* anchor = nullptr);
    void showCategory(int category, juce::Component* anchor);
    void showProjectKeyMenu();
    void showSyncMenu();
    void showMeterMenu();
    void showGridMenu();
    void showTrackMenu(juce::Component* anchor = nullptr);
    void showClipMenu(juce::Component* anchor = nullptr);
    void showLaneMenu();
    void showSourceMenu();
    void showRecordMenu();
    void showMidiMappings();
    void initNiController();
    void pushControllerSnapshot();
    void pluginMenu(juce::Component* anchor = nullptr);
    void outputMenu();
    void automationMenu(bool retarget = false);

    static juce::ValueTree findClipEffect(te::AudioClipBase& clip, te::ClipEffect::EffectType effect);
    void toggleClipEffect(te::ClipEffect::EffectType effect);
    void createSendBus();
    bool armInput(te::InputDeviceInstance& in);
    void recordNow();
    void split();
    void deleteClip();
    void duplicateClip();
    void copyClip();
    void pasteClip();
    void renameLane();

    void setBrowserVisible(bool visible);
    void setInspectorVisible(bool visible);
    void floatBrowser(bool floating);
    void floatInspector(bool floating);
    void showMixer();
    void showRack();
    void openPiano();
    void openWave();
    void openChannelRack();
    void openAutomation();
    void openPlugin(te::Plugin::Ptr plugin);
    void loadSamplerSample(te::Plugin::Ptr plugin);

    void detachSessionUI();
    void syncInspector();
    void saveLocalPreset(te::Plugin& plugin);
    void checkForUpdates(bool interactive);
    void offerRecovery();
    void saveProject(bool forceSaveAs = false);
    void chooseProject(bool existing);
    void importDialog();
    void audioSettings();
    void scanPlugins();
    void exportDialog(bool midi);
    void exportStemsDialog();
    void bounceSelection();

    void timerCallback() override;
    void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier&) override { stateChanged(); }
    void valueTreeChildAdded(juce::ValueTree&, juce::ValueTree&) override { stateChanged(); }
    void valueTreeChildRemoved(juce::ValueTree&, juce::ValueTree&, int) override { stateChanged(); }
    void valueTreeChildOrderChanged(juce::ValueTree&, int, int) override { stateChanged(); }
    void stateChanged();
    void handleAsyncUpdate() override;
};

} // namespace minidaw
