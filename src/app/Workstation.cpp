#include "app/Workstation.h"
#include "app/CommandId.h"
#include "core/EditTool.h"
#include "core/MusicTheory.h"
#include "core/TimeUtils.h"
#include "engine/PresetManager.h"
#include "ui/editors/PianoEditor.h"
#include "ui/panels/MidiMappingsPanel.h"
#include "ui/panels/SourceRack.h"
#include "ui/theme/Theme.h"

#include <cctype>
#include <cmath>

namespace minidaw {

using namespace juce;

Workstation::MidiActivityIndicator::MidiActivityIndicator(Session& s) : session(s) {
    setMouseCursor(MouseCursor::PointingHandCursor);
    setTooltip("MIDI input activity. Click to toggle Catch MIDI on selected channel; right-click for Audio / MIDI devices.");
}

void Workstation::MidiActivityIndicator::pulse() {
    auto snap = session.midiActivity();
    glow = 1.0f;
    lastEventMs = snap.lastEventMs != 0 ? snap.lastEventMs : Time::getMillisecondCounter();
    labelText = snap.summary();
    repaint();
    if (!isTimerRunning()) startTimer(33);
}

void Workstation::MidiActivityIndicator::paint(Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(Palette::recessed);
    g.fillRoundedRectangle(r, 4.0f);
    g.setColour(glow > 0.05f ? Palette::accent.withAlpha(0.35f + 0.55f * glow) : Palette::border);
    g.drawRoundedRectangle(r, 4.0f, 1.0f);

    const float cy = r.getCentreY();
    const float lx = r.getX() + 11.0f;
    if (glow > 0.05f) {
        g.setColour(Palette::accent.withAlpha(0.28f * glow));
        g.fillEllipse(lx - 7.0f, cy - 7.0f, 14.0f, 14.0f);
    }
    g.setColour(glow > 0.02f
        ? Palette::recessed.brighter(0.2f).interpolatedWith(Palette::accent.brighter(0.25f), glow)
        : Palette::ink.withAlpha(0.22f));
    g.fillEllipse(lx - 3.8f, cy - 3.8f, 7.6f, 7.6f);

    g.setColour(glow > 0.05f ? Palette::ink : Palette::ink.withAlpha(0.58f));
    g.setFont(FontOptions(10.5f, glow > 0.2f ? Font::bold : Font::plain));
    g.drawText(labelText, (int)r.getX() + 21, (int)r.getY(), (int)r.getWidth() - 25, (int)r.getHeight(),
               Justification::centredLeft, true);
}

void Workstation::MidiActivityIndicator::mouseUp(const MouseEvent& e) {
    if (!getLocalBounds().contains(e.getPosition())) return;
    if (e.mods.isPopupMenu()) {
        if (onRightClick) onRightClick();
    } else if (onLeftClick) {
        onLeftClick();
    }
}

void Workstation::MidiActivityIndicator::timerCallback() {
    const uint32_t elapsed = Time::getMillisecondCounter() - lastEventMs;
    glow = jlimit(0.0f, 1.0f, 1.0f - (float)elapsed / 360.0f);
    if (elapsed > 1400) {
        glow = 0.0f;
        labelText = "MIDI IN";
        stopTimer();
    }
    repaint();
}

Workstation::Workstation(File initial) {
    setWantsKeyboardFocus(true);
    chooserFolder = File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("MiniDAW Playlist Projects");
    chooserFolder.createDirectory();
    auto previous = File(s.engine.getPropertyStorage().getPropertiesFile().getValue("lastProject"));
    const bool validPrevious = previous.existsAsFile()
                            && !previous.getFileNameWithoutExtension().equalsIgnoreCase("Untitled")
                            && !previous.isAChildOf(File::getSpecialLocation(File::tempDirectory));
    auto scratchUntitled = s.engine.getTemporaryFileManager().getTempDirectory()
                               .getNonexistentChildFile("Untitled", {}, false)
                               .getChildFile("Untitled.tracktionedit");
    auto first = initial != File() ? initial : validPrevious ? previous : scratchUntitled;
    first.getParentDirectory().createDirectory();
    if (!s.open(first))
        s.open(s.engine.getTemporaryFileManager().getTempDirectory()
                   .getNonexistentChildFile("Recovered", {}, false)
                   .getChildFile("Untitled.tracktionedit"));
    s.edit->state.addListener(this);

    for (auto* c : std::initializer_list<Component*>{
            &play, &stop, &record, &rewind, &undoBtn, &redoBtn, &settingsBtn, &linkBtn,
            &timeSigBtn, &keySigBtn, &loop, &click, &economy, &midiLearnBtn, &title, &midiActivity, &clock, &bpm, &bpmLabel,
            &arrangementButton, &mixerButton, &pianoButton, &rackButton, &patternButton, &browserBtn, &inspectorBtn, &arrangement })
        addAndMakeVisible(c);

    s.onMidiActivity = [this] { midiActivity.pulse(); };
    midiActivity.onLeftClick = [this] {
        if (auto* t = s.track()) {
            transaction("Toggle Catch MIDI");
            s.toggleCatchMidi(*t);
            syncInspector();
        }
    };
    midiActivity.onRightClick = [this] { audioSettings(); };

    for (auto* c : std::initializer_list<Component*>{
            &timeline, &browser, &tools, &addTrackMenu, &clipTools, &gridBtn, &snap, &stretch, &status, &inspector })
        arrangement.addAndMakeVisible(c);

    arrangement.addKeyListener(this);

    wireTransport();
    wireBrowser();
    wireTimeline();
    wireInspector();
    registerCommands();

    const StringArray categories { "File", "Edit", "Add", "View", "Tools", "Options", "Help" };
    for (int i = 0; i < categories.size(); ++i) {
        auto* button = menus.add(new TextButton(categories[i]));
        addAndMakeVisible(button);
        button->onClick = [this, i, button] { showCategory(i, button); };
    }

    mixer.selected = [this] { s.selectedClip = nullptr; s.selectedAutomation = {}; syncInspector(); };
    mixer.contextMenu = [this] { showTrackMenu(); };
    mixer.onChanged = [this] { syncInspector(); };

    syncInspector();
    initNiController();
    setSize(1160, 760);
    startTimer(500);

    MessageManager::callAsync([safe = SafePointer<Workstation>(this)] { if (safe) safe->offerRecovery(); });
    if (initial == File())
        Timer::callAfterDelay(1500, [safe = SafePointer<Workstation>(this)] { if (safe) safe->checkForUpdates(false); });
}

Workstation::~Workstation() {
    s.onMidiActivity = nullptr;
    if (niController) niController->stopController();
    niController.reset();
    stopTimer();
    cancelPendingUpdate();
    browser.stopPreview();
    renderService.cancel();
    if (auto* wo = s.engine.getDeviceManager().getWaveOutDevice(0))
        wo->levelMeasurer.removeClient(masterClient);
    arrangement.removeKeyListener(this);
    detachSessionUI();
    windowManager.closeAll();
    if (s.edit) {
        s.edit->state.removeListener(this);
        s.edit->getTransport().stop(false, false);
        if (dirty && !s.isUntitled()) te::EditFileOperations(*s.edit).saveTempVersion(true);
    }
}

void Workstation::wireTransport() {
    arrangementButton.setTooltip("Playlist / Arrangement (F5)");
    arrangementButton.onClick = [this] { showArrangement(); };
    pianoButton.setButtonText({});
    pianoButton.setTooltip("Piano roll (F7)");
    pianoButton.onClick = [this] { openPiano(); };
    mixerButton.setButtonText({});
    mixerButton.setTooltip("Mixer window (F9)");
    mixerButton.onClick = [this] { showMixer(); };
    browserBtn.setButtonText({});
    browserBtn.setTooltip("Show or hide Browser");
    browserBtn.setClickingTogglesState(true);
    browserBtn.setToggleState(true, dontSendNotification);
    browserBtn.onClick = [this] {
        setBrowserVisible(windowManager.isBrowserFloating() ? !windowManager.isBrowserFloatingVisible() : browserBtn.getToggleState());
    };
    inspectorBtn.setTooltip("Show or hide Inspector sidebar");
    inspectorBtn.setClickingTogglesState(true);
    inspectorBtn.setToggleState(true, dontSendNotification);
    inspectorBtn.onClick = [this] {
        setInspectorVisible(windowManager.isInspectorFloating() ? !windowManager.isInspectorFloatingVisible() : inspectorBtn.getToggleState());
    };
    rackButton.setTooltip("Source & Instrument Rack");
    rackButton.onClick = [this] { showRack(); };
    patternButton.setTooltip("Channel Rack / Step Sequencer (F8)");
    patternButton.onClick = [this] { openChannelRack(); };

    play.setButtonText({});
    stop.setButtonText({});
    rewind.setButtonText({});
    record.setButtonText({});
    loop.setButtonText({});
    click.setButtonText({});

    linkBtn.setTooltip("MIDI clock output and timecode input");
    linkBtn.onClick = [this] { showSyncMenu(); };
    undoBtn.setTooltip("Undo (Ctrl+Z)");
    redoBtn.setTooltip("Redo (Ctrl+Shift+Z)");
    undoBtn.onClick = [this] { windowManager.closeEditors(); s.undo(false); syncInspector(); };
    redoBtn.onClick = [this] { windowManager.closeEditors(); s.undo(true); syncInspector(); };
    settingsBtn.setTooltip("Audio / MIDI devices...");
    settingsBtn.onClick = [this] { audioSettings(); };

    if (auto* wo = s.engine.getDeviceManager().getWaveOutDevice(0))
        wo->levelMeasurer.addClient(masterClient);

    timeSigBtn.onClick = [this] { showMeterMenu(); };
    keySigBtn.onClick = [this] { showProjectKeyMenu(); };
    gridBtn.onClick = [this] { showGridMenu(); };
    title.setFont(FontOptions(12.0f));
    rewind.setTooltip("Return to start (Home)");
    rewind.onClick = [this] { s.edit->getTransport().setPosition(tp(0)); timeline.offset = 0; refresh(); };
    addTrackMenu.onClick = [this] { showCategory(2, &addTrackMenu); };
    clipTools.onClick = [this] { showClipMenu(&clipTools); };

    record.setColour(TextButton::buttonColourId, Colour(0xff773f4b));
    play.setColour(TextButton::buttonColourId, Colour(0xff277d68));
    play.onClick = [this] {
        browser.stopPreview();
        auto& t = s.edit->getTransport();
        if (t.isPlaying()) t.stop(false, false);
        else { s.playlist->compileAutomation(); s.playlist->applyLaneMutes(); t.play(false); }
        refresh();
    };
    stop.onClick = [this] {
        browser.stopPreview();
        auto& t = s.edit->getTransport();
        bool rec = t.isRecording();
        t.stop(false, rec);
        if (rec && s.playlist) {
            s.edit->dispatchPendingUpdatesSynchronously();
            s.playlist->ensureMediaLanes(s.playlist->undo());
            s.playlist->applyLaneMutes();
            if (!s.isUntitled()) s.save();
            else s.message = "Recorded (press Ctrl+S to save project)";
        }
        refresh();
    };
    record.setTooltip("Record directly into playlist (R). Right-click: choose what to record");
    record.onClick = [this] { recordNow(); };
    record.onRightClick = [this] { showRecordMenu(); };
    loop.onClick = [this] { s.edit->getTransport().looping = loop.getToggleState(); timeline.repaint(); };
    click.onClick = [this] { s.edit->clickTrackEnabled = click.getToggleState(); };
    snap.setToggleState(true, dontSendNotification);
    snap.onClick = [this] { timeline.snap = snap.getToggleState(); };
    stretch.setTooltip("Time-stretch audio clips when dragging right handle");
    stretch.onClick = [this] { timeline.stretch = stretch.getToggleState(); timeline.repaint(); };
    tools.changed = [this] { timeline.repaint(); };
    economy.setToggleState(true, dontSendNotification);
    economy.onClick = [this] { refresh(); };
    midiLearnBtn.setTooltip("MIDI Learn mode (Ctrl+M): move any control, then turn a MIDI knob");
    midiLearnBtn.onClick = [this] { s.setMidiLearnActive(midiLearnBtn.getToggleState()); refresh(); };
    midiLearnWatcher = std::make_unique<MidiLearnWatcher>(*this, s.engine.getMidiLearnState());
    bpm.setTextBoxStyle(Slider::TextBoxLeft, false, 48, 24);
    bpm.setIncDecButtonsMode(Slider::incDecButtonsDraggable_Vertical);
    bpm.setRange(30.0, 300.0, 1.0);
    bpm.setNumDecimalPlacesToDisplay(1);
    bpm.setTooltip("Project tempo (BPM): drag up/down, click +/-, or type a value");
    bpm.setValue(s.edit->tempoSequence.getTempo(0)->getBpm(), dontSendNotification);
    bpm.onDragStart = [this] { transaction("Tempo"); };
    bpm.onDragEnd = [this] { syncInspector(); };
    bpm.onValueChange = [this] {
        if (!syncing) {
            if (!bpm.isMouseButtonDown()) transaction("Tempo");
            const double oldBpm = s.edit->tempoSequence.getTempo(0)->getBpm();
            const double newBpm = bpm.getValue();
            s.setBpm(newBpm);
            if (oldBpm > 0.0 && newBpm > 0.0) {
                const double ratio = newBpm / oldBpm;
                timeline.pixelsPerSecond = jlimit(4.0, 400.0, timeline.pixelsPerSecond * ratio);
                timeline.offset = jmax(0.0, timeline.offset / ratio);
            }
            if (s.playlist) s.playlist->compileAutomation();
            clock.repaint();
            timeline.syncScrollbars();
    timeline.repaint();
            if (!bpm.isMouseButtonDown()) syncInspector();
        }
    };
}

void Workstation::wireBrowser() {
    browser.onToggleDock = [this] {
        if (windowManager.isBrowserFloating()) floatBrowser(false);
        else { browser.dockRight = !browser.dockRight; browser.refresh(); layoutArrangement(); }
    };
    browser.onHide = [this] { setBrowserVisible(false); };
    browser.onAddPlugin = [this](const String& type, const PluginDescription& d) {
        if (!s.track()) return;
        transaction("Add plugin");
        s.addPlugin(type, d);
        syncInspector();
    };
    browser.onPreset = [this](const File& file) {
        transaction("Load local preset");
        s.message = s.loadLocalPreset(file) ? "Loaded preset: " + file.getFileNameWithoutExtension() : "Unable to load MiniDAW preset";
        syncInspector();
    };
    browser.onImportFile = [this](const File& f) {
        transaction("Import from browser");
        s.importFile(f);
        syncInspector();
    };
}

void Workstation::wireTimeline() {
    timeline.trackCommand = [this](int command) {
        if (command == 0) { showLaneMenu(); return; }
        auto lane = s.playlist->lane(s.selectedLane);
        if (!lane.isValid()) return;
        transaction(command == 1 ? "Mute playlist lane" : "Solo playlist lane");
        lane.setProperty(command == 1 ? "muted" : "solo", !(bool)lane[command == 1 ? "muted" : "solo"], s.playlist->undo());
        s.playlist->applyLaneMutes();
        s.playlist->compileAutomation();
        refresh();
    };
    timeline.clipMenu = [this] { showClipMenu(); };
    timeline.pluginDropped = [this](const String& typeId, const String& ident, int lane, double at) {
        PluginDescription desc;
        if (ident.isNotEmpty())
            for (auto& d : s.engine.getPluginManager().knownPluginList.getTypes())
                if (d.createIdentifierString() == ident) { desc = d; break; }
        bool isInst = (typeId == te::FourOscPlugin::xmlTypeName || typeId == te::SamplerPlugin::xmlTypeName || desc.isInstrument);
        transaction(isInst ? "Drop instrument into playlist" : "Drop plugin on track");
        if (isInst) {
            s.addTrack(false);
            if (auto* t = s.track()) {
                t->setName(desc.name.isNotEmpty() ? desc.name : typeId == te::SamplerPlugin::xmlTypeName ? "Sampler" : "4OSC");
                t->state.setProperty("minidawDefaultLane", s.playlist->laneID(lane), s.playlist->undo());
            }
            s.addPlugin(typeId, desc);
            s.selectedLane = lane;
            s.edit->getTransport().setPosition(tp(at));
            s.newMidiClip();
        } else {
            s.addPlugin(typeId, desc);
        }
        syncInspector();
    };
    timeline.changed = [this] {
        if (s.selectedAutomation.isValid())
            if (auto* p = s.playlist->parameter(s.selectedAutomation))
                if (auto* track = p->getTrack()) {
                    int i = te::getAudioTracks(*s.edit).indexOf(dynamic_cast<te::AudioTrack*>(track));
                    if (i >= 0) s.selectedTrack = i;
                }
        syncInspector();
        refresh();
    };
    timeline.editMidi = [this] { openPiano(); };
    timeline.editWave = [this] { openWave(); };
    timeline.editAutomation = [this] { openAutomation(); };
}

void Workstation::wireInspector() {
    inspector.onToggleDock = [this] {
        if (windowManager.isInspectorFloating()) floatInspector(false);
        else { inspector.dockLeft = !inspector.dockLeft; inspector.updateDockButtons(false); layoutArrangement(); }
    };
    inspector.onToggleFloat = [this] { floatInspector(!windowManager.isInspectorFloating()); };
    inspector.onHide = [this] { setInspectorVisible(false); };
    inspector.onTransaction = [this](const String& name) { transaction(name); };
    inspector.onSyncNeeded = [this] { syncInspector(); };
    inspector.onRefreshNeeded = [this] { timeline.repaint(); };
    inspector.onCloseEditors = [this] { windowManager.closeEditors(); };
    inspector.onOpenPlugin = [this](te::Plugin::Ptr p) { openPlugin(p); };
    inspector.onSaveLocalPreset = [this](te::Plugin& p) { saveLocalPreset(p); };
    inspector.onShowPluginMenu = [this](Component* anchor) { pluginMenu(anchor); };
    inspector.onShowTrackMenu = [this](Component* anchor) { showTrackMenu(anchor); };
    inspector.onOpenPiano = [this] { openPiano(); };
    inspector.onOpenMidiTools = [this] {
        openPiano();
        if (auto* editor = windowManager.pianoEditor()) editor->showNoteActions();
    };
    inspector.onOpenWave = [this] { openWave(); };
    inspector.onOpenAutomation = [this] { openAutomation(); };
    inspector.onRetargetAutomation = [this] { automationMenu(true); };
    inspector.onRouteSource = [this] { showSourceMenu(); };
    inspector.onDuplicateSelection = [this] { duplicateClip(); };
    inspector.onCopySelection = [this] { copyClip(); };
    inspector.onLoopSelection = [this] { if (auto it = commands.find(cmdLoopSelection); it != commands.end()) it->second.callback(); };
    inspector.onApplyShortFades = [this] { if (auto it = commands.find(cmdClipFades); it != commands.end()) it->second.callback(); };
    inspector.onDeleteSelection = [this] { deleteClip(); };
    inspector.onToggleClipEffect = [this](te::ClipEffect::EffectType effect) { toggleClipEffect(effect); };
}

void Workstation::addAction(int cmdId, const String& label, std::function<void()> callback, std::function<bool()> enabledFn) {
    commands[cmdId] = { label, std::move(callback), enabledFn ? std::move(enabledFn) : [] { return true; } };
}

void Workstation::registerCommands() {
    addAction(cmdNewProject, "New", [this] { chooseProject(false); });
    addAction(cmdOpenProject, "Open", [this] { chooseProject(true); });
    addAction(cmdSaveProject, "Save", [this] { saveProject(false); });
    addAction(cmdSaveProjectAs, "Save As", [this] { saveProject(true); });
    addAction(cmdImportMedia, "Import", [this] { importDialog(); });
    addAction(cmdAddAudioTrack, "+ Audio", [this] { transaction("Add audio track"); s.addTrack(false); syncInspector(); });
    addAction(cmdAddInstrumentTrack, "+ Instrument", [this] { transaction("Add instrument track"); s.addTrack(true); syncInspector(); });
    addAction(cmdNewMidiClip, "+ MIDI clip", [this] { transaction("Add MIDI clip"); s.newMidiClip(); openPiano(); });
    addAction(cmdSplitClip, "Split", [this] { split(); });
    addAction(cmdDeleteClip, "Delete", [this] { deleteClip(); });
    addAction(cmdUndo, "Undo", [this] { windowManager.closeEditors(); s.undo(false); syncInspector(); },
              [this] { return s.edit && s.edit->getUndoManager().canUndo(); });
    addAction(cmdRedo, "Redo", [this] { windowManager.closeEditors(); s.undo(true); syncInspector(); },
              [this] { return s.edit && s.edit->getUndoManager().canRedo(); });
    addAction(cmdExportWav, "Export WAV", [this] { exportDialog(false); });
    addAction(cmdAudioSettings, "Audio / MIDI", [this] { audioSettings(); });
    addAction(cmdScanPlugins, "Scan plugins", [this] { scanPlugins(); });
    addAction(cmdInsertPlugin, "+ Insert / instrument", [this] { pluginMenu(inspector.insertButtonAnchor()); });
    addAction(cmdLoopSelection, "Loop selection", [this] {
        auto clips = timeline.effectiveSelectedClips();
        auto autos = timeline.effectiveSelectedAutos();
        if (clips.isEmpty() && autos.isEmpty()) return;
        double minStart = 1e18, maxEnd = 0.0;
        for (auto* c : clips) {
            minStart = jmin(minStart, c->getPosition().getStart().inSeconds());
            maxEnd = jmax(maxEnd, c->getPosition().getEnd().inSeconds());
        }
        for (auto a : autos) {
            const double st = a["start"];
            minStart = jmin(minStart, st);
            maxEnd = jmax(maxEnd, st + (double)a["length"]);
        }
        if (maxEnd > minStart) {
            s.edit->getTransport().setLoopRange({ tp(minStart), tp(maxEnd) });
            s.edit->getTransport().looping = true;
            refresh();
        }
    });
    addAction(cmdFreezeThaw, "Freeze / thaw", [this] {
        if (auto* t = s.track()) {
            auto r = t->setFrozen(!t->isFrozen(te::Track::individualFreeze), te::Track::individualFreeze);
            s.message = r.wasOk() ? "Track freeze updated" : r.getErrorMessage();
            refresh();
        }
    });
    addAction(cmdExportMidi, "MIDI export", [this] { exportDialog(true); });
    addAction(cmdZoomIn, "Zoom +", [this] { timeline.pixelsPerSecond = jmin(400.0, timeline.pixelsPerSecond * 1.5); timeline.repaint(); });
    addAction(cmdZoomOut, "Zoom -", [this] { timeline.pixelsPerSecond = jmax(4.0, timeline.pixelsPerSecond / 1.5); timeline.repaint(); });
    addAction(cmdCreateSendBus, "+ Send bus", [this] { createSendBus(); });
    addAction(cmdAutomationMenu, "Automation", [this] { automationMenu(); });
    addAction(cmdClipFades, "Clip fades", [this] {
        auto clips = timeline.effectiveSelectedClips();
        bool any = false;
        for (auto* c : clips) {
            if (auto* ab = dynamic_cast<te::AudioClipBase*>(c)) {
                if (!any) { transaction("Clip fades"); any = true; }
                ab->setFadeIn(td(.01));
                ab->setFadeOut(td(.05));
            }
        }
        if (any) refresh();
    });
    addAction(cmdRefreshIO, "Refresh I/O", [this] { s.enableInputs(); syncInspector(); });
    addAction(cmdOutputRouting, "Output routing", [this] { outputMenu(); });
    addAction(cmdDeleteTrack, "Delete track", [this] {
        if (!s.track()) return;
        detachSessionUI();
        transaction("Delete track");
        s.edit->deleteTrack(s.track());
        s.selectedTrack = jmax(0, s.selectedTrack - 1);
        if (te::getAudioTracks(*s.edit).isEmpty()) s.addTrack(false);
        syncInspector();
    });
    addAction(cmdHistory, "History", [this] {
        windowManager.showHistory([this](int count, bool redo) {
            windowManager.closeEditors();
            s.selectedClip = nullptr;
            s.edit->getUndoManager().beginNewTransaction();
            for (int i = 0; i < count; ++i) s.undo(redo);
            syncInspector();
        });
    });
    addAction(cmdAddLane, "+ Lane", [this] { transaction("Add playlist lane"); s.selectedLane = s.playlist->addLane({}, s.playlist->undo()); refresh(); });
    addAction(cmdAutomationClip, "Automation clip", [this] { automationMenu(); });
    addAction(cmdDuplicateClip, "Duplicate clip", [this] { duplicateClip(); },
              [this] { return timeline.totalSelectedCount() > 0; });
    addAction(cmdCopyClip, "Copy", [this] { copyClip(); },
              [this] { return timeline.totalSelectedCount() > 0; });
    addAction(cmdPasteClip, "Paste", [this] { pasteClip(); },
              [this] { return timeline.hasClipboard(); });
    addAction(cmdSelectAllClips, "Select all", [this] { timeline.selectAll(); refresh(); });
    addAction(cmdInstrumentRack, "Instrument rack", [this] { showRack(); });
    addAction(cmdMixerBus, "Mixer bus", [this] { transaction("Add mixer bus"); s.addBus(); syncInspector(); });
}

void Workstation::paint(Graphics& g) {
    g.fillAll(Palette::bg);
    // 1. Top menu bar
    g.setColour(Palette::panel);
    g.fillRect(0, 0, getWidth(), 28);
    g.setColour(Palette::border);
    g.drawHorizontalLine(28, 0, (float)getWidth());
    Path logo;
    logo.startNewSubPath(12, 17);
    logo.lineTo(16, 12);
    logo.lineTo(19, 18);
    logo.lineTo(24, 7);
    logo.lineTo(28, 17);
    logo.lineTo(32, 13);
    logo.lineTo(35, 17);
    g.setColour(Palette::accent);
    g.strokePath(logo, PathStrokeType(1.7f, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour(Palette::ink);
    g.setFont(FontOptions(12.0f, Font::bold));
    g.drawText("MiniDAW", 43, 0, 57, 28, Justification::centredLeft);

    // 2-5. Transport group cards
    auto drawCard = [&](Rectangle<int> r) {
        g.setColour(Palette::panel);
        g.fillRoundedRectangle(r.toFloat(), 5.0f);
        g.setColour(Palette::border);
        g.drawRoundedRectangle(r.toFloat().reduced(.5f), 5.0f, 1.0f);
    };
    drawCard({ 10, 33, 318, 48 });
    drawCard({ 336, 33, 204, 48 });
    drawCard({ 548, 33, 156, 48 });
    int g5x = 712, g5w = jmax(180, getWidth() - g5x - 10);
    drawCard({ g5x, 33, g5w, 48 });

    // Compact Master L/R meter on the left side of group 5
    const int mx = g5x + 16;
    const int mw = jlimit(48, 130, (getWidth() - 16 - 310) - 10 - mx);
    g.setFont(10.0f);
    g.setColour(Palette::ink.withAlpha(.55f));
    g.drawText("L", mx - 11, 43, 10, 12, Justification::centredLeft);
    g.drawText("R", mx - 11, 59, 10, 12, Justification::centredLeft);
    auto drawBar = [&](int y, float db) {
        g.setColour(Colour(0xff0f1519));
        g.fillRoundedRectangle((float)mx, (float)y, (float)mw, 10.0f, 3.0f);
        float norm = jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
        if (norm > 0.01f) {
            g.setColour(db > 0.0f ? Colours::salmon : db > -6.0f ? Colour(0xffdbaa70) : Palette::accent);
            g.fillRoundedRectangle((float)mx, (float)y, mw * norm, 10.0f, 3.0f);
        }
    };
    drawBar(44, masterL);
    drawBar(60, masterR);
    g.setColour(Palette::border.withAlpha(.65f));
    g.drawVerticalLine(mx + mw + 6, 40.0f, 74.0f);
}

void Workstation::paintArrangement(Graphics& g) {
    g.fillAll(Palette::bg);
    auto drawCard = [&](Rectangle<int> r) {
        g.setColour(Palette::panel);
        g.fillRoundedRectangle(r.toFloat(), 6.0f);
        g.setColour(Palette::border);
        g.drawRoundedRectangle(r.toFloat().reduced(.5f), 6.0f, 1.0f);
    };
    const int contentTop = arrangementTop;
    const int width = arrangement.getWidth(), height = arrangement.getHeight();
    const bool browserDocked = browserVisible && !windowManager.isBrowserFloating();
    const bool inspDocked = inspectorVisible && !windowManager.isInspectorFloating();
    int mainX = 10;
    int mainR = width - 10;
    if (browserDocked && !browser.dockRight) mainX += browserWidth + 8;
    if (inspDocked && inspector.dockLeft) mainX += inspectorWidth + 8;
    if (browserDocked && browser.dockRight) mainR -= browserWidth + 8;
    if (inspDocked && !inspector.dockLeft) mainR -= inspectorWidth + 8;
    int mainW = jmax(320, mainR - mainX);
    int arrH = jmax(180, height - 28 - contentTop);
    drawCard({ mainX, contentTop, mainW, arrH });
    g.setColour(Colour(0xff202d36));
    g.drawHorizontalLine(contentTop + 36, (float)mainX + 1, (float)(mainX + mainW - 1));
    g.setColour(Palette::accent);
    g.setFont(FontOptions(12.0f, Font::bold));
    g.drawText("Playlist", mainX + 12, contentTop + 4, 110, 28, Justification::centredLeft);
}

void Workstation::paintOverChildren(Graphics& g) {
    drawVectorIcon(g, undoBtn.getBounds().toFloat(), "Undo", Palette::ink.withAlpha(undoBtn.isEnabled() ? .9f : .3f));
    drawVectorIcon(g, redoBtn.getBounds().toFloat(), "Redo", Palette::ink.withAlpha(redoBtn.isEnabled() ? .9f : .3f));
    drawVectorIcon(g, rewind.getBounds().toFloat(), "Rewind", Palette::ink);
    drawVectorIcon(g, stop.getBounds().toFloat(), "Stop", Palette::ink);
    drawVectorIcon(g, play.getBounds().toFloat(), "Play", Colours::white);
    drawVectorIcon(g, record.getBounds().toFloat(), "Rec", s.edit->getTransport().isRecording() ? Colours::white : Colour(0xffe04848));
    drawVectorIcon(g, loop.getBounds().toFloat(), "Loop", loop.getToggleState() ? Colours::white : Palette::ink);
    drawVectorIcon(g, click.getBounds().toFloat(), "Click", click.getToggleState() ? Colours::white : Palette::ink);
    drawVectorIcon(g, linkBtn.getBounds().toFloat(), "Link", Palette::ink.withAlpha(.75f));
    drawVectorIcon(g, settingsBtn.getBounds().toFloat(), "Settings", Palette::ink.withAlpha(.85f));
    drawVectorIcon(g, arrangementButton.getBounds().toFloat(), "Playlist", Palette::accent);
    drawVectorIcon(g, pianoButton.getBounds().toFloat(), "Piano", windowManager.isPianoVisible() ? Palette::accent : Palette::ink);
    drawVectorIcon(g, mixerButton.getBounds().toFloat(), "Mixer", windowManager.isMixerVisible() ? Palette::accent : Palette::ink);
    drawVectorIcon(g, browserBtn.getBounds().toFloat(), "Browser",
                   (windowManager.isBrowserFloating() ? windowManager.isBrowserFloatingVisible() : browserVisible)
                       ? Palette::accent : Palette::ink.withAlpha(.55f));
    drawVectorIcon(g, rackButton.getBounds().toFloat(), "Rack", windowManager.isRackVisible() ? Palette::accent : Palette::ink);
}

void Workstation::resized() {
    for (int i = 0; i < menus.size(); ++i) menus[i]->setBounds(100 + i * 54, 2, 50, 24);
    title.setBounds(488, 2, jmax(100, getWidth() - 624), 24);
    title.setJustificationType(Justification::centredRight);
    midiActivity.setBounds(getWidth() - 128, 3, 118, 22);

    undoBtn.setBounds(18, 43, 26, 28);
    redoBtn.setBounds(46, 43, 26, 28);
    rewind.setBounds(78, 43, 28, 28);
    stop.setBounds(109, 43, 42, 28);
    play.setBounds(154, 43, 44, 28);
    record.setBounds(201, 43, 42, 28);
    loop.setBounds(248, 43, 38, 28);
    click.setBounds(289, 43, 32, 28);

    bpmLabel.setBounds(342, 35, 40, 14);
    bpm.setBounds(344, 47, 76, 26);
    timeSigBtn.setBounds(424, 44, 40, 26);
    keySigBtn.setBounds(468, 44, 48, 26);
    linkBtn.setBounds(519, 44, 22, 26);

    clock.setBounds(550, 35, 152, 44);

    const int g5x = 712;
    const int g5r = getWidth() - 16;
    const int mx = g5x + 16;
    const int mw = jlimit(48, 120, (g5r - 360) - 10 - mx);
    int vx = mx + mw + 12;
    arrangementButton.setBounds(vx, 43, 26, 28); vx += 29;
    pianoButton.setBounds(vx, 43, 26, 28); vx += 29;
    mixerButton.setBounds(vx, 43, 26, 28); vx += 29;
    browserBtn.setBounds(vx, 43, 26, 28); vx += 29;
    rackButton.setBounds(vx, 43, 26, 28); vx += 30;
    patternButton.setBounds(vx, 43, 40, 28); vx += 43;
    inspectorBtn.setBounds(vx, 43, 40, 28);

    settingsBtn.setBounds(g5r - 26, 43, 26, 28);
    economy.setBounds(g5r - 73, 43, 44, 28);
    midiLearnBtn.setBounds(g5r - 125, 43, 49, 28);

    arrangement.setBounds(getLocalBounds().withTrimmedTop(88));
}

void Workstation::layoutArrangement() {
    const int contentTop = arrangementTop;
    const int width = arrangement.getWidth(), height = arrangement.getHeight();
    const int totalH = jmax(180, height - contentTop - 28);
    const bool browserDocked = browserVisible && !windowManager.isBrowserFloating();
    const bool inspDocked = inspectorVisible && !windowManager.isInspectorFloating();

    int leftX = 10;
    int rightX = width - 10;
    if (browserDocked && !browser.dockRight) {
        browser.setBounds(leftX, contentTop, browserWidth, totalH);
        leftX += browserWidth + 8;
    }
    if (inspDocked && inspector.dockLeft) {
        inspector.setBounds(leftX, contentTop, inspectorWidth, totalH);
        leftX += inspectorWidth + 8;
    }
    if (inspDocked && !inspector.dockLeft) {
        rightX -= inspectorWidth;
        inspector.setBounds(rightX, contentTop, inspectorWidth, totalH);
        rightX -= 8;
    }
    if (browserDocked && browser.dockRight) {
        rightX -= browserWidth;
        browser.setBounds(rightX, contentTop, browserWidth, totalH);
        rightX -= 8;
    }

    const int mainX = leftX;
    const int mainW = jmax(320, rightX - leftX);
    const int arrH = totalH;

    int ty = contentTop + 6;
    tools.setBounds(mainX + 116, ty, 136, 24);
    snap.setBounds(mainX + 260, ty, 46, 24);
    gridBtn.setBounds(mainX + 309, ty, 42, 24);
    stretch.setBounds(mainX + 355, ty, 58, 24);
    addTrackMenu.setBounds(mainX + 420, ty, 54, 24);
    clipTools.setBounds(mainX + 478, ty, 46, 24);

    timeline.setBounds(mainX + 4, contentTop + 38, mainW - 8, jmax(100, arrH - 42));
    status.setBounds(10, height - 24, width - 20, 20);
    arrangement.repaint();
}

bool Workstation::keyPressed(const KeyPress& k) {
    if (dynamic_cast<TextEditor*>(Component::getCurrentlyFocusedComponent())) return false;
    auto chLower = CharacterFunctions::toLowerCase(k.getTextCharacter());
    auto isCmd = [&](char letter, int ctrlChar) {
        return k.getModifiers().isCommandDown()
            && (k.getKeyCode() == std::toupper((unsigned char)letter) || chLower == letter || k.getTextCharacter() == ctrlChar);
    };
    if (k.getKeyCode() == KeyPress::F5Key) { showArrangement(); return true; }
    if (k.getKeyCode() == KeyPress::F9Key) { showMixer(); return true; }
    if (k.getKeyCode() == KeyPress::F7Key) { openPiano(); return true; }
    if (k.getKeyCode() == KeyPress::F8Key) { openChannelRack(); return true; }
    if (k.getKeyCode() == KeyPress::F11Key) { setFullscreenMode(!windowManager.isFullscreen()); return true; }
    if (k == KeyPress::spaceKey) { play.onClick(); return true; }
    if (isCmd('s', 19)) { saveProject(k.getModifiers().isShiftDown()); return true; }
    if (isCmd('c', 3)) { copyClip(); return true; }
    if (isCmd('v', 22)) { pasteClip(); return true; }
    if (isCmd('d', 4)) { duplicateClip(); return true; }
    if (isCmd('a', 1)) { timeline.selectAll(); refresh(); return true; }
    if (isCmd('m', 13)) { s.setMidiLearnActive(!s.isMidiLearnActive()); refresh(); return true; }
    if (k.getKeyCode() == KeyPress::deleteKey || k.getKeyCode() == KeyPress::backspaceKey) { deleteClip(); return true; }
    if (isCmd('z', 26)) {
        windowManager.closeEditors();
        s.undo(k.getModifiers().isShiftDown());
        syncInspector();
        return true;
    }
    if (k.getTextCharacter() == 'r') { recordNow(); return true; }
    if (k == KeyPress::homeKey) { s.edit->getTransport().setPosition(tp(0)); timeline.offset = 0; refresh(); return true; }
    if (!k.getModifiers().isAnyModifierKeyDown()) {
        if (chLower == 'i') { timeline.setLoopIn(s.edit->getTransport().getPosition().inSeconds()); refresh(); return true; }
        if (chLower == 'o') { timeline.setLoopOut(s.edit->getTransport().getPosition().inSeconds()); refresh(); return true; }
        if (chLower == 'l') { timeline.toggleLoop(); refresh(); return true; }
        int t = chLower == 'v' ? toolSelect : chLower == 'p' ? toolPen : chLower == 'b' ? toolBrush : chLower == 'c' ? toolCut : -1;
        if (t >= 0) { s.tool = t; tools.sync(); timeline.repaint(); return true; }
    }
    return false;
}

void Workstation::captureSmoke(const File& dir) {
    dir.createDirectory();
    s.selectedTrack = 0;
    s.edit->getTransport().setPosition(tp(0));
    if (s.track()->getClips().isEmpty()) s.importFile(dir.getChildFile("render.wav"));
    if (s.playlist->automationClips().getNumChildren() > 0 && !s.track()->getClips().isEmpty()) {
        auto* audio = dynamic_cast<te::WaveAudioClip*>(s.track()->getClips()[0]);
        if (audio && s.track()->getClips().size() == 1) {
            transaction("Demo audio placement");
            s.playlist->duplicate(*audio, 4, 2);
        }
    }
    s.selectedTrack = 1;
    syncInspector();
    if (s.track() && !s.track()->getClips().isEmpty()) s.selectedClip = s.track()->getClips()[0];
    refresh();
    auto saveImage = [](Component& component, const File& dest) {
        auto image = component.createComponentSnapshot(component.getLocalBounds());
        dest.deleteFile();
        FileOutputStream stream(dest);
        PNGImageFormat png;
        png.writeImageToStream(image, stream);
    };
    saveImage(*this, dir.getChildFile("transport.png"));
    showArrangement();
    saveImage(arrangement, dir.getChildFile("workspace.png"));
    auto fullBounds = getBounds();
    setSize(960, 618);
    saveImage(arrangement, dir.getChildFile("workspace-small.png"));
    setBounds(fullBounds);
    floatBrowser(true);
    if (auto* bw = windowManager.browserPanelWindow()) saveImage(*bw, dir.getChildFile("browser.png"));
    floatBrowser(false);
    floatInspector(true);
    if (auto* iw = windowManager.inspectorPanelWindow()) saveImage(*iw, dir.getChildFile("track-inspector.png"));
    floatInspector(false);
    showMixer();
    if (auto* mw = windowManager.mixerDocWindow()) { saveImage(*mw, dir.getChildFile("mixer.png")); mw->setVisible(false); }
    openPiano();
    if (auto* pw = windowManager.pianoDocWindow()) { saveImage(*pw, dir.getChildFile("piano-roll.png")); pw->setVisible(false); }
    showRack();
    if (auto* rw = windowManager.rackDocWindow()) { saveImage(*rw, dir.getChildFile("source-rack.png")); rw->setVisible(false); }
    if (s.playlist->automationClips().getNumChildren() > 0) {
        s.selectedClip = nullptr;
        s.selectedAutomation = s.playlist->automationClips().getChild(0);
        openAutomation();
        if (auto* aw = windowManager.automationDocWindow()) { saveImage(*aw, dir.getChildFile("automation-editor.png")); aw->setVisible(false); }
    }
    s.edit->getTransport().setPosition(tp(3661.234));
    refresh();
    saveImage(clock, dir.getChildFile("timecode-hour.png"));
    s.edit->getTransport().setPosition(tp(0));
    refresh();
    s.message = "UI smoke capture complete";
    refresh();
    Timer::callAfterDelay(1200, [safe = SafePointer<Workstation>(this), dir] {
        if (!safe) return;
        auto image = safe->arrangement.createComponentSnapshot(safe->arrangement.getLocalBounds());
        auto file = dir.getChildFile("workspace.png");
        file.deleteFile();
        FileOutputStream stream(file);
        PNGImageFormat png;
        png.writeImageToStream(image, stream);
        safe->showMixer();
    });
}

void Workstation::transaction(const String& name) {
    s.edit->getUndoManager().beginNewTransaction(name);
}

void Workstation::refresh() {
    auto& t = s.edit->getTransport();
    undoBtn.setEnabled(s.edit->getUndoManager().canUndo());
    redoBtn.setEnabled(s.edit->getUndoManager().canRedo());
    undoBtn.setTooltip("Undo: " + s.edit->getUndoManager().getUndoDescription());
    redoBtn.setTooltip("Redo: " + s.edit->getUndoManager().getRedoDescription());
    masterL = jmax(masterClient.getAndClearAudioLevel(0).dB, masterL - 4.5f);
    masterR = jmax(masterClient.getAndClearAudioLevel(1).dB, masterR - 4.5f);
    repaint(712, 33, 160, 48);
    play.setButtonText({});
    record.setButtonText({});
    loop.setToggleState(t.looping, dontSendNotification);
    click.setToggleState(s.edit->clickTrackEnabled, dontSendNotification);
    midiLearnBtn.setToggleState(s.isMidiLearnActive(), dontSendNotification);
    auto seconds = t.getPosition().inSeconds();
    if (t.isPlaying() && seconds > timeline.xToTime(timeline.getWidth() - 20)) timeline.offset = seconds;
    if (t.isPlaying() && seconds < timeline.offset) timeline.offset = seconds;
    clock.repaint();
    if (!bpm.isMouseButtonDown() && !bpm.hasKeyboardFocus(true)) {
        const double currentBpm = s.edit->tempoSequence.getTempo(0)->getBpm();
        if (std::abs(bpm.getValue() - currentBpm) > 0.01)
            bpm.setValue(currentBpm, dontSendNotification);
    }
    timeSigBtn.setButtonText(s.edit->tempoSequence.getTimeSigAt(t.getPosition()).getStringTimeSig());
    keySigBtn.setButtonText(Session::scaleName(s.scaleKey()));
    title.setText(s.file.getFileNameWithoutExtension() + (dirty ? "  *" : ""), dontSendNotification);
    clipTools.setEnabled(timeline.totalSelectedCount() > 0);
    pianoButton.setEnabled(dynamic_cast<te::MidiClip*>(s.selectedClip.get()) != nullptr);
    status.setText((renderService.isRendering() ? "Rendering...  " : "") + s.message + (dirty ? "  /  unsaved" : "") + "  |  " + s.file.getFullPathName(), dontSendNotification);
    timeline.syncScrollbars();
    timeline.repaint();
    mixer.updateMeters(jmax(masterL, masterR));
    pushControllerSnapshot();
    startTimer(t.isPlaying() ? (economy.getToggleState() ? 100 : 50) : 500);
}

void Workstation::menuCommand(PopupMenu& menu, int cmdId, const String& name) {
    if (auto it = commands.find(cmdId); it != commands.end())
        menu.addItem(cmdId, name.isEmpty() ? it->second.label : name, it->second.isEnabled());
}

void Workstation::present(PopupMenu menu, Component* anchor) {
    auto state = s.edit->state;
    auto options = PopupMenu::Options();
    if (anchor) options = options.withTargetComponent(anchor);
    menu.showMenuAsync(options, [safe = SafePointer<Workstation>(this), state](int id) {
        if (!safe || !id || safe->s.edit->state != state) return;
        switch (id) {
            case cmdFocusArrangement: safe->showArrangement(); return;
            case cmdToggleFullscreen: safe->setFullscreenMode(!safe->windowManager.isFullscreen()); return;
            case cmdToggleMonoInputs: safe->s.setMonoAudioInputs(!safe->s.monoAudioInputs()); safe->syncInspector(); return;
            case cmdShowMixer: safe->showMixer(); return;
            case cmdOpenPiano: safe->openPiano(); return;
            case cmdOpenChannelRack: safe->openChannelRack(); return;
            case cmdOpenAutomation: safe->openAutomation(); return;
            case cmdRouteSource: safe->showSourceMenu(); return;
            case cmdRenameLane: safe->renameLane(); return;
            case cmdRetargetAutomation: safe->automationMenu(true); return;
            case cmdToggleBrowser:
                safe->setBrowserVisible(safe->windowManager.isBrowserFloating()
                    ? !safe->windowManager.isBrowserFloatingVisible()
                    : !safe->browserVisible);
                return;
            case cmdDockBrowser:
                if (safe->windowManager.isBrowserFloating()) safe->floatBrowser(false);
                else { safe->browser.dockRight = !safe->browser.dockRight; safe->browser.refresh(); safe->layoutArrangement(); }
                return;
            case cmdFloatBrowser: safe->floatBrowser(true); return;
            case cmdToggleInspector:
                safe->setInspectorVisible(safe->windowManager.isInspectorFloating()
                    ? !safe->windowManager.isInspectorFloatingVisible()
                    : !safe->inspectorVisible);
                return;
            case cmdSwitchInspectorSide:
                if (safe->windowManager.isInspectorFloating()) safe->floatInspector(false);
                else { safe->inspector.dockLeft = !safe->inspector.dockLeft; safe->inspector.updateDockButtons(false); safe->layoutArrangement(); }
                return;
            case cmdFloatInspector: safe->floatInspector(true); return;
            case cmdDockInspector: safe->floatInspector(false); return;
            case cmdNormaliseClip: safe->toggleClipEffect(te::ClipEffect::EffectType::normalise); return;
            case cmdReverseClip: safe->toggleClipEffect(te::ClipEffect::EffectType::reverse); return;
            case cmdMidiNoteTools:
                safe->openPiano();
                if (auto* editor = safe->windowManager.pianoEditor()) editor->showNoteActions();
                return;
            case cmdUserGuide:
                AlertWindow::showMessageBoxAsync(MessageBoxIconType::InfoIcon, "MiniDAW User Guide",
                    "Start with File > New Project or import audio/MIDI. Right-click Record to select and arm an input. Use Space to play and Stop to keep recorded clips.\n\n"
                    "F5 opens Playlist, F7 opens the selected MIDI clip and F9 opens Mixer. V selects, P draws, B paints and C cuts. Use the grid control to change clip snap.\n\n"
                    "Select a lane or clip before editing. The Playlist inspector handles inserts and recording sources. Save via Ctrl+S or export via File > Export.");
                return;
            case cmdOpenWaveEditor: safe->openWave(); return;
            case cmdExportStems: safe->exportStemsDialog(); return;
            case cmdCheckUpdates: safe->checkForUpdates(true); return;
            case cmdResetStretch: {
                auto clips = safe->timeline.effectiveSelectedClips();
                bool any = false;
                for (auto* c : clips) {
                    if (auto* ab = dynamic_cast<te::AudioClipBase*>(c)) {
                        if (!any) { safe->transaction("Reset audio stretch"); any = true; }
                        safe->s.resetClipStretch(*ab);
                    }
                }
                if (any) safe->syncInspector();
                return;
            }
            case cmdAllClipsStretchDefault: {
                safe->transaction("Set all clips to stretch mode");
                const int n = safe->s.setAllClipsStretchMode(true);
                safe->s.message = n > 0
                    ? "Enabled Stretch mode (Auto-Tempo) on " + String(n) + " audio clip(s)"
                    : "No audio clips in project";
                safe->syncInspector();
                return;
            }
            case cmdAllClipsStretchDisable: {
                safe->transaction("Disable stretch mode on all clips");
                const int n = safe->s.setAllClipsStretchMode(false);
                safe->s.message = n > 0
                    ? "Disabled Stretch mode on " + String(n) + " audio clip(s)"
                    : "No audio clips in project";
                safe->syncInspector();
                return;
            }
            case cmdAllClipsResetStretch: {
                safe->transaction("Reset stretch on all clips");
                const int n = safe->s.resetAllClipsStretch();
                safe->s.message = n > 0
                    ? "Reset stretch on " + String(n) + " audio clip(s)"
                    : "No audio clips in project";
                safe->syncInspector();
                return;
            }
            case cmdBounceSelection:
                safe->bounceSelection();
                return;
            case cmdCountInOff:
                safe->s.setCountInMode(te::Edit::CountIn::none);
                safe->s.message = "Count-in: Off";
                safe->refresh();
                return;
            case cmdCountIn1Bar:
                safe->s.setCountInMode(te::Edit::CountIn::oneBar);
                safe->s.message = "Count-in: 1 Bar";
                safe->refresh();
                return;
            case cmdCountIn2Bar:
                safe->s.setCountInMode(te::Edit::CountIn::twoBar);
                safe->s.message = "Count-in: 2 Bars";
                safe->refresh();
                return;
            case cmdTogglePunch:
                safe->s.setPunchInOut(!safe->s.punchInOut());
                safe->s.message = safe->s.punchInOut() ? "Punch In/Out enabled on loop region" : "Punch In/Out disabled";
                safe->refresh();
                return;
            case cmdToggleMidiLearn:
                safe->s.setMidiLearnActive(!safe->s.isMidiLearnActive());
                safe->refresh();
                return;
            case cmdMidiMappings:
                safe->showMidiMappings();
                return;
            default: break;
        }
        if (id >= cmdTimeStretchBase && id < cmdTimeStretchEnd) {
            auto modes = te::TimeStretcher::getPossibleModes(safe->s.engine, true);
            int idx = id - cmdTimeStretchBase;
            if (isPositiveAndBelow(idx, modes.size())) {
                const auto mode = te::TimeStretcher::getModeFromName(safe->s.engine, modes[idx]);
                bool any = false;
                for (auto* c : safe->timeline.effectiveSelectedClips()) {
                    if (auto* ab = dynamic_cast<te::AudioClipBase*>(c)) {
                        if (!any) { safe->transaction("Time-stretch mode"); any = true; }
                        safe->s.setClipStretchMode(*ab, mode, mode != te::TimeStretcher::disabled);
                    }
                }
                if (any) safe->syncInspector();
            }
            return;
        }
        if (id >= cmdAllClipsStretchBase && id < cmdAllClipsStretchEnd) {
            auto modes = te::TimeStretcher::getPossibleModes(safe->s.engine, true);
            int idx = id - cmdAllClipsStretchBase;
            if (isPositiveAndBelow(idx, modes.size())) {
                const auto mode = te::TimeStretcher::getModeFromName(safe->s.engine, modes[idx]);
                safe->transaction("Set stretch mode on all clips");
                const bool enable = mode != te::TimeStretcher::disabled;
                const int n = safe->s.setAllClipsStretchMode(enable, mode);
                safe->s.message = n > 0
                    ? "Set " + modes[idx] + " on " + String(n) + " audio clip(s)"
                    : "No audio clips in project";
                safe->syncInspector();
            }
            return;
        }
        if (auto it = safe->commands.find(id); it != safe->commands.end() && it->second.callback)
            it->second.callback();
    });
}

void Workstation::showCategory(int category, Component* anchor) {
    PopupMenu menu;
    if (category == 0) {
        menuCommand(menu, cmdNewProject, "New project...");
        menuCommand(menu, cmdOpenProject, "Open project...");
        menuCommand(menu, cmdSaveProject, s.isUntitled() ? "Save project as...    Ctrl+S" : "Save project    Ctrl+S");
        menuCommand(menu, cmdSaveProjectAs, "Save project as...    Ctrl+Shift+S");
        menu.addSeparator();
        menuCommand(menu, cmdImportMedia, "Import audio / MIDI...");
        PopupMenu exportMenu;
        menuCommand(exportMenu, cmdExportWav, "Stereo WAV...");
        exportMenu.addItem(cmdExportStems, "Stems (WAV per track)...");
        menuCommand(exportMenu, cmdExportMidi, "MIDI file...");
        menu.addSubMenu("Export", exportMenu);
    } else if (category == 1) {
        menuCommand(menu, cmdUndo, "Undo  " + s.edit->getUndoManager().getUndoDescription());
        menuCommand(menu, cmdRedo, "Redo  " + s.edit->getUndoManager().getRedoDescription());
        menu.addSeparator();
        menuCommand(menu, cmdCopyClip, "Copy    Ctrl+C");
        menuCommand(menu, cmdPasteClip, "Paste    Ctrl+V");
        menuCommand(menu, cmdDuplicateClip, "Duplicate    Ctrl+D");
        menuCommand(menu, cmdSelectAllClips, "Select all    Ctrl+A");
        menu.addSeparator();
        menuCommand(menu, cmdHistory, "History...");
        menu.addSeparator();
        menu.addItem(cmdMidiNoteTools, "MIDI note tools...", dynamic_cast<te::MidiClip*>(s.selectedClip.get()) != nullptr);
    } else if (category == 2) {
        menuCommand(menu, cmdNewMidiClip, "New MIDI clip");
        menuCommand(menu, cmdAutomationClip, "New automation clip...");
        menuCommand(menu, cmdImportMedia, "Import audio / MIDI...");
        menu.addSeparator();
        menuCommand(menu, cmdAddInstrumentTrack, "New instrument (4OSC)");
        menuCommand(menu, cmdAddAudioTrack, "New audio input");
        menu.addSeparator();
        menuCommand(menu, cmdMixerBus, "New mixer channel");
        menuCommand(menu, cmdCreateSendBus, "New send bus");
    } else if (category == 3) {
        menu.addItem(cmdToggleBrowser, "Browser", true, windowManager.isBrowserFloating() ? windowManager.isBrowserFloatingVisible() : browserVisible);
        menu.addItem(cmdDockBrowser, windowManager.isBrowserFloating() ? "Dock Browser" : browser.dockRight ? "Dock Browser Left" : "Dock Browser Right");
        menu.addItem(cmdFloatBrowser, "Floating Browser", true, windowManager.isBrowserFloatingVisible());
        menu.addSeparator();
        menu.addItem(cmdToggleInspector, "Inspector", true, windowManager.isInspectorFloating() ? windowManager.isInspectorFloatingVisible() : inspectorVisible);
        menu.addItem(cmdSwitchInspectorSide, windowManager.isInspectorFloating() ? "Dock Inspector" : inspector.dockLeft ? "Dock Inspector Right" : "Dock Inspector Left");
        menu.addItem(cmdFloatInspector, "Floating Inspector", true, windowManager.isInspectorFloatingVisible());
        if (windowManager.isInspectorFloating()) menu.addItem(cmdDockInspector, "Dock Inspector");
        menu.addSeparator();
        menu.addItem(cmdFocusArrangement, "Focus Playlist    F5");
        menu.addItem(cmdShowMixer, "Mixer window    F9", true, windowManager.isMixerVisible());
        menu.addItem(cmdOpenPiano, "Piano roll    F7", dynamic_cast<te::MidiClip*>(s.selectedClip.get()) != nullptr);
        menuCommand(menu, cmdInstrumentRack, "Instrument / source rack...");
        menu.addSeparator();
        menu.addItem(cmdToggleFullscreen, "Fullscreen mode (keep awake)    F11", true, windowManager.isFullscreen());
        menu.addSeparator();
        menuCommand(menu, cmdZoomIn, "Zoom in");
        menuCommand(menu, cmdZoomOut, "Zoom out");
    } else if (category == 4) {
        int audioCount = 0, stretchedCount = 0;
        for (auto* t : te::getAudioTracks(*s.edit))
            for (auto* c : t->getClips())
                if (auto* ab = dynamic_cast<te::AudioClipBase*>(c)) {
                    ++audioCount;
                    if (ab->getAutoTempo() && ab->getTimeStretchMode() != te::TimeStretcher::disabled)
                        ++stretchedCount;
                }
        menu.addSectionHeader("Audio Clips (" + String(stretchedCount) + "/" + String(audioCount) + " stretched)");
        menu.addItem(cmdAllClipsStretchDefault, "Set all audio clips to Stretch mode (Auto-Tempo)", audioCount > 0, audioCount > 0 && stretchedCount == audioCount);
        PopupMenu allStretchMenu;
        auto modes = te::TimeStretcher::getPossibleModes(s.engine, true);
        for (int i = 0; i < modes.size() && i < (cmdAllClipsStretchEnd - cmdAllClipsStretchBase); ++i)
            allStretchMenu.addItem(cmdAllClipsStretchBase + i, modes[i], audioCount > 0);
        menu.addSubMenu("Set all audio clips stretch engine", allStretchMenu, audioCount > 0);
        menu.addItem(cmdAllClipsStretchDisable, "Disable Stretch mode on all audio clips", audioCount > 0);
        menu.addItem(cmdAllClipsResetStretch, "Reset stretch (1.0x) on all audio clips", audioCount > 0);
        menu.addSeparator();
        menu.addItem(cmdBounceSelection, "Consolidate / Bounce selected clips to audio", !timeline.effectiveSelectedClips().isEmpty());
        menu.addItem(cmdMidiNoteTools, "MIDI note tools...", dynamic_cast<te::MidiClip*>(s.selectedClip.get()) != nullptr);
    } else if (category == 5) {
        menuCommand(menu, cmdAudioSettings, "Audio / MIDI devices...");
        menuCommand(menu, cmdScanPlugins, "Plugin scanner (isolated)...");
        menuCommand(menu, cmdRefreshIO, "Refresh inputs");
        menu.addSeparator();
        PopupMenu recMenu;
        const auto ci = s.countInMode();
        recMenu.addItem(cmdCountInOff, "Count-in: Off", true, ci == te::Edit::CountIn::none);
        recMenu.addItem(cmdCountIn1Bar, "Count-in: 1 Bar", true, ci == te::Edit::CountIn::oneBar);
        recMenu.addItem(cmdCountIn2Bar, "Count-in: 2 Bars", true, ci == te::Edit::CountIn::twoBar);
        recMenu.addSeparator();
        recMenu.addItem(cmdTogglePunch, "Punch In/Out on Loop Region", true, s.punchInOut());
        menu.addSubMenu("Recording", recMenu);
        menu.addSeparator();
        menu.addItem(cmdToggleMidiLearn, "MIDI Learn mode    Ctrl+M", true, s.isMidiLearnActive());
        menu.addItem(cmdMidiMappings, "MIDI Mappings...");
        menu.addSeparator();
        menu.addItem(cmdToggleMonoInputs, "Mono audio inputs", true, s.monoAudioInputs());
    } else if (category == 6) {
        menu.addItem(cmdUserGuide, "User Guide / Manual...");
        menu.addItem(cmdCheckUpdates, "Check for updates...");
        menu.addSeparator();
        menu.addItem(cmdVersionInfo, String("MiniDAW v") + MINIDAW_VERSION, false);
    }
    present(std::move(menu), anchor);
}

void Workstation::showProjectKeyMenu() {
    PopupMenu menu, major, minor;
    menu.addItem(1, "Chromatic", true, s.scaleKey() == 0);
    for (int i = 1; i <= 12; ++i) {
        major.addItem(i + 1, Session::scaleName(i), true, s.scaleKey() == i);
        minor.addItem(i + 13, Session::scaleName(i + 12), true, s.scaleKey() == i + 12);
    }
    menu.addSubMenu("Major", major);
    menu.addSubMenu("Natural minor", minor);
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&keySigBtn),
                       [safe = SafePointer<Workstation>(this), state = s.edit->state](int id) mutable {
        if (!safe || !isPositiveAndBelow(id - 1, 25) || state != safe->s.edit->state) return;
        safe->transaction("Change project key");
        state.setProperty("minidawScale", id - 1, &safe->s.edit->getUndoManager());
        if (auto* editor = safe->windowManager.pianoEditor()) editor->refreshScale();
        safe->refresh();
    });
}

void Workstation::showSyncMenu() {
    auto& manager = s.engine.getDeviceManager();
    PopupMenu menu, timecode;
    auto& transport = s.edit->getTransport();
    const bool stopped = !transport.isPlaying() && !transport.isRecording();
    auto current = s.edit->getCurrentMidiTimecodeSource();
    StringArray inputIds;
    timecode.addItem(5000, "Off", stopped, !s.edit->isTimecodeSyncEnabled());
    for (auto& port : manager.getMidiInDevices()) {
        if (port && port->isEnabled()) {
            inputIds.add(port->getDeviceID());
            timecode.addItem(5000 + inputIds.size(), port->getName(), stopped,
                s.edit->isTimecodeSyncEnabled() && current == port);
        }
    }
    menu.addSubMenu("Follow MIDI timecode", timecode);
    menu.addSeparator();
    menu.addSectionHeader("Send MIDI clock");
    StringArray ports;
    for (int i = 0; i < manager.getNumMidiOutDevices(); ++i)
        if (auto* port = manager.getMidiOutDevice(i)) {
            ports.add(port->getDeviceID());
            menu.addItem(ports.size(), port->getName(), port->isEnabled(), port->isSendingClock());
        }
    if (ports.isEmpty()) menu.addItem(1, "No MIDI outputs", false);
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&linkBtn),
                       [safe = SafePointer<Workstation>(this), ports, inputIds, state = s.edit->state](int id) {
        if (!safe || safe->s.edit->state != state) return;
        auto& mgr = safe->s.engine.getDeviceManager();
        if (id >= 5000) {
            auto& edit = *safe->s.edit;
            if (edit.getTransport().isPlaying() || edit.getTransport().isRecording()) return;
            if (id == 5000) edit.enableTimecodeSync(false);
            else if (isPositiveAndBelow(id - 5001, inputIds.size()))
                if (auto port = mgr.findMidiInputDeviceForID(inputIds[id - 5001]); port && port->isEnabled()) {
                    safe->browser.stopPreview();
                    if (edit.isTimecodeSyncEnabled()) edit.setCurrentMidiTimecodeSource(port);
                    else { edit.setCurrentMidiTimecodeSource(port); edit.enableTimecodeSync(true); }
                }
            safe->refresh();
            return;
        }
        if (!isPositiveAndBelow(id - 1, ports.size())) return;
        for (int i = 0; i < mgr.getNumMidiOutDevices(); ++i)
            if (auto* port = mgr.getMidiOutDevice(i); port && port->getDeviceID() == ports[id - 1] && port->isEnabled())
                port->setSendingClock(!port->isSendingClock());
    });
}

