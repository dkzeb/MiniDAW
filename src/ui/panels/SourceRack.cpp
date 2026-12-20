#include "ui/panels/SourceRack.h"
#include "engine/Session.h"
#include "ui/theme/Theme.h"

namespace minidaw {

using namespace juce;

SourceRack::SourceRack(Session& session) : s(session) {
    for (auto* c : std::initializer_list<Component*>{ &list, &instrument, &audio, &bus })
        addAndMakeVisible(c);
    list.setRowHeight(58);
    instrument.onClick = [this] {
        s.edit->getUndoManager().beginNewTransaction("Add instrument source");
        s.addTrack(true);
        if (changed) changed();
        refresh();
    };
    audio.onClick = [this] {
        s.edit->getUndoManager().beginNewTransaction("Add audio source");
        s.addTrack(false);
        if (changed) changed();
        refresh();
    };
    bus.onClick = [this] {
        s.edit->getUndoManager().beginNewTransaction("Add mixer bus");
        s.addBus();
        if (changed) changed();
        refresh();
    };
    setSize(600, 380);
}

SourceRack::~SourceRack() {
    list.setModel(nullptr);
}

void SourceRack::refresh() {
    list.updateContent();
    list.repaint();
}

void SourceRack::paint(Graphics& g) {
    g.fillAll(Palette::bg);
    g.setColour(Palette::ink.withAlpha(.6f));
    g.setFont(11.0f);
    g.drawText("Select a source for new MIDI/audio clips. Double-click an instrument to open its editor.",
               12, 4, getWidth() - 24, 29, Justification::centredLeft);
}

void SourceRack::resized() {
    instrument.setBounds(12, 40, 130, 28);
    audio.setBounds(150, 40, 140, 28);
    bus.setBounds(298, 40, 130, 28);
    list.setBounds(10, 80, getWidth() - 20, getHeight() - 90);
}

int SourceRack::getNumRows() {
    return te::getAudioTracks(*s.edit).size();
}

Rectangle<int> SourceRack::catchMidiRect(int width, int height) {
    return { jmax(140, width - 102), (height - 26) / 2, 92, 26 };
}

void SourceRack::paintListBoxItem(int index, Graphics& g, int width, int height, bool highlighted) {
    auto tracks = te::getAudioTracks(*s.edit);
    if (!isPositiveAndBelow(index, tracks.size())) return;
    auto* track = tracks[index];
    bool synth = false;
    for (auto* p : track->pluginList.getPlugins()) synth |= p->isSynth();
    const bool catching = s.isCatchingMidi(*track);
    const String midiDev = catching ? s.catchMidiDeviceName(*track) : String();
    auto btnRect = catchMidiRect(width, height);

    g.fillAll(highlighted ? Colour(0xff304c58) : Palette::panel);
    g.setColour(synth ? Colour(0xff7fb7e7) : track->state["minidawRole"].toString() == "bus" ? Colour(0xffdbaa70) : Palette::accent);
    g.setFont(13.0f);
    g.drawText(String(index + 1).paddedLeft('0', 2) + "  " + track->getName(), 10, 3, btnRect.getX() - 18, 25, Justification::centredLeft, true);
    g.setColour(Palette::ink.withAlpha(.6f));
    g.setFont(11.0f);
    String sub = (synth ? "Instrument" : track->state["minidawRole"].toString() == "bus" ? "Mixer bus" : "Audio source")
        + String("  \xe2\x86\x92  ") + track->getOutput().getOutputName();
    if (catching && midiDev.isNotEmpty())
        sub += "  |  MIDI: " + midiDev;
    g.drawText(sub, 10, 29, btnRect.getX() - 18, height - 30, Justification::centredLeft, true);

    g.setColour(catching ? Palette::accent : Palette::raised);
    g.fillRoundedRectangle(btnRect.toFloat(), 5.0f);
    g.setColour(catching ? Palette::accent.brighter(0.2f) : Palette::border);
    g.drawRoundedRectangle(btnRect.toFloat(), 5.0f, 1.0f);
    g.setColour(catching ? Colour(0xff0d1519) : Palette::ink.withAlpha(0.85f));
    g.setFont(FontOptions(11.0f, catching ? Font::bold : Font::plain));
    g.drawText("Catch MIDI", btnRect, Justification::centred, false);
}

void SourceRack::listBoxItemClicked(int index, const MouseEvent& e) {
    auto tracks = te::getAudioTracks(*s.edit);
    if (!isPositiveAndBelow(index, tracks.size())) return;
    auto btnRect = catchMidiRect(list.getRowPosition(index, true).getWidth(), list.getRowHeight());
    if (btnRect.contains(e.getPosition())) {
        if (e.mods.isPopupMenu()) {
            showCatchMidiMenu(index, e);
            return;
        }
        s.edit->getUndoManager().beginNewTransaction("Toggle Catch MIDI");
        s.toggleCatchMidi(*tracks[index]);
        if (changed) changed();
        refresh();
    } else if (e.mods.isPopupMenu()) {
        showCatchMidiMenu(index, e);
    }
}

void SourceRack::showCatchMidiMenu(int index, const MouseEvent& e) {
    auto tracks = te::getAudioTracks(*s.edit);
    if (!isPositiveAndBelow(index, tracks.size()) || !s.edit) return;
    auto* t = tracks[index];
    PopupMenu menu;
    menu.addSectionHeader("Catch MIDI on " + t->getName());
    auto midiDevs = s.midiInputDevices();
    const bool catching = s.isCatchingMidi(*t);
    const String curName = s.catchMidiDeviceName(*t);
    StringArray devIds;
    for (int i = 0; i < midiDevs.size(); ++i) {
        auto& dev = midiDevs[i]->getInputDevice();
        devIds.add(dev.getDeviceID());
        menu.addItem(i + 1, dev.getName(), true, catching && dev.getName() == curName);
    }
    if (midiDevs.isEmpty())
        menu.addItem(-1, "No MIDI inputs detected", false);
    menu.addSeparator();
    menu.addItem(1000, "Off (stop catching MIDI)", catching, !catching);

    auto editState = s.edit->state;
    auto trackId = t->itemID;
    menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea({ e.getScreenX(), e.getScreenY(), 1, 1 }),
        [safe = Component::SafePointer<SourceRack>(this), editState, trackId, devIds](int id) {
            if (!safe || !id || !safe->s.edit || safe->s.edit->state != editState) return;
            auto* tr = dynamic_cast<te::AudioTrack*>(te::findTrackForID(*safe->s.edit, trackId));
            if (!tr) return;
            safe->s.edit->getUndoManager().beginNewTransaction("Catch MIDI device");
            if (id == 1000) safe->s.setCatchMidi(*tr, false);
            else if (isPositiveAndBelow(id - 1, devIds.size())) safe->s.setCatchMidi(*tr, true, devIds[id - 1]);
            if (safe->changed) safe->changed();
            safe->refresh();
        });
}

void SourceRack::selectedRowsChanged(int index) {
    if (index >= 0 && selected) selected(index);
}

void SourceRack::listBoxItemDoubleClicked(int index, const MouseEvent&) {
    if (editInstrument) editInstrument(index);
}

} // namespace minidaw
