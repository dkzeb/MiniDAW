#include "ui/panels/TrackInspectorPanel.h"
#include "engine/Session.h"
#include "ui/theme/Theme.h"

namespace minidaw {

using namespace juce;

TrackInspectorPanel::TrackInspectorPanel(Session& session) : s(session) {
    for (auto* c : std::initializer_list<Component*>{
            &eqBtn, &compBtn, &delayBtn, &reverbBtn, &trackTools, &trackTitle,
            &gain, &pan, &gainLabel, &panLabel, &arm, &monitor, &mute, &solo,
            &inputs, &sourceSelector, &trackName, &addPluginBtn, &pluginViewport })
        addAndMakeVisible(c);

    eqBtn.onClick = [this] { toggleQuickEffect(te::EqualiserPlugin::xmlTypeName); };
    compBtn.onClick = [this] { toggleQuickEffect(te::CompressorPlugin::xmlTypeName); };
    delayBtn.onClick = [this] { toggleQuickEffect(te::DelayPlugin::xmlTypeName); };
    reverbBtn.onClick = [this] { toggleQuickEffect(te::ReverbPlugin::xmlTypeName); };

    addPluginBtn.onClick = [this] { if (onShowPluginMenu) onShowPluginMenu(&addPluginBtn); };
    trackTools.onClick = [this] { if (onShowTrackMenu) onShowTrackMenu(&trackTools); };

    gain.setRange(-60, 12, .1);
    pan.setRange(-1, 1, .01);
    gain.onDragStart = pan.onDragStart = [this] { beginTransaction("Mixer"); };
    gain.onValueChange = [this] {
        if (!syncing)
            if (auto* t = s.track())
                if (auto* v = t->getVolumePlugin()) v->setVolumeDb((float)gain.getValue());
    };
    pan.onValueChange = [this] {
        if (!syncing)
            if (auto* t = s.track())
                if (auto* v = t->getVolumePlugin()) v->setPan((float)pan.getValue());
    };

    trackName.onReturnKey = [this] {
        if (auto* t = s.track()) {
            beginTransaction("Rename track");
            t->setName(trackName.getText());
            if (onRefreshNeeded) onRefreshNeeded();
        }
    };
    trackName.onFocusLost = trackName.onReturnKey;

    mute.onClick = [this] {
        if (auto* t = s.track()) {
            beginTransaction("Track mute");
            t->setMute(mute.getToggleState());
        }
        if (onRefreshNeeded) onRefreshNeeded();
    };
    solo.onClick = [this] {
        if (auto* t = s.track()) {
            beginTransaction("Track solo");
            t->setSolo(solo.getToggleState());
        }
        if (onRefreshNeeded) onRefreshNeeded();
    };
    arm.onClick = [this] {
        if (auto* t = s.track())
            for (auto* in : s.edit->getAllInputDevices())
                if (te::isOnTargetTrack(*in, *t, 0))
                    in->setRecordingEnabled(t->itemID, arm.getToggleState());
        if (onRefreshNeeded) onRefreshNeeded();
    };
    monitor.onClick = [this] {
        if (auto* t = s.track())
            for (auto* in : s.edit->getAllInputDevices())
                if (te::isOnTargetTrack(*in, *t, 0))
                    in->getInputDevice().setMonitorMode(monitor.getToggleState()
                        ? te::InputDevice::MonitorMode::on
                        : te::InputDevice::MonitorMode::off);
    };

    inputs.onChange = [this] { assignInput(); };
    sourceSelector.onChange = [this] {
        if (syncing) return;
        int source = sourceSelector.getSelectedId() - 1;
        if (!isPositiveAndBelow(source, te::getAudioTracks(*s.edit).size())) return;
        if (s.selectedClip) {
            beginTransaction("Route playlist clip");
            if (!s.playlist->route(*s.selectedClip, *te::getAudioTracks(*s.edit)[source])) {
                s.message = "That source cannot play this clip type";
                if (onSyncNeeded) onSyncNeeded();
                return;
            }
        }
        s.selectedTrack = source;
        if (onSyncNeeded) onSyncNeeded();
    };

    pluginViewport.setViewedComponent(&pluginContainer, false);
    pluginViewport.setScrollBarsShown(true, false);
}

void TrackInspectorPanel::beginTransaction(const String& name) {
    if (onTransaction) onTransaction(name);
    else if (s.edit) s.edit->getUndoManager().beginNewTransaction(name);
}

te::Plugin* TrackInspectorPanel::quickEffect(const String& type) {
    if (auto* track = s.track())
        for (auto* plugin : track->pluginList.getPlugins())
            if (plugin->getPluginType() == type) return plugin;
    return nullptr;
}

void TrackInspectorPanel::toggleQuickEffect(const String& type) {
    if (!s.track()) return;
    beginTransaction("Toggle channel effect");
    if (auto* plugin = quickEffect(type)) plugin->setEnabled(!plugin->isEnabled());
    else s.addPlugin(type);
    if (onSyncNeeded) onSyncNeeded();
}

void TrackInspectorPanel::syncQuickEffects() {
    for (auto [button, type] : std::initializer_list<std::pair<TextButton*, const char*>>{
            { &eqBtn, te::EqualiserPlugin::xmlTypeName },
            { &compBtn, te::CompressorPlugin::xmlTypeName },
            { &delayBtn, te::DelayPlugin::xmlTypeName },
            { &reverbBtn, te::ReverbPlugin::xmlTypeName } }) {
        auto* plugin = quickEffect(type);
        button->setEnabled(s.track() != nullptr);
        button->setToggleState(plugin && plugin->isEnabled(), dontSendNotification);
    }
}

void TrackInspectorPanel::assignInput() {
    if (syncing || !s.track()) return;
    beginTransaction("Track input");
    auto* track = s.track();
    int index = inputs.getSelectedId() - 2;
    auto devices = s.edit->getAllInputDevices();
    for (auto* in : devices)
        if (te::isOnTargetTrack(*in, *track, 0)) {
            auto result = in->removeTarget(track->itemID, &s.edit->getUndoManager());
            ignoreUnused(result);
        }
    if (isPositiveAndBelow(index, devices.size())) {
        auto* in = devices[index];
        auto result = in->setTarget(track->itemID, false, &s.edit->getUndoManager(), 0);
        if (!result) s.message = String(result.error());
        else {
            in->setRecordingEnabled(track->itemID, true);
            s.message = "Input assigned; track armed";
        }
    }
    if (onSyncNeeded) onSyncNeeded();
}

void TrackInspectorPanel::clearPlugins() {
    pluginButtons.clear();
    bypassButtons.clear();
    removeButtons.clear();
}

void TrackInspectorPanel::sync() {
    syncing = true;
    if (auto* t = s.track()) {
        trackTitle.setText("CHANNEL " + String(s.selectedTrack + 1), dontSendNotification);
        sourceSelector.clear(dontSendNotification);
        auto sources = te::getAudioTracks(*s.edit);
        for (int i = 0; i < sources.size(); ++i)
            sourceSelector.addItem(String(i + 1) + "  " + sources[i]->getName(), i + 1);
        sourceSelector.setSelectedId(s.selectedTrack + 1, dontSendNotification);
        trackName.setText(t->getName(), false);
        mute.setToggleState(t->isMuted(false), dontSendNotification);
        solo.setToggleState(t->isSolo(false), dontSendNotification);
        if (auto* v = t->getVolumePlugin()) {
            gain.setValue(v->getVolumeDb(), dontSendNotification);
            pan.setValue(v->getPan(), dontSendNotification);
        }
        inputs.clear(dontSendNotification);
        inputs.addItem("No input", 1);
        int id = 2, current = 1;
        bool armed = false, mon = false;
        for (auto* in : s.edit->getAllInputDevices()) {
            inputs.addItem(in->getInputDevice().getName(), id);
            if (te::isOnTargetTrack(*in, *t, 0)) {
                current = id;
                armed = in->isRecordingEnabled(t->itemID);
                mon = (in->getInputDevice().getMonitorMode() != te::InputDevice::MonitorMode::off);
            }
            ++id;
        }
        inputs.setSelectedId(current, dontSendNotification);
        arm.setToggleState(armed, dontSendNotification);
        monitor.setToggleState(mon, dontSendNotification);

        clearPlugins();
        for (te::Plugin::Ptr p : t->pluginList.getPlugins()) {
            if (p.get() == t->getVolumePlugin() || p.get() == t->getLevelMeterPlugin()) continue;
            auto* b = pluginButtons.add(new TextButton(p->getName()));
            pluginContainer.addAndMakeVisible(b);
            b->setTooltip("Click: editor. Shift-click: reorder insert.");
            b->onClick = [this, p] {
                if (!ModifierKeys::getCurrentModifiers().isShiftDown()) {
                    if (onOpenPlugin) onOpenPlugin(p);
                    return;
                }
                PopupMenu menu;
                menu.addItem(1, "Move earlier");
                menu.addItem(2, "Move later");
                if (Session::supportsLocalPreset(p->getPluginType()))
                    menu.addItem(3, "Save local preset...");
                auto state = s.edit->state;
                menu.showMenuAsync(PopupMenu::Options(), [safe = SafePointer<TrackInspectorPanel>(this), p, state](int choice) {
                    if (!safe || !choice || safe->s.edit->state != state) return;
                    if (choice == 3) {
                        if (safe->onSaveLocalPreset) safe->onSaveLocalPreset(*p);
                        return;
                    }
                    auto parent = p->state.getParent();
                    if (!parent.isValid()) return;
                    auto index = parent.indexOf(p->state);
                    auto dest = jlimit(0, parent.getNumChildren() - 1, index + (choice == 1 ? -1 : 1));
                    safe->beginTransaction("Reorder insert");
                    parent.moveChild(index, dest, &safe->s.edit->getUndoManager());
                    if (safe->onSyncNeeded) safe->onSyncNeeded();
                });
            };
            auto* toggle = bypassButtons.add(new ToggleButton());
            toggle->setToggleState(p->isEnabled(), dontSendNotification);
            pluginContainer.addAndMakeVisible(toggle);
            toggle->setTooltip("Enable / bypass plugin");
            toggle->onClick = [this, p, toggle] {
                p->setEnabled(toggle->getToggleState());
                syncQuickEffects();
            };
            auto* remove = removeButtons.add(new TextButton("x"));
            pluginContainer.addAndMakeVisible(remove);
            remove->onClick = [this, p] {
                if (onCloseEditors) onCloseEditors();
                p->deleteFromParent();
                MessageManager::callAsync([safe = SafePointer<TrackInspectorPanel>(this)] {
                    if (safe && safe->onSyncNeeded) safe->onSyncNeeded();
                });
            };
        }
    }
    syncQuickEffects();
    syncing = false;
    resized();
}

void TrackInspectorPanel::paint(Graphics& g) {
    auto body = getLocalBounds().toFloat().reduced(.5f);
    g.setColour(Palette::panel);
    g.fillRoundedRectangle(body, 6.0f);
    g.setColour(Palette::border);
    g.drawRoundedRectangle(body, 6.0f, 1.0f);
    g.drawHorizontalLine(28, 1.0f, body.getRight());
    g.setColour(Palette::accent);
    g.setFont(FontOptions(12.0f, Font::bold));
    g.drawText("Track Inspector", 12, 2, 130, 24, Justification::centredLeft);
    g.setColour(Palette::ink.withAlpha(.55f));
    g.setFont(10.0f);
    g.drawText("INSERTS", getWidth() / 2 + 12, 2, 140, 24, Justification::centredLeft);
}

void TrackInspectorPanel::resized() {
    constexpr int mainX = 0, inspY = 0;
    const int mainW = getWidth();
    int col1 = mainX + 12, colW = jmax(180, mainW / 2 - 24), col2 = mainX + mainW / 2 + 12;
    trackTitle.setBounds(mainX + 140, inspY + 3, jmax(80, colW - 130), 22);
    sourceSelector.setBounds(col1, inspY + 34, colW / 2 - 4, 24);
    trackName.setBounds(col1 + colW / 2 + 2, inspY + 34, colW / 2 - 4, 24);
    inputs.setBounds(col1, inspY + 64, colW - 36, 24);
    trackTools.setBounds(col1 + colW - 32, inspY + 64, 30, 24);
    int bw = (colW - 18) / 4;
    arm.setBounds(col1, inspY + 94, bw, 24);
    monitor.setBounds(col1 + bw + 6, inspY + 94, bw, 24);
    mute.setBounds(col1 + (bw + 6) * 2, inspY + 94, bw, 24);
    solo.setBounds(col1 + (bw + 6) * 3, inspY + 94, bw, 24);
    gainLabel.setBounds(col1, inspY + 124, 54, 22);
    gain.setBounds(col1 + 54, inspY + 124, colW - 54, 22);
    panLabel.setBounds(col1, inspY + 148, 54, 22);
    pan.setBounds(col1 + 54, inspY + 148, colW - 54, 22);

    int qx = col2, qw = jmax(80, mainW / 2 - 24);
    int fxW = jmin(110, qw / 3);
    eqBtn.setBounds(qx, inspY + 34, fxW, 24);
    compBtn.setBounds(qx, inspY + 64, fxW, 24);
    delayBtn.setBounds(qx, inspY + 94, fxW, 24);
    reverbBtn.setBounds(qx, inspY + 124, fxW, 24);
    int px = qx + fxW + 10, pw = jmax(120, qw - fxW - 10);
    addPluginBtn.setBounds(px, inspY + 34, pw, 24);
    pluginViewport.setBounds(px, inspY + 64, pw, jmax(0, getHeight() - 72));
    pluginContainer.setSize(jmax(100, pw - 16), jmax(pluginViewport.getHeight(), pluginButtons.size() * 32));
    for (int i = 0; i < pluginButtons.size(); ++i) {
        bypassButtons[i]->setBounds(0, i * 32, 26, 26);
        pluginButtons[i]->setBounds(30, i * 32, jmax(40, pw - 78), 26);
        removeButtons[i]->setBounds(jmax(72, pw - 44), i * 32, 26, 26);
    }
}

} // namespace minidaw