void Workstation::showMeterMenu() {
    static constexpr const char* meters[] { "2/4", "3/4", "4/4", "5/4", "7/4", "6/8", "9/8", "12/8" };
    auto& seq = s.edit->tempoSequence;
    auto bar = seq.toBarsAndBeats(s.edit->getTransport().getPosition());
    bar.beats = bd(0);
    const auto beat = seq.toBeats(bar);
    auto state = s.edit->state;
    PopupMenu menu;
    menu.addSectionHeader("Time signature from bar " + String(bar.bars + 1));
    for (int i = 0; i < 8; ++i)
        menu.addItem(i + 1, meters[i], true, seq.getTimeSigAt(beat).getStringTimeSig() == meters[i]);
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&timeSigBtn),
                       [safe = SafePointer<Workstation>(this), state, beat](int id) {
        if (!safe || !isPositiveAndBelow(id - 1, 8) || safe->s.edit->state != state) return;
        safe->s.setMeterAt(beat, meters[id - 1]);
        safe->refresh();
    });
}

void Workstation::showGridMenu() {
    static constexpr const char* labels[] { "1/4", "1/8", "1/16", "1/32", "1/4T", "1/8T", "1/16T", "1/32T" };
    static constexpr int divisions[] { 1, 2, 4, 8, 3, 6, 12, 24 };
    PopupMenu menu;
    for (int i = 0; i < 8; ++i)
        menu.addItem(i + 1, labels[i], true, timeline.gridDivisions == divisions[i]);
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&gridBtn),
                       [safe = SafePointer<Workstation>(this)](int id) {
        if (!safe || !isPositiveAndBelow(id - 1, 8)) return;
        safe->timeline.gridDivisions = divisions[id - 1];
        safe->gridBtn.setButtonText(labels[id - 1]);
        safe->timeline.repaint();
    });
}

