#pragma once

#include "platform/PowerInhibitor.h"
#include "ui/editors/PluginEditorWindow.h"
#include "ui/panels/HistoryPanel.h"
#include "ui/theme/Widgets.h"

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <functional>
#include <memory>

namespace minidaw {

namespace te = tracktion;

class BrowserPanel;
class InspectorPanel;
class Mixer;
class PianoEditor;
class Session;
class SourceRack;

class WindowManager {
public:
    WindowManager(juce::Component& mainOwner, Session& session, std::unique_ptr<IPowerInhibitor> inhibitor = std::make_unique<PowerInhibitor>());
    ~WindowManager();

    WindowManager(const WindowManager&) = delete;
    WindowManager& operator=(const WindowManager&) = delete;

    // Secondary windows
    void showMixer(Mixer& mixer);
    void openPiano(std::function<void()> onToolChanged);
    void openWave(std::function<void()> onChanged);
    void openChannelRack(std::function<void()> onChanged, std::function<void()> onOpenPiano);
    void openAutomation(std::function<void()> onToolChanged);
    void showRack(std::function<void(int)> onSelect, std::function<void()> onChanged, std::function<void(int)> onEditInstrument);
    void showHistory(std::function<void(int, bool)> onTravel);
    void openPlugin(te::Plugin::Ptr plugin, std::function<void(te::Plugin::Ptr)> onLoadSampler);

    void floatBrowser(bool floating, BrowserPanel& browser, juce::Component& browserHost, juce::Component& arrangement, std::function<void()> onClosing);
    void floatInspector(bool floating, InspectorPanel& inspector, juce::Component& arrangement, std::function<void()> onClosing = {});

    void closeEditors();
    void closeSessionWindows();
    void closeAll();

    // Queries & updates
    bool isMixerVisible() const;
    bool isPianoVisible() const;
    bool isRackVisible() const;
    bool isBrowserFloating() const { return browserWindow != nullptr; }
    bool isBrowserFloatingVisible() const;
    bool isInspectorFloating() const { return inspectorWindow != nullptr; }
    bool isInspectorFloatingVisible() const;

    PianoEditor* pianoEditor() const;
    SourceRack* sourceRack() const;
    PanelWindow* browserPanelWindow() const { return browserWindow.get(); }
    PanelWindow* inspectorPanelWindow() const { return inspectorWindow.get(); }
    juce::DocumentWindow* mixerDocWindow() const { return mixerWindow.get(); }
    juce::DocumentWindow* pianoDocWindow() const { return pianoWindow.get(); }
    juce::DocumentWindow* rackDocWindow() const { return rackWindow.get(); }
    juce::DocumentWindow* automationDocWindow() const { return automationWindow.get(); }

    // Fullscreen & workspace clamping
    bool isFullscreen() const noexcept { return fullscreenMode; }
    void setFullscreenMode(bool enabled);
    void constrainWindowToWorkspace(juce::DocumentWindow* win) const;
    void constrainAllSecondaryWindows() const;

    static juce::BorderSize<int> peerFrameSize(const juce::Component* c, juce::BorderSize<int> fallback = { 32, 0, 0, 0 });
    juce::Rectangle<int> fullscreenDisplayArea() const;
    juce::Rectangle<int> fullscreenWorkspaceArea() const;

private:
    juce::Component& owner;
    Session& s;
    std::unique_ptr<IPowerInhibitor> powerInhibitor;

    juce::OwnedArray<PluginEditorWindow> pluginWindows;
    std::unique_ptr<PanelWindow> pianoWindow, waveWindow, patternWindow;
    std::unique_ptr<HistoryWindow> historyWindow;
    std::unique_ptr<PanelWindow> mixerWindow, automationWindow, rackWindow;
    std::unique_ptr<PanelWindow> inspectorWindow, browserWindow;

    bool fullscreenMode = false;
    juce::Rectangle<int> savedWindowBounds;
};

} // namespace minidaw
