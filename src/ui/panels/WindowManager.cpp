#include "ui/panels/WindowManager.h"
#include "core/WindowGeometry.h"
#include "engine/Session.h"
#include "ui/editors/AutomationEditor.h"
#include "ui/editors/ChannelRack.h"
#include "ui/editors/PianoEditor.h"
#include "ui/editors/WaveEditor.h"
#include "ui/panels/BrowserPanel.h"
#include "ui/panels/InspectorPanel.h"
#include "ui/panels/Mixer.h"
#include "ui/panels/SourceRack.h"

namespace minidaw {

using namespace juce;

WindowManager::WindowManager(Component& mainOwner, Session& session, std::unique_ptr<IPowerInhibitor> inhibitor)
    : owner(mainOwner), s(session), powerInhibitor(std::move(inhibitor)) {}

WindowManager::~WindowManager() {
    if (powerInhibitor) powerInhibitor->setActive(false);
    closeAll();
}

void WindowManager::showMixer(Mixer& mixer) {
    if (!mixerWindow) {
        mixerWindow = std::make_unique<PanelWindow>(
            "MiniDAW / Mixer", mixer, 780, 280, 360, 270, 2400, 700, DocumentWindow::allButtons, true);
    }
    constrainWindowToWorkspace(mixerWindow.get());
    mixerWindow->setVisible(true);
    mixerWindow->toFront(true);
}

void WindowManager::openPiano(std::function<void()> onToolChanged) {
    if (auto* midi = dynamic_cast<te::MidiClip*>(s.selectedClip.get())) {
        if (auto* editor = pianoEditor(); editor && editor->editsClip(midi)) {
            constrainWindowToWorkspace(pianoWindow.get());
            pianoWindow->setVisible(true);
            pianoWindow->toFront(true);
            return;
        }
        pianoWindow.reset();
        auto ed = std::make_unique<PianoEditor>(s, midi);
        ed->toolChanged = std::move(onToolChanged);
        pianoWindow = std::make_unique<PanelWindow>(
            "MiniDAW / Piano roll", std::move(ed), 1040, 650, 640, 400, 2000, 1200);
        constrainWindowToWorkspace(pianoWindow.get());
    }
}

void WindowManager::openWave(std::function<void()> onChanged) {
    if (auto* wave = dynamic_cast<te::WaveAudioClip*>(s.selectedClip.get())) {
        if (waveWindow) {
            if (auto* editor = dynamic_cast<WaveEditor*>(waveWindow->getContentComponent()); editor && editor->editsClip(wave)) {
                constrainWindowToWorkspace(waveWindow.get());
                waveWindow->setVisible(true);
                waveWindow->toFront(true);
                return;
            }
        }
        waveWindow.reset();
        auto ed = std::make_unique<WaveEditor>(s, *wave);
        ed->changed = std::move(onChanged);
        waveWindow = std::make_unique<PanelWindow>(
            "MiniDAW / Wave editor", std::move(ed), 960, 420, 640, 300, 2000, 1200);
        constrainWindowToWorkspace(waveWindow.get());
    }
}

void WindowManager::openChannelRack(std::function<void()> onChanged, std::function<void()> onOpenPiano) {
    if (patternWindow) {
        if (auto* rack = dynamic_cast<ChannelRack*>(patternWindow->getContentComponent()))
            rack->syncFromSession();
        constrainWindowToWorkspace(patternWindow.get());
        patternWindow->setVisible(true);
        patternWindow->toFront(true);
        return;
    }
    auto rack = std::make_unique<ChannelRack>(s);
    rack->changed = std::move(onChanged);
    rack->openPianoRoll = std::move(onOpenPiano);
    patternWindow = std::make_unique<PanelWindow>(
        "MiniDAW / Channel Rack", std::move(rack), 920, 420, 680, 260, 2000, 1200);
    constrainWindowToWorkspace(patternWindow.get());
}

void WindowManager::openAutomation(std::function<void()> onToolChanged) {
    if (!s.selectedAutomation.isValid()) return;
    automationWindow.reset();
    auto ed = std::make_unique<AutomationEditor>(s, s.selectedAutomation);
    ed->toolChanged = std::move(onToolChanged);
    automationWindow = std::make_unique<PanelWindow>(
        "MiniDAW / Automation clip", std::move(ed), 900, 430, 600, 280, 1800, 900);
    constrainWindowToWorkspace(automationWindow.get());
}

void WindowManager::showRack(std::function<void(int)> onSelect, std::function<void()> onChanged, std::function<void(int)> onEditInstrument) {
    if (!rackWindow) {
        auto rack = std::make_unique<SourceRack>(s);
        rack->selected = std::move(onSelect);
        rack->changed = std::move(onChanged);
        rack->editInstrument = std::move(onEditInstrument);
        rackWindow = std::make_unique<PanelWindow>(
            "MiniDAW / Source and instrument rack", std::move(rack), 660, 440, 460, 240, 1400, 900);
    }
    if (auto* rack = sourceRack()) rack->refresh();
    constrainWindowToWorkspace(rackWindow.get());
    rackWindow->setVisible(true);
    rackWindow->toFront(true);
}

void WindowManager::showHistory(std::function<void(int, bool)> onTravel) {
    if (historyWindow) {
        historyWindow->setVisible(true);
        constrainWindowToWorkspace(historyWindow.get());
        historyWindow->toFront(true);
        return;
    }
    historyWindow = std::make_unique<HistoryWindow>(new HistoryPanel(s.edit->getUndoManager(), std::move(onTravel)));
    constrainWindowToWorkspace(historyWindow.get());
}

void WindowManager::openPlugin(te::Plugin::Ptr plugin, std::function<void(te::Plugin::Ptr)> onLoadSampler) {
    for (auto* w : pluginWindows) {
        if (w->plugin == plugin) {
            constrainWindowToWorkspace(w);
            w->setVisible(true);
            w->toFront(true);
            return;
        }
    }
    if (dynamic_cast<te::SamplerPlugin*>(plugin.get()) && onLoadSampler)
        onLoadSampler(plugin);

    auto editor = PluginEditorFactory::createEditor(plugin);
    pluginWindows.add(new PluginEditorWindow(plugin, std::move(editor)));
    constrainWindowToWorkspace(pluginWindows.getLast());
}

void WindowManager::floatBrowser(bool floating, BrowserPanel& browser, Component& browserHost, Component& arrangement, std::function<void()> onClosing) {
    if (floating && !browserWindow) {
        browserHost.addAndMakeVisible(browser);
        browserWindow = std::make_unique<PanelWindow>("MiniDAW / Browser", browserHost, 280, 640, 220, 280);
        browserWindow->closing = std::move(onClosing);
        browserHost.resized();
    } else if (!floating && browserWindow) {
        browserWindow.reset();
        arrangement.addAndMakeVisible(browser);
    }
    constrainWindowToWorkspace(browserWindow.get());
}

void WindowManager::floatInspector(bool floating, InspectorPanel& inspector, Component& arrangement, std::function<void()> onClosing) {
    if (floating) {
        if (!inspectorWindow) {
            inspectorWindow = std::make_unique<PanelWindow>("MiniDAW / Inspector", inspector, 290, 640, 240, 320);
            inspectorWindow->closing = std::move(onClosing);
        }
        constrainWindowToWorkspace(inspectorWindow.get());
        inspectorWindow->setVisible(true);
        inspectorWindow->toFront(true);
    } else if (inspectorWindow) {
        inspectorWindow.reset();
        arrangement.addAndMakeVisible(inspector);
    }
    inspector.updateDockButtons(inspectorWindow != nullptr);
}

void WindowManager::closeEditors() {
    automationWindow.reset();
    pianoWindow.reset();
    waveWindow.reset();
    patternWindow.reset();
    pluginWindows.clear();
}

void WindowManager::closeSessionWindows() {
    rackWindow.reset();
    historyWindow.reset();
    closeEditors();
}

void WindowManager::closeAll() {
    browserWindow.reset();
    inspectorWindow.reset();
    rackWindow.reset();
    mixerWindow.reset();
    closeEditors();
    historyWindow.reset();
}

bool WindowManager::isMixerVisible() const { return mixerWindow && mixerWindow->isVisible(); }
bool WindowManager::isPianoVisible() const { return pianoWindow && pianoWindow->isVisible(); }
bool WindowManager::isRackVisible() const { return rackWindow && rackWindow->isVisible(); }
bool WindowManager::isBrowserFloatingVisible() const { return browserWindow && browserWindow->isVisible(); }
bool WindowManager::isInspectorFloatingVisible() const { return inspectorWindow && inspectorWindow->isVisible(); }

PianoEditor* WindowManager::pianoEditor() const {
    return pianoWindow ? dynamic_cast<PianoEditor*>(pianoWindow->getContentComponent()) : nullptr;
}

SourceRack* WindowManager::sourceRack() const {
    return rackWindow ? dynamic_cast<SourceRack*>(rackWindow->getContentComponent()) : nullptr;
}

BorderSize<int> WindowManager::peerFrameSize(const Component* c, BorderSize<int> fallback) {
    if (c)
        if (auto* peer = c->getPeer())
            if (auto f = peer->getFrameSizeIfPresent())
                return *f;
    return fallback;
}

Rectangle<int> WindowManager::fullscreenDisplayArea() const {
    auto* top = owner.getTopLevelComponent();
    auto bounds = top ? top->getScreenBounds() : Rectangle<int>();
    if (auto* display = bounds.isEmpty()
            ? Desktop::getInstance().getDisplays().getPrimaryDisplay()
            : Desktop::getInstance().getDisplays().getDisplayForRect(bounds))
        return display->userBounds.getLargestIntegerWithin();
    return {};
}

Rectangle<int> WindowManager::fullscreenWorkspaceArea() const {
    auto area = fullscreenDisplayArea();
    if (area.isEmpty()) return area;
    if (auto* top = owner.getTopLevelComponent()) {
        const int topY = top->getScreenBounds().getY() + 88;
        return area.withTop(jlimit(area.getY(), area.getBottom(), topY));
    }
    return area;
}

void WindowManager::constrainWindowToWorkspace(DocumentWindow* win) const {
    if (!fullscreenMode || !win) return;
    auto area = fullscreenWorkspaceArea();
    if (area.isEmpty()) return;
    auto frame = peerFrameSize(win);
    auto usable = Rectangle<int>(
        area.getX() + frame.getLeft(),
        area.getY() + frame.getTop(),
        jmax(200, area.getWidth() - frame.getLeft() - frame.getRight()),
        jmax(160, area.getHeight() - frame.getTop() - frame.getBottom()));
    win->setBounds(clampWindowBoundsToArea(win->getBounds(), usable));
}

void WindowManager::constrainAllSecondaryWindows() const {
    for (auto* w : std::initializer_list<DocumentWindow*>{
            mixerWindow.get(), rackWindow.get(), automationWindow.get(),
            pianoWindow.get(), waveWindow.get(), patternWindow.get(), historyWindow.get(),
            inspectorWindow.get(), browserWindow.get() })
        constrainWindowToWorkspace(w);
    for (auto* w : pluginWindows)
        constrainWindowToWorkspace(w);
}

void WindowManager::setFullscreenMode(bool enabled) {
    if (fullscreenMode == enabled) return;
    auto* mainWin = owner.getTopLevelComponent();
    if (enabled) {
        if (mainWin) savedWindowBounds = mainWin->getBounds();
        fullscreenMode = true;
        if (powerInhibitor) powerInhibitor->setActive(true);
        auto area = fullscreenDisplayArea();
        if (!area.isEmpty() && mainWin) {
            auto frame = peerFrameSize(mainWin);
            mainWin->setBounds(
                area.getX() + frame.getLeft(),
                area.getY() + frame.getTop(),
                jmax(940, area.getWidth() - frame.getLeft() - frame.getRight()),
                jmax(580, area.getHeight() - frame.getTop() - frame.getBottom()));
        }
        constrainAllSecondaryWindows();
        s.message = "Fullscreen mode on (sleep/screensaver inhibited)";
    } else {
        fullscreenMode = false;
        if (powerInhibitor) powerInhibitor->setActive(false);
        if (mainWin && !savedWindowBounds.isEmpty())
            mainWin->setBounds(savedWindowBounds);
        s.message = "Fullscreen mode off";
    }
}

} // namespace minidaw