void Workstation::showTrackMenu(Component* anchor) {
    PopupMenu menu;
    menu.addSectionHeader(s.track() ? s.track()->getName() : "Source / mixer channel");
    menuCommand(menu, cmdNewMidiClip, "New MIDI clip");
    menuCommand(menu, cmdInsertPlugin, "Add instrument / insert...");
    menu.addSeparator();
    menuCommand(menu, cmdCreateSendBus, "Create send / return bus");
    menuCommand(menu, cmdOutputRouting, "Output routing...");
    menuCommand(menu, cmdAutomationMenu, "Create automation clip...");
    menuCommand(menu, cmdFreezeThaw, "Freeze / thaw");
    menu.addSeparator();
    menuCommand(menu, cmdDeleteTrack, "Delete track");
    present(std::move(menu), anchor);
}

ValueTree Workstation::findClipEffect(te::AudioClipBase& clip, te::ClipEffect::EffectType effect) {
    const auto type = te::ClipEffect::create(effect)[te::IDs::type];
    for (auto node : clip.state.getChildWithName(te::IDs::EFFECTS))
        if (node[te::IDs::type] == type) return node;
    return {};
}

void Workstation::toggleClipEffect(te::ClipEffect::EffectType effect) {
    if (s.edit->getTransport().isRecording() || renderService.isRendering()) return;
    Array<te::AudioClipBase*> audioClips;
    for (auto* c : timeline.effectiveSelectedClips())
        if (auto* ab = dynamic_cast<te::AudioClipBase*>(c); ab && ab->canHaveEffects())
            audioClips.add(ab);
    if (audioClips.isEmpty()) return;

    bool allHave = true;
    for (auto* ab : audioClips)
        if (!findClipEffect(*ab, effect).isValid()) { allHave = false; break; }

    auto& undo = s.edit->getUndoManager();
    transaction(effect == te::ClipEffect::EffectType::normalise ? "Toggle clip normalization" : "Toggle clip reverse");
    for (auto* ab : audioClips) {
        auto node = findClipEffect(*ab, effect);
        if (allHave) {
            if (node.isValid()) node.getParent().removeChild(node, &undo);
        } else if (!node.isValid()) {
            if (!ab->state.getChildWithName(te::IDs::EFFECTS).isValid()) ab->enableEffects(true, false);
            ab->addEffect(te::ClipEffect::create(effect));
        }
    }
    refresh();
}

