#include "engine/Session.h"
#include "engine/EngineBehaviours.h"
#include "engine/SpectrumTapPlugin.h"
#include "platform/PluginScanner.h"
#include "core/TimeUtils.h"

#include <atomic>
#include <utility>
#include <vector>

namespace minidaw {

using namespace juce;

String MidiActivitySnapshot::summary() const {
    switch (type) {
        case 1: return MidiMessage::getMidiNoteName(jlimit(0, 127, data1), true, true, 4) + " v" + String(data2);
        case 2: return MidiMessage::getMidiNoteName(jlimit(0, 127, data1), true, true, 4) + " off";
        case 3: return "CC" + String(data1) + " " + String(data2);
        case 4: return "PB " + String(data1);
        case 5: return channel > 0 ? ("Ch " + String(channel)) : "MIDI";
        default: return "MIDI IN";
    }
}

struct Session::MidiActivityMonitor : public te::PhysicalMidiInputDevice::Listener,
                                      public juce::ChangeListener,
                                      private juce::AsyncUpdater {
    Session& owner;
    std::vector<std::weak_ptr<te::PhysicalMidiInputDevice>> attached;
    std::atomic<uint32_t> eventCount { 0 };
    std::atomic<uint32_t> lastEventMs { 0 };
    std::atomic<int> channel { 0 };
    std::atomic<int> type { 0 };
    std::atomic<int> data1 { 0 };
    std::atomic<int> data2 { 0 };

    explicit MidiActivityMonitor(Session& s) : owner(s) {
        owner.engine.getDeviceManager().addChangeListener(this);
    }

    ~MidiActivityMonitor() override {
        cancelPendingUpdate();
        owner.engine.getDeviceManager().removeChangeListener(this);
        detachAll();
    }

    void detachAll() {
        for (auto& w : attached)
            if (auto dev = w.lock())
                dev->removeListener(this);
        attached.clear();
    }

    void attachAll() {
        detachAll();
        auto& dm = owner.engine.getDeviceManager();
        for (auto& m : dm.getMidiInDevices()) {
            if (auto phys = std::dynamic_pointer_cast<te::PhysicalMidiInputDevice>(m)) {
                phys->addListener(this);
                attached.push_back(phys);
            }
        }
    }

    void record(const MidiMessage& msg) {
        if (msg.isMidiClock() || msg.isActiveSense())
            return;

        int t = 5, d1 = 0, d2 = 0;
        if (msg.isNoteOn()) {
            t = 1;
            d1 = msg.getNoteNumber();
            d2 = msg.getVelocity();
        } else if (msg.isNoteOff()) {
            t = 2;
            d1 = msg.getNoteNumber();
            d2 = 0;
        } else if (msg.isController()) {
            t = 3;
            d1 = msg.getControllerNumber();
            d2 = msg.getControllerValue();
        } else if (msg.isPitchWheel()) {
            t = 4;
            d1 = msg.getPitchWheelValue() - 8192;
            d2 = 0;
        }

        channel.store(msg.getChannel(), std::memory_order_relaxed);
        type.store(t, std::memory_order_relaxed);
        data1.store(d1, std::memory_order_relaxed);
        data2.store(d2, std::memory_order_relaxed);
        lastEventMs.store(Time::getMillisecondCounter(), std::memory_order_relaxed);
        eventCount.fetch_add(1, std::memory_order_release);
        triggerAsyncUpdate();
    }

    void handleIncomingMidiMessage(const MidiMessage& msg) override {
        record(msg);
    }

    void changeListenerCallback(ChangeBroadcaster*) override {
        attachAll();
    }

    void handleAsyncUpdate() override {
        if (owner.onMidiActivity)
            owner.onMidiActivity();
    }

    MidiActivitySnapshot snapshot() const {
        MidiActivitySnapshot snap;
        snap.eventCount = eventCount.load(std::memory_order_acquire);
        snap.lastEventMs = lastEventMs.load(std::memory_order_relaxed);
        snap.channel = channel.load(std::memory_order_relaxed);
        snap.type = type.load(std::memory_order_relaxed);
        snap.data1 = data1.load(std::memory_order_relaxed);
        snap.data2 = data2.load(std::memory_order_relaxed);
        return snap;
    }
};

Session::Session(bool offline)
    : engine(std::make_unique<MiniDAWProperties>(),
             std::make_unique<NativeUIBehaviour>(offline),
             std::make_unique<DeviceBehaviour>(offline)) {
    // MiniDAW does not expose retrospective recording; disable the 30s per-input
    // ring buffers so high-channel virtual devices (e.g. PipeWire ALSA 128ch) stay bounded.
    engine.getPropertyStorage().setProperty(te::SettingID::retrospectiveRecord, 0);
    engine.getPluginManager().createBuiltInType<SpectrumTapPlugin>();
    if (!offline)
        engine.getPluginManager().knownPluginList.setCustomScanner(std::make_unique<OutOfProcessPluginScanner>(10000));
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
    midiActivityMonitor = std::make_unique<MidiActivityMonitor>(*this);
    midiActivityMonitor->attachAll();
}

Session::~Session() {
    onMidiActivity = nullptr;
    midiActivityMonitor.reset();
    engine.getMidiLearnState().setActive(false);
    if (auto* ui = dynamic_cast<NativeUIBehaviour*>(&engine.getUIBehaviour()))
        ui->setFocusedEdit(nullptr);
}

te::AudioTrack* Session::track() const {
    if (!edit) return nullptr;
    auto tracks = te::getAudioTracks(*edit);
    return isPositiveAndBelow(selectedTrack, tracks.size()) ? tracks[selectedTrack] : nullptr;
}

void Session::replaceEdit(std::unique_ptr<te::Edit> next) {
    if (auto* ui = dynamic_cast<NativeUIBehaviour*>(&engine.getUIBehaviour()))
        ui->setFocusedEdit(nullptr);
    edit = std::move(next);
    if (auto* ui = dynamic_cast<NativeUIBehaviour*>(&engine.getUIBehaviour()))
        ui->setFocusedEdit(edit.get());
}

bool Session::open(const File& f) {
    if (f.getParentDirectory().createDirectory().failed()) {
        message = "Cannot create project directory";
        return false;
    }
    const bool isNew = !f.existsAsFile();
    auto candidate = isNew ? te::createEmptyEdit(engine, f) : te::loadEditFromFile(engine, f);
    if (!candidate) {
        message = "Project could not be opened; previous session preserved";
        return false;
    }
    selectedClip = nullptr;
    selectedAutomation = {};
    playlist.reset();
    if (edit) edit->getTransport().stop(false, false);
    replaceEdit(std::move(candidate));
    file = f;
    edit->editFileRetriever = [f] { return f; };
    edit->filePathResolver = [f](const String& path) { return f.getParentDirectory().getChildFile(path); };
    if (isNew && !save()) return false;
    edit->playInStopEnabled = true;
    selectedTrack = 0;
    selectedLane = 0;
    playlist = std::make_unique<PlaylistModel>(*edit);
    if (te::getAudioTracks(*edit).isEmpty()) addTrack(false);
    if (isNew) {
        ensureDefaultMixerChannels(4);
        selectedTrack = 0;
        edit->getTransport().setLoopRange({ tp(0), tp(8) });
    }
    enableInputs();
    if (!isUntitled() && !f.isAChildOf(File::getSpecialLocation(File::tempDirectory)))
        engine.getPropertyStorage().getPropertiesFile().setValue("lastProject", f.getFullPathName());
    // Strip any transient spectrum taps that might have been saved while an EQ window was open
    for (auto* p : te::getAllPlugins(*edit, true))
        if (p->getPluginType() == SpectrumTapPlugin::xmlTypeName)
            p->deleteFromParent();
    playlist->ensureMediaLanes(nullptr);
    playlist->applyLaneMutes();
    playlist->compileAutomation();
    edit->getParameterControlMappings().loadFromEdit();
    message = file.getFileNameWithoutExtension();
    return true;
}

bool Session::isUntitled() const {
    return file == File() || file.getFileNameWithoutExtension().equalsIgnoreCase("Untitled");
}

void Session::setBpm(double newBpm) {
    if (!edit) return;
    newBpm = jlimit(30.0, 300.0, newBpm);
    if (auto* tempo = edit->tempoSequence.getTempo(0)) {
        tempo->setBpm(newBpm);
        edit->tempoSequence.updateTempoData();
    }
}

te::Edit::CountIn Session::countInMode() const {
    return edit ? edit->getCountInMode() : te::Edit::CountIn::none;
}

void Session::setCountInMode(te::Edit::CountIn mode) {
    if (!edit) return;
    edit->setCountInMode(mode);
    if (mode != te::Edit::CountIn::none)
        edit->clickTrackEnabled = true;
}

bool Session::punchInOut() const {
    return edit && edit->recordingPunchInOut.get();
}

void Session::setPunchInOut(bool enabled) {
    if (edit) edit->recordingPunchInOut = enabled;
}

int Session::unpackClipTakesToSubTracks(te::WaveAudioClip& clip) {
    if (!edit || !playlist || !clip.hasAnyTakes()) return 0;
    const int baseLane = playlist->laneOf(clip);
    auto* um = &edit->getUndoManager();
    auto unpacked = clip.unpackTakes(false);
    int placed = 0;
    for (auto* c : unpacked) {
        if (!c) continue;
        const int targetLane = playlist->insertLaneAt(baseLane + 1 + placed,
                                                      "Take " + String(placed + 1), um);
        playlist->setSubLane(targetLane, true, um);
        playlist->assign(*c, targetLane, um);
        ++placed;
    }
    if (placed > 0) {
        playlist->ensureFreeLanesAtEnd(8);
        playlist->applyLaneMutes();
    }
    return placed;
}

void Session::setClipStretchMode(te::AudioClipBase& clip, te::TimeStretcher::Mode mode, bool enableAutoTempo) {
    if (mode != te::TimeStretcher::disabled && enableAutoTempo) {
        double sourceLen = clip.getSourceLength().inSeconds();
        if (sourceLen <= 0.0) {
            te::AudioFile af(engine, clip.getSourceFileReference().getFile());
            sourceLen = af.getLength();
        }
        if ((!clip.getAutoTempo() || clip.getLoopInfo().getNumBeats() <= 0.0) && sourceLen > 0.0) {
            const double curBpm = (edit && edit->tempoSequence.getTempo(0))
                ? edit->tempoSequence.getTempo(0)->getBpm() : 120.0;
            const double speed = jmax(0.01, clip.getSpeedRatio());
            auto info = clip.getLoopInfo();
            info.setNumBeats((sourceLen / speed) * curBpm / 60.0);
            clip.setLoopInfo(info);
            if (std::abs(speed - 1.0) > 1e-6)
                clip.setSpeedRatio(1.0);
        }
        clip.setTimeStretchMode(mode);
        clip.setSyncType(te::Clip::syncBarsBeats);
        clip.setAutoTempo(true);
    } else {
        clip.setAutoTempo(false);
        clip.setTimeStretchMode(mode);
    }
}

void Session::fitClipToBars(te::AudioClipBase& clip, double targetBars, bool useLoopRegion) {
    if (!edit || targetBars <= 0.0) return;
    double sourceLen = clip.getSourceLength().inSeconds();
    if (sourceLen <= 0.0) {
        te::AudioFile af(engine, clip.getSourceFileReference().getFile());
        sourceLen = af.getLength();
    }
    if (sourceLen <= 0.0) return;

    const auto pos = clip.getPosition();
    const auto& ts = edit->tempoSequence;
    const double curBpm = ts.getTempo(0) ? ts.getTempo(0)->getBpm() : 120.0;
    const auto& timeSig = ts.getTimeSigAt(pos.getStart());
    const double beatsPerBar = jmax(1.0, (double)timeSig.numerator.get());
    const double targetBeats = jlimit(0.25, 4096.0, targetBars * beatsPerBar);

    auto mode = clip.getTimeStretchMode();
    if (mode == te::TimeStretcher::disabled) mode = te::TimeStretcher::defaultMode;

    // Effective full-source duration in current timeline seconds before this operation
    double effSourceDur = sourceLen / jmax(0.01, clip.getSpeedRatio());
    if (clip.getAutoTempo() && clip.getLoopInfo().getNumBeats() > 0.0 && curBpm > 0.0)
        effSourceDur = clip.getLoopInfo().getNumBeats() * 60.0 / curBpm;
    effSourceDur = jmax(0.01, effSourceDur);

    const bool hasLoop = useLoopRegion && clip.isLooping() && clip.getLoopRange().getLength().inSeconds() > 0.01;
    if (hasLoop) {
        const auto lr = clip.getLoopRange();
        const double loopStartFrac = jlimit(0.0, 0.99, lr.getStart().inSeconds() / effSourceDur);
        const double loopLenFrac = jlimit(0.01, 1.0, lr.getLength().inSeconds() / effSourceDur);
        const double newTotalBeats = jlimit(0.25, 16384.0, targetBeats / loopLenFrac);

        auto info = clip.getLoopInfo();
        info.setNumBeats(newTotalBeats);
        clip.setLoopInfo(info);
        clip.setSpeedRatio(1.0);
        clip.setTimeStretchMode(mode);
        clip.setSyncType(te::Clip::syncBarsBeats);
        clip.setAutoTempo(true);

        const double newLoopStartBeats = loopStartFrac * newTotalBeats;
        clip.setLoopRangeBeats({ te::BeatPosition::fromBeats(newLoopStartBeats),
                                 te::BeatPosition::fromBeats(newLoopStartBeats + targetBeats) });

        // Keep clip length aligned to at least one full targetBars cycle (or exact targetBars if shorter/unlooped)
        const auto startBeat = ts.toBeats(pos.getStart());
        const auto barEnd = ts.toTime(startBeat + bd(targetBeats));
        const double targetSec = jmax(0.05, (barEnd - pos.getStart()).inSeconds());
        clip.setLength(td(targetSec), true);
    } else {
        const double offsetFrac = jlimit(0.0, 0.99, pos.getOffset().inSeconds() / effSourceDur);
        const double activeFrac = jlimit(0.01, 1.0, pos.getLength().inSeconds() / effSourceDur);
        const double newTotalBeats = jlimit(0.25, 16384.0, targetBeats / activeFrac);

        auto info = clip.getLoopInfo();
        info.setNumBeats(newTotalBeats);
        clip.setLoopInfo(info);
        clip.setSpeedRatio(1.0);
        clip.setTimeStretchMode(mode);
        clip.setSyncType(te::Clip::syncBarsBeats);
        clip.setAutoTempo(true);

        const auto startBeat = ts.toBeats(pos.getStart());
        const auto newEnd = ts.toTime(startBeat + bd(targetBeats));
        const double newOffsetSec = (offsetFrac * newTotalBeats) * 60.0 / jmax(1.0, curBpm);
        clip.setPosition({ { pos.getStart(), newEnd }, td(newOffsetSec) });
    }
    clip.pitchTempoTrackChanged();
    if (edit->getTransport().isPlaying()) edit->restartPlayback();
}

void Session::scaleClipStretch(te::AudioClipBase& clip, double lengthMultiplier) {
    if (!edit || lengthMultiplier <= 0.0) return;
    lengthMultiplier = jlimit(0.125, 8.0, lengthMultiplier);
    auto mode = clip.getTimeStretchMode();
    if (mode == te::TimeStretcher::disabled) mode = te::TimeStretcher::defaultMode;
    if (!clip.getAutoTempo() || clip.getLoopInfo().getNumBeats() <= 0.0)
        setClipStretchMode(clip, mode, true);

    const auto pos = clip.getPosition();
    auto info = clip.getLoopInfo();
    const double curBeats = info.getNumBeats();
    if (curBeats > 0.0) {
        info.setNumBeats(jlimit(0.25, 16384.0, curBeats * lengthMultiplier));
        clip.setLoopInfo(info);
    }
    if (clip.isLooping()) {
        const auto lbStart = clip.getLoopStartBeats().inBeats() * lengthMultiplier;
        const auto lbLen = clip.getLoopLengthBeats().inBeats() * lengthMultiplier;
        clip.setLoopRangeBeats({ te::BeatPosition::fromBeats(lbStart),
                                 te::BeatPosition::fromBeats(lbStart + lbLen) });
    }
    clip.setTimeStretchMode(mode);
    clip.setSyncType(te::Clip::syncBarsBeats);
    clip.setAutoTempo(true);
    const double newLen = jmax(0.05, pos.getLength().inSeconds() * lengthMultiplier);
    const double newOffset = jmax(0.0, pos.getOffset().inSeconds() * lengthMultiplier);
    clip.setPosition({ { pos.getStart(), pos.getStart() + td(newLen) }, td(newOffset) });
    clip.pitchTempoTrackChanged();
    if (edit->getTransport().isPlaying()) edit->restartPlayback();
}

void Session::resetClipStretch(te::AudioClipBase& clip) {
    const double curBpm = (edit && edit->tempoSequence.getTempo(0))
        ? edit->tempoSequence.getTempo(0)->getBpm() : 120.0;
    if (clip.getAutoTempo()) {
        double sourceLen = clip.getSourceLength().inSeconds();
        if (sourceLen <= 0.0) {
            te::AudioFile af(engine, clip.getSourceFileReference().getFile());
            sourceLen = af.getLength();
        }
        const double numBeats = clip.getLoopInfo().getNumBeats();
        const double curSourceDur = (numBeats > 0.0 && curBpm > 0.0) ? (numBeats * 60.0 / curBpm) : 0.0;
        clip.setAutoTempo(false);
        clip.setSpeedRatio(1.0);
        clip.setTimeStretchMode(te::TimeStretcher::disabled);
        if (sourceLen > 0.0 && curSourceDur > 0.0)
            clip.setLength(td(jmax(0.02, clip.getPosition().getLength().inSeconds() * (sourceLen / curSourceDur))), true);
    } else {
        const double oldSpeed = clip.getSpeedRatio();
        clip.setSpeedRatio(1.0);
        clip.setTimeStretchMode(te::TimeStretcher::disabled);
        if (std::abs(oldSpeed - 1.0) > 1e-6)
            clip.setLength(td(jmax(0.02, clip.getPosition().getLength().inSeconds() * oldSpeed)), true);
    }
}

int Session::setAllClipsStretchMode(bool enable, te::TimeStretcher::Mode mode) {
    if (!edit) return 0;
    int count = 0;
    const auto effectiveMode = enable
        ? (mode == te::TimeStretcher::disabled ? te::TimeStretcher::defaultMode : mode)
        : te::TimeStretcher::disabled;
    for (auto* t : te::getAudioTracks(*edit)) {
        for (auto* c : t->getClips()) {
            if (auto* ab = dynamic_cast<te::AudioClipBase*>(c)) {
                setClipStretchMode(*ab, effectiveMode, enable);
                ++count;
            }
        }
    }
    return count;
}

int Session::resetAllClipsStretch() {
    if (!edit) return 0;
    int count = 0;
    for (auto* t : te::getAudioTracks(*edit)) {
        for (auto* c : t->getClips()) {
            if (auto* ab = dynamic_cast<te::AudioClipBase*>(c)) {
                resetClipStretch(*ab);
                ++count;
            }
        }
    }
    return count;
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
    attachMidiActivityListeners();
}

void Session::recordMidiActivity(const MidiMessage& msg) {
    if (midiActivityMonitor)
        midiActivityMonitor->record(msg);
}

MidiActivitySnapshot Session::midiActivity() const {
    return midiActivityMonitor ? midiActivityMonitor->snapshot() : MidiActivitySnapshot {};
}

void Session::attachMidiActivityListeners() {
    if (midiActivityMonitor)
        midiActivityMonitor->attachAll();
}

bool Session::isMidiInput(const te::InputDeviceInstance& in) {
    const auto type = in.owner.getDeviceType();
    return type == te::InputDevice::physicalMidiDevice
        || type == te::InputDevice::virtualMidiDevice;
}

Array<te::InputDeviceInstance*> Session::midiInputDevices() const {
    Array<te::InputDeviceInstance*> result;
    if (!edit) return result;
    edit->getTransport().ensureContextAllocated();
    te::InputDeviceInstance* allMidi = nullptr;
    for (auto* in : edit->getAllInputDevices()) {
        if (!in || !isMidiInput(*in)) continue;
        if (in->getInputDevice().getDeviceID() == "all_midi_in")
            allMidi = in;
        else
            result.add(in);
    }
    if (allMidi) result.insert(0, allMidi);
    return result;
}

bool Session::isCatchingMidi(const te::AudioTrack& track) const {
    if (!edit || !edit->getTransport().getCurrentPlaybackContext()) return false;
    for (auto* in : edit->getAllInputDevices()) {
        if (!in || !isMidiInput(*in)) continue;
        if (!in->getTargets().contains(track.itemID)) continue;
        if (in->isLivePlayEnabled(track) || in->isRecordingEnabled(track.itemID))
            return true;
    }
    return false;
}

String Session::catchMidiDeviceName(const te::AudioTrack& track) const {
    if (!edit || !edit->getTransport().getCurrentPlaybackContext()) return {};
    for (auto* in : edit->getAllInputDevices()) {
        if (!in || !isMidiInput(*in)) continue;
        if (!in->getTargets().contains(track.itemID)) continue;
        if (in->isLivePlayEnabled(track) || in->isRecordingEnabled(track.itemID))
            return in->getInputDevice().getName();
    }
    return {};
}

bool Session::setCatchMidi(te::AudioTrack& track, bool enabled, const String& preferredDeviceID) {
    if (!edit) return false;
    auto& dm = engine.getDeviceManager();
    auto* um = &edit->getUndoManager();

    if (!enabled) {
        if (edit->getTransport().getCurrentPlaybackContext()) {
            for (auto* in : edit->getAllInputDevices()) {
                if (!in || !isMidiInput(*in)) continue;
                if (in->getTargets().contains(track.itemID)) {
                    in->setRecordingEnabled(track.itemID, false);
                    auto res = in->removeTarget(track.itemID, um);
                    ignoreUnused(res);
                }
            }
        }
        message = "Catch MIDI OFF: " + track.getName();
        return true;
    }

    // Ensure all physical & virtual MIDI inputs are enabled so newly connected USB keyboards
    // (e.g. Komplete Kontrol S49) immediately feed "All MIDI Ins" and direct port routing.
    for (auto& m : dm.getMidiInDevices()) {
        if (!m->isEnabled()) m->setEnabled(true);
        if (m->getMonitorMode() == te::InputDevice::MonitorMode::off)
            m->setMonitorMode(te::InputDevice::MonitorMode::automatic);
    }

    edit->getTransport().ensureContextAllocated();
    auto midiDevs = midiInputDevices();
    if (midiDevs.isEmpty()) {
        message = "No MIDI input devices available";
        return false;
    }

    te::InputDeviceInstance* chosen = nullptr;
    if (preferredDeviceID.isNotEmpty()) {
        for (auto* in : midiDevs) {
            if (in->getInputDevice().getDeviceID() == preferredDeviceID) {
                chosen = in;
                break;
            }
        }
    }
    if (!chosen) {
        // Keep an already assigned MIDI input on this track if one exists
        for (auto* in : midiDevs) {
            if (in->getTargets().contains(track.itemID)) {
                chosen = in;
                break;
            }
        }
    }
    if (!chosen) {
        // Prefer "All MIDI Ins" (first in midiInputDevices()), else default/first MIDI device
        chosen = midiDevs[0];
    }

    // Remove other MIDI inputs on this track so we don't double-trigger notes
    for (auto* other : midiDevs) {
        if (other != chosen && other->getTargets().contains(track.itemID)) {
            other->setRecordingEnabled(track.itemID, false);
            auto res = other->removeTarget(track.itemID, um);
            ignoreUnused(res);
        }
    }

    auto& dev = chosen->getInputDevice();
    if (!dev.isEnabled()) dev.setEnabled(true);
    if (dev.getMonitorMode() == te::InputDevice::MonitorMode::off)
        dev.setMonitorMode(te::InputDevice::MonitorMode::automatic);

    if (!chosen->getTargets().contains(track.itemID)) {
        auto res = chosen->setTarget(track.itemID, false, um, 0);
        if (!res) {
            message = String(res.error());
            return false;
        }
    }
    chosen->setRecordingEnabled(track.itemID, true);
    message = "Catch MIDI ON: " + track.getName() + " <- " + dev.getName();
    return true;
}

bool Session::toggleCatchMidi(te::AudioTrack& track) {
    return setCatchMidi(track, !isCatchingMidi(track));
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
    addMixerChannel();
}

bool Session::isMixerChannel(const te::AudioTrack* t) {
    if (!t) return false;
    const auto role = t->state["minidawRole"].toString();
    return role == "mixer" || role == "bus" || role == "send";
}

bool Session::isSendChannel(const te::AudioTrack* t) {
    if (!t) return false;
    if (t->state["minidawRole"].toString() == "send") return true;
    for (auto* p : t->pluginList.getPlugins())
        if (dynamic_cast<te::AuxReturnPlugin*>(p)) return true;
    return false;
}

String Session::mixerDock(const te::AudioTrack& t) {
    const auto d = t.state["minidawMixerDock"].toString();
    if (d == "left" || d == "center" || d == "right") return d;
    return isSendChannel(&t) ? "right" : "center";
}

void Session::setMixerDock(te::AudioTrack& t, const String& dock, UndoManager* um) {
    t.state.setProperty("minidawMixerDock", dock, um);
}

String Session::mixerGroup(const te::AudioTrack& t) {
    return t.state["minidawMixerGroup"].toString();
}

void Session::setMixerGroup(te::AudioTrack& t, const String& group, UndoManager* um) {
    if (group.trim().isEmpty())
        t.state.removeProperty("minidawMixerGroup", um);
    else
        t.state.setProperty("minidawMixerGroup", group.trim(), um);
}

Array<te::AudioTrack*> Session::mixerChannels() const {
    Array<te::AudioTrack*> out;
    if (!edit) return out;
    for (auto* t : te::getAudioTracks(*edit))
        if (isMixerChannel(t)) out.add(t);
    return out;
}

te::AudioTrack* Session::addMixerChannel(const String& name, const String& dock) {
    if (!edit) return nullptr;
    auto tracks = te::getAudioTracks(*edit);
    int insertNum = 1;
    for (auto* t : tracks)
        if (isMixerChannel(t) && !isSendChannel(t)) ++insertNum;
    const int idx = tracks.size();
    edit->ensureNumberOfAudioTracks(idx + 1);
    auto* created = te::getAudioTracks(*edit)[idx];
    if (!created) return nullptr;
    auto* um = &edit->getUndoManager();
    created->setName(name.isNotEmpty() ? name : "Insert " + String(insertNum));
    created->state.setProperty("minidawRole", "mixer", um);
    created->state.setProperty("minidawMixerDock", dock, um);
    created->getOutput().setOutputToDefaultDevice(false);
    selectedTrack = idx;
    return created;
}

te::AudioTrack* Session::addSendChannel(const String& name) {
    if (!edit) return nullptr;
    int bus = 0;
    int sendNum = 1;
    for (auto* t : te::getAudioTracks(*edit)) {
        if (isSendChannel(t)) ++sendNum;
        for (auto* p : t->pluginList.getPlugins())
            if (auto* r = dynamic_cast<te::AuxReturnPlugin*>(p))
                bus = jmax(bus, r->busNumber.get() + 1);
    }
    if (bus >= 32) {
        message = "Maximum 32 aux send buses";
        return nullptr;
    }
    auto ret = edit->getPluginCache().createNewPlugin(te::AuxReturnPlugin::xmlTypeName, {});
    if (!ret) return nullptr;
    dynamic_cast<te::AuxReturnPlugin*>(ret.get())->busNumber = bus;

    const int idx = te::getAudioTracks(*edit).size();
    edit->ensureNumberOfAudioTracks(idx + 1);
    auto* created = te::getAudioTracks(*edit)[idx];
    if (!created) return nullptr;
    auto* um = &edit->getUndoManager();
    created->setName(name.isNotEmpty() ? name : "Send " + String(sendNum));
    created->state.setProperty("minidawRole", "send", um);
    created->state.setProperty("minidawMixerDock", "right", um);
    created->getOutput().setOutputToDefaultDevice(false);
    created->pluginList.insertPlugin(ret, 0, nullptr);
    selectedTrack = idx;
    return created;
}

bool Session::routeSend(te::AudioTrack& source, te::AudioTrack& sendChannel, float gainDb) {
    if (!edit || &source == &sendChannel) return false;
    int bus = -1;
    for (auto* p : sendChannel.pluginList.getPlugins())
        if (auto* r = dynamic_cast<te::AuxReturnPlugin*>(p)) { bus = r->busNumber.get(); break; }
    if (bus < 0) return false;
    for (auto* p : source.pluginList.getPlugins()) {
        if (auto* sPlug = dynamic_cast<te::AuxSendPlugin*>(p); sPlug && sPlug->busNumber.get() == bus) {
            sPlug->setGainDb(gainDb);
            return true;
        }
    }
    auto send = edit->getPluginCache().createNewPlugin(te::AuxSendPlugin::xmlTypeName, {});
    if (!send) return false;
    auto* aux = dynamic_cast<te::AuxSendPlugin*>(send.get());
    aux->busNumber = bus;
    aux->setGainDb(gainDb);
    const int insertPos = source.pluginList.indexOf(source.getVolumePlugin()) + 1;
    source.pluginList.insertPlugin(send, jmax(0, insertPos), nullptr);
    return true;
}

void Session::assignToMixerChannel(te::AudioTrack& source, te::AudioTrack* mixerChannel) {
    if (mixerChannel == nullptr || mixerChannel == &source || mixerChannel->getOutput().feedsInto(&source)) {
        source.getOutput().setOutputToDefaultDevice(false);
        return;
    }
    source.getOutput().setOutputToTrack(mixerChannel);
}

int Session::assignedSourceCount(const te::AudioTrack& mixerChannel) const {
    if (!edit) return 0;
    int count = 0;
    for (auto* t : te::getAudioTracks(*edit))
        if (t != &mixerChannel && t->getOutput().getDestinationTrack() == &mixerChannel)
            ++count;
    return count;
}

void Session::ensureDefaultMixerChannels(int count) {
    if (!edit || !mixerChannels().isEmpty()) return;
    const int prevSelected = selectedTrack;
    for (int i = 0; i < count; ++i)
        addMixerChannel("Insert " + String(i + 1), "center");
    selectedTrack = prevSelected;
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
    if (!edit) return;
    if (masterSelected) {
        if (auto p = edit->getPluginCache().createNewPlugin(type, desc)) {
            if (auto* external = dynamic_cast<te::ExternalPlugin*>(p.get()); external && !external->getAudioPluginInstance()) {
                message = "Plugin could not be loaded: " + desc.name;
                return;
            }
            if (p->isSynth()) return; // Do not insert synth instruments on Master bus
            auto& list = edit->getMasterPluginList();
            const int volIdx = list.indexOf(edit->getMasterVolumePlugin());
            list.insertPlugin(p, volIdx >= 0 ? volIdx : -1, nullptr);
        }
        return;
    }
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
    if (isUntitled() && file.existsAsFile()) {
        message = "Untitled project cannot be overwritten; use Save As";
        return false;
    }
    if (playlist) {
        playlist->ensureMediaLanes(nullptr);
        playlist->applyLaneMutes();
        playlist->compileAutomation();
    }
    edit->getParameterControlMappings().saveToEdit();
    edit->flushState();
    TemporaryFile temporary(file);
    auto xml = edit->state.createXml();
    bool ok = xml && xml->writeTo(temporary.getFile());
    if (ok && file.existsAsFile() && !isUntitled())
        ok = file.copyFileTo(file.withFileExtension("tracktionedit.backup"));
    if (ok)
        ok = temporary.overwriteTargetFileWithTemporary();
    if (ok)
        te::EditFileOperations(*edit).deleteTempVersion();
    message = ok ? "Saved: " + file.getFileName() : "ERROR: project could not be saved";
    return ok;
}

bool Session::saveAs(const File& targetFile) {
    if (!edit || targetFile == File()) return false;
    if (targetFile.getFileNameWithoutExtension().equalsIgnoreCase("Untitled")) {
        message = "Choose a project name other than Untitled";
        return false;
    }
    if (targetFile.getParentDirectory().createDirectory().failed()) {
        message = "Cannot create project directory";
        return false;
    }
    // Copy any recorded/imported media from the old session folder into the new project folder.
    const auto oldMedia = file.getParentDirectory().getChildFile("Media");
    const auto newMedia = targetFile.getParentDirectory().getChildFile("Media");
    if (oldMedia != newMedia && oldMedia.isDirectory()) {
        newMedia.createDirectory();
        for (const auto& mediaFile : oldMedia.findChildFiles(File::findFiles, false)) {
            auto dest = newMedia.getChildFile(mediaFile.getFileName());
            if (!dest.existsAsFile()) mediaFile.copyFileTo(dest);
        }
    }
    file = targetFile;
    edit->editFileRetriever = [targetFile] { return targetFile; };
    edit->filePathResolver = [targetFile](const String& path) { return targetFile.getParentDirectory().getChildFile(path); };
    const bool ok = save();
    if (ok)
        engine.getPropertyStorage().getPropertiesFile().setValue("lastProject", targetFile.getFullPathName());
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
        if (!t || isMixerChannel(t)) return false;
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
        if (!t || isMixerChannel(t)) return false;
        for (auto* p : t->pluginList.getPlugins())
            if (p->isSynth() && !p->takesAudioInput()) return false;
        return true;
    };
    if (usable(track())) return;
    auto tracks = te::getAudioTracks(*edit);
    for (int i = 0; i < tracks.size(); ++i)
        if (usable(tracks[i])) {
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

bool Session::isMidiLearnActive() const {
    return const_cast<te::Engine&>(engine).getMidiLearnState().isActive();
}

void Session::setMidiLearnActive(bool active) {
    engine.getMidiLearnState().setActive(active);
    if (active)
        message = "MIDI Learn ON: move any control, then turn a MIDI knob";
    else if (message.startsWith("MIDI Learn"))
        message = "MIDI Learn OFF";
}

void Session::startMidiLearnForParameter(te::AutomatableParameter::Ptr param) {
    if (!edit || !param) return;
    engine.getMidiLearnState().setActive(true);
    edit->getParameterChangeHandler().parameterChanged(*param, false);
    message = "MIDI Learn: turn a MIDI knob to map -> " + param->getFullName();
}

void Session::clearMidiMapping(te::AutomatableParameter& param) {
    if (!edit) return;
    if (edit->getParameterControlMappings().removeParameterMapping(param)) {
        engine.getMidiLearnState().assignmentChanged(te::MidiLearnState::removed);
        message = "Cleared MIDI mapping for " + param.getFullName();
    }
}

void Session::clearAllMidiMappings() {
    if (!edit) return;
    auto& pcm = edit->getParameterControlMappings();
    while (pcm.getNumControllerIDs() > 0)
        pcm.removeMapping(pcm.getNumControllerIDs() - 1);
    engine.getMidiLearnState().assignmentChanged(te::MidiLearnState::removed);
    message = "Cleared all MIDI mappings";
}

String Session::midiMappingLabel(te::AutomatableParameter& param) const {
    if (!edit) return {};
    int ch = -1, cc = -1;
    if (edit->getParameterControlMappings().getParameterMapping(param, ch, cc))
        return "CC " + String(cc) + " (Ch " + String(ch) + ")";
    return {};
}

} // namespace minidaw
