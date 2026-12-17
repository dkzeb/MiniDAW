#include "ui/editors/PianoEditor.h"
#include "engine/Session.h"
#include "ui/theme/Theme.h"

namespace minidaw {

using namespace juce;

void PianoEditor::VelocityLane::paint(Graphics& g) {
    if (owner.roll) owner.roll->paintVelocity(g, getLocalBounds(), owner.view.getViewPositionX());
}

PianoEditor::PianoEditor(Session& s, te::MidiClip::Ptr clip)
    : session(s), midiClip(clip), controllers(*midiClip), clipState(clip->state), tools(s.tool) {
    addAndMakeVisible(automationTab);
    addChildComponent(automationClips);
    addChildComponent(controllers);
    addChildComponent(addBinding);
    addBinding.onClick = [this] { addParameterBinding(); };
    automationClips.setTextWhenNothingSelected("No overlapping automation");
    automationClips.onChange = [this] { selectAutomation(); };
    automationTab.onClick = [this] { toggleAutomation(); };
    clipState.addListener(this);
    addAndMakeVisible(velocity);
    view.changed = [this] { velocity.repaint(); };
    roll = new PianoRoll(s, clip);
    view.setViewedComponent(roll, true);
    view.setScrollBarsShown(false, false);
    addAndMakeVisible(view);
    addAndMakeVisible(tools);
    addAndMakeVisible(quantizeBtn);
    addAndMakeVisible(scaleBtn);
    addAndMakeVisible(hint);
    addAndMakeVisible(hScroll);
    addAndMakeVisible(vScroll);
    quantizeBtn.onClick = [this] { roll->showNoteActions(quantizeBtn); };
    scaleBtn.onClick = [this] { roll->showScaleOptions(scaleBtn); };
    hint.setColour(Label::textColourId, Palette::ink.withAlpha(.6f));
    hint.setFont(FontOptions(11.0f));
    tools.changed = [this] { if (toolChanged) toolChanged(); };
    roll->toolChanged = [this] { tools.sync(); if (toolChanged) toolChanged(); };
    roll->viewChanged = [this] { syncScrollbars(); velocity.repaint(); };
    hScroll.onChange = [this](double start, double span) {
        if (syncing || !roll) return;
        syncing = true;
        double vw = jmax(1, view.getWidth() - 60);
        roll->beatWidth = jlimit(15.0, 300.0, vw / jmax(1.0, span));
        roll->updateSize();
        view.setViewPosition(roundToInt(start * roll->beatWidth), view.getViewPositionY());
        velocity.repaint();
        syncing = false;
    };
    hScroll.onReset = [this] {
        if (!roll) return;
        roll->beatWidth = 50;
        roll->updateSize();
        view.setViewPosition(0, view.getViewPositionY());
        syncScrollbars();
        velocity.repaint();
    };
    vScroll.onChange = [this](double start, double span) {
        if (syncing || !roll) return;
        syncing = true;
        double vh = jmax(1, view.getHeight());
        roll->noteHeight = jlimit(6, 28, roundToInt(vh / jmax(4.0, span)));
        roll->updateSize();
        view.setViewPosition(view.getViewPositionX(), roundToInt(start * roll->noteHeight));
        syncing = false;
    };
    vScroll.onReset = [this] {
        if (!roll) return;
        roll->noteHeight = 12;
        roll->updateSize();
        roll->centreOnNotes(view);
        syncScrollbars();
    };
    setSize(1040, 650);
    resized();
    roll->centreOnNotes(view);
    syncScrollbars();
}

PianoEditor::~PianoEditor() {
    view.changed = {};
    clipState.removeListener(this);
}

void PianoEditor::showNoteActions() {
    if (showAutomation) toggleAutomation();
    roll->showNoteActions(quantizeBtn);
}

void PianoEditor::refreshScale() {
    roll->repaint();
}

void PianoEditor::addParameterBinding() {
    auto* track = midiClip->getTrack();
    if (!track) return;
    PopupMenu menu;
    std::vector<std::pair<te::Plugin::Ptr, int>> choices;
    for (te::Plugin::Ptr plugin : track->pluginList.getPlugins()) {
        PopupMenu sub;
        const auto& params = plugin->getAutomatableParameters();
        for (int i = 0; i < params.size(); ++i) {
            choices.emplace_back(plugin, i);
            sub.addItem((int)choices.size(), params[i]->getParameterName());
        }
        if (sub.getNumItems()) menu.addSubMenu(plugin->getName(), sub);
    }
    if (choices.empty()) menu.addItem(1, "No automatable inserts on this source", false);
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&addBinding),
                       [safe = SafePointer<PianoEditor>(this), choices = std::move(choices)](int id) {
        if (!safe || !isPositiveAndBelow(id - 1, (int)choices.size())) return;
        const auto& [plugin, index] = choices[(size_t)id - 1];
        if (plugin->getOwnerTrack() != safe->midiClip->getTrack()) return;
        const auto& params = plugin->getAutomatableParameters();
        if (!isPositiveAndBelow(index, params.size())) return;
        auto& s = safe->session;
        const auto time = safe->midiClip->getPosition().time;
        s.edit->getUndoManager().beginNewTransaction("Create parameter binding");
        auto clip = s.playlist->createAutomation(*params[index], s.playlist->laneOf(*safe->midiClip),
            time.getStart().inSeconds(), time.getLength().inSeconds());
        s.playlist->compileAutomation();
        safe->toggleAutomation();
        safe->toggleAutomation();
        for (int i = 0; i < (int)safe->automationChoices.size(); ++i)
            if (safe->automationChoices[(size_t)i] == clip)
                safe->automationClips.setSelectedItemIndex(i, sendNotificationSync);
    });
}