void Workstation::showClipMenu(Component* anchor) {
    auto clips = timeline.effectiveSelectedClips();
    auto autos = timeline.effectiveSelectedAutos();
    const int total = clips.size() + autos.size();
    if (total == 0) {
        if (!timeline.hasClipboard()) return;
        PopupMenu menu;
        menuCommand(menu, cmdPasteClip, "Paste at playhead    Ctrl+V");
        present(std::move(menu), anchor);
        return;
    }
    if (clips.isEmpty() && autos.size() == 1) {
        PopupMenu menu;
        menu.addSectionHeader(autos[0]["name"].toString());
        menu.addItem(cmdOpenAutomation, "Edit automation curve...");
        menu.addItem(cmdRetargetAutomation, "Retarget parameter...");
        menuCommand(menu, cmdCopyClip, "Copy    Ctrl+C");
        menuCommand(menu, cmdPasteClip, "Paste    Ctrl+V");
        menuCommand(menu, cmdDuplicateClip, "Duplicate    Ctrl+D");
        menuCommand(menu, cmdLoopSelection, "Loop this clip");
        menuCommand(menu, cmdSplitClip, "Split at playhead");
        menu.addSeparator();
        menuCommand(menu, cmdDeleteClip, "Delete automation clip");
        present(std::move(menu), anchor);
        return;
    }

    PopupMenu menu;
    menu.addSectionHeader(total > 1 ? String(total) + " selected clips" : clips[0]->getName());
    menuCommand(menu, cmdCopyClip, "Copy    Ctrl+C");
    menuCommand(menu, cmdPasteClip, "Paste    Ctrl+V");
    menuCommand(menu, cmdDuplicateClip, total > 1 ? "Duplicate " + String(total) + " clips    Ctrl+D" : "Duplicate    Ctrl+D");
    if (!clips.isEmpty())
        menu.addItem(cmdRouteSource, total > 1 ? "Route all to instrument / mixer channel..." : "Route to instrument / mixer channel...");
    if (total == 1 && !clips.isEmpty())
        menu.addItem(cmdOpenPiano, "Open piano roll", dynamic_cast<te::MidiClip*>(clips[0].get()) != nullptr);
    menuCommand(menu, cmdSplitClip, "Split at playhead");
    menuCommand(menu, cmdLoopSelection, total > 1 ? "Loop selected region" : "Loop this clip");
    if (!clips.isEmpty())
        menu.addItem(cmdBounceSelection, total > 1 ? "Consolidate / Bounce selection to audio" : "Bounce clip to audio");

    Array<te::AudioClipBase*> audioClips;
    bool anyStretched = false, anyCanEffects = false, allNorm = true, allRev = true;
    for (auto* c : clips) {
        if (auto* ab = dynamic_cast<te::AudioClipBase*>(c)) {
            audioClips.add(ab);
            if (std::abs(ab->getSpeedRatio() - 1.0) > 0.01) anyStretched = true;
            if (ab->canHaveEffects()) anyCanEffects = true;
            if (!findClipEffect(*ab, te::ClipEffect::EffectType::normalise).isValid()) allNorm = false;
            if (!findClipEffect(*ab, te::ClipEffect::EffectType::reverse).isValid()) allRev = false;
        }
    }
    if (!audioClips.isEmpty()) {
        menuCommand(menu, cmdClipFades, "Apply short fades");
        if (total == 1 && dynamic_cast<te::WaveAudioClip*>(audioClips[0]))
            menu.addItem(cmdOpenWaveEditor, "Wave editor / warp markers...");
        PopupMenu stretchMenu;
        auto modes = te::TimeStretcher::getPossibleModes(s.engine, true);
        auto curMode = te::TimeStretcher::getNameOfMode(audioClips[0]->getTimeStretchMode());
        for (int i = 0; i < modes.size(); ++i)
            stretchMenu.addItem(cmdTimeStretchBase + i, modes[i], true, audioClips.size() == 1 && modes[i] == curMode);
        menu.addSubMenu("Time-stretch mode", stretchMenu);
        if (anyStretched) menu.addItem(cmdResetStretch, "Reset stretch (1.0x)");
        menu.addItem(cmdNormaliseClip, "Normalize source to 0 dBFS", anyCanEffects, allNorm);
        menu.addItem(cmdReverseClip, "Reverse source", anyCanEffects, allRev);
    }
    menu.addSeparator();
    menuCommand(menu, cmdDeleteClip, total > 1 ? "Delete " + String(total) + " clips" : "Delete clip");
    present(std::move(menu), anchor);
}

