#include "ui/panels/Mixer.h"
#include "engine/Session.h"
#include "ui/theme/Theme.h"

namespace minidaw {

using namespace juce;

Colour Mixer::groupColour(const String& groupName) {
    if (groupName.isEmpty()) return Palette::accent;
    if (groupName.equalsIgnoreCase("Drums")) return Colour(0xffe07b42);
    if (groupName.equalsIgnoreCase("Bass")) return Colour(0xff7e6ce0);
    if (groupName.equalsIgnoreCase("Keys") || groupName.equalsIgnoreCase("Synths") || groupName.equalsIgnoreCase("Keys / Synths"))
        return Colour(0xff42b8e0);
    if (groupName.equalsIgnoreCase("Vocals")) return Colour(0xffe05a9a);
    if (groupName.equalsIgnoreCase("Guitars")) return Colour(0xff67c96e);
    if (groupName.equalsIgnoreCase("FX") || groupName.equalsIgnoreCase("Send")) return Colour(0xffe0b242);
    const int h = std::abs(groupName.hashCode()) % 6;
    return Palette::channelColour(h);
}

ChannelStrip::ChannelStrip(te::AudioTrack* t, te::VolumeAndPanPlugin::Ptr v,
                           ReferenceCountedObjectPtr<te::LevelMeterPlugin> m,
                           Colour colour, const String& groupName,
                           const String& routeBadge, int insertCount,
                           bool isSelected, bool isCatchingMidi, const String& midiDeviceName,
                           std::vector<SendSlot> sends,
                           std::function<void()> selectedCb,
                           std::function<void(Component*)> menuCb,
                           std::function<void(bool)> toggleCatchMidiCb,
                           std::function<void(Component*)> catchMidiMenuCb)
    : track(t), volume(v), meter(m), sendSlots(std::move(sends)), stripColour(colour), groupText(groupName),
      selectedStrip(isSelected), onSelected(std::move(selectedCb)), onMenu(std::move(menuCb)),
      onToggleCatchMidi(std::move(toggleCatchMidiCb)), onCatchMidiMenu(std::move(catchMidiMenuCb)) {
    for (auto* c : std::initializer_list<Component*>{ &name, &routeLabel, &fader, &pan, &select, &options, &mute, &solo, &catchMidi })
        addAndMakeVisible(c);

    name.setText(t ? t->getName() : "MASTER", dontSendNotification);
    name.setFont(FontOptions(11.5f, Font::bold));
    name.setInterceptsMouseClicks(false, false);

    routeLabel.setText(routeBadge, dontSendNotification);
    routeLabel.setFont(FontOptions(9.5f));
    routeLabel.setColour(Label::textColourId, Palette::ink.withAlpha(0.62f));
    routeLabel.setJustificationType(Justification::centredLeft);
    routeLabel.setInterceptsMouseClicks(false, false);

    select.setButtonText(insertCount > 0 ? "FX (" + String(insertCount) + ")" : "Inserts");
    fader.setRange(-60, 12, .1);
    fader.setDoubleClickReturnValue(true, 0.0);
    fader.setValue(v ? v->getVolumeDb() : 0.0, dontSendNotification);
    fader.onDragStart = [this] { if (volume) volume->edit.getUndoManager().beginNewTransaction("Mixer fader"); };
    fader.onValueChange = [this] { if (volume) volume->setVolumeDb((float)fader.getValue()); };
    fader.addMouseListener(midiLearnListeners.add(new MidiLearnMouseListener(
        [vol = volume]() -> te::AutomatableParameter::Ptr { return vol ? vol->volParam : nullptr; })), false);

    pan.setRange(-1, 1, .01);
    pan.setDoubleClickReturnValue(true, 0.0);
    pan.setValue(v ? v->getPan() : 0.0, dontSendNotification);
    pan.onValueChange = [this] { if (volume) volume->setPan((float)pan.getValue()); };
    pan.setTooltip("Channel pan (double-click to center, right-click for MIDI Learn)");
    pan.addMouseListener(midiLearnListeners.add(new MidiLearnMouseListener(
        [vol = volume]() -> te::AutomatableParameter::Ptr { return vol ? vol->panParam : nullptr; })), false);

    select.onClick = [this] { if (auto fn = onSelected) fn(); };
    select.setEnabled(true); // Master is selectable for Master inserts too
    options.onClick = [this] { if (auto fn = onMenu) fn(&options); };
    options.setVisible(t != nullptr);
    mute.setEnabled(t != nullptr);
    solo.setEnabled(t != nullptr);
    catchMidi.setEnabled(t != nullptr);
    catchMidi.setVisible(t != nullptr);
    catchMidi.setToggleState(isCatchingMidi, dontSendNotification);
    catchMidi.setTooltip(isCatchingMidi && midiDeviceName.isNotEmpty()
        ? ("Catch MIDI ON (" + midiDeviceName + ") - click to turn off, right-click to choose port")
        : "Catch MIDI input on this channel (right-click to choose MIDI port)");
    catchMidi.onClick = [this] { if (auto fn = onToggleCatchMidi) fn(catchMidi.getToggleState()); };
    catchMidi.onRightClick = [this] { if (auto fn = onCatchMidiMenu) fn(&catchMidi); };
    mute.onClick = [this] { if (track) track->setMute(mute.getToggleState()); };
    solo.onClick = [this] { if (track) track->setSolo(solo.getToggleState()); };
    if (track) {
        mute.setToggleState(track->isMuted(false), dontSendNotification);
        solo.setToggleState(track->isSolo(false), dontSendNotification);
    }

    const int maxKnobs = jmin(3, (int)sendSlots.size());
    for (int i = 0; i < maxKnobs; ++i) {
        auto* k = sendKnobs.add(new Slider(Slider::RotaryHorizontalVerticalDrag, Slider::NoTextBox));
        k->setRange(-60.0, 6.0, 0.2);
        k->setDoubleClickReturnValue(true, -12.0);
        auto plug = sendSlots[(size_t)i].plugin;
        const String lbl = sendSlots[(size_t)i].label;
        k->setValue(plug ? plug->getGainDb() : -12.0, dontSendNotification);
        k->setTooltip("Send to " + lbl + ": " + String(plug ? plug->getGainDb() : -12.0f, 1) + " dB (double-click -12 dB)");
        k->onDragStart = [plug] { if (plug) plug->edit.getUndoManager().beginNewTransaction("Send level"); };
        k->onValueChange = [k, plug, lbl] {
            if (plug) {
                plug->setGainDb((float)k->getValue());
                k->setTooltip("Send to " + lbl + ": " + String(k->getValue(), 1) + " dB");
            }
        };
        k->addMouseListener(midiLearnListeners.add(new MidiLearnMouseListener(
            [plug]() -> te::AutomatableParameter::Ptr { return plug ? plug->gain : nullptr; })), false);
        addAndMakeVisible(k);
    }
    if (meter) meter->measurer.addClient(meterClient);
}

ChannelStrip::~ChannelStrip() {
    if (meter) meter->measurer.removeClient(meterClient);
}

void ChannelStrip::updateMeter(float master) {
    level = meter ? meterClient.getAndClearAudioLevel(0).dB : track ? -100.0f : master;
    repaint(78, 121, 15, 84);
    if (volume && !fader.isMouseButtonDown()) fader.setValue(volume->getVolumeDb(), dontSendNotification);
    if (volume && !pan.isMouseButtonDown()) pan.setValue(volume->getPan(), dontSendNotification);
}

void ChannelStrip::mouseUp(const MouseEvent& e) {
    if (e.mods.isPopupMenu() && track) {
        if (auto fn = onMenu) fn(this);
        return;
    }
    if (auto fn = onSelected) fn();
}

void ChannelStrip::paint(Graphics& g) {
    auto card = getLocalBounds().toFloat().reduced(.5f);
    g.setColour(track ? (selectedStrip ? Palette::raised : Palette::panel) : Colour(0xff18222a));
    g.fillRoundedRectangle(card, 6.0f);
    g.setColour(selectedStrip ? Palette::accent.withAlpha(0.85f) : Palette::border);
    g.drawRoundedRectangle(card, 6.0f, selectedStrip ? 1.4f : 1.0f);

    // Top group / identity bar
    if (groupText.isNotEmpty()) {
        const auto gc = Mixer::groupColour(groupText);
        g.setColour(gc.withAlpha(0.28f));
        g.fillRoundedRectangle(4.0f, 4.0f, getWidth() - 8.0f, 15.0f, 3.0f);
        g.setColour(gc);
        g.setFont(FontOptions(9.0f, Font::bold));
        g.drawText(groupText.toUpperCase(), 6, 4, getWidth() - 12, 15, Justification::centred);
    } else {
        g.setColour(stripColour);
        g.fillRoundedRectangle(6.0f, 7.0f, getWidth() - 12.0f, 3.5f, 1.5f);
    }

    g.setFont(9.0f);
    g.setColour(Palette::ink.withAlpha(.54f));
    g.drawText("L", 24, 96, 12, 14, Justification::centred);
    g.drawText("R", 64, 96, 12, 14, Justification::centred);
    const int marks[] { 0, -12, -24, -36, -60 };
    for (int db : marks) {
        const int y = 123 - db * 78 / 60;
        g.drawText(String(db), 7, y - 5, 23, 11, Justification::centredRight);
        g.drawHorizontalLine(y, 32, 36);
    }

    g.setColour(Palette::recessed);
    g.fillRoundedRectangle(79.0f, 123.0f, 12.0f, 78.0f, 2.0f);
    auto h = 78.0f * jlimit(0.0f, 1.0f, (level + 60.0f) / 60.0f);
    if (h > 0) {
        g.setColour(level > 0 ? Colours::salmon : Palette::accent);
        g.fillRoundedRectangle(81.0f, 201.0f - h, 8.0f, h, 1.0f);
    }
}

void ChannelStrip::resized() {
    name.setBounds(5, 21, 68, 20);
    options.setBounds(75, 21, 24, 19);
    routeLabel.setBounds(6, 41, 90, 14);
    select.setBounds(5, 57, 94, 21);
    pan.setBounds(35, 81, 32, 36);
    fader.setBounds(30, 118, 44, 106);
    if (track != nullptr) {
        mute.setBounds(5, 227, 27, 23);
        solo.setBounds(34, 227, 27, 23);
        catchMidi.setBounds(63, 227, 36, 23);
    } else {
        mute.setBounds(5, 227, 45, 23);
        solo.setBounds(54, 227, 45, 23);
    }
    if (!sendKnobs.isEmpty()) {
        const int n = sendKnobs.size();
        const int kw = jmin(30, (getWidth() - 10) / n);
        const int totalW = n * kw;
        const int startX = (getWidth() - totalW) / 2;
        for (int i = 0; i < n; ++i)
            sendKnobs[i]->setBounds(startX + i * kw, 254, kw, 28);
    }
}

Mixer::Mixer(Session& session) : s(session) {
    addAndMakeVisible(addChannelBtn);
    addAndMakeVisible(addSendBtn);
    addAndMakeVisible(showSourcesBtn);
    addAndMakeVisible(infoLabel);
    addAndMakeVisible(centerView);
    centerView.setViewedComponent(&centerChannels, false);
    centerView.setScrollBarsShown(false, true);

    addChannelBtn.setTooltip("Add a new empty mixer insert channel");
    addChannelBtn.onClick = [this] {
        if (!s.edit) return;
        s.edit->getUndoManager().beginNewTransaction("Add mixer channel");
        s.addMixerChannel();
        rebuild();
        if (onChanged) onChanged();
    };

    addSendBtn.setTooltip("Add a new Send / Return bus (docked right)");
    addSendBtn.onClick = [this] {
        if (!s.edit) return;
        s.edit->getUndoManager().beginNewTransaction("Add send channel");
        s.addSendChannel();
        rebuild();
        if (onChanged) onChanged();
    };

    showSourcesBtn.setTooltip("Also show raw audio/instrument source tracks alongside mixer channels");
    showSourcesBtn.setToggleState(false, dontSendNotification);
    showSourcesBtn.onClick = [this] { rebuild(); };

    infoLabel.setFont(FontOptions(10.5f));
    infoLabel.setColour(Label::textColourId, Palette::ink.withAlpha(0.6f));
    infoLabel.setJustificationType(Justification::centredRight);
}

void Mixer::clear() {
    leftStrips.clear();
    centerStrips.clear();
    rightStrips.clear();
}

ChannelStrip* Mixer::createStripFor(te::AudioTrack* t, int trackIndex) {
    const bool isSend = Session::isSendChannel(t);
    const String grp = Session::mixerGroup(*t);
    const String displayGrp = grp.isNotEmpty() ? grp : (isSend ? "SEND" : String());
    Colour col = displayGrp.isNotEmpty() ? groupColour(displayGrp) : Palette::channelColour(trackIndex);

    String badge;
    if (Session::isMixerChannel(t)) {
        const int srcCount = s.assignedSourceCount(*t);
        auto* dest = t->getOutput().getDestinationTrack();
        if (dest) badge = "-> " + dest->getName();
        else if (isSend) badge = "Send -> M";
        else badge = srcCount > 0 ? String(srcCount) + " src -> M" : "Empty -> M";
    } else {
        auto* dest = t->getOutput().getDestinationTrack();
        badge = dest ? "-> " + dest->getName() : "-> Master";
    }

    int fxCount = 0;
    std::vector<ChannelStrip::SendSlot> sendSlots;
    for (auto* p : t->pluginList.getPlugins()) {
        if (auto* auxSend = dynamic_cast<te::AuxSendPlugin*>(p)) {
            String destName = "Bus " + String(auxSend->busNumber.get() + 1);
            for (auto* other : te::getAudioTracks(*s.edit))
                for (auto* op : other->pluginList.getPlugins())
                    if (auto* ret = dynamic_cast<te::AuxReturnPlugin*>(op); ret && ret->busNumber.get() == auxSend->busNumber.get())
                        destName = other->getName();
            sendSlots.push_back({ juce::ReferenceCountedObjectPtr<te::AuxSendPlugin>(auxSend), destName });
            continue;
        }
        if (p != t->getVolumePlugin() && p != t->getLevelMeterPlugin()
            && !dynamic_cast<te::AuxReturnPlugin*>(p)
            && p->getPluginType() != "minidawSpectrumTap")
            ++fxCount;
    }

    return new ChannelStrip(
        t, t->getVolumePlugin(), t->getLevelMeterPlugin(),
        col, displayGrp, badge, fxCount,
        !s.masterSelected && s.selectedTrack == trackIndex,
        s.isCatchingMidi(*t),
        s.catchMidiDeviceName(*t),
        std::move(sendSlots),
        [this, trackIndex] {
            auto* self = this;
            self->s.masterSelected = false;
            self->s.selectedTrack = trackIndex;
            if (self->selected) self->selected();
            else self->rebuild();
        },
        [this, trackPtr = te::AudioTrack::Ptr(t), trackIndex](Component* anchor) {
            auto* self = this;
            auto tr = trackPtr;
            const int idx = trackIndex;
            const auto screenArea = anchor ? anchor->getScreenBounds() : Rectangle<int>();
            self->s.masterSelected = false;
            self->s.selectedTrack = idx;
            if (self->selected) self->selected();
            if (tr) self->showStripMenu(*tr, idx, screenArea);
        },
        [this, trackPtr = te::AudioTrack::Ptr(t)](bool enabled) {
            auto* self = this;
            auto tr = trackPtr;
            if (!tr || !self->s.edit) return;
            self->s.edit->getUndoManager().beginNewTransaction("Toggle Catch MIDI");
            self->s.setCatchMidi(*tr, enabled);
            if (self->onChanged) self->onChanged();
            else self->rebuild();
        },
        [this, trackPtr = te::AudioTrack::Ptr(t)](Component* anchor) {
            auto* self = this;
            auto tr = trackPtr;
            const auto screenArea = anchor ? anchor->getScreenBounds() : Rectangle<int>();
            if (tr) self->showCatchMidiMenu(*tr, screenArea);
        });
}

void Mixer::showCatchMidiMenu(te::AudioTrack& track, Rectangle<int> anchorScreenArea) {
    if (!s.edit) return;
    PopupMenu menu;
    menu.addSectionHeader("Catch MIDI on " + track.getName());
    auto midiDevs = s.midiInputDevices();
    const bool catching = s.isCatchingMidi(track);
    const String curName = s.catchMidiDeviceName(track);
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
    auto trackId = track.itemID;
    auto opts = PopupMenu::Options();
    if (!anchorScreenArea.isEmpty()) opts = opts.withTargetScreenArea(anchorScreenArea);
    menu.showMenuAsync(opts, [safe = Component::SafePointer<Mixer>(this), editState, trackId, devIds](int id) {
        if (!safe || !id || !safe->s.edit || safe->s.edit->state != editState) return;
        auto* tr = dynamic_cast<te::AudioTrack*>(te::findTrackForID(*safe->s.edit, trackId));
        if (!tr) return;
        safe->s.edit->getUndoManager().beginNewTransaction("Catch MIDI device");
        if (id == 1000) safe->s.setCatchMidi(*tr, false);
        else if (isPositiveAndBelow(id - 1, devIds.size())) safe->s.setCatchMidi(*tr, true, devIds[id - 1]);
        if (safe->onChanged) safe->onChanged();
        else safe->rebuild();
    });
}

void Mixer::rebuild() {
    leftStrips.clear();
    centerStrips.clear();
    rightStrips.clear();
    if (!s.edit) return;

    // 1. MASTER is always pinned furthest to the left (and clickable for Master inserts!)
    int masterFx = 0;
    for (auto* p : s.edit->getMasterPluginList().getPlugins())
        if (p != s.edit->getMasterVolumePlugin() && p->getPluginType() != "minidawSpectrumTap")
            ++masterFx;
    auto* master = leftStrips.add(new ChannelStrip(
        nullptr, s.edit->getMasterVolumePlugin(), nullptr,
        Palette::accent, "MASTER", "Main Out", masterFx, s.masterSelected, false, {}, {},
        [this] {
            auto* self = this;
            self->s.masterSelected = true;
            if (self->selected) self->selected();
            else self->rebuild();
        }));
    addAndMakeVisible(master);

    auto tracks = te::getAudioTracks(*s.edit);
    const bool includeSources = showSourcesBtn.getToggleState();

    // Collect tracks by dock zone; group together within center zone if grouped
    struct Entry { te::AudioTrack* track; int index; String group; };
    std::vector<Entry> leftList, centerList, rightList;
    int insertCount = 0, sendCount = 0;

    for (int i = 0; i < tracks.size(); ++i) {
        auto* t = tracks[i];
        const bool isMixer = Session::isMixerChannel(t);
        if (!isMixer && !includeSources) continue;
        if (Session::isSendChannel(t)) ++sendCount;
        else if (isMixer) ++insertCount;

        const String dock = Session::mixerDock(*t);
        Entry e { t, i, Session::mixerGroup(*t) };
        if (dock == "left") leftList.push_back(e);
        else if (dock == "right") rightList.push_back(e);
        else centerList.push_back(e);
    }

    // Keep grouped channels visually adjacent inside the center zone
    std::stable_sort(centerList.begin(), centerList.end(), [](const Entry& a, const Entry& b) {
        if (a.group.isEmpty() != b.group.isEmpty()) return !a.group.isEmpty();
        return a.group.compareIgnoreCase(b.group) < 0;
    });

    for (auto& e : leftList) {
        auto* strip = leftStrips.add(createStripFor(e.track, e.index));
        addAndMakeVisible(strip);
    }
    for (auto& e : centerList) {
        auto* strip = centerStrips.add(createStripFor(e.track, e.index));
        centerChannels.addAndMakeVisible(strip);
    }
    for (auto& e : rightList) {
        auto* strip = rightStrips.add(createStripFor(e.track, e.index));
        addAndMakeVisible(strip);
    }

    infoLabel.setText(String(insertCount) + " ch  |  " + String(sendCount) + " send  |  Right-click strip: dock / group / route",
                      dontSendNotification);
    resized();
    repaint();
}

void Mixer::showStripMenu(te::AudioTrack& track, int trackIndex, Rectangle<int> anchorScreenArea) {
    PopupMenu m;
    m.addSectionHeader(track.getName());
    m.addItem(1, "Rename channel...");
    m.addSeparator();

    const String curDock = Session::mixerDock(track);
    PopupMenu dockMenu;
    dockMenu.addItem(10, "Dock Left (next to Master)", true, curDock == "left");
    dockMenu.addItem(11, "Center (Scrollable)", true, curDock == "center");
    dockMenu.addItem(12, "Dock Right", true, curDock == "right");
    m.addSubMenu("Dock position", dockMenu);

    const String curGrp = Session::mixerGroup(track);
    PopupMenu grpMenu;
    grpMenu.addItem(20, "None", true, curGrp.isEmpty());
    static constexpr const char* presetGroups[] { "Drums", "Bass", "Keys / Synths", "Vocals", "Guitars", "FX" };
    for (int i = 0; i < 6; ++i)
        grpMenu.addItem(21 + i, presetGroups[i], true, curGrp.equalsIgnoreCase(presetGroups[i]));
    grpMenu.addSeparator();
    grpMenu.addItem(29, "Custom group...");
    if (curGrp.isNotEmpty()) {
        grpMenu.addSeparator();
        grpMenu.addItem(30, "Mute group \"" + curGrp + "\"");
        grpMenu.addItem(31, "Unmute group \"" + curGrp + "\"");
        grpMenu.addItem(32, "Solo group \"" + curGrp + "\"");
    }
    m.addSubMenu("Group", grpMenu);

    // Quick Send to any Send bus
    PopupMenu sendMenu;
    Array<te::AudioTrack*> sends;
    for (auto* t : te::getAudioTracks(*s.edit))
        if (t != &track && Session::isSendChannel(t)) sends.add(t);
    for (int i = 0; i < sends.size(); ++i)
        sendMenu.addItem(100 + i, "Send to " + sends[i]->getName() + " (-12 dB)");
    if (!sends.isEmpty()) sendMenu.addSeparator();
    sendMenu.addItem(199, "+ Create new Send bus & route");
    m.addSubMenu("Send to", sendMenu);

    // Quick Output routing to Master or another Mixer channel
    PopupMenu routeMenu;
    auto* curDest = track.getOutput().getDestinationTrack();
    routeMenu.addItem(200, "Master (Direct)", true, curDest == nullptr);
    Array<te::AudioTrack*> targets;
    for (auto* t : s.mixerChannels())
        if (t != &track && !t->getOutput().feedsInto(&track))
            targets.add(t);
    for (int i = 0; i < targets.size(); ++i)
        routeMenu.addItem(201 + i, "Channel: " + targets[i]->getName(), true, curDest == targets[i]);
    m.addSubMenu("Route output to", routeMenu);

    m.addSeparator();
    m.addItem(40, "Track & insert tools...");
    if (te::getAudioTracks(*s.edit).size() > 1)
        m.addItem(41, "Delete channel");

    auto state = s.edit->state;
    auto options = PopupMenu::Options();
    if (!anchorScreenArea.isEmpty()) options = options.withTargetScreenArea(anchorScreenArea);
    m.showMenuAsync(options, [safe = SafePointer<Mixer>(this), state, trackPtr = te::AudioTrack::Ptr(&track), trackIndex, sends, targets](int id) {
        if (!safe || !id || !safe->s.edit || safe->s.edit->state != state || !trackPtr) return;
        auto* um = &safe->s.edit->getUndoManager();
        if (id == 1) {
            safe->renameTrackDialog(*trackPtr);
            return;
        }
        if (id >= 10 && id <= 12) {
            um->beginNewTransaction("Dock mixer channel");
            Session::setMixerDock(*trackPtr, id == 10 ? "left" : id == 12 ? "right" : "center", um);
            safe->rebuild();
            if (safe->onChanged) safe->onChanged();
            return;
        }
        if (id == 20 || (id >= 21 && id <= 26)) {
            static constexpr const char* presetGroups[] { "Drums", "Bass", "Keys / Synths", "Vocals", "Guitars", "FX" };
            um->beginNewTransaction("Set mixer channel group");
            Session::setMixerGroup(*trackPtr, id == 20 ? String() : String(presetGroups[id - 21]), um);
            safe->rebuild();
            if (safe->onChanged) safe->onChanged();
            return;
        }
        if (id == 29) {
            safe->customGroupDialog(*trackPtr);
            return;
        }
        if (id >= 30 && id <= 32) {
            const String grp = Session::mixerGroup(*trackPtr);
            um->beginNewTransaction("Mixer group mute/solo");
            for (auto* t : te::getAudioTracks(*safe->s.edit)) {
                if (Session::mixerGroup(*t).equalsIgnoreCase(grp)) {
                    if (id == 30) t->setMute(true);
                    else if (id == 31) t->setMute(false);
                    else if (id == 32) t->setSolo(!t->isSolo(false));
                }
            }
            safe->rebuild();
            if (safe->onChanged) safe->onChanged();
            return;
        }
        if (id >= 100 && id < 199 && isPositiveAndBelow(id - 100, sends.size())) {
            um->beginNewTransaction("Route channel to send");
            safe->s.routeSend(*trackPtr, *sends[id - 100], -12.0f);
            safe->s.message = "Routed " + trackPtr->getName() + " -> " + sends[id - 100]->getName();
            safe->rebuild();
            if (safe->onChanged) safe->onChanged();
            return;
        }
        if (id == 199) {
            um->beginNewTransaction("Create send and route");
            if (auto* sendCh = safe->s.addSendChannel()) {
                safe->s.routeSend(*trackPtr, *sendCh, -12.0f);
                safe->s.selectedTrack = trackIndex;
                safe->s.message = "Created " + sendCh->getName() + " and routed " + trackPtr->getName();
            }
            safe->rebuild();
            if (safe->onChanged) safe->onChanged();
            return;
        }
        if (id == 200) {
            um->beginNewTransaction("Route output to Master");
            safe->s.assignToMixerChannel(*trackPtr, nullptr);
            safe->rebuild();
            if (safe->onChanged) safe->onChanged();
            return;
        }
        if (id >= 201 && isPositiveAndBelow(id - 201, targets.size())) {
            um->beginNewTransaction("Route output to mixer channel");
            safe->s.assignToMixerChannel(*trackPtr, targets[id - 201]);
            safe->rebuild();
            if (safe->onChanged) safe->onChanged();
            return;
        }
        if (id == 40) {
            if (safe->contextMenu) safe->contextMenu();
            return;
        }
        if (id == 41) {
            um->beginNewTransaction("Delete mixer channel");
            safe->s.edit->deleteTrack(trackPtr.get());
            safe->s.selectedTrack = jlimit(0, jmax(0, te::getAudioTracks(*safe->s.edit).size() - 1), safe->s.selectedTrack);
            safe->rebuild();
            if (safe->onChanged) safe->onChanged();
        }
    });
}

void Mixer::renameTrackDialog(te::AudioTrack& track) {
    auto* dialog = new AlertWindow("Rename mixer channel", {}, MessageBoxIconType::NoIcon);
    dialog->addTextEditor("name", track.getName());
    dialog->addButton("Rename", 1);
    dialog->addButton("Cancel", 0);
    auto state = s.edit->state;
    dialog->enterModalState(true, ModalCallbackFunction::create(
        [safe = SafePointer<Mixer>(this), dialog, trackPtr = te::AudioTrack::Ptr(&track), state](int res) {
            if (safe && res == 1 && safe->s.edit && safe->s.edit->state == state && trackPtr) {
                const auto name = dialog->getTextEditorContents("name").trim();
                if (name.isNotEmpty()) {
                    safe->s.edit->getUndoManager().beginNewTransaction("Rename mixer channel");
                    trackPtr->setName(name);
                    safe->rebuild();
                    if (safe->onChanged) safe->onChanged();
                }
            }
        }), true);
}

void Mixer::customGroupDialog(te::AudioTrack& track) {
    auto* dialog = new AlertWindow("Channel group", "Enter a group name (leave empty to ungroup):", MessageBoxIconType::NoIcon);
    dialog->addTextEditor("group", Session::mixerGroup(track));
    dialog->addButton("Apply", 1);
    dialog->addButton("Cancel", 0);
    auto state = s.edit->state;
    dialog->enterModalState(true, ModalCallbackFunction::create(
        [safe = SafePointer<Mixer>(this), dialog, trackPtr = te::AudioTrack::Ptr(&track), state](int res) {
            if (safe && res == 1 && safe->s.edit && safe->s.edit->state == state && trackPtr) {
                safe->s.edit->getUndoManager().beginNewTransaction("Set mixer channel group");
                Session::setMixerGroup(*trackPtr, dialog->getTextEditorContents("group"), &safe->s.edit->getUndoManager());
                safe->rebuild();
                if (safe->onChanged) safe->onChanged();
            }
        }), true);
}

void Mixer::updateMeters(float master) {
    if (!isShowing()) return;
    for (auto* strip : leftStrips) strip->updateMeter(master);
    for (auto* strip : rightStrips) strip->updateMeter(master);
    const auto viewArea = centerView.getViewArea();
    for (auto* strip : centerStrips)
        if (strip->getBounds().intersects(viewArea))
            strip->updateMeter(master);
}

void Mixer::paint(Graphics& g) {
    g.fillAll(Palette::bg);
    g.setColour(Palette::panel);
    g.fillRect(0, 0, getWidth(), 32);
    g.setColour(Palette::border);
    g.drawHorizontalLine(31, 0.0f, (float)getWidth());

    const int top = 38;
    const int bottom = getHeight() - 8;
    if (leftZoneWidth > 0) {
        g.setColour(Palette::accent.withAlpha(0.35f));
        g.drawVerticalLine(8 + leftZoneWidth + 3, (float)top, (float)bottom);
    }
    if (rightZoneWidth > 0) {
        g.setColour(Palette::accent.withAlpha(0.35f));
        g.drawVerticalLine(getWidth() - 8 - rightZoneWidth - 4, (float)top, (float)bottom);
    }
}

void Mixer::resized() {
    const int pad = 8;
    const int stripW = 104;
    const int stripStep = 108;
    const int stripH = 286;
    const int topY = 38;

    addChannelBtn.setBounds(8, 4, 82, 24);
    addSendBtn.setBounds(94, 4, 68, 24);
    showSourcesBtn.setBounds(168, 4, 112, 24);
    infoLabel.setBounds(284, 4, jmax(60, getWidth() - 294), 24);

    // Pinned Left zone (Master + left-docked channels)
    leftZoneWidth = leftStrips.isEmpty() ? 0 : leftStrips.size() * stripStep - 4;
    for (int i = 0; i < leftStrips.size(); ++i)
        leftStrips[i]->setBounds(pad + i * stripStep, topY, stripW, stripH);

    // Pinned Right zone (right-docked channels & sends)
    rightZoneWidth = rightStrips.isEmpty() ? 0 : rightStrips.size() * stripStep - 4;
    const int rightStartX = getWidth() - pad - rightZoneWidth;
    for (int i = 0; i < rightStrips.size(); ++i)
        rightStrips[i]->setBounds(rightStartX + i * stripStep, topY, stripW, stripH);

    // Center scrollable zone
    const int centerX = pad + leftZoneWidth + (leftZoneWidth > 0 ? 10 : 0);
    const int centerR = rightZoneWidth > 0 ? (rightStartX - 10) : (getWidth() - pad);
    const int centerW = jmax(60, centerR - centerX);
    const int centerH = jmax(stripH + 14, getHeight() - topY - 4);
    centerView.setBounds(centerX, topY, centerW, centerH);

    const int contentW = jmax(centerW, centerStrips.size() * stripStep);
    centerChannels.setSize(contentW, stripH);
    for (int i = 0; i < centerStrips.size(); ++i)
        centerStrips[i]->setBounds(i * stripStep, 0, stripW, stripH);
}

} // namespace minidaw