void PianoEditor::selectAutomation() {
    automation.reset();
    const int index = automationClips.getSelectedItemIndex();
    controllers.setVisible(showAutomation && index == 0);
    if (isPositiveAndBelow(index - 1, (int)automationChoices.size())) {
        automation = std::make_unique<AutomationEditor>(session, automationChoices[(size_t)index - 1]);
        automation->toolChanged = [this] { tools.sync(); if (toolChanged) toolChanged(); };
        addAndMakeVisible(*automation);
    }
    resized();
}

void PianoEditor::toggleAutomation() {
    showAutomation = !showAutomation;
    automationTab.setButtonText(showAutomation ? "Notes" : "Automation");
    for (auto* c : std::initializer_list<Component*>{ &view, &velocity, &tools, &quantizeBtn, &scaleBtn, &hint, &hScroll, &vScroll })
        c->setVisible(!showAutomation);
    automationClips.setVisible(showAutomation);
    addBinding.setVisible(showAutomation);
    if (showAutomation) {
        automationChoices.clear();
        automationClips.clear(dontSendNotification);
        automationClips.addItem("MIDI CC", 1);
        const auto lane = session.playlist->laneID(session.playlist->laneOf(*midiClip));
        const auto time = midiClip->getPosition().time;
        for (auto clip : session.playlist->automationClips()) {
            const double start = clip["start"], end = start + (double)clip["length"];
            if (clip["lane"].toString() != lane || start >= time.getEnd().inSeconds() || end <= time.getStart().inSeconds()) continue;
            automationChoices.push_back(clip);
            automationClips.addItem(clip["name"].toString(), 1 + (int)automationChoices.size());
        }
        automationClips.setSelectedItemIndex(automationChoices.empty() ? 0 : 1, dontSendNotification);
    }
    selectAutomation();
}

void PianoEditor::syncScrollbars() {
    if (syncing || !roll) return;
    syncing = true;
    double vw = jmax(1, view.getWidth() - 60), vh = jmax(1, view.getHeight());
    double startBeat = view.getViewPositionX() / roll->beatWidth, spanBeats = vw / roll->beatWidth;
    hScroll.setRange(jmax(roll->totalBeats(), startBeat + spanBeats), startBeat, spanBeats, vw / 300.0);
    double startNote = view.getViewPositionY() / (double)roll->noteHeight, spanNotes = vh / (double)roll->noteHeight;
    vScroll.setRange(128.0, startNote, spanNotes, vh / 28.0);
    syncing = false;
}

void PianoEditor::paint(Graphics& g) {
    g.fillAll(Palette::bg);
    g.setColour(Colour(0xff141d23));
    g.fillRect(getWidth() - 14, getHeight() - 14, 14, 14);
}

void PianoEditor::resized() {
    tools.setBounds(8, 6, 220, 26);
    quantizeBtn.setBounds(236, 6, 104, 26);
    scaleBtn.setBounds(346, 6, 96, 26);
    automationTab.setBounds(getWidth() - 106, 6, 98, 26);
    automationClips.setBounds(8, 6, jmin(400, getWidth() - 120), 26);
    if (showAutomation) {
        auto content = getLocalBounds().withTrimmedTop(38);
        controllers.setBounds(content);
        addBinding.setBounds(420, 6, 104, 26);
        if (automation) automation->setBounds(content);
        return;
    }
    hint.setBounds(450, 6, jmax(0, getWidth() - 564), 26);
    constexpr int scrollbar = 14, toolbar = 38, velocityHeight = 58;
    const int bottom = getHeight() - scrollbar - velocityHeight;
    view.setBounds(0, toolbar, getWidth() - scrollbar, bottom - toolbar);
    velocity.setBounds(0, bottom, getWidth() - scrollbar, velocityHeight);
    hScroll.setBounds(60, getHeight() - scrollbar, jmax(1, getWidth() - 60 - scrollbar), scrollbar);
    vScroll.setBounds(getWidth() - scrollbar, toolbar, scrollbar, jmax(1, bottom - toolbar));
    syncScrollbars();
}

} // namespace minidaw