void Workstation::showArrangement(bool takeFocus) {
    if (auto* top = getTopLevelComponent()) {
        top->setVisible(true);
        if (takeFocus) {
            top->toFront(true);
            arrangement.grabKeyboardFocus();
        }
    }
}

void Workstation::setFullscreenMode(bool enabled) {
    windowManager.setFullscreenMode(enabled);
    refresh();
}

void Workstation::setBrowserVisible(bool visible) {
    if (!visible) browser.stopPreview();
    browserVisible = visible;
    browserBtn.setToggleState(visible, dontSendNotification);
    browser.setVisible(visible);
    if (auto* bw = windowManager.browserPanelWindow()) {
        bw->setVisible(visible);
        if (visible) bw->toFront(true);
    }
    layoutArrangement();
    repaint();
}

void Workstation::floatBrowser(bool floating) {
    windowManager.floatBrowser(floating, browser, browserHost, arrangement, [this] { setBrowserVisible(false); });
    setBrowserVisible(true);
}

void Workstation::setInspectorVisible(bool visible) {
    inspectorVisible = visible;
    inspectorBtn.setToggleState(visible, dontSendNotification);
    inspector.setVisible(visible);
    if (auto* iw = windowManager.inspectorPanelWindow()) {
        iw->setVisible(visible);
        if (visible) iw->toFront(true);
    }
    layoutArrangement();
    repaint();
}

void Workstation::floatInspector(bool floating) {
    windowManager.floatInspector(floating, inspector, arrangement, [this] { setInspectorVisible(false); });
    setInspectorVisible(true);
}

void Workstation::showMixer() { windowManager.showMixer(mixer); }
void Workstation::openPiano() { windowManager.openPiano([this] { tools.sync(); timeline.repaint(); }); }
void Workstation::openWave() { windowManager.openWave([this] { timeline.repaint(); }); }
void Workstation::openChannelRack() { windowManager.openChannelRack([this] { refresh(); }, [this] { openPiano(); }); }
void Workstation::openAutomation() { windowManager.openAutomation([this] { tools.sync(); timeline.repaint(); }); }

void Workstation::showRack() {
    windowManager.showRack(
        [this](int i) { if (syncing) return; s.selectedClip = nullptr; s.selectedAutomation = {}; s.selectedTrack = i; syncInspector(); },
        [this] { syncInspector(); },
        [this](int i) {
            s.selectedTrack = i;
            syncInspector();
            if (auto* track = s.track())
                for (auto* p : track->pluginList.getPlugins())
                    if (p->isSynth()) { openPlugin(p); break; }
        });
}

void Workstation::openPlugin(te::Plugin::Ptr plugin) {
    windowManager.openPlugin(plugin, [this](te::Plugin::Ptr p) { loadSamplerSample(p); });
}

void Workstation::loadSamplerSample(te::Plugin::Ptr p) {
    chooser = std::make_unique<FileChooser>("Load sample (root note C4 / MIDI 60)", chooserFolder, "*.wav;*.flac;*.aif;*.ogg");
    auto state = s.edit->state;
    chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                         [safe = SafePointer<Workstation>(this), p, state](const FileChooser& fc) {
        if (!safe || fc.getResult() == File() || safe->s.edit->state != state) return;
        auto source = fc.getResult();
        auto media = safe->s.file.getSiblingFile("Media");
        media.createDirectory();
        auto dest = media.getNonexistentChildFile(source.getFileNameWithoutExtension(), source.getFileExtension());
        if (!source.copyFileTo(dest)) return;
        te::AudioFile af(safe->s.engine, dest);
        auto* sampler = dynamic_cast<te::SamplerPlugin*>(p.get());
        if (!af.isValid() || !sampler) return;
        auto error = sampler->addSound(dest.getFullPathName(), dest.getFileNameWithoutExtension(), 0, af.getLength(), 0);
        if (error.isEmpty()) sampler->setSoundParams(sampler->getNumSounds() - 1, 60, 0, 127);
        safe->s.message = error.isEmpty() ? "Sample loaded: " + dest.getFileName() : error;
        safe->refresh();
    });
}

void Workstation::detachSessionUI() {
    browser.stopPreview();
    s.selectedAutomation = {};
    windowManager.closeSessionWindows();
    inspector.clearSelection();
    inspector.clearPlugins();
    mixer.clear();
    timeline.reset();
    s.selectedClip = nullptr;
}

void Workstation::syncInspector() {
    syncing = true;
    InspectorSelection sel;
    sel.clips = timeline.effectiveSelectedClips();
    sel.autos = timeline.effectiveSelectedAutos();
    sel.selectedLane = s.selectedLane;
    inspector.sync(sel);
    bpm.setValue(s.edit->tempoSequence.getTempo(0)->getBpm(), dontSendNotification);
    mixer.rebuild();
    if (auto* rack = windowManager.sourceRack()) rack->refresh();
    syncing = false;
    layoutArrangement();
    refresh();
}

void Workstation::saveLocalPreset(te::Plugin& plugin) {
    auto folder = browser.presetFolder();
    if (folder.createDirectory().failed()) {
        s.message = "Unable to create the preset folder";
        refresh();
        return;
    }
    auto preset = PresetManager::createPresetTree(plugin);
    chooser = std::make_unique<FileChooser>("Save local preset", folder.getChildFile(File::createLegalFileName(plugin.getName()) + ".minidawpreset"), "*.minidawpreset");
    chooser->launchAsync(FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                         [safe = SafePointer<Workstation>(this), preset](const FileChooser& fc) {
        if (!safe || fc.getResult() == File()) return;
        auto file = fc.getResult().withFileExtension(".minidawpreset");
        if (file != fc.getResult() && file.exists()) {
            safe->s.message = "A preset with that name already exists";
            safe->refresh();
            return;
        }
        safe->s.message = preset.createXml()->writeTo(file) ? "Preset saved" : "Unable to write preset";
        safe->browser.refresh();
        safe->refresh();
    });
}

void Workstation::checkForUpdates(bool interactive) {
    if (interactive) { s.message = "Checking for updates..."; refresh(); }
    updater.checkAsync(MINIDAW_VERSION, [safe = SafePointer<Workstation>(this), interactive](const Updater::Result& r) {
        if (!safe) return;
        if (!r.ok) {
            if (interactive) {
                safe->s.message = "Update check failed";
                safe->refresh();
                AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon, "Check for updates",
                    "Could not reach GitHub Releases right now.");
            }
            return;
        }
        if (!r.updateAvailable) {
            if (interactive) {
                safe->s.message = "MiniDAW is up to date (v" + r.currentVersion + ")";
                safe->refresh();
                AlertWindow::showMessageBoxAsync(MessageBoxIconType::InfoIcon, "Check for updates",
                    "You are running the latest version (v" + r.currentVersion + ").");
            }
            return;
        }
        safe->s.message = "Update available: " + r.latestTag;
        safe->refresh();
        AlertWindow::showAsync(MessageBoxOptions()
            .withTitle("Update available")
            .withMessage("MiniDAW " + r.latestTag + " is available (you are on v" + r.currentVersion + ").")
            .withButton("Update now", 1)
            .withButton("Release page", 2)
            .withButton("Later", 0),
            [safe, tag = r.latestTag](int choice) {
                if (!safe) return;
                if (choice == 1) {
                    Updater::launchUpdate(tag, [safe](const String& msg) {
                        if (safe) { safe->s.message = msg; safe->refresh(); }
                    });
                } else if (choice == 2) {
                    URL("https://github.com/dkzeb/MiniDAW/releases/tag/" + tag).launchInDefaultBrowser();
                }
            });
    });
}

void Workstation::offerRecovery() {
    if (s.file.getFileNameWithoutExtension().equalsIgnoreCase("Untitled")) return;
    auto recovery = te::EditFileOperations::getTempVersionOfEditFile(s.file);
    if (!recovery.existsAsFile() || (s.file.existsAsFile() && recovery.getLastModificationTime() <= s.file.getLastModificationTime())) return;
    AlertWindow::showAsync(
        MessageBoxOptions()
            .withTitle("Recover unsaved session?")
            .withMessage("An autosave is available for " + s.file.getFileName() + ". The saved project will be preserved until you save.")
            .withButton("Recover", 1)
            .withButton("Keep saved project", 0),
        [safe = SafePointer<Workstation>(this), recovery](int result) {
            if (!safe || result != 1) return;
            auto candidate = te::loadEditFromFile(safe->s.engine, recovery);
            if (!candidate) { safe->s.message = "Autosave could not be read"; safe->refresh(); return; }
            safe->detachSessionUI();
            safe->s.selectedClip = nullptr;
            safe->s.edit->state.removeListener(safe.getComponent());
            safe->s.edit->getTransport().stop(false, false);
            safe->s.playlist.reset();
            safe->s.replaceEdit(std::move(candidate));
            safe->s.playlist = std::make_unique<PlaylistModel>(*safe->s.edit);
            auto file = safe->s.file;
            safe->s.edit->editFileRetriever = [file] { return file; };
            safe->s.edit->filePathResolver = [file](const String& path) { return file.getParentDirectory().getChildFile(path); };
            safe->s.edit->state.addListener(safe.getComponent());
            safe->s.selectedTrack = 0;
            safe->s.enableInputs();
            safe->s.edit->getParameterControlMappings().loadFromEdit();
            safe->dirty = true;
            safe->syncInspector();
        });
}

void Workstation::outputMenu() {
    if (!s.track()) return;
    auto state = s.edit->state;
    te::AudioTrack::Ptr source = s.track();
    auto tracks = te::getAudioTracks(*s.edit);
    StringArray midiIDs;
    PopupMenu m;
    m.addItem(1, "Master / default audio");
    m.addItem(2, "No direct output (send only)");
    for (int i = 0; i < tracks.size(); ++i)
        if (tracks[i] != source.get() && !tracks[i]->getOutput().feedsInto(source.get()))
            m.addItem(100 + i, "Track: " + tracks[i]->getName());
    auto& dm = s.engine.getDeviceManager();
    for (int i = 0; i < dm.getNumMidiOutDevices(); ++i)
        if (auto* out = dm.getMidiOutDevice(i)) {
            midiIDs.add(out->getDeviceID());
            m.addItem(1000 + midiIDs.size(), "MIDI: " + out->getName());
        }
    m.showMenuAsync(PopupMenu::Options(), [safe = SafePointer<Workstation>(this), state, source, midiIDs, tracks](int id) {
        if (!safe || !id || safe->s.edit->state != state) return;
        safe->transaction("Output routing");
        if (id == 1) source->getOutput().setOutputToDefaultDevice(false);
        if (id == 2) source->getOutput().setOutputToNone();
        if (id >= 100 && id < 1000 && isPositiveAndBelow(id - 100, tracks.size()))
            source->getOutput().setOutputToTrack(tracks[id - 100]);
        if (id > 1000 && isPositiveAndBelow(id - 1001, midiIDs.size())) {
            auto device = midiIDs[id - 1001];
            auto& devMgr = safe->s.engine.getDeviceManager();
            for (int i = 0; i < devMgr.getNumMidiOutDevices(); ++i)
                if (auto* out = devMgr.getMidiOutDevice(i); out && out->getDeviceID() == device) out->setEnabled(true);
            source->getOutput().setOutputToDeviceID(device);
        }
        safe->s.message = "Output: " + source->getOutput().getOutputName();
        safe->refresh();
    });
}

