#include "ui/panels/MidiMappingsPanel.h"
#include "engine/Session.h"
#include "ui/theme/Theme.h"

using namespace juce;

namespace minidaw {

MidiLearnMouseListener::MidiLearnMouseListener(std::function<te::AutomatableParameter::Ptr()> paramGetter,
                                               std::function<void(const String&)> onStatus)
    : getParam(std::move(paramGetter)), statusCb(std::move(onStatus)) {}

void MidiLearnMouseListener::mouseDown(const MouseEvent& e) {
    if (!e.mods.isPopupMenu()) return;
    auto param = getParam ? getParam() : te::AutomatableParameter::Ptr{};
    if (!param) return;

    auto& edit = param->getEdit();
    auto& pcm = edit.getParameterControlMappings();
    auto& learn = edit.engine.getMidiLearnState();
    int ch = -1, cc = -1;
    const bool mapped = pcm.getParameterMapping(*param, ch, cc);
    const String label = mapped ? ("CC " + String(cc) + " (Ch " + String(ch) + ")") : String{};

    PopupMenu menu;
    menu.addSectionHeader(param->getFullName());
    if (mapped)
        menu.addItem(99, "Mapped: " + label, false);
    menu.addItem(1, mapped ? "Re-learn MIDI CC..." : "MIDI Learn...");
    if (mapped)
        menu.addItem(2, "Clear MIDI Mapping");
    if (learn.isActive()) {
        menu.addSeparator();
        menu.addItem(3, "Stop MIDI Learn");
    }

    auto cb = statusCb;
    menu.showMenuAsync(PopupMenu::Options().withTargetScreenArea({ e.getScreenX(), e.getScreenY(), 1, 1 }),
        [param, cb](int id) {
            auto& ed = param->getEdit();
            if (id == 1) {
                ed.engine.getMidiLearnState().setActive(true);
                ed.getParameterChangeHandler().parameterChanged(*param, false);
                if (cb) cb("MIDI Learn: turn a MIDI knob -> " + param->getFullName());
            } else if (id == 2) {
                if (ed.getParameterControlMappings().removeParameterMapping(*param))
                    ed.engine.getMidiLearnState().assignmentChanged(te::MidiLearnState::removed);
                if (cb) cb("Cleared MIDI mapping for " + param->getFullName());
            } else if (id == 3) {
                ed.engine.getMidiLearnState().setActive(false);
                if (cb) cb("MIDI Learn OFF");
            }
        });
}

MidiMappingsPanel::MidiMappingsPanel(Session& session, std::function<void()> onChanged)
    : te::MidiLearnState::Listener(session.engine.getMidiLearnState()),
      s(session),
      changed(std::move(onChanged)) {
    setSize(480, 320);

    learnBtn.setClickingTogglesState(true);
    learnBtn.setColour(TextButton::buttonOnColourId, Palette::accent);
    learnBtn.setColour(TextButton::textColourOnId, Palette::bg);
    learnBtn.onClick = [this] {
        s.setMidiLearnActive(learnBtn.getToggleState());
        refresh();
        if (changed) changed();
    };
    removeBtn.onClick = [this] {
        if (!s.edit) return;
        auto& pcm = s.edit->getParameterControlMappings();
        const int row = list.getSelectedRow();
        if (isPositiveAndBelow(row, pcm.getNumControllerIDs())) {
            pcm.removeMapping(row);
            s.engine.getMidiLearnState().assignmentChanged(te::MidiLearnState::removed);
            refresh();
            if (changed) changed();
        }
    };
    clearAllBtn.onClick = [this] {
        s.clearAllMidiMappings();
        refresh();
        if (changed) changed();
    };

    hintLabel.setFont(FontOptions(11.5f));
    hintLabel.setColour(Label::textColourId, Palette::ink.withAlpha(0.75f));

    list.setColour(ListBox::backgroundColourId, Palette::bg);
    list.setRowHeight(24);

    addAndMakeVisible(learnBtn);
    addAndMakeVisible(removeBtn);
    addAndMakeVisible(clearAllBtn);
    addAndMakeVisible(hintLabel);
    addAndMakeVisible(list);
    refresh();
}

MidiMappingsPanel::~MidiMappingsPanel() = default;

void MidiMappingsPanel::refresh() {
    const bool active = s.isMidiLearnActive();
    learnBtn.setToggleState(active, dontSendNotification);
    learnBtn.setButtonText(active ? "MIDI Learn: ON" : "MIDI Learn");
    hintLabel.setText(active
        ? "Move any parameter in MiniDAW, then turn a knob/fader on your MIDI controller."
        : "Right-click any fader/knob for MIDI Learn, or toggle MIDI Learn above.",
        dontSendNotification);
    const int count = s.edit ? s.edit->getParameterControlMappings().getNumControllerIDs() : 0;
    removeBtn.setEnabled(count > 0);
    clearAllBtn.setEnabled(count > 0);
    list.updateContent();
    list.repaint();
}

void MidiMappingsPanel::paint(Graphics& g) {
    g.fillAll(Palette::panel);
}

void MidiMappingsPanel::resized() {
    auto r = getLocalBounds().reduced(10);
    auto top = r.removeFromTop(28);
    learnBtn.setBounds(top.removeFromLeft(126));
    top.removeFromLeft(8);
    removeBtn.setBounds(top.removeFromLeft(84));
    top.removeFromLeft(6);
    clearAllBtn.setBounds(top.removeFromLeft(84));
    r.removeFromTop(6);
    hintLabel.setBounds(r.removeFromTop(20));
    r.removeFromTop(6);
    list.setBounds(r);
}

int MidiMappingsPanel::getNumRows() {
    return s.edit ? s.edit->getParameterControlMappings().getNumControllerIDs() : 0;
}

void MidiMappingsPanel::paintListBoxItem(int row, Graphics& g, int w, int h, bool selected) {
    if (!s.edit) return;
    auto& pcm = s.edit->getParameterControlMappings();
    if (!isPositiveAndBelow(row, pcm.getNumControllerIDs())) return;

    g.fillAll(selected ? Palette::raised.brighter(0.15f) : (row % 2 == 0 ? Palette::bg : Palette::bg.brighter(0.04f)));
    auto textPair = pcm.getTextForRow(row);
    g.setFont(FontOptions(12.0f, Font::bold));
    g.setColour(Palette::accent);
    g.drawText(textPair.first, 8, 0, 120, h, Justification::centredLeft, true);

    g.setFont(FontOptions(12.0f));
    g.setColour(Palette::ink);
    g.drawText(textPair.second, 134, 0, w - 142, h, Justification::centredLeft, true);
}

void MidiMappingsPanel::midiLearnStatusChanged(bool) {
    refresh();
}

void MidiMappingsPanel::midiLearnAssignmentChanged(te::MidiLearnState::ChangeType) {
    refresh();
}

} // namespace minidaw
