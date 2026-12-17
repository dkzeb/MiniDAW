#include "engine/Session.h"
#include "engine/EngineBehaviours.h"
#include "core/TimeUtils.h"

#include <utility>
#include <vector>

namespace minidaw {

using namespace juce;

Session::Session(bool offline)
    : engine(std::make_unique<MiniDAWProperties>(),
             std::make_unique<NativeUIBehaviour>(offline),
             std::make_unique<DeviceBehaviour>(offline)) {
    // MiniDAW does not expose retrospective recording; disable the 30s per-input
    // ring buffers so high-channel virtual devices (e.g. PipeWire ALSA 128ch) stay bounded.
    engine.getPropertyStorage().setProperty(te::SettingID::retrospectiveRecord, 0);
    if (!offline) {
        auto& dm = engine.getDeviceManager();
        dm.initialise(2, 2);
        auto& properties = engine.getPropertyStorage().getPropertiesFile();
        if (!properties.getBoolValue("outputsConfigured", false)) {
            for (int i = 1; i < dm.getNumWaveOutDevices(); ++i)
                if (auto* output = dm.getWaveOutDevice(i))
                    dm.setDeviceEnabled(*output, false);
            for (int i = 1; i < dm.getNumWaveInDevices(); ++i)
                if (auto* input = dm.getWaveInDevice(i))
                    dm.setDeviceEnabled(*input, false);
            auto setup = dm.deviceManager.getAudioDeviceSetup();
            setup.useDefaultOutputChannels = false;
            setup.outputChannels.clear();
            setup.outputChannels.setRange(0, 2, true);
            setup.useDefaultInputChannels = false;
            setup.inputChannels.clear();
            setup.inputChannels.setRange(0, 2, true);
            auto error = dm.deviceManager.setAudioDeviceSetup(setup, true);
            if (error.isNotEmpty()) {
                setup.inputChannels.clear();
                setup.inputChannels.setBit(0, true);
                error = dm.deviceManager.setAudioDeviceSetup(setup, true);
            }
            if (error.isNotEmpty()) message = error;
            properties.setValue("outputsConfigured", true);
        }
        {
            auto setup = dm.deviceManager.getAudioDeviceSetup();
            bool fix = setup.inputChannels.countNumberOfSetBits() == 0;
            if (setup.outputDeviceName.containsIgnoreCase("PipeWire") && !setup.inputDeviceName.containsIgnoreCase("PipeWire")) {
                setup.inputDeviceName = setup.outputDeviceName;
                fix = true;
            }
            if (setup.sampleRate < 44100.0) {
                setup.sampleRate = 48000.0;
                fix = true;
            }
            if (fix) {
                setup.useDefaultInputChannels = false;
                setup.inputChannels.clear();
                setup.inputChannels.setRange(0, 2, true);
                auto error = dm.deviceManager.setAudioDeviceSetup(setup, true);
                if (error.isNotEmpty()) {
                    setup.inputChannels.clear();
                    setup.inputChannels.setBit(0, true);
                    error = dm.deviceManager.setAudioDeviceSetup(setup, true);
                }
                if (error.isNotEmpty() && message.isEmpty()) message = error;
            }
        }
    }
    engine.getPluginManager().setUsesSeparateProcessForScanning(true);
}

te::AudioTrack* Session::track() const {
    if (!edit) return nullptr;
    auto tracks = te::getAudioTracks(*edit);
    return isPositiveAndBelow(selectedTrack, tracks.size()) ? tracks[selectedTrack] : nullptr;
}

bool Session::open(const File& f) {
    if (f.getParentDirectory().createDirectory().failed()) {
        message = "Cannot create project directory";
        return false;
    }
    auto candidate = f.existsAsFile() ? te::loadEditFromFile(engine, f) : te::createEmptyEdit(engine, f);
    if (!candidate) {
        message = "Project could not be opened; previous session preserved";
        return false;
    }
    selectedClip = nullptr;
    selectedAutomation = {};
    playlist.reset();
    if (edit) edit->getTransport().stop(false, false);
    edit = std::move(candidate);
    file = f;
    edit->editFileRetriever = [f] { return f; };
    edit->filePathResolver = [f](const String& path) { return f.getParentDirectory().getChildFile(path); };
    if (!f.existsAsFile() && !save()) return false;
    edit->playInStopEnabled = true;
    selectedTrack = 0;
    selectedLane = 0;
    playlist = std::make_unique<PlaylistModel>(*edit);
    if (te::getAudioTracks(*edit).isEmpty()) addTrack(false);
    enableInputs();
    if (!f.existsAsFile()) edit->getTransport().setLoopRange({ tp(0), tp(8) });
    engine.getPropertyStorage().getPropertiesFile().setValue("lastProject", f.getFullPathName());
    playlist->ensureMediaLanes(nullptr);
    playlist->applyLaneMutes();
    playlist->compileAutomation();
    message = file.getFileNameWithoutExtension();
    return true;
}

bool Session::monoAudioInputs() const {
    return engine.getPropertyStorage().getPropertiesFile().getBoolValue("monoAudioInputs", true);
}

void Session::setMonoAudioInputs(bool mono) {
    engine.getPropertyStorage().getPropertiesFile().setValue("monoAudioInputs", mono);
    enableInputs();
}

void Session::enableInputs() {
    auto& dm = engine.getDeviceManager();
    for (auto& m : dm.getMidiInDevices()) {
        m->setMonitorMode(te::InputDevice::MonitorMode::automatic);
        m->setEnabled(true);
    }
    BigInteger activeInputs;
    if (auto* currentDev = dm.deviceManager.getCurrentAudioDevice())
        activeInputs = currentDev->getActiveInputChannels();
    if (activeInputs.countNumberOfSetBits() == 0)
        activeInputs = dm.deviceManager.getAudioDeviceSetup().inputChannels;
    const bool limitToActive = activeInputs.countNumberOfSetBits() > 0;
    auto isDeviceActive = [&](const te::WaveInputDevice& w) {
        if (w.isTrackDevice() || !limitToActive) return true;
        for (const auto& ch : w.getChannels())
            if (activeInputs[ch.indexInDevice]) return true;
        return false;
    };
    const bool wantMono = monoAudioInputs();
    for (int i = dm.getNumWaveInDevices(); --i >= 0;) {
        if (auto* w = dm.getWaveInDevice(i)) {
            if (!w->isTrackDevice() && isDeviceActive(*w) && (w->getChannels().getNumChannels() == 2) == wantMono) {
                w->setStereoPair(!wantMono);
                i = jmin(i, dm.getNumWaveInDevices());
            }
        }
    }
    for (int i = 0; i < dm.getNumWaveInDevices(); ++i) {
        if (auto* w = dm.getWaveInDevice(i)) {
            const bool active = isDeviceActive(*w);
            w->setEnabled(active);
            if (active) {
                w->setRecordTriggerDb(-100.0f);
                // No software audio monitoring until explicitly enabled by the user.
                w->setMonitorMode(te::InputDevice::MonitorMode::off);
            }
        }
    }
    edit->getTransport().ensureContextAllocated();
}

void Session::addTrack(bool midi) {
    auto n = te::getAudioTracks(*edit).size();
    edit->ensureNumberOfAudioTracks(n + 1);
    selectedTrack = n;
    track()->setName((midi ? "MIDI " : "Audio ") + String(n + 1));
    if (midi) addPlugin(te::FourOscPlugin::xmlTypeName);
    if (playlist) selectedLane = playlist->sourceLane(*track(), &edit->getUndoManager());
}

void Session::addBus() {
    auto count = te::getAudioTracks(*edit).size();
    edit->ensureNumberOfAudioTracks(count + 1);
    selectedTrack = count;
    track()->setName("Mixer bus " + String(count + 1));
    track()->state.setProperty("minidawRole", "bus", &edit->getUndoManager());
}

void Session::setMeterAt(te::BeatPosition beat, const String& signature) {
    auto& seq = edit->tempoSequence;
    auto& previous = seq.getTimeSigAt(beat);
    if (previous.getStringTimeSig() == signature) return;
    auto& undoMgr = edit->getUndoManager();
    undoMgr.beginNewTransaction("Change time signature");
    if (previous.getStartBeat() == beat) {
        previous.setStringTimeSig(signature);
        return;
    }
    // The engine insertion helper rounds to a quarter note. Preserve exact bar starts.
    auto tree = previous.state.createCopy();
    auto parent = previous.state.getParent();
    tree.setProperty(te::IDs::startBeat, beat.inBeats(), nullptr);
    tree.setProperty(te::IDs::numerator, signature.upToFirstOccurrenceOf("/", false, false).getIntValue(), nullptr);
    tree.setProperty(te::IDs::denominator, signature.fromFirstOccurrenceOf("/", false, false).getIntValue(), nullptr);
    parent.addChild(tree, parent.indexOf(previous.state) + 1, &undoMgr);
}

bool Session::loadLocalPreset(const File& presetFile) {
    if (!edit || !track()) return false;
    return PresetManager::loadLocalPreset(*edit, *track(), presetFile);
}

int Session::scaleKey() const {
    return jlimit(0, 24, (int)edit->state.getProperty("minidawScale", 0));
}

void Session::addPlugin(const String& type, const PluginDescription& desc) {
    if (auto* t = track()) {
        if (auto p = edit->getPluginCache().createNewPlugin(type, desc)) {
            if (auto* external = dynamic_cast<te::ExternalPlugin*>(p.get()); external && !external->getAudioPluginInstance()) {
                message = "Plugin could not be loaded: " + desc.name;
                return;
            }
            if (p->isSynth())
                for (auto* existing : t->pluginList.getPlugins())
                    if (existing->isSynth()) existing->deleteFromParent();
            const int insertIdx = (type == te::FourOscPlugin::xmlTypeName || type == te::SamplerPlugin::xmlTypeName || desc.isInstrument)
                ? 0
                : t->pluginList.indexOf(t->getVolumePlugin());
            t->pluginList.insertPlugin(p, insertIdx, nullptr);
        }
    }
}

double Session::projectLength() const {
    double length = edit->getLength().inSeconds();
    if (playlist)
        for (auto c : playlist->automationClips())
            length = jmax(length, (double)c["start"] + (double)c["length"]);
    return length;
}

bool Session::save() {
    if (playlist) {
        playlist->ensureMediaLanes(nullptr);
        playlist->applyLaneMutes();
        playlist->compileAutomation();
    }
    edit->flushState();
    TemporaryFile temporary(file);
    auto xml = edit->state.createXml();
    bool ok = xml && xml->writeTo(temporary.getFile());
    if (ok && file.existsAsFile())
        ok = file.copyFileTo(file.withFileExtension("tracktionedit.backup"));
    if (ok)
        ok = temporary.overwriteTargetFileWithTemporary();
    if (ok)
        te::EditFileOperations(*edit).deleteTempVersion();
    message = ok ? "Saved: " + file.getFileName() : "ERROR: project could not be saved";
    return ok;
}

bool Session::importFile(const File& source) {
    if (!track() || !source.existsAsFile()) return false;
    auto media = file.getParentDirectory().getChildFile("Media");
    if (media.createDirectory().failed()) {
        message = "Cannot create Media directory";
        return false;
    }
    auto dest = media.getNonexistentChildFile(source.getFileNameWithoutExtension(), source.getFileExtension());
    if (!source.copyFileTo(dest)) {
        message = "Cannot copy media into project";
        return false;
    }
    auto pos = edit->getTransport().getPosition();
    edit->getUndoManager().beginNewTransaction("Import media");
    if (source.hasFileExtension("mid;midi")) {
        ensureMidiSource();
        MidiFile midi;
        FileInputStream stream(dest);
        if (!midi.readFrom(stream)) {
            message = "Invalid MIDI file";
            return false;
        }
        midi.convertTimestampTicksToSeconds();
        auto length = jmax(1.0, midi.getLastTimestamp());
        auto c = track()->insertMIDIClip(source.getFileNameWithoutExtension(), { pos, pos + td(length) }, nullptr);
        if (!c) return false;
        for (int i = 0; i < midi.getNumTracks(); ++i)
            c->getSequence().importMidiSequence(*midi.getTrack(i), edit.get(), tp(0), &edit->getUndoManager());
        selectedClip = c;
    } else {
        ensureAudioSource();
        te::AudioFile af(engine, dest);
        if (!af.isValid()) {
            message = "Unsupported or unreadable audio file";
            return false;
        }
        selectedClip = track()->insertWaveClip(
            source.getFileNameWithoutExtension(), dest,
            { { pos, pos + td(af.getLength()) }, {} }, false);
    }
    if (selectedClip && playlist) {
        playlist->assign(*selectedClip, selectedLane, &edit->getUndoManager());
        selectedAutomation = {};
    }
    message = "Imported " + source.getFileName();
    return selectedClip != nullptr;
}

void Session::ensureMidiSource() {
    auto usable = [](te::AudioTrack* t) {
        if (!t) return false;
        for (auto* p : t->pluginList.getPlugins())
            if (p->isSynth()) return true;
        auto* device = t->getOutput().getOutputDevice(true);
        return device && device->isMidi();
    };
    if (usable(track())) return;
    auto tracks = te::getAudioTracks(*edit);
    for (int i = 0; i < tracks.size(); ++i)
        if (usable(tracks[i])) { selectedTrack = i; return; }
    int lane = selectedLane;
    addTrack(true);
    selectedLane = lane;
}

void Session::ensureAudioSource() {
    auto usable = [](te::AudioTrack* t) {
        if (!t) return false;
        for (auto* p : t->pluginList.getPlugins())
            if (p->isSynth() && !p->takesAudioInput()) return false;
        return true;
    };
    if (usable(track())) return;
    auto tracks = te::getAudioTracks(*edit);
    for (int i = 0; i < tracks.size(); ++i)
        if (usable(tracks[i]) && tracks[i]->state["minidawRole"].toString() != "bus") {
            selectedTrack = i;
            return;
        }
    int lane = selectedLane;
    addTrack(false);
    selectedLane = lane;
}

te::MidiClip* Session::newMidiClip() {
    ensureMidiSource();
    auto pos = edit->getTransport().getPosition();
    auto startBeat = edit->tempoSequence.toBeats(pos);
    auto end = edit->tempoSequence.toTime(startBeat + bd(16));
    auto c = track()->insertMIDIClip("MIDI clip", { pos, end }, nullptr);
    selectedClip = c;
    selectedAutomation = {};
    if (c && playlist) playlist->assign(*c, selectedLane, &edit->getUndoManager());
    return c.get();
}

void Session::undo(bool redo) {
    edit->getUndoManager().beginNewTransaction();
    selectedClip = nullptr;
    selectedAutomation = {};
    std::vector<std::pair<String, ValueTree>> pluginStates;
    for (auto* plugin : te::getAllPlugins(*edit, true))
        pluginStates.emplace_back(plugin->itemID.toString(), plugin->state.createCopy());
    if (redo) edit->getUndoManager().redo();
    else edit->getUndoManager().undo();
    // ValueTree properties are authoritative. Reconcile only the plugins whose
    // state changed; do not overwrite unrelated native-editor changes.
    for (auto* plugin : te::getAllPlugins(*edit, true)) {
        for (auto& before : pluginStates) {
            if (before.first == plugin->itemID.toString() && !plugin->state.isEquivalentTo(before.second)) {
                plugin->restorePluginStateFromValueTree(plugin->state.createCopy());
                break;
            }
        }
    }
    if (playlist) {
        playlist->invalidateAutomation();
        playlist->compileAutomation();
    }
}

} // namespace minidaw