void Workstation::createSendBus() {
    auto* source = s.track();
    if (!source) return;
    transaction("Create send and return bus");
    int bus = 0;
    for (auto* t : te::getAudioTracks(*s.edit))
        for (auto p : t->pluginList.getPlugins())
            if (auto* r = dynamic_cast<te::AuxReturnPlugin*>(p))
                bus = jmax(bus, r->busNumber.get() + 1);
    if (bus >= 32) { s.message = "Maximum 32 aux buses"; refresh(); return; }
    auto send = s.edit->getPluginCache().createNewPlugin(te::AuxSendPlugin::xmlTypeName, {});
    auto ret = s.edit->getPluginCache().createNewPlugin(te::AuxReturnPlugin::xmlTypeName, {});
    if (!send || !ret) return;
    auto* aux = dynamic_cast<te::AuxSendPlugin*>(send.get());
    aux->busNumber = bus;
    aux->setGainDb(-12);
    dynamic_cast<te::AuxReturnPlugin*>(ret.get())->busNumber = bus;
    source->pluginList.insertPlugin(send, source->pluginList.indexOf(source->getVolumePlugin()) + 1, nullptr);
    s.addTrack(false);
    s.track()->setName("Return " + String(bus + 1));
    s.track()->pluginList.insertPlugin(ret, 0, nullptr);
    s.message = "Post-fader send created at -12 dB; edit send level in source inserts";
    syncInspector();
}

void Workstation::automationMenu(bool retarget) {
    if (!s.track()) return;
    PopupMenu m;
    Array<te::AutomatableParameter*> params;
    for (auto p : s.track()->pluginList.getPlugins()) {
        PopupMenu sub;
        for (auto* param : p->getAutomatableParameters()) {
            params.add(param);
            sub.addItem(params.size(), param->getParameterName());
        }
        if (sub.getNumItems() > 0) m.addSubMenu(p->getName(), sub);
    }
    auto state = s.edit->state;
    m.showMenuAsync(PopupMenu::Options(), [safe = SafePointer<Workstation>(this), params, state, retarget](int id) {
        if (!safe || safe->s.edit->state != state || !isPositiveAndBelow(id - 1, params.size())) return;
        auto* p = params[id - 1];
        safe->transaction(retarget ? "Retarget automation clip" : "Create automation clip");
        if (retarget && safe->s.selectedAutomation.isValid())
            safe->s.playlist->bind(safe->s.selectedAutomation, *p);
        else {
            safe->s.selectedClip = nullptr;
            safe->s.selectedAutomation = safe->s.playlist->createAutomation(*p, safe->s.selectedLane, safe->s.edit->getTransport().getPosition().inSeconds(), 8);
        }
        safe->s.playlist->compileAutomation();
        safe->openAutomation();
        safe->refresh();
    });
}

void Workstation::showRecordMenu() {
    PopupMenu menu;
    menu.addSectionHeader("Record into " + s.playlist->lane(s.selectedLane)["name"].toString());
    auto devices = s.edit->getAllInputDevices();
    for (int i = 0; i < devices.size(); ++i) {
        auto* in = devices[i];
        bool isWave = in->getInputDevice().getDeviceType() == te::InputDevice::waveDevice;
        bool armedHere = false;
        for (auto* t : te::getAudioTracks(*s.edit))
            if (in->isRecordingEnabled(t->itemID)) armedHere = true;
        menu.addItem(i + 1, String(isWave ? "[Audio] " : "[MIDI]  ") + in->getInputDevice().getName(), true, armedHere);
    }
    if (devices.isEmpty()) menu.addItem(-1, "No inputs available", false);
    PopupMenu laneMenu;
    for (int i = 0; i < s.playlist->numLanes(); ++i)
        laneMenu.addItem(1000 + i, s.playlist->lane(i)["name"].toString(), true, i == s.selectedLane);
    menu.addSeparator();
    PopupMenu ciMenu;
    const auto ci = s.countInMode();
    ciMenu.addItem(2010, "Off", true, ci == te::Edit::CountIn::none);
    ciMenu.addItem(2011, "1 Bar", true, ci == te::Edit::CountIn::oneBar);
    ciMenu.addItem(2012, "2 Bars", true, ci == te::Edit::CountIn::twoBar);
    menu.addSubMenu("Count-in", ciMenu);
    menu.addItem(2013, "Punch In/Out on Loop Region", true, s.punchInOut());
    menu.addSubMenu("Target playlist track", laneMenu);
    menu.addItem(2001, "Audio / MIDI devices...");
    auto state = s.edit->state;
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&record), [safe = SafePointer<Workstation>(this), state](int id) {
        if (!safe || !id || safe->s.edit->state != state) return;
        if (id == 2001) { safe->audioSettings(); return; }
        if (id == 2010) { safe->s.setCountInMode(te::Edit::CountIn::none); safe->s.message = "Count-in: Off"; safe->refresh(); return; }
        if (id == 2011) { safe->s.setCountInMode(te::Edit::CountIn::oneBar); safe->s.message = "Count-in: 1 Bar"; safe->refresh(); return; }
        if (id == 2012) { safe->s.setCountInMode(te::Edit::CountIn::twoBar); safe->s.message = "Count-in: 2 Bars"; safe->refresh(); return; }
        if (id == 2013) { safe->s.setPunchInOut(!safe->s.punchInOut()); safe->refresh(); return; }
        if (id >= 1000 && id < 2000) {
            safe->s.selectedLane = jlimit(0, safe->s.playlist->numLanes() - 1, id - 1000);
            safe->syncInspector();
            return;
        }
        auto devs = safe->s.edit->getAllInputDevices();
        int idx = id - 1;
        if (!isPositiveAndBelow(idx, devs.size())) return;
        safe->transaction("Select recording input");
        safe->armInput(*devs[idx]);
        safe->syncInspector();
    });
}

bool Workstation::armInput(te::InputDeviceInstance& in) {
    bool isWave = in.getInputDevice().getDeviceType() == te::InputDevice::waveDevice;
    if (isWave) s.ensureAudioSource();
    else s.ensureMidiSource();
    auto* track = s.track();
    if (!track) return false;
    for (auto* other : s.edit->getAllInputDevices())
        if (te::isOnTargetTrack(*other, *track, 0)) {
            auto r = other->removeTarget(track->itemID, &s.edit->getUndoManager());
            ignoreUnused(r);
        }
    auto res = in.setTarget(track->itemID, false, &s.edit->getUndoManager(), 0);
    if (!res) { s.message = String(res.error()); return false; }
    in.setRecordingEnabled(track->itemID, true);
    track->state.setProperty("minidawDefaultLane", s.playlist->laneID(s.selectedLane), s.playlist->undo());
    s.message = "Armed " + in.getInputDevice().getName() + " -> " + s.playlist->lane(s.selectedLane)["name"].toString();
    return true;
}

void Workstation::recordNow() {
    browser.stopPreview();
    auto& transport = s.edit->getTransport();
    if (transport.isRecording()) {
        transport.stop(false, true);
        s.edit->dispatchPendingUpdatesSynchronously();
        if (s.playlist) { s.playlist->ensureMediaLanes(s.playlist->undo()); s.playlist->applyLaneMutes(); }
        if (!s.isUntitled()) s.save();
        else s.message = "Recorded (press Ctrl+S to save project)";
        syncInspector();
        return;
    }
    bool armed = false;
    for (auto* in : s.edit->getAllInputDevices())
        for (auto* t : te::getAudioTracks(*s.edit))
            if (in->isRecordingEnabled(t->itemID)) armed = true;
    if (!armed) {
        auto devices = s.edit->getAllInputDevices();
        if (devices.isEmpty()) { s.message = "No audio or MIDI inputs available"; refresh(); showRecordMenu(); return; }
        te::InputDeviceInstance* chosen = devices[0];
        for (auto* d : devices)
            if (d->getInputDevice().getDeviceType() == te::InputDevice::waveDevice) { chosen = d; break; }
        transaction("Auto-arm recording input");
        armed = armInput(*chosen);
        if (!armed) { refresh(); return; }
    }
    if (s.playlist) {
        int targetLane = s.playlist->firstFreeLane(transport.getPosition().inSeconds(), s.selectedLane);
        s.selectedLane = targetLane;
        auto laneId = s.playlist->laneID(targetLane);
        for (auto* in : s.edit->getAllInputDevices())
            for (auto* t : te::getAudioTracks(*s.edit))
                if (in->isRecordingEnabled(t->itemID))
                    t->state.setProperty("minidawDefaultLane", laneId, s.playlist->undo());
    }
    if (!s.isUntitled() && !s.save()) { refresh(); return; }
    s.edit->dispatchPendingUpdatesSynchronously();
    auto setup = s.engine.getDeviceManager().deviceManager.getAudioDeviceSetup();
    s.message = "Recording (" + setup.inputDeviceName + " @ " + String(setup.sampleRate, 0) + "Hz)";
    transport.record(false);
    refresh();
}

void Workstation::saveProject(bool forceSaveAs) {
    if (!forceSaveAs && !s.isUntitled()) {
        if (s.save()) dirty = false;
        refresh();
        return;
    }
    if (renderService.isRendering() || s.edit->getTransport().isRecording()) {
        s.message = "Stop recording / rendering before saving as a new project";
        refresh();
        return;
    }
    chooser = std::make_unique<FileChooser>("Save MiniDAW project as...", chooserFolder.getChildFile("My Song.tracktionedit"), "*.tracktionedit");
    chooser->launchAsync(FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                         [safe = SafePointer<Workstation>(this)](const FileChooser& fc) {
        if (!safe) return;
        auto f = fc.getResult();
        if (f == File()) return;
        auto name = f.getFileNameWithoutExtension().trim();
        if (name.isEmpty() || name.equalsIgnoreCase("Untitled")) {
            safe->s.message = "Choose a project name other than Untitled";
            safe->refresh();
            return;
        }
        auto folder = f.getParentDirectory().getChildFile(name);
        if (folder.createDirectory().failed()) {
            safe->s.message = "Cannot create project folder";
            safe->refresh();
            return;
        }
        auto target = folder.getChildFile(name + ".tracktionedit");
        if (safe->s.saveAs(target)) {
            safe->dirty = false;
            safe->browser.refresh();
        }
        safe->refresh();
    });
}

void Workstation::chooseProject(bool existing) {
    if (renderService.isRendering() || s.edit->getTransport().isRecording()) {
        s.message = "Stop recording / rendering before changing project";
        refresh();
        return;
    }
    if (dirty && !s.isUntitled() && !s.save()) return;
    chooser = std::make_unique<FileChooser>(existing ? "Open MiniDAW project" : "New MiniDAW project", chooserFolder, "*.tracktionedit");
    chooser->launchAsync((existing ? FileBrowserComponent::openMode : FileBrowserComponent::saveMode)
                             | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                         [safe = SafePointer<Workstation>(this), existing](const FileChooser& fc) {
        if (!safe) return;
        auto f = fc.getResult();
        if (f == File()) return;
        if (!existing) {
            auto name = f.getFileNameWithoutExtension();
            auto folder = f.getParentDirectory().getNonexistentChildFile(name, {}, false);
            if (folder.createDirectory().failed()) return;
            f = folder.getChildFile(name + ".tracktionedit");
        }
        safe->detachSessionUI();
        safe->s.edit->state.removeListener(safe.getComponent());
        safe->timeline.reset();
        safe->s.open(f);
        safe->browser.refresh();
        safe->s.edit->state.addListener(safe.getComponent());
        safe->dirty = false;
        safe->syncInspector();
        safe->offerRecovery();
    });
}

void Workstation::importDialog() {
    if (renderService.isRendering()) return;
    chooser = std::make_unique<FileChooser>("Import audio or MIDI", chooserFolder, "*.wav;*.flac;*.aif;*.aiff;*.ogg;*.mp3;*.mid;*.midi");
    chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems,
                         [safe = SafePointer<Workstation>(this)](const FileChooser& fc) {
        if (safe) {
            for (auto f : fc.getResults()) safe->s.importFile(f);
            safe->syncInspector();
        }
    });
}

void Workstation::split() {
    auto clips = timeline.effectiveSelectedClips();
    auto autos = timeline.effectiveSelectedAutos();
    if (clips.isEmpty() && autos.isEmpty()) return;
    transaction("Split playlist clip");
    double at = s.edit->getTransport().getPosition().inSeconds();
    for (auto* c : clips) {
        const auto pos = c->getPosition();
        if (at > pos.getStart().inSeconds() + 1e-4 && at < pos.getEnd().inSeconds() - 1e-4)
            if (auto* track = s.playlist->source(*c)) track->splitClip(*c, tp(at));
    }
    for (auto a : autos)
        s.playlist->splitAutomation(a, at);
    s.playlist->applyLaneMutes();
    s.playlist->compileAutomation();
    refresh();
}

void Workstation::deleteClip() {
    windowManager.closeEditors();
    transaction("Delete playlist clip");
    for (auto* c : timeline.selectedClips)
        if (c && c != s.selectedClip.get()) c->removeFromParent();
    if (s.selectedClip) { s.selectedClip->removeFromParent(); s.selectedClip = nullptr; }
    for (auto a : timeline.selectedAutos)
        if (a.isValid() && a != s.selectedAutomation) s.playlist->removeAutomation(a);
    if (s.selectedAutomation.isValid()) { s.playlist->removeAutomation(s.selectedAutomation); s.selectedAutomation = {}; }
    timeline.selectedClips.clear();
    timeline.selectedAutos.clear();
    s.playlist->compileAutomation();
    refresh();
}

void Workstation::duplicateClip() {
    if (timeline.duplicateSelection()) {
        s.message = "Duplicated " + String(timeline.totalSelectedCount()) + " clip(s)";
        refresh();
    }
}

void Workstation::copyClip() {
    if (timeline.copySelection()) {
        s.message = "Copied " + String(timeline.totalSelectedCount()) + " clip(s)";
        refresh();
    }
}

void Workstation::pasteClip() {
    const double at = timeline.snapped(s.edit->getTransport().getPosition().inSeconds());
    if (timeline.pasteAt(at, s.selectedLane)) {
        s.message = "Pasted " + String(timeline.totalSelectedCount()) + " clip(s)";
        refresh();
    }
}

void Workstation::showLaneMenu() {
    PopupMenu menu;
    const int idx = s.selectedLane;
    auto lane = s.playlist->lane(idx);
    menu.addSectionHeader(lane["name"].toString());
    menu.addItem(cmdRenameLane, "Rename track...");
    menu.addSeparator();

    const bool isSub = s.playlist->isSubLane(idx);
    menu.addItem(1420, "Group with track above (Sub-track)", idx > 0, isSub);
    if (s.playlist->hasSubLanes(idx))
        menu.addItem(1421, s.playlist->isCollapsed(idx) ? "Expand sub-tracks" : "Collapse sub-tracks");
    menu.addItem(1422, "Insert track above");
    menu.addItem(1423, "Move track up", idx > 0);
    menu.addItem(1424, "Move track down", idx + 1 < s.playlist->numLanes());
    menu.addSeparator();

    PopupMenu colours;
    static constexpr const char* names[] { "Turquoise", "Amber", "Lavender", "Green", "Purple", "Gold" };
    colours.addItem(1400, "Automatic", true, !lane.hasProperty("colourIndex"));
    for (int i = 0; i < 6; ++i)
        colours.addColouredItem(1401 + i, names[i], Palette::channelColour(i), true, (int)lane.getProperty("colourIndex", -1) == i);
    PopupMenu icons;
    icons.addItem(1410, "Track number", true, !lane.hasProperty("icon"));
    icons.addItem(1411, "Audio", true, lane["icon"].toString() == "Mixer");
    icons.addItem(1412, "MIDI", true, lane["icon"].toString() == "Piano");
    icons.addItem(1413, "Automation", true, lane["icon"].toString() == "Playlist");
    menu.addSubMenu("Track icon", icons);
    menu.addSubMenu("Track colour", colours);
    menu.addSeparator();
    menuCommand(menu, cmdNewMidiClip, "New MIDI clip here");
    menuCommand(menu, cmdAutomationClip, "New automation clip...");
    menu.showMenuAsync(PopupMenu::Options(), [safe = SafePointer<Workstation>(this), state = s.edit->state, lane, idx](int id) mutable {
        if (!safe || !id || safe->s.edit->state != state) return;
        if (id >= 1400 && id <= 1406) {
            if (!lane.getParent().isValid()) return;
            safe->transaction("Change track colour");
            if (id == 1400) lane.removeProperty("colourIndex", safe->s.playlist->undo());
            else lane.setProperty("colourIndex", id - 1401, safe->s.playlist->undo());
            safe->refresh();
        } else if (id >= 1410 && id <= 1413) {
            if (!lane.getParent().isValid()) return;
            safe->transaction("Change track icon");
            static constexpr const char* iconNames[] { "Mixer", "Piano", "Playlist" };
            if (id == 1410) lane.removeProperty("icon", safe->s.playlist->undo());
            else lane.setProperty("icon", iconNames[id - 1411], safe->s.playlist->undo());
            safe->refresh();
        } else if (id == 1420) {
            safe->transaction("Toggle sub-track");
            safe->s.playlist->setSubLane(idx, !safe->s.playlist->isSubLane(idx), safe->s.playlist->undo());
            safe->s.playlist->applyLaneMutes();
            safe->refresh();
        } else if (id == 1421) {
            safe->transaction("Collapse / expand sub-tracks");
            safe->s.playlist->setCollapsed(idx, !safe->s.playlist->isCollapsed(idx), safe->s.playlist->undo());
            safe->refresh();
        } else if (id == 1422) {
            safe->transaction("Insert playlist track");
            safe->s.selectedLane = safe->s.playlist->insertLaneAt(idx, {}, safe->s.playlist->undo());
            safe->refresh();
        } else if (id == 1423) {
            safe->transaction("Move playlist track up");
            if (safe->s.playlist->moveLane(idx, idx - 1, safe->s.playlist->undo()))
                safe->s.selectedLane = idx - 1;
            safe->refresh();
        } else if (id == 1424) {
            safe->transaction("Move playlist track down");
            if (safe->s.playlist->moveLane(idx, idx + 1, safe->s.playlist->undo()))
                safe->s.selectedLane = idx + 1;
            safe->refresh();
        } else if (id == cmdRenameLane) {
            safe->renameLane();
        } else if (auto it = safe->commands.find(id); it != safe->commands.end() && it->second.callback) {
            it->second.callback();
        }
    });
}

void Workstation::renameLane() {
    auto lane = s.playlist->lane(s.selectedLane);
    if (!lane.isValid()) return;
    auto* dialog = new AlertWindow("Rename playlist lane", "Lane names do not change audio routing.", MessageBoxIconType::NoIcon);
    dialog->addTextEditor("name", lane["name"].toString());
    dialog->addButton("Rename", 1);
    dialog->addButton("Cancel", 0);
    auto state = s.edit->state;
    dialog->enterModalState(true, ModalCallbackFunction::create([safe = SafePointer<Workstation>(this), dialog, lane, state](int result) mutable {
        if (safe && result == 1 && safe->s.edit->state == state) {
            safe->transaction("Rename playlist lane");
            lane.setProperty("name", dialog->getTextEditorContents("name"), safe->s.playlist->undo());
            safe->refresh();
        }
    }), true);
}

void Workstation::showSourceMenu() {
    PopupMenu menu;
    auto tracks = te::getAudioTracks(*s.edit);
    for (int i = 0; i < tracks.size(); ++i)
        menu.addItem(i + 1, String(i + 1) + "  " + tracks[i]->getName(), true, i == s.selectedTrack);
    auto state = s.edit->state;
    menu.showMenuAsync(PopupMenu::Options(), [safe = SafePointer<Workstation>(this), state](int id) {
        if (!safe || !id || safe->s.edit->state != state) return;
        auto trackList = te::getAudioTracks(*safe->s.edit);
        if (!isPositiveAndBelow(id - 1, trackList.size())) return;
        auto clips = safe->timeline.effectiveSelectedClips();
        if (!clips.isEmpty()) {
            safe->transaction("Route playlist clip(s)");
            bool anyFailed = false;
            for (auto* c : clips)
                if (!safe->s.playlist->route(*c, *trackList[id - 1])) anyFailed = true;
            if (anyFailed) safe->s.message = "Some clips could not be routed to that source";
        }
        safe->s.selectedTrack = id - 1;
        safe->syncInspector();
    });
}

void Workstation::pluginMenu(Component* anchor) {
    PopupMenu m;
    const StringArray names { "4OSC instrument", "Sampler instrument", "4-band EQ", "Compressor", "Reverb", "Delay", "Chorus", "Phaser", "Low-pass filter" };
    for (int i = 0; i < names.size(); ++i) m.addItem(i + 1, names[i]);
    m.addSeparator();
    auto types = s.engine.getPluginManager().knownPluginList.getTypes();
    for (int i = 0; i < types.size(); ++i) m.addItem(100 + i, types[i].name + " [" + types[i].pluginFormatName + "]");
    auto options = PopupMenu::Options();
    if (anchor) options = options.withTargetComponent(anchor);
    m.showMenuAsync(options, [safe = SafePointer<Workstation>(this), types](int id) {
        if (!safe || id == 0) return;
        safe->windowManager.closeEditors();
        safe->transaction("Insert plugin");
        const char* builtins[] {
            te::FourOscPlugin::xmlTypeName, te::SamplerPlugin::xmlTypeName,
            te::EqualiserPlugin::xmlTypeName, te::CompressorPlugin::xmlTypeName,
            te::ReverbPlugin::xmlTypeName, te::DelayPlugin::xmlTypeName,
            te::ChorusPlugin::xmlTypeName, te::PhaserPlugin::xmlTypeName,
            te::LowPassPlugin::xmlTypeName
        };
        if (id < 100) safe->s.addPlugin(builtins[id - 1]);
        else if (isPositiveAndBelow(id - 100, types.size())) safe->s.addPlugin(te::ExternalPlugin::xmlTypeName, types[id - 100]);
        safe->syncInspector();
    });
}

void Workstation::audioSettings() {
    browser.stopPreview();
    DialogWindow::LaunchOptions o;
    auto* c = new AudioDeviceSelectorComponent(s.engine.getDeviceManager().deviceManager, 0, 32, 1, 32, true, true, true, false);
    c->setSize(640, 560);
    o.content.setOwned(c);
    o.dialogTitle = "Audio / MIDI devices";
    o.dialogBackgroundColour = Palette::panel;
    o.useNativeTitleBar = true;
    o.resizable = true;
    if (auto* dw = o.create()) {
        dw->setVisible(true);
        dw->enterModalState(false, ModalCallbackFunction::create([safe = SafePointer<Workstation>(this)](int) {
            if (!safe) return;
            safe->s.enableInputs();
            safe->syncInspector();
        }), true);
    }
    s.message = "Audio / MIDI device settings opened";
}

void Workstation::scanPlugins() {
    DialogWindow::LaunchOptions o;
    auto& pm = s.engine.getPluginManager();
    auto* c = new PluginListComponent(pm.pluginFormatManager, pm.knownPluginList,
        s.engine.getTemporaryFileManager().getTempFile("MiniDAWScanCrash"),
        &s.engine.getPropertyStorage().getPropertiesFile(), true);
    c->setSize(760, 520);
    o.content.setOwned(c);
    o.dialogTitle = "Plugin scanner / VST3 + LV2";
    o.dialogBackgroundColour = Palette::panel;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

void Workstation::exportDialog(bool midi) {
    if (renderService.isRendering() || s.edit->getTransport().isRecording()) return;
    if (s.projectLength() <= 0) { s.message = "Add or record clips before exporting"; refresh(); return; }
    chooser = std::make_unique<FileChooser>(
        midi ? "Export project MIDI" : "Export stereo WAV / 48 kHz / 24 bit / 2 second tail",
        s.file.getSiblingFile(midi ? "Mix.mid" : "Mix.wav"),
        midi ? "*.mid" : "*.wav");
    chooser->launchAsync(FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                         [safe = SafePointer<Workstation>(this), midi](const FileChooser& fc) {
        if (!safe || fc.getResult() == File()) return;
        safe->setEnabled(false);
        safe->renderService.renderMix(safe->s, fc.getResult(), midi, [safe](bool, const String& msg) {
            if (!safe) return;
            safe->setEnabled(true);
            safe->s.message = msg;
            safe->refresh();
        });
        safe->refresh();
    });
}

void Workstation::exportStemsDialog() {
    if (renderService.isRendering() || s.edit->getTransport().isRecording()) return;
    if (s.projectLength() <= 0) { s.message = "Add or record clips before exporting"; refresh(); return; }
    chooser = std::make_unique<FileChooser>("Choose folder for WAV stems (48 kHz / 24 bit)", s.file.getParentDirectory());
    chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                         [safe = SafePointer<Workstation>(this)](const FileChooser& fc) {
        if (!safe || fc.getResult() == File()) return;
        safe->setEnabled(false);
        safe->renderService.renderStems(safe->s, fc.getResult(), [safe](bool, const String& msg) {
            if (!safe) return;
            safe->setEnabled(true);
            safe->s.message = msg;
            safe->refresh();
        });
        safe->refresh();
    });
}

void Workstation::bounceSelection() {
    if (renderService.isRendering() || s.edit->getTransport().isRecording()) return;
    auto clips = timeline.effectiveSelectedClips();
    if (clips.isEmpty()) {
        s.message = "Select one or more clips to bounce";
        refresh();
        return;
    }
    double minStart = 1e18, maxEnd = 0.0;
    int targetLane = 0;
    Array<te::Track*> tracks;
    for (auto* c : clips) {
        minStart = jmin(minStart, c->getPosition().getStart().inSeconds());
        maxEnd = jmax(maxEnd, c->getPosition().getEnd().inSeconds());
        targetLane = jmax(targetLane, s.playlist->laneOf(*c));
        if (auto* tr = c->getTrack())
            tracks.addIfNotAlreadyThere(tr);
    }
    if (tracks.isEmpty() || maxEnd <= minStart + 0.01) return;

    auto mediaDir = s.file.getParentDirectory().getChildFile("Media");
    mediaDir.createDirectory();
    auto dest = mediaDir.getNonexistentChildFile("Bounce", ".wav");

    setEnabled(false);
    s.message = "Consolidating selection to audio...";
    refresh();
    renderService.bounceRange(s, { tp(minStart), tp(maxEnd) }, tracks, dest,
        [safe = SafePointer<Workstation>(this), dest, minStart, targetLane, clips](bool ok, const String& msg) {
            if (!safe) return;
            safe->setEnabled(true);
            if (!ok || !dest.existsAsFile()) {
                safe->s.message = msg;
                safe->refresh();
                return;
            }
            safe->transaction("Consolidate / Bounce selection");
            for (auto* c : clips)
                if (c && c->getTrack() != nullptr)
                    c->state.setProperty("minidawOwnMute", true, safe->s.playlist->undo());
            const int destLane = safe->s.playlist->firstFreeLane(minStart, targetLane + 1);
            safe->s.selectedLane = destLane;
            safe->s.edit->getTransport().setPosition(tp(minStart));
            safe->s.importFile(dest);
            safe->s.playlist->applyLaneMutes();
            safe->s.playlist->ensureFreeLanesAtEnd(8);
            safe->s.message = "Bounced to " + dest.getFileName() + " (originals muted)";
            safe->syncInspector();
        });
}

void Workstation::timerCallback() {
    auto& t = s.edit->getTransport();
    bool armed = false;
    for (auto* in : s.edit->getAllInputDevices())
        for (auto* tr : te::getAudioTracks(*s.edit))
            if (in->isRecordingEnabled(tr->itemID)) { armed = true; break; }
    const bool playingOrRec = t.isPlaying() || t.isRecording();
    const bool active = playingOrRec || armed;
    if (!t.isPlayContextActive() && !renderService.isRendering())
        t.ensureContextAllocated();

    if (playingOrRec) {
        refresh();
        timeline.updateLive();
    } else if (armed) {
        timeline.updateLive();
    } else if (masterL > -95.0f || masterR > -95.0f) {
        masterL = jmax(-100.0f, masterL - 12.0f);
        masterR = jmax(-100.0f, masterR - 12.0f);
        repaint(712, 33, 160, 48);
    }

    startTimer(active ? (economy.getToggleState() ? 80 : 50) : 1000);
    if (!playingOrRec && !renderService.isRendering() && dirty && !s.isUntitled()
        && Time::getCurrentTime() - lastAutosave > RelativeTime::seconds(30)) {
        te::EditFileOperations(*s.edit).saveTempVersion(true);
        lastAutosave = Time::getCurrentTime();
    }
}

void Workstation::stateChanged() {
    dirty = true;
    triggerAsyncUpdate();
}

void Workstation::MidiLearnWatcher::midiLearnStatusChanged(bool active) {
    owner.midiLearnBtn.setToggleState(active, dontSendNotification);
    owner.refresh();
}

void Workstation::MidiLearnWatcher::midiLearnAssignmentChanged(te::MidiLearnState::ChangeType type) {
    if (type == te::MidiLearnState::added && owner.s.edit) {
        auto& pcm = owner.s.edit->getParameterControlMappings();
        if (pcm.getNumControllerIDs() > 0) {
            auto text = pcm.getTextForRow(pcm.getNumControllerIDs() - 1);
            owner.s.message = "MIDI Learn: Mapped " + text.first + " -> " + text.second;
        }
        owner.dirty = true;
    }
    owner.refresh();
}

void Workstation::showMidiMappings() {
    DialogWindow::LaunchOptions o;
    o.content.setOwned(new MidiMappingsPanel(s, [safe = SafePointer<Workstation>(this)] {
        if (safe) { safe->dirty = true; safe->refresh(); }
    }));
    o.dialogTitle = "MIDI Mappings";
    o.dialogBackgroundColour = Palette::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

void Workstation::initNiController() {
    NiControllerCallbacks cbs;
    auto safeThis = SafePointer<Workstation>(this);

    cbs.onPlay = [safeThis] { if (safeThis && safeThis->play.onClick) safeThis->play.onClick(); };
    cbs.onRestart = [safeThis] {
        if (!safeThis || !safeThis->s.edit) return;
        safeThis->s.edit->getTransport().setPosition(tp(0));
        safeThis->s.edit->getTransport().play(false);
        safeThis->refresh();
    };
    cbs.onStop = [safeThis] { if (safeThis && safeThis->stop.onClick) safeThis->stop.onClick(); };
    cbs.onRecord = [safeThis] { if (safeThis) safeThis->recordNow(); };
    cbs.onToggleCountIn = [safeThis] {
        if (!safeThis) return;
        const auto cur = safeThis->s.countInMode();
        const auto next = (cur == te::Edit::CountIn::none) ? te::Edit::CountIn::oneBar : te::Edit::CountIn::none;
        safeThis->s.setCountInMode(next);
        safeThis->s.message = (next == te::Edit::CountIn::none) ? "Count-in: Off" : "Count-in: 1 Bar";
        safeThis->refresh();
    };
    cbs.onToggleLoop = [safeThis] {
        if (!safeThis || !safeThis->s.edit) return;
        auto& tr = safeThis->s.edit->getTransport();
        tr.looping = !tr.looping;
        safeThis->refresh();
    };
    cbs.onToggleClick = [safeThis] {
        if (!safeThis || !safeThis->s.edit) return;
        safeThis->s.edit->clickTrackEnabled = !safeThis->s.edit->clickTrackEnabled;
        safeThis->refresh();
    };
    cbs.onUndo = [safeThis] {
        if (!safeThis) return;
        safeThis->windowManager.closeEditors();
        safeThis->s.undo(false);
        safeThis->syncInspector();
    };
    cbs.onRedo = [safeThis] {
        if (!safeThis) return;
        safeThis->windowManager.closeEditors();
        safeThis->s.undo(true);
        safeThis->syncInspector();
    };
    cbs.onQuantize = [safeThis] {
        if (!safeThis || !safeThis->s.edit) return;
        if (auto* mc = dynamic_cast<te::MidiClip*>(safeThis->s.selectedClip.get())) {
            safeThis->transaction("Quantize MIDI");
            auto& seq = mc->getSequence();
            for (auto* note : seq.getNotes()) {
                const double b = std::round(note->getStartBeat().inBeats() * 4.0) / 4.0;
                note->setStartAndLength(bp(b), note->getLengthBeats(), &safeThis->s.edit->getUndoManager());
            }
            safeThis->s.message = "Quantized MIDI clip to 1/16";
            safeThis->refresh();
        }
    };
    cbs.onCycleScale = [safeThis] {
        if (!safeThis || !safeThis->s.edit) return;
        safeThis->transaction("Change project key");
        const int next = (safeThis->s.scaleKey() + 1) % 25;
        safeThis->s.edit->state.setProperty("minidawScale", next, &safeThis->s.edit->getUndoManager());
        if (auto* editor = safeThis->windowManager.pianoEditor()) editor->refreshScale();
        safeThis->s.message = "Project key: " + Session::scaleName(next);
        safeThis->refresh();
    };
    cbs.onToggleMidiLearn = [safeThis] {
        if (!safeThis) return;
        safeThis->s.setMidiLearnActive(!safeThis->s.isMidiLearnActive());
        safeThis->refresh();
    };
    cbs.onToggleMute = [safeThis] {
        if (!safeThis) return;
        if (auto* t = safeThis->s.track()) {
            safeThis->transaction("Track mute");
            t->setMute(!t->isMuted(false));
            safeThis->syncInspector();
        }
    };
    cbs.onToggleSolo = [safeThis] {
        if (!safeThis) return;
        if (auto* t = safeThis->s.track()) {
            safeThis->transaction("Track solo");
            t->setSolo(!t->isSolo(false));
            safeThis->syncInspector();
        }
    };
    cbs.onFocusPlaylist = [safeThis] {
        if (!safeThis) return;
        safeThis->showArrangement(true);
        if (auto* top = safeThis->getTopLevelComponent()) top->toFront(true);
    };
    cbs.onOpenPattern = [safeThis] {
        if (!safeThis) return;
        if (dynamic_cast<te::MidiClip*>(safeThis->s.selectedClip.get()) != nullptr)
            safeThis->openPiano();
        else
            safeThis->openChannelRack();
    };
    cbs.onOpenStep = [safeThis] { if (safeThis) safeThis->openChannelRack(); };
    cbs.onOpenPiano = [safeThis] { if (safeThis) safeThis->openPiano(); };
    cbs.onCloseSecondaryWindows = [safeThis] {
        if (!safeThis) return;
        if (safeThis->windowManager.isBrowserFloating()) safeThis->floatBrowser(false);
        if (safeThis->windowManager.isInspectorFloating()) safeThis->floatInspector(false);
        safeThis->windowManager.closeAll();
        safeThis->showArrangement(true);
        if (auto* top = safeThis->getTopLevelComponent()) top->toFront(true);
        safeThis->refresh();
    };
    cbs.onAdjustBpm = [safeThis](double deltaBpm) {
        if (!safeThis || !safeThis->s.edit) return;
        const double oldBpm = safeThis->s.edit->tempoSequence.getTempo(0)->getBpm();
        const double newBpm = jlimit(30.0, 300.0, std::round((oldBpm + deltaBpm) * 2.0) * 0.5);
        if (std::abs(newBpm - oldBpm) < 0.01) return;
        safeThis->s.setBpm(newBpm);
        if (oldBpm > 0.0 && newBpm > 0.0) {
            const double ratio = newBpm / oldBpm;
            safeThis->timeline.pixelsPerSecond = jlimit(4.0, 400.0, safeThis->timeline.pixelsPerSecond * ratio);
            safeThis->timeline.offset = jmax(0.0, safeThis->timeline.offset / ratio);
        }
        if (safeThis->s.playlist) safeThis->s.playlist->compileAutomation();
        safeThis->s.message = "Tempo: " + String(newBpm, 1) + " BPM";
        safeThis->refresh();
    };
    cbs.onToggleBrowser = [safeThis] { if (safeThis) safeThis->setBrowserVisible(!safeThis->browserVisible); };
    cbs.onToggleBrowserMode = [safeThis] {
        if (!safeThis) return;
        safeThis->niBrowserMode = !safeThis->niBrowserMode;
        if (safeThis->niBrowserMode && safeThis->browser.currentSelectedRow() < 0 && safeThis->browser.totalRows() > 0)
            safeThis->browser.selectRowByIndex(0);
        safeThis->pushControllerSnapshot();
    };
    cbs.onBrowserScroll = [safeThis](int delta) {
        if (!safeThis) return;
        const int cur = safeThis->browser.currentSelectedRow();
        safeThis->browser.selectRowByIndex((cur < 0 ? 0 : cur) + delta);
        safeThis->pushControllerSnapshot();
    };
    cbs.onBrowserActivate = [safeThis] {
        if (!safeThis) return;
        safeThis->browser.activateSelectedRow();
        safeThis->refresh();
    };
    cbs.onBrowserAudition = [safeThis] {
        if (!safeThis) return;
        safeThis->browser.auditionSelectedRow();
        safeThis->pushControllerSnapshot();
    };
    cbs.onBrowserSetTab = [safeThis](int tab) {
        if (!safeThis) return;
        safeThis->browser.setActiveTab(tab);
        safeThis->pushControllerSnapshot();
    };
    cbs.onShowMixerWindow = [safeThis] { if (safeThis) safeThis->showMixer(); };
    cbs.onSetMixerMode = [safeThis](bool mixerMode) {
        if (!safeThis) return;
        safeThis->niBrowserMode = false;
        safeThis->niMixerMode = mixerMode;
        safeThis->pushControllerSnapshot();
    };
    cbs.onStepTrack = [safeThis](int delta) {
        if (!safeThis || !safeThis->s.edit) return;
        auto tracks = te::getAudioTracks(*safeThis->s.edit);
        if (tracks.isEmpty()) return;
        safeThis->s.masterSelected = false;
        safeThis->s.selectedTrack = jlimit(0, tracks.size() - 1, safeThis->s.selectedTrack + delta);
        safeThis->niPluginIdx = 0;
        safeThis->niParamPage = 0;
        safeThis->syncInspector();
    };
    cbs.onStepPlugin = [safeThis](int delta) {
        if (!safeThis) return;
        safeThis->niPluginIdx = jmax(0, safeThis->niPluginIdx + delta);
        safeThis->niParamPage = 0;
        safeThis->pushControllerSnapshot();
    };
    cbs.onStepPage = [safeThis](int delta) {
        if (!safeThis) return;
        safeThis->niParamPage = jmax(0, safeThis->niParamPage + delta);
        safeThis->pushControllerSnapshot();
    };
    cbs.onEncoderDelta = [safeThis](int encIdx, float deltaNorm) {
        if (!safeThis || !safeThis->s.edit || encIdx < 0 || encIdx >= 8) return;
        if (safeThis->niMixerMode) {
            auto tracks = te::getAudioTracks(*safeThis->s.edit);
            if (isPositiveAndBelow(encIdx, tracks.size())) {
                if (auto* vol = tracks[encIdx]->getVolumePlugin()) {
                    const float nextDb = jlimit(-60.0f, 12.0f, vol->getVolumeDb() + deltaNorm * 72.0f);
                    vol->setVolumeDb(nextDb);
                    safeThis->refresh();
                }
            }
            return;
        }
        // Plugin mode: adjust parameter at (niParamPage * 8 + encIdx)
        Array<te::Plugin*> fx;
        if (safeThis->s.masterSelected) {
            for (auto* p : safeThis->s.edit->getMasterPluginList().getPlugins())
                if (p != safeThis->s.edit->getMasterVolumePlugin().get() && p->getPluginType() != "minidawSpectrumTap")
                    fx.add(p);
        } else if (auto* t = safeThis->s.track()) {
            for (auto* p : t->pluginList.getPlugins())
                if (p != t->getVolumePlugin() && p != t->getLevelMeterPlugin() && p->getPluginType() != "minidawSpectrumTap")
                    fx.add(p);
        }
        if (fx.isEmpty()) {
            if (auto* t = safeThis->s.track()) {
                if (auto* vol = t->getVolumePlugin()) {
                    if (encIdx == 0 && vol->volParam)
                        vol->volParam->setNormalisedParameter(jlimit(0.0f, 1.0f, vol->volParam->getCurrentNormalisedValue() + deltaNorm), sendNotification);
                    else if (encIdx == 1 && vol->panParam)
                        vol->panParam->setNormalisedParameter(jlimit(0.0f, 1.0f, vol->panParam->getCurrentNormalisedValue() + deltaNorm), sendNotification);
                    safeThis->refresh();
                }
            }
            return;
        }
        const int pIdx = jlimit(0, fx.size() - 1, safeThis->niPluginIdx);
        auto params = fx[pIdx]->getAutomatableParameters();
        const int idx = safeThis->niParamPage * 8 + encIdx;
        if (isPositiveAndBelow(idx, params.size())) {
            auto* p = params[idx];
            p->setNormalisedParameter(jlimit(0.0f, 1.0f, p->getCurrentNormalisedValue() + deltaNorm), sendNotification);
            safeThis->pushControllerSnapshot();
        }
    };
    cbs.onEncoderAbsolute = [safeThis](int encIdx, float absNorm) {
        if (!safeThis || !safeThis->s.edit || encIdx < 0 || encIdx >= 8) return;
        const float norm = jlimit(0.0f, 1.0f, absNorm);
        if (safeThis->niMixerMode) {
            auto tracks = te::getAudioTracks(*safeThis->s.edit);
            if (isPositiveAndBelow(encIdx, tracks.size())) {
                if (auto* vol = tracks[encIdx]->getVolumePlugin()) {
                    vol->setVolumeDb(-60.0f + norm * 72.0f);
                    safeThis->refresh();
                }
            }
            return;
        }
        Array<te::Plugin*> fx;
        if (safeThis->s.masterSelected) {
            for (auto* p : safeThis->s.edit->getMasterPluginList().getPlugins())
                if (p != safeThis->s.edit->getMasterVolumePlugin().get() && p->getPluginType() != "minidawSpectrumTap")
                    fx.add(p);
        } else if (auto* t = safeThis->s.track()) {
            for (auto* p : t->pluginList.getPlugins())
                if (p != t->getVolumePlugin() && p != t->getLevelMeterPlugin() && p->getPluginType() != "minidawSpectrumTap")
                    fx.add(p);
        }
        if (fx.isEmpty()) {
            if (auto* t = safeThis->s.track()) {
                if (auto* vol = t->getVolumePlugin()) {
                    if (encIdx == 0 && vol->volParam) vol->volParam->setNormalisedParameter(norm, sendNotification);
                    else if (encIdx == 1 && vol->panParam) vol->panParam->setNormalisedParameter(norm, sendNotification);
                    safeThis->refresh();
                }
            }
            return;
        }
        const int pIdx = jlimit(0, fx.size() - 1, safeThis->niPluginIdx);
        auto params = fx[pIdx]->getAutomatableParameters();
        const int idx = safeThis->niParamPage * 8 + encIdx;
        if (isPositiveAndBelow(idx, params.size())) {
            params[idx]->setNormalisedParameter(norm, sendNotification);
            safeThis->pushControllerSnapshot();
        }
    };

    niController = std::make_unique<KompleteKontrolS49>(std::move(cbs));
    niController->startController();
    pushControllerSnapshot();
}

void Workstation::pushControllerSnapshot() {
    if (!niController || !s.edit) return;
    NiControllerSnapshot snap;
    snap.revision = ++niSnapshotRev;
    snap.projectName = s.file.getFileNameWithoutExtension();
    auto& tr = s.edit->getTransport();
    snap.playing = tr.isPlaying();
    snap.recording = tr.isRecording();
    snap.looping = tr.looping;
    snap.clickEnabled = s.edit->clickTrackEnabled;
    snap.midiLearn = s.isMidiLearnActive();
    snap.bpm = s.edit->tempoSequence.getTempo(0)->getBpm();
    snap.timeSig = s.edit->tempoSequence.getTimeSigAt(tr.getPosition()).getStringTimeSig();
    snap.scaleKey = s.scaleKey();
    snap.scaleName = Session::scaleName(snap.scaleKey);

    const auto bb = s.edit->tempoSequence.toBarsAndBeats(tr.getPosition());
    snap.positionText = String(bb.bars + 1) + ":" + String(bb.getWholeBeats() + 1) + "." + String((int)(bb.getFractionalBeats().inBeats() * 10.0));
    snap.meterDb = jmax(masterL, masterR);
    snap.mixerMode = niMixerMode;
    snap.browserMode = niBrowserMode;
    if (niBrowserMode) {
        snap.browserTab = browser.currentTab();
        snap.browserTotalRows = browser.totalRows();
        snap.browserSelectedRow = jmax(0, browser.currentSelectedRow());
        int startIdx = 0;
        auto win = browser.rowsWindow(snap.browserSelectedRow, 8, startIdx);
        snap.browserStartRow = startIdx;
        for (int i = 0; i < (int)win.size() && i < 8; ++i) {
            snap.browserRows[(size_t)i] = { win[(size_t)i].label, win[(size_t)i].sub,
                                            win[(size_t)i].isGroup, win[(size_t)i].expanded,
                                            win[(size_t)i].indent, true };
        }
    }

    auto tracks = te::getAudioTracks(*s.edit);
    snap.trackCount = tracks.size();
    snap.trackIndex = s.selectedTrack;
    snap.masterSelected = s.masterSelected;

    if (s.masterSelected) {
        snap.trackName = "MASTER";
        snap.trackColour = Palette::accent;
        if (auto v = s.edit->getMasterVolumePlugin()) {
            snap.volumeDb = v->getVolumeDb();
            snap.pan = v->getPan();
        }
    } else if (auto* t = s.track()) {
        snap.trackName = t->getName();
        snap.trackColour = t->getColour();
        snap.muted = t->isMuted(false);
        snap.soloed = t->isSolo(false);
        for (auto* in : s.edit->getAllInputDevices())
            if (in->isRecordingEnabled(t->itemID)) { snap.armed = true; break; }
        if (auto* v = t->getVolumePlugin()) {
            snap.volumeDb = v->getVolumeDb();
            snap.pan = v->getPan();
        }
    }

    for (int i = 0; i < 8 && i < tracks.size(); ++i) {
        auto* t = tracks[i];
        auto& ms = snap.mixerSlots[(size_t)i];
        ms.valid = true;
        ms.name = t->getName();
        ms.colour = t->getColour();
        ms.muted = t->isMuted(false);
        ms.soloed = t->isSolo(false);
        ms.selected = (!s.masterSelected && i == s.selectedTrack);
        if (auto* v = t->getVolumePlugin()) {
            ms.volumeDb = v->getVolumeDb();
            ms.pan = v->getPan();
        }
    }

    Array<te::Plugin*> fx;
    if (s.masterSelected) {
        for (auto* p : s.edit->getMasterPluginList().getPlugins())
            if (p != s.edit->getMasterVolumePlugin().get() && p->getPluginType() != "minidawSpectrumTap")
                fx.add(p);
    } else if (auto* t = s.track()) {
        for (auto* p : t->pluginList.getPlugins())
            if (p != t->getVolumePlugin() && p != t->getLevelMeterPlugin() && p->getPluginType() != "minidawSpectrumTap")
                fx.add(p);
    }

    snap.pluginCount = fx.size();
    if (!fx.isEmpty()) {
        niPluginIdx = jlimit(0, fx.size() - 1, niPluginIdx);
        snap.pluginIndex = niPluginIdx;
        snap.pluginName = fx[niPluginIdx]->getName();
        auto params = fx[niPluginIdx]->getAutomatableParameters();
        snap.paramPageCount = jmax(1, (params.size() + 7) / 8);
        niParamPage = jlimit(0, snap.paramPageCount - 1, niParamPage);
        snap.paramPage = niParamPage;
        for (int i = 0; i < 8; ++i) {
            const int idx = niParamPage * 8 + i;
            if (!isPositiveAndBelow(idx, params.size())) break;
            auto* p = params[idx];
            auto& slot = snap.params[(size_t)i];
            slot.valid = true;
            slot.name = p->getParameterName();
            slot.valueText = p->getCurrentValueAsString();
            slot.normalised = p->getCurrentNormalisedValue();
        }
    } else if (auto* t = s.track()) {
        snap.pluginName = "Channel Strip";
        if (auto* v = t->getVolumePlugin()) {
            if (v->volParam) {
                snap.params[0] = { "Volume", v->volParam->getCurrentValueAsString(), v->volParam->getCurrentNormalisedValue(), true };
            }
            if (v->panParam) {
                snap.params[1] = { "Pan", v->panParam->getCurrentValueAsString(), v->panParam->getCurrentNormalisedValue(), true };
            }
        }
    }

    niController->updateSnapshot(snap);
}

void Workstation::handleAsyncUpdate() {
    if (s.playlist) {
        s.playlist->ensureMediaLanes(nullptr);
        s.playlist->applyLaneMutes();
        s.playlist->compileAutomation();
    }
    refresh();
}

} // namespace minidaw
