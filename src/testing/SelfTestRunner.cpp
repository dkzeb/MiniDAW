#include "testing/SelfTestRunner.h"
#include "controllers/KompleteKontrolS49.h"
#include "controllers/NiDisplayProtocol.h"
#include "core/MusicTheory.h"
#include "core/TimeUtils.h"
#include "core/WindowGeometry.h"
#include "engine/Session.h"
#include "platform/PluginScanner.h"
#include "platform/Updater.h"
#include "ui/editors/EqualiserEditor.h"
#include "ui/editors/PianoRoll.h"
#include "ui/panels/InspectorPanel.h"
#include "ui/panels/Timeline.h"

#include <cmath>
#include <iostream>

namespace minidaw {

using namespace juce;

namespace {
bool check(bool pass, const char* label) {
    std::cout << (pass ? "PASS " : "FAIL ") << label << std::endl;
    return pass;
}
} // namespace

bool SelfTestRunner::runPlaylistTests(Session& s, const File& dir) {
    bool ok = true;
    auto legacy = s.edit->state.createCopy();
    legacy.removeChild(legacy.getChildWithName("MINIDAW_PLAYLIST"), nullptr);
    auto legacyFile = dir.getChildFile("Legacy.tracktionedit");
    legacy.createXml()->writeTo(legacyFile);
    int oldSources = te::getAudioTracks(*s.edit).size();
    s.open(legacyFile);
    for (int i = 0; i < te::getAudioTracks(*s.edit).size(); ++i)
        if (!te::getAudioTracks(*s.edit)[i]->getClips().isEmpty()
            && dynamic_cast<te::MidiClip*>(te::getAudioTracks(*s.edit)[i]->getClips()[0])) {
            s.selectedTrack = i;
            break;
        }
    ok &= check(s.playlist->numLanes() >= 4 && te::getAudioTracks(*s.edit).size() == oldSources,
                "legacy migration creates layout without extra audio channels");

    auto* midi = dynamic_cast<te::MidiClip*>(s.track()->getClips()[0]);
    if (!midi) return false;
    auto sourceID = midi->getTrack()->itemID;
    int oldLane = s.playlist->laneOf(*midi);
    double oldStart = midi->getPosition().getStart().inSeconds();
    s.edit->getUndoManager().clearUndoHistory();
    s.edit->getUndoManager().beginNewTransaction("Move playlist clip");
    midi->setStart(tp(2), false, true);
    s.playlist->assign(*midi, 3, s.playlist->undo());
    ok &= check(midi->getTrack()->itemID == sourceID && s.playlist->laneOf(*midi) == 3,
                "vertical MIDI move preserves instrument and insert routing");
    s.undo(false);
    ok &= check(s.playlist->laneOf(*midi) == oldLane && std::abs(midi->getPosition().getStart().inSeconds() - oldStart) < .00001,
                "playlist move undo restores lane and position together");
    s.undo(true);
    ok &= check(s.playlist->laneOf(*midi) == 3 && std::abs(midi->getPosition().getStart().inSeconds() - 2) < .00001,
                "playlist move redo");

    auto* copy = dynamic_cast<te::MidiClip*>(s.playlist->duplicate(*midi, 4, 0).get());
    ok &= check(copy && copy->itemID != midi->itemID && copy->getTrack()->itemID == sourceID,
                "duplicate has new identity and retains source");
    if (copy) {
        int originalNotes = midi->getSequence().getNumNotes();
        copy->getSequence().addNote(72, bp(0), bd(.5), 90, 0, s.playlist->undo());
        ok &= check(midi->getSequence().getNumNotes() == originalNotes,
                    "duplicate MIDI notes edit independently");
        s.addTrack(true);
        auto* alternate = s.track();
        ok &= check(s.playlist->route(*copy, *alternate) && copy->getTrack() == alternate && s.playlist->laneOf(*copy) == 0,
                    "explicit source reassignment is independent of playlist lane");
    }
    if (copy)
        ok &= check(!s.playlist->route(*copy, *te::getAudioTracks(*s.edit)[0]),
                    "MIDI cannot be silently rerouted into an audio-only source");

    s.selectedTrack = te::getAudioTracks(*s.edit).size() - 1;
    s.selectedLane = 0;
    s.edit->getTransport().setPosition(tp(0));
    ok &= check(s.importFile(dir.getChildFile("Track 1_Take_1.wav")), "recorded audio imported into playlist");
    auto* wave = dynamic_cast<te::WaveAudioClip*>(s.selectedClip.get());
    if (!wave) return false;
    ok &= check(s.selectedTrack == 0 && s.playlist->laneOf(*wave) == 0,
                "audio import from instrument selection chooses audio source and keeps lane");
    s.playlist->assign(*midi, 0, s.playlist->undo());
    ok &= check(s.playlist->laneOf(*wave) == s.playlist->laneOf(*midi) && wave->getTrack() != midi->getTrack(),
                "audio and MIDI share a lane but keep separate routing");
    s.playlist->lane(0).setProperty("muted", true, s.playlist->undo());
    s.playlist->applyLaneMutes();
    ok &= check(wave->isMuted() && midi->isMuted(), "lane mute reaches audio and MIDI on different sources");
    s.playlist->lane(0).setProperty("muted", false, s.playlist->undo());
    s.playlist->applyLaneMutes();
    ok &= check(!wave->isMuted() && !midi->isMuted(), "unmuting lane restores media clips");

    auto* gain = s.track()->getVolumePlugin()->volParam.get();
    float baseline = gain->getCurrentValue();
    s.edit->getUndoManager().beginNewTransaction("Create automation clip");
    auto automation = s.playlist->createAutomation(*gain, 2, 0, 2);
    automation.getChild(0).setProperty("value", .05, s.playlist->undo());
    automation.getChild(1).setProperty("value", .85, s.playlist->undo());
    s.playlist->compileAutomation();
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(1), 0) - .45) < .0001,
                "automation clip compiles an interpolated native parameter curve");

    WavAudioFormat wav;
    te::Renderer::Parameters params(*s.edit);
    Array<te::Track*> tracks;
    tracks.add(te::getAudioTracks(*s.edit)[0]);
    params.tracksToDo = te::toBitSet(tracks);
    params.destFile = dir.getChildFile("automation-render.wav");
    params.audioFormat = &wav;
    params.sampleRateForAudio = 48000;
    params.bitDepth = 24;
    params.time = { tp(0), tp(2) };
    params.useMasterPlugins = true;
    auto out = te::Renderer::renderToFile("Playlist automation regression", params);
    AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> reader(fm.createReaderFor(out));
    bool audibleAutomation = false;
    if (reader && reader->lengthInSamples >= 90000) {
        AudioBuffer<float> data((int)reader->numChannels, (int)reader->lengthInSamples);
        reader->read(&data, 0, data.getNumSamples(), 0, true, true);
        float early = data.getRMSLevel(0, 4800, 7200), late = data.getRMSLevel(0, 72000, 7200);
        std::cout << "Automation render RMS early=" << early << " late=" << late << std::endl;
        audibleAutomation = late > early * 2 && late > .001;
    }
    ok &= check(audibleAutomation, "automation changes actual rendered audio, not only the UI");

    s.edit->getUndoManager().beginNewTransaction("Move automation clip");
    automation.setProperty("start", 4.0, s.playlist->undo());
    automation.setProperty("lane", s.playlist->laneID(1), s.playlist->undo());
    s.playlist->compileAutomation();
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(1), 0) - baseline) < .0001
                    && std::abs(gain->getCurve().getValueAt(tp(5), 0) - .45) < .0001,
                "moving automation moves its sound and restores baseline outside the clip");
    s.undo(false);
    ok &= check((double)automation["start"] == 0 && std::abs(gain->getCurve().getValueAt(tp(1), 0) - .45) < .0001,
                "automation move undo recompiles DSP without a second history");
    s.undo(true);
    auto overlay = s.playlist->createAutomation(*gain, 1, 5, .5);
    for (auto p : overlay) if (p.hasType("POINT")) p.setProperty("value", .2, s.playlist->undo());
    s.playlist->compileAutomation();
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(5.25), 0) - .2) < .0001
                    && std::abs(gain->getCurve().getValueAt(tp(5.75), 0) - .75) < .0002,
                "automation overlap uses latest start then resumes underlying curve");
    automation.setProperty("stepped", true, s.playlist->undo());
    s.playlist->compileAutomation();
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(4.5), 0) - .05) < .0001,
                "step automation holds its previous value");
    automation.setProperty("stepped", false, s.playlist->undo());
    s.edit->getUndoManager().beginNewTransaction("Mute playlist lane");
    s.playlist->lane(1).setProperty("muted", true, s.playlist->undo());
    s.playlist->compileAutomation();
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(5.25), 0) - baseline) < .0001,
                "muting an automation lane restores parameter baseline");
    s.undo(false);
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(5.25), 0) - .2) < .0001,
                "lane mute undo restores automation");

    auto autoCopy = s.playlist->duplicateAutomation(automation, 7, 2);
    autoCopy.setProperty("offset", 1.0, s.playlist->undo());
    autoCopy.setProperty("length", 1.0, s.playlist->undo());
    s.playlist->compileAutomation();
    ok &= check(autoCopy["id"] != automation["id"] && std::abs(gain->getCurve().getValueAt(tp(7), 0) - .45) < .0001,
                "automation copy and source-offset trim preserve the curve");
    auto* pan = s.track()->getVolumePlugin()->panParam.get();
    s.playlist->bind(autoCopy, *pan);
    s.playlist->compileAutomation();
    ok &= check(std::abs(pan->getCurve().getValueAt(tp(7), 0) + .1) < .0001
                    && std::abs(gain->getCurve().getValueAt(tp(7), 0) - baseline) < .0001,
                "automation retarget restores old parameter and drives the new one");
    s.playlist->bind(autoCopy, *gain);
    s.playlist->compileAutomation();

    auto autoID = automation["id"].toString();
    auto mediaID = wave->itemID.toString();
    s.selectedClip = nullptr;
    s.selectedAutomation = {};
    int sourcesBeforeBus = te::getAudioTracks(*s.edit).size(), lanesBeforeBus = s.playlist->numLanes();
    s.addBus();
    s.playlist->ensureMediaLanes(nullptr);
    ok &= check(te::getAudioTracks(*s.edit).size() == sourcesBeforeBus + 1 && s.playlist->numLanes() == lanesBeforeBus,
                "mixer bus can be added without a playlist lane");
    s.playlist->compileAutomation();
    s.file = dir.getChildFile("Playlist.tracktionedit");
    auto projectFile = s.file;
    s.edit->editFileRetriever = [projectFile] { return projectFile; };
    s.edit->filePathResolver = [projectFile](const String& path) { return projectFile.getParentDirectory().getChildFile(path); };
    s.playlist->lane(0).setProperty("colourIndex", 3, s.playlist->undo());
    s.playlist->lane(0).setProperty("icon", "Mixer", s.playlist->undo());
    s.edit->state.setProperty("minidawScale", 13, &s.edit->getUndoManager());
    ok &= check(s.save(), "playlist project saved");
    auto file = s.file;
    s.open(file);
    bool foundAuto = false, foundMedia = false;
    for (auto c : s.playlist->automationClips())
        if (c["id"].toString() == autoID) foundAuto = (double)c["start"] == 4 && s.playlist->parameter(c) != nullptr;
    for (auto* c : s.playlist->mediaClips())
        if (c->itemID.toString() == mediaID) foundMedia = s.playlist->laneOf(*c) == 0 && c->getSourceFileReference().getFile().existsAsFile();
    ok &= check(foundAuto && foundMedia, "playlist lanes, media, automation binding and points survive reload");
    gain = te::getAudioTracks(*s.edit)[0]->getVolumePlugin()->volParam.get();
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(5.25), 0) - .2) < .0001,
                "reloaded automation still drives native DSP curve");

    ok &= check(!s.playlist->laneFreeFrom(0, 0.5) && s.playlist->laneFreeFrom(0, 8.0),
                "lane is free only when no clip extends past start time");
    ok &= check(s.playlist->firstFreeLane(0.0, 0) == 3, "firstFreeLane picks first open lane from start time");
    ok &= check((int)s.playlist->lane(0)["colourIndex"] == 3 && s.playlist->lane(0)["icon"].toString() == "Mixer"
                    && s.scaleKey() == 13 && Session::inScale(13, 63) && !Session::inScale(13, 64),
                "playlist lane styling and project scale survive reload");
    ok &= check(std::abs(MusicTheory::quantizedMidiStart(.28, .25, 1.0, .2) - .3) < 1e-8
                    && std::abs(MusicTheory::quantizedMidiStart(.28, .25, .5, .2) - .29) < 1e-8
                    && std::abs(MusicTheory::quantizedMidiStart(.97, .25, 1.0, 0) - 1.0) < 1e-8,
                "MIDI quantize applies nearest grid, strength and swing");

    auto& tempo = s.edit->tempoSequence;
    s.setMeterAt(bp(0), "9/8");
    auto nextBar = tempo.toBeats(te::tempo::BarsAndBeats { 1, bd(0), 9 });
    s.setMeterAt(nextBar, "3/4");
    ok &= check(std::abs(nextBar.inBeats() - 9.0) < 1e-8
                    && tempo.getTimeSigAt(nextBar).getStringTimeSig() == "3/4"
                    && tempo.getTimeSigAt(nextBar - bd(.01)).getStringTimeSig() == "9/8",
                "odd-meter changes preserve the engine's bar boundary");
    s.undo(false);
    ok &= check(tempo.getTimeSigAt(nextBar).getStringTimeSig() == "9/8", "meter insertion is undoable");
    s.undo(false);

    s.selectedTrack = 0;
    auto eq = s.edit->getPluginCache().createNewPlugin(te::EqualiserPlugin::xmlTypeName, {});
    ValueTree preset("MINIDAW_PRESET");
    preset.setProperty("version", 1, nullptr);
    auto presetFile = dir.getChildFile("Test.minidawpreset");
    if (eq) preset.addChild(eq->state.createCopy(), -1, nullptr);
    auto count = s.track()->pluginList.size();
    ok &= check(eq && preset.createXml()->writeTo(presetFile) && s.loadLocalPreset(presetFile)
                    && s.track()->pluginList.size() == count + 1,
                "local built-in preset inserts a new plugin");

    auto tracktionPreset = dir.getChildFile("Test.trkpreset");
    ValueTree wrappedPreset("PRESET");
    if (eq) wrappedPreset.addChild(eq->state.createCopy(), -1, nullptr);
    ok &= check(eq && wrappedPreset.createXml()->writeTo(tracktionPreset)
                    && s.loadLocalPreset(tracktionPreset) && s.track()->pluginList.size() == count + 2,
                "supported single-plugin Tracktion XML preset imports");

    bool ccOutput = false, ccUndo = false;
    for (auto* candidate : s.playlist->mediaClips()) {
        auto* midiClip = dynamic_cast<te::MidiClip*>(candidate);
        if (!midiClip) continue;
        auto& events = midiClip->getSequence();
        auto& undo = s.edit->getUndoManager();
        undo.beginNewTransaction("Test MIDI CC lane");
        const auto beat = midiClip->getContentBeatAtTime(midiClip->getPosition().getStart()) + bd(.25);
        auto* event = events.addControllerEvent(beat, 74, 93 << 7, &undo);
        if (event) {
            auto sequence = events.exportToPlaybackMidiSequence(*midiClip, te::MidiList::TimeBase::beats, false);
            for (auto* playback : sequence)
                ccOutput |= playback->message.isControllerOfType(74) && playback->message.getControllerValue() == 93;
            undo.undo();
            ccUndo = events.getControllerEventAt(beat, 74) == nullptr;
        }
        break;
    }
    ok &= check(ccOutput && ccUndo, "MIDI CC values reach playback and undo removes the event");

    auto factory = File::getSpecialLocation(File::currentExecutableFile).getParentDirectory()
        .getChildFile("../share/minidaw/Sounds");
    if (!factory.isDirectory()) factory = File(MINIDAW_BUILD_SOUNDS);
    bool factoryPresets = true;
    for (const auto* name : { "Starter EQ", "Starter Delay", "Starter Reverb" })
        factoryPresets &= s.loadLocalPreset(factory.getChildFile("Presets/" + String(name) + ".minidawpreset"));
    ok &= check(factoryPresets, "all three shipped factory presets load");

    bool allLoopsMatched = true;
    const auto targetBpm = s.edit->tempoSequence.getTempo(0)->getBpm();
    for (int bpmVal : { 90, 120, 150 }) {
        auto loop = factory.getChildFile("Loops/Four Beat Drums " + String(bpmVal) + " BPM.wav");
        bool matched = false;
        auto audition = te::Edit::createEditForPreviewingFile(s.engine, loop, s.edit.get(), true, false, &matched, {});
        const auto length = audition ? audition->getTransport().getLoopRange().getLength().inSeconds() : 0.0;
        allLoopsMatched &= loop.existsAsFile() && matched && std::abs(length - 240.0 / targetBpm) < .02;
    }
    ok &= check(allLoopsMatched, "90, 120 and 150 BPM tagged factory loops match session tempo");

    bool synced = false;
    const auto previewSource = dir.getChildFile("render.wav");
    auto preview = te::Edit::createEditForPreviewingFile(s.engine, previewSource, s.edit.get(), false, false, &synced, {});
    bool audible = false;
    if (preview && preview->getLength().inSeconds() > 0.0) {
        WavAudioFormat format;
        te::Renderer::Parameters previewParams(*preview);
        previewParams.tracksToDo = te::toBitSet(te::getAllTracks(*preview));
        previewParams.destFile = dir.getChildFile("preview-render.wav");
        previewParams.audioFormat = &format;
        previewParams.sampleRateForAudio = 48000;
        previewParams.useMasterPlugins = true;
        previewParams.time = { tp(0), tp(1.0) };
        auto output = te::Renderer::renderToFile("Preview regression", previewParams);
        AudioFormatManager readerFormats;
        readerFormats.registerBasicFormats();
        if (std::unique_ptr<AudioFormatReader> previewReader { readerFormats.createReaderFor(output) }) {
            AudioBuffer<float> data(1, 48000);
            previewReader->read(&data, 0, data.getNumSamples(), 0, true, false);
            audible = data.getMagnitude(0, data.getNumSamples()) > .0001f;
        }
    }
    ok &= check(audible && !synced && !s.edit->getTransport().isPlaying(),
                "browser preview source renders audibly in its own edit");

    const auto stretchModes = te::TimeStretcher::getPossibleModes(s.engine, true);
    bool stretchOk = te::TimeStretcher::checkModeIsAvailable(te::TimeStretcher::signalsmithDefault) == te::TimeStretcher::signalsmithDefault
                  && stretchModes.contains(te::TimeStretcher::getNameOfMode(te::TimeStretcher::signalsmithDefault));
   #if TRACKTION_ENABLE_TIMESTRETCH_RUBBERBAND
    stretchOk &= te::TimeStretcher::checkModeIsAvailable(te::TimeStretcher::rubberbandMelodic) == te::TimeStretcher::rubberbandMelodic
              && stretchModes.contains(te::TimeStretcher::getNameOfMode(te::TimeStretcher::rubberbandMelodic));
   #endif
    ok &= check(stretchOk, "Time-stretch modes are available");

    bool stemOk = false;
    if (auto* stemTrack = te::getAudioTracks(*s.edit).getFirst()) {
        WavAudioFormat stemFmt;
        te::Renderer::Parameters stemParams(*s.edit);
        stemParams.tracksToDo = te::toBitSet(Array<te::Track*>{ stemTrack });
        stemParams.destFile = dir.getChildFile("stem-track-1.wav");
        stemParams.audioFormat = &stemFmt;
        stemParams.sampleRateForAudio = 48000;
        stemParams.useMasterPlugins = false;
        stemParams.time = { tp(0), tp(1.0) };
        auto stemOut = te::Renderer::renderToFile("Stem render regression", stemParams);
        stemOk = stemOut.existsAsFile() && stemOut.getSize() > 1024;
    }
    ok &= check(stemOk, "per-track stem WAV render succeeds");
    ok &= check(Updater::isNewerVersion("v0.4.3", "0.4.2")
                    && !Updater::isNewerVersion("v0.4.2", "0.4.2")
                    && Updater::isNewerVersion("v1.0.0", "0.9.9"),
                "in-app updater semver comparison works");

    return ok;
}

bool SelfTestRunner::runAll(Session& s, const File& dir) {
    dir.createDirectory();
    auto& dm = s.engine.getDeviceManager();
    auto& hosted = dm.getHostedAudioDeviceInterface();
    hosted.initialise({ .sampleRate = 48000, .blockSize = 256, .inputChannels = 1, .outputChannels = 2 });
    hosted.prepareToPlay(48000, 256);
    dm.rescanMidiDeviceList();
    MessageManager::getInstance()->runDispatchLoopUntil(100);
    dm.dispatchPendingUpdates();
    dm.setCpuLimitBeforeMuting(1000);
    s.open(dir.getChildFile("Test.tracktionedit"));

    bool ok = true;
    s.addTrack(true);
    auto audioTrack = te::getAudioTracks(*s.edit)[0];
    auto midiTrack = s.track();
    for (auto* in : s.edit->getAllInputDevices()) {
        auto* target = in->getInputDevice().getDeviceType() == te::InputDevice::waveDevice ? audioTrack : midiTrack;
        auto result = in->setTarget(target->itemID, true, nullptr, 0);
        if (result) in->setRecordingEnabled(target->itemID, true);
    }
    s.edit->dispatchPendingUpdatesSynchronously();
    s.edit->getTransport().record(false);
    AudioBuffer<float> incoming(2, 256);
    MidiBuffer events;
    for (int block = 0; block < 375; ++block) {
        incoming.clear();
        events.clear();
        for (int i = 0; i < 256; ++i)
            incoming.setSample(0, i, .25f * std::sin((block * 256 + i) * MathConstants<double>::twoPi * 220 / 48000));
        if (block == 0) events.addEvent(MidiMessage::noteOn(1, 60, (uint8)100), 0);
        if (block == 188) events.addEvent(MidiMessage::noteOff(1, 60), 0);
        hosted.processBlock(incoming, events);
        if (block % 16 == 0) {
            MessageManager::getInstance()->runDispatchLoopUntil(1);
            Thread::sleep(1);
        }
    }
    s.edit->getTransport().stop(false, true);
    MessageManager::getInstance()->runDispatchLoopUntil(50);
    ok &= check(!audioTrack->getClips().isEmpty(), "audio recording creates clip");
    {
        bool anyNonTrackWaveIn = false, allMono = true;
        for (int i = 0; i < dm.getNumWaveInDevices(); ++i)
            if (auto* w = dm.getWaveInDevice(i))
                if (!w->isTrackDevice()) { anyNonTrackWaveIn = true; allMono &= (w->getChannels().getNumChannels() != 2); }
        ok &= check(anyNonTrackWaveIn && allMono, "audio inputs default to mono");
    }
    if (!audioTrack->getClips().isEmpty()) {
        auto* wave = dynamic_cast<te::WaveAudioClip*>(audioTrack->getClips()[0]);
        AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> recorded(wave ? formats.createReaderFor(wave->getSourceFileReference().getFile()) : nullptr);
        ok &= check(recorded && std::abs(recorded->lengthInSamples - 96000) < 512, "recorded audio has expected sample count");
        if (recorded) {
            AudioBuffer<float> data(1, (int)recorded->lengthInSamples);
            recorded->read(&data, 0, data.getNumSamples(), 0, true, false);
            ok &= check(data.getMagnitude(0, data.getNumSamples()) > .2f, "recorded audio contains input signal");
        }
    }
    bool capturedMidi = false;
    for (auto* c : midiTrack->getClips())
        if (auto* mc = dynamic_cast<te::MidiClip*>(c))
            capturedMidi |= mc->getSequence().getNumNotes() > 0;
    ok &= check(capturedMidi, "MIDI recording captures note events");

    s.save();
    s.open(dir.getChildFile("Composition.tracktionedit"));
    s.addTrack(true);
    auto* clip = s.newMidiClip();
    clip->getSequence().addNote(60, bp(0), bd(1), 100, 0, &s.edit->getUndoManager());
    clip->getSequence().addNote(64, bp(1), bd(1), 90, 0, &s.edit->getUndoManager());
    s.track()->getVolumePlugin()->setVolumeDb(-6);
    s.track()->getVolumePlugin()->setPan(.25f);
    s.addPlugin(te::EqualiserPlugin::xmlTypeName);
    auto* volume = s.track()->getVolumePlugin();
    s.edit->getUndoManager().clearUndoHistory();
    s.edit->getUndoManager().beginNewTransaction("Track gain");
    volume->setVolumeDb(-12);
    s.edit->getUndoManager().beginNewTransaction();
    ok &= check(s.edit->getUndoManager().getUndoDescription() == "Track gain", "named ValueTree undo history");
    s.undo(false);
    ok &= check(std::abs(volume->getVolumeDb() + 6) < .1f, "gain property undo restores value");
    s.undo(true);
    ok &= check(std::abs(volume->getVolumeDb() + 12) < .1f, "gain property redo restores value");
    volume->setVolumeDb(-6);
    volume->volParam->getCurve().addPoint(tp(0), volume->getSliderPos(), 0, &s.edit->getUndoManager());
    const int savedTrackCount = te::getAudioTracks(*s.edit).size();
    const int midiTrackIdx = s.selectedTrack;
    ok &= check(s.save(), "project saved");
    auto file = s.file;
    s.open(file);
    s.selectedTrack = midiTrackIdx;
    ok &= check(te::getAudioTracks(*s.edit).size() == savedTrackCount, "track count survives reload");
    auto* loaded = dynamic_cast<te::MidiClip*>(s.track()->getClips()[0]);
    ok &= check(loaded && loaded->getSequence().getNumNotes() == 2, "MIDI notes survive reload");
    ok &= check(std::abs(s.track()->getVolumePlugin()->getVolumeDb() + 6) < .1f, "mixer state survives reload");
    ok &= check(s.track()->pluginList.getPlugins().size() >= 4, "instrument and inserts survive reload");
    if (loaded) {
        s.edit->getUndoManager().beginNewTransaction("Test note");
        loaded->getSequence().addNote(67, bp(2), bd(1), 100, 0, &s.edit->getUndoManager());
        s.edit->getUndoManager().beginNewTransaction();
        s.edit->getUndoManager().undo();
        ok &= check(loaded->getSequence().getNumNotes() == 2, "MIDI undo");
    }
    auto* track = s.track();
    auto before = track->getClips().size();
    if (loaded) track->splitClip(*loaded, tp(1));
    ok &= check(track->getClips().size() == before + 1, "nondestructive clip split");

    auto& pm = s.engine.getPluginManager();
    te::ExternalPlugin* externalGain = nullptr;
    for (auto* format : pm.pluginFormatManager.getFormats()) {
        if (format->getName() == "LV2") {
            OwnedArray<PluginDescription> descriptions;
            format->findAllTypesForFile(descriptions, "urn:minidaw:test-gain");
            ok &= check(!descriptions.isEmpty(), "native LV2 discovery");
            if (!descriptions.isEmpty()) {
                pm.knownPluginList.addType(*descriptions[0]);
                s.addPlugin(te::ExternalPlugin::xmlTypeName, *descriptions[0]);
                for (auto* plugin : s.track()->pluginList.getPlugins())
                    if (auto* ep = dynamic_cast<te::ExternalPlugin*>(plugin)) externalGain = ep;
                ok &= check(externalGain && externalGain->getAudioPluginInstance(), "LV2 instantiated as track insert");
                if (externalGain) {
                    s.edit->dispatchPendingUpdatesSynchronously();
                    AudioBuffer<float> silent(2, 256);
                    MidiBuffer noEvents;
                    for (int i = 0; i < 8; ++i) { silent.clear(); hosted.processBlock(silent, noEvents); }
                    auto* instance = externalGain->getAudioPluginInstance();
                    if (instance && !instance->getParameters().isEmpty()) {
                        auto parameters = externalGain->getAutomatableParameters();
                        for (auto* param : parameters) {
                            std::cout << "Engine parameter: " << param->getParameterName() << " = " << param->getCurrentValue() << std::endl;
                            if (param->getParameterName() == "Gain") param->setParameter(.25f, sendNotification);
                        }
                        std::cout << "Native parameter: " << instance->getParameters()[0]->getName(80) << std::endl;
                        instance->getParameters()[0]->setValueNotifyingHost(.25f);
                        std::cout << "Native immediate value: " << instance->getParameters()[0]->getValue() << std::endl;
                        for (int i = 0; i < 8; ++i) { silent.clear(); hosted.processBlock(silent, noEvents); }
                        MessageManager::getInstance()->runDispatchLoopUntil(50);
                        std::cout << "LV2 parameter before save: " << instance->getParameters()[0]->getValue() << std::endl;
                    }
                }
            }
        }
    }
    if (externalGain) {
        s.save();
        auto reloadFile = s.file;
        s.open(reloadFile);
        s.selectedTrack = midiTrackIdx;
        externalGain = nullptr;
        for (auto* plugin : s.track()->pluginList.getPlugins())
            if (auto* ep = dynamic_cast<te::ExternalPlugin*>(plugin)) externalGain = ep;
        auto* instance = externalGain ? externalGain->getAudioPluginInstance() : nullptr;
        if (instance && !instance->getParameters().isEmpty())
            std::cout << "LV2 parameter after reload: " << instance->getParameters()[0]->getValue() << std::endl;
        ok &= check(instance && !instance->getParameters().isEmpty() && std::abs(instance->getParameters()[0]->getValue() - .25f) < .01f,
                    "LV2 parameter state survives save and reload");
    }

    WavAudioFormat wav;
    te::Renderer::Parameters params(*s.edit);
    params.tracksToDo = te::toBitSet(te::getAllTracks(*s.edit));
    params.destFile = dir.getChildFile("render.wav");
    params.audioFormat = &wav;
    params.sampleRateForAudio = 48000;
    params.bitDepth = 24;
    params.time = { tp(0), tp(3) };
    params.useMasterPlugins = true;
    auto output = te::Renderer::renderToFile("Self-test render", params);
    AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> reader(fm.createReaderFor(output));
    ok &= check(reader && reader->lengthInSamples >= 144000, "offline WAV render length");
    if (reader) {
        AudioBuffer<float> data((int)reader->numChannels, (int)reader->lengthInSamples);
        reader->read(&data, 0, data.getNumSamples(), 0, true, true);
        ok &= check(data.getMagnitude(0, data.getNumSamples()) > .0001f, "render contains actual instrument audio");
    }

    ok &= runPlaylistTests(s, dir);

    {
        const Rectangle<int> area(100, 120, 1280, 720);
        const auto clamped = clampWindowBoundsToArea({ -50, 40, 1600, 900 }, area);
        ok &= check(clamped == area, "fullscreen window bounds clamped to workspace area");
        const auto shifted = clampWindowBoundsToArea({ 1200, 800, 400, 200 }, area);
        ok &= check(shifted == Rectangle<int>(980, 640, 400, 200), "fullscreen window position kept inside workspace area");
        const Rectangle<int> viewport(170, 26, 800, 400);
        ok &= check(Timeline::visibleClipCenterX({ 250, 40, 200, 60 }, viewport) == 350, "gain handle centered on fully visible clip");
        ok &= check(Timeline::visibleClipCenterX({ -300, 40, 1500, 60 }, viewport) == 570, "gain handle centered on visible portion of wide clip");

        const auto fwdLoop = Timeline::makeLoopRange(2.0, 6.0);
        const auto revLoop = Timeline::makeLoopRange(6.0, 2.0);
        const auto minLoop = Timeline::makeLoopRange(3.0, 3.0);
        ok &= check(std::abs(fwdLoop.getStart().inSeconds() - 2.0) < 1e-6 && std::abs(fwdLoop.getEnd().inSeconds() - 6.0) < 1e-6
                        && std::abs(revLoop.getStart().inSeconds() - 2.0) < 1e-6 && std::abs(revLoop.getEnd().inSeconds() - 6.0) < 1e-6
                        && minLoop.getLength().inSeconds() >= 0.05 - 1e-9,
                    "timeline loop active-region range supports forward, reverse and minimum span");

        Timeline tl(s);
        tl.setLoopIn(1.5, true);
        tl.setLoopOut(5.5, true);
        const auto lr = s.edit->getTransport().getLoopRange();
        ok &= check(s.edit->getTransport().looping
                        && std::abs(lr.getStart().inSeconds() - 1.5) < 1e-6
                        && std::abs(lr.getEnd().inSeconds() - 5.5) < 1e-6,
                    "timeline setLoopIn and setLoopOut update transport loop range");
        tl.toggleLoop();
        ok &= check(!s.edit->getTransport().looping, "timeline toggleLoop disables loop");

        // Multi-clip selectAll, copy/paste and duplicate tests
        tl.selectAll();
        const int beforeMedia = s.playlist->mediaClips().size();
        const int beforeAuto = s.playlist->automationClips().getNumChildren();
        const int selCount = tl.totalSelectedCount();
        ok &= check(selCount == beforeMedia + beforeAuto && selCount >= 2,
                    "timeline selectAll selects all media and automation clips");
        ok &= check(tl.copySelection() && tl.hasClipboard(), "timeline copySelection populates clipboard");
        ok &= check(tl.pasteAt(20.0, 0)
                        && s.playlist->mediaClips().size() == beforeMedia * 2
                        && s.playlist->automationClips().getNumChildren() == beforeAuto * 2,
                    "timeline pasteAt duplicates full multi-clip selection at target time");
        const int beforeDupMedia = s.playlist->mediaClips().size();
        const int beforeDupAuto = s.playlist->automationClips().getNumChildren();
        ok &= check(tl.duplicateSelection()
                        && s.playlist->mediaClips().size() == beforeDupMedia + beforeMedia
                        && s.playlist->automationClips().getNumChildren() == beforeDupAuto + beforeAuto,
                    "timeline duplicateSelection duplicates all selected clips as a group");

        // PianoRoll copy/paste/duplicate tests
        te::MidiClip* testMidi = nullptr;
        for (auto* c : s.playlist->mediaClips())
            if (auto* mc = dynamic_cast<te::MidiClip*>(c)) { testMidi = mc; break; }
        if (testMidi) {
            PianoRoll roll(s, testMidi);
            roll.selectAllNotes();
            const int origNotes = testMidi->getSequence().getNumNotes();
            ok &= check(origNotes > 0 && roll.duplicateSelectedNotes()
                            && testMidi->getSequence().getNumNotes() == origNotes * 2,
                        "piano roll Ctrl+D duplicates all selected notes");
            ok &= check(roll.copySelectedNotes() && roll.pasteNotes()
                            && testMidi->getSequence().getNumNotes() == origNotes * 3,
                        "piano roll Ctrl+C / Ctrl+V copies and pastes selected notes");
        }

        // Generic Inspector object classification tests
        {
            te::WaveAudioClip* anyAudio = nullptr;
            for (auto* c : s.playlist->mediaClips())
                if (auto* wc = dynamic_cast<te::WaveAudioClip*>(c)) { anyAudio = wc; break; }
            InspectorSelection emptySel;
            ok &= check(InspectorPanel::classifySelection(emptySel, true) == InspectedKind::Lane
                            && InspectorPanel::classifySelection(emptySel, false) == InspectedKind::Track,
                        "inspector classifies empty selection as lane or track");
            if (anyAudio && testMidi) {
                InspectorSelection audioSel; audioSel.clips.add(anyAudio);
                InspectorSelection midiSel; midiSel.clips.add(testMidi);
                InspectorSelection multiSel; multiSel.clips.add(anyAudio); multiSel.clips.add(testMidi);
                InspectorSelection autoSel;
                if (s.playlist->automationClips().getNumChildren() > 0)
                    autoSel.autos.add(s.playlist->automationClips().getChild(0));
                ok &= check(InspectorPanel::classifySelection(audioSel, true) == InspectedKind::AudioClip
                                && InspectorPanel::classifySelection(midiSel, true) == InspectedKind::MidiClip
                                && InspectorPanel::classifySelection(multiSel, true) == InspectedKind::MultiSelection
                                && (autoSel.autos.isEmpty() || InspectorPanel::classifySelection(autoSel, true) == InspectedKind::AutomationClip),
                            "inspector classifies audio clip, MIDI clip, automation clip and multi-selection");
            }
        }

        // Tempo update, Stretch-mode beat-lock, and Untitled overwrite protection tests
        {
            const double prevBpm = s.edit->tempoSequence.getTempo(0)->getBpm();
            s.setBpm(140.0);
            const double fourBeatsSec = s.edit->tempoSequence.toTime(bp(4)).inSeconds();
            ok &= check(std::abs(s.edit->tempoSequence.getTempo(0)->getBpm() - 140.0) < 1e-6
                            && std::abs(fourBeatsSec - (240.0 / 140.0)) < 1e-4,
                        "session setBpm updates tempoSequence and beat-to-time mapping immediately");

            // Stretch mode locks audio clip start & end beats across tempo changes
            te::AudioClipBase* stretchAudio = nullptr;
            for (auto* c : s.playlist->mediaClips())
                if (auto* ab = dynamic_cast<te::AudioClipBase*>(c)) { stretchAudio = ab; break; }
            if (stretchAudio) {
                s.setBpm(120.0);
                const int stretchedCount = s.setAllClipsStretchMode(true);
                ok &= check(stretchedCount > 0 && stretchAudio->getAutoTempo()
                                && stretchAudio->getTimeStretchMode() != te::TimeStretcher::disabled
                                && stretchAudio->getSyncType() == te::Clip::syncBarsBeats,
                            "setAllClipsStretchMode(true) enables autoTempo and beat sync on all audio clips");
                const double startBeat120 = s.edit->tempoSequence.toBeats(stretchAudio->getPosition().getStart()).inBeats();
                const double endBeat120 = s.edit->tempoSequence.toBeats(stretchAudio->getPosition().getEnd()).inBeats();
                s.setBpm(150.0);
                const double startBeat150 = s.edit->tempoSequence.toBeats(stretchAudio->getPosition().getStart()).inBeats();
                const double endBeat150 = s.edit->tempoSequence.toBeats(stretchAudio->getPosition().getEnd()).inBeats();
                s.setBpm(90.0);
                const double startBeat90 = s.edit->tempoSequence.toBeats(stretchAudio->getPosition().getStart()).inBeats();
                const double endBeat90 = s.edit->tempoSequence.toBeats(stretchAudio->getPosition().getEnd()).inBeats();
                ok &= check(std::abs(startBeat120 - startBeat150) < 1e-3
                                && std::abs(endBeat120 - endBeat150) < 1e-3
                                && std::abs(startBeat120 - startBeat90) < 1e-3
                                && std::abs(endBeat120 - endBeat90) < 1e-3,
                            "stretched audio clip keeps start and end beat positions locked across tempo changes");
                s.setAllClipsStretchMode(false);
                ok &= check(!stretchAudio->getAutoTempo()
                                && stretchAudio->getTimeStretchMode() == te::TimeStretcher::disabled,
                            "setAllClipsStretchMode(false) disables autoTempo and stretch mode on all audio clips");

                // Fit-to-bars (4 bars) and loop-based fit-to-bars (2 bars) + scaleClipStretch
                s.setBpm(120.0);
                s.fitClipToBars(*stretchAudio, 4.0, false);
                const double fourBarLen120 = stretchAudio->getPosition().getLength().inSeconds();
                s.setBpm(150.0);
                const double fourBarBeats150 = (s.edit->tempoSequence.toBeats(stretchAudio->getPosition().getEnd())
                                              - s.edit->tempoSequence.toBeats(stretchAudio->getPosition().getStart())).inBeats();
                ok &= check(std::abs(fourBarLen120 - 8.0) < 0.02 && std::abs(fourBarBeats150 - 16.0) < 0.05,
                            "fitClipToBars(4) stretches clip to 4 bars and keeps it locked across tempo changes");

                s.setBpm(120.0);
                stretchAudio->setLoopRange({ tp(0.0), tp(2.0) });
                s.fitClipToBars(*stretchAudio, 2.0, true);
                const double loopBeats = stretchAudio->getLoopLengthBeats().inBeats();
                ok &= check(stretchAudio->isLooping() && std::abs(loopBeats - 8.0) < 0.05,
                            "fitClipToBars(2, useLoopRegion) stretches active loop region to exactly 2 bars");

                const double beforeHalf = stretchAudio->getPosition().getLength().inSeconds();
                const double speedBeforeHalf = Timeline::effectiveSpeedRatio(*stretchAudio, 120.0);
                s.scaleClipStretch(*stretchAudio, 0.5);
                const double speedAfterHalf = Timeline::effectiveSpeedRatio(*stretchAudio, 120.0);
                ok &= check(std::abs(stretchAudio->getPosition().getLength().inSeconds() - beforeHalf * 0.5) < 0.02
                                && std::abs(speedAfterHalf - speedBeforeHalf * 2.0) < 0.02,
                            "scaleClipStretch(0.5) halves clip length and doubles effective waveform speed");
                stretchAudio->disableLooping();
                s.resetClipStretch(*stretchAudio);
            }
            s.setBpm(prevBpm);

            tl.reset();
            const auto untitledFile = dir.getChildFile("Untitled.tracktionedit");
            ok &= check(s.open(untitledFile) && s.isUntitled(), "untitled session is detected");
            ok &= check(!s.save(), "untitled project refuses direct overwrite via save()");

            // FL-style mixer defaults, assignment, docking, grouping & sends
            {
                auto mixChs = s.mixerChannels();
                auto* src0 = te::getAudioTracks(*s.edit).getFirst();
                ok &= check(mixChs.size() == 4 && src0 != nullptr
                                && !Session::isMixerChannel(src0)
                                && src0->getOutput().getDestinationTrack() == nullptr,
                            "new project starts with 4 empty mixer channels and unassigned source direct to Master");
                if (src0 && !mixChs.isEmpty()) {
                    s.assignToMixerChannel(*src0, mixChs[0]);
                    ok &= check(src0->getOutput().getDestinationTrack() == mixChs[0]
                                    && s.assignedSourceCount(*mixChs[0]) == 1,
                                "source assigns cleanly to mixer channel");
                    Session::setMixerDock(*mixChs[0], "left");
                    Session::setMixerGroup(*mixChs[0], "Drums");
                    auto* sendBus = s.addSendChannel("Reverb Send");
                    ok &= check(sendBus != nullptr && Session::isSendChannel(sendBus)
                                    && Session::mixerDock(*sendBus) == "right"
                                    && s.routeSend(*mixChs[0], *sendBus, -9.0f),
                                "send channel docks right and routes AuxSend from mixer channel");
                    ok &= check(Session::mixerDock(*mixChs[0]) == "left"
                                    && Session::mixerGroup(*mixChs[0]) == "Drums",
                                "mixer channel dock side and group metadata persist");
                }
            }

            // FL-style playlist: 24+ auto-expanding rows, sub-tracks, collapse & parent mute
            {
                ok &= check(s.playlist->numLanes() >= 24, "FL-style playlist initializes with at least 24 open rows");
                s.playlist->setSubLane(2, true);
                ok &= check(s.playlist->isSubLane(2) && s.playlist->parentLaneOf(2) == 1 && s.playlist->hasSubLanes(1),
                            "playlist sub-track groups cleanly under parent track above");
                s.playlist->setCollapsed(1, true);
                ok &= check(s.playlist->isLaneHidden(2), "collapsing parent track hides its sub-track");
                s.playlist->setCollapsed(1, false);
                s.playlist->lane(1).setProperty("muted", true, nullptr);
                ok &= check(s.playlist->laneMuted(2), "muting parent track mutes its sub-track");
                s.playlist->lane(1).setProperty("muted", false, nullptr);
            }

            // Count-in, punch in/out, Master inserts & out-of-process scanner command parsing
            {
                s.setCountInMode(te::Edit::CountIn::twoBar);
                const bool ci2 = s.countInMode() == te::Edit::CountIn::twoBar && s.edit->clickTrackEnabled;
                s.setCountInMode(te::Edit::CountIn::none);
                s.setPunchInOut(true);
                const bool punchOn = s.punchInOut();
                s.setPunchInOut(false);
                ok &= check(ci2 && s.countInMode() == te::Edit::CountIn::none && punchOn && !s.punchInOut(),
                            "count-in bars and punch in/out recording modes toggle cleanly");

                const int beforeMaster = s.edit->getMasterPluginList().getPlugins().size();
                s.masterSelected = true;
                s.addPlugin(te::EqualiserPlugin::xmlTypeName);
                s.addPlugin(te::FourOscPlugin::xmlTypeName); // Must be ignored on Master
                const int afterMaster = s.edit->getMasterPluginList().getPlugins().size();
                s.masterSelected = false;
                ok &= check(afterMaster == beforeMaster + 1,
                            "Master bus accepts effect inserts and rejects synth instruments");

                int exitCode = -1;
                const bool normalIgnored = !OutOfProcessPluginScanner::runChildScanIfRequested("--self-test /tmp", exitCode);
                const bool malformedHandled = OutOfProcessPluginScanner::runChildScanIfRequested("--scan-plugin-file VST3", exitCode) && exitCode != 0;
                ok &= check(normalIgnored && malformedHandled,
                            "out-of-process plugin scanner parses child scan requests safely");
            }

            // 4-band EQ analytical biquad frequency response check
            {
                const double peakAtCenter = EqualiserEditor::bandMagnitudeDb(1, 48000.0, 1000.0f, 1.0f, 6.0f, 1000.0);
                const double peakFarAway  = EqualiserEditor::bandMagnitudeDb(1, 48000.0, 1000.0f, 1.0f, 6.0f, 40.0);
                const double shelfAtBass  = EqualiserEditor::bandMagnitudeDb(0, 48000.0, 200.0f, 0.7f, 6.0f, 30.0);
                const double shelfAtHigh  = EqualiserEditor::bandMagnitudeDb(0, 48000.0, 200.0f, 0.7f, 6.0f, 12000.0);
                ok &= check(std::abs(peakAtCenter - 6.0) < 0.25 && std::abs(peakFarAway) < 0.25
                                && std::abs(shelfAtBass - 6.0) < 0.5 && std::abs(shelfAtHigh) < 0.25,
                            "4-band EQ analytical biquad frequency response matches peak and shelf targets");
            }

            // PanelWindow always-on-top pin toggle (requires a display server on Linux)
            {
               #if JUCE_LINUX
                const bool hasDisplay = std::getenv("DISPLAY") != nullptr || std::getenv("WAYLAND_DISPLAY") != nullptr;
               #else
                const bool hasDisplay = true;
               #endif
                if (hasDisplay) {
                    Component dummy;
                    PanelWindow pw("Test Pin Window", dummy, 200, 120, 120, 80, 400, 300, DocumentWindow::closeButton, false);
                    pw.setPinned(true);
                    const bool pinnedOn = pw.isPinned() && pw.isAlwaysOnTop();
                    pw.setPinned(false);
                    const bool pinnedOff = !pw.isPinned() && !pw.isAlwaysOnTop();
                    ok &= check(pinnedOn && pinnedOff, "PanelWindow always-on-top toggle updates window state");
                }
            }

            // MIDI Learn: focused edit, CC learn binding, live CC control, persistence & clear
            {
                auto* focused = s.engine.getUIBehaviour().getCurrentlyFocusedEdit();
                ok &= check(focused == s.edit.get(),
                            "UIBehaviour reports active Session edit for MIDI Learn routing");

                const int mappedTrackIdx = s.selectedTrack;
                auto* tr = s.track();
                auto* vol = tr ? tr->getVolumePlugin() : nullptr;
                auto volParam = vol ? vol->volParam : te::AutomatableParameter::Ptr{};
                if (volParam) {
                    s.startMidiLearnForParameter(volParam);
                    auto& pcm = s.edit->getParameterControlMappings();
                    pcm.sendChange(74, 0.5f, 1);
                    MessageManager::getInstance()->runDispatchLoopUntil(50);
                    s.setMidiLearnActive(false);

                    int ch = -1, cc = -1;
                    const bool mapped = pcm.getParameterMapping(*volParam, ch, cc) && cc == 74 && ch == 1;
                    const float before = volParam->getCurrentNormalisedValue();
                    pcm.sendChange(74, 0.25f, 1);
                    const float after = volParam->getCurrentNormalisedValue();
                    ok &= check(mapped && std::abs(after - 0.25f) < 0.02f && std::abs(after - before) > 0.05f,
                                "MIDI Learn binds CC 74 Ch 1 to track volume and live CC moves parameter");

                    const auto learnFile = dir.getChildFile("MidiLearnTest").getChildFile("MidiLearnTest.tracktionedit");
                    const bool savedLearn = s.saveAs(learnFile) && s.open(learnFile);
                    s.selectedTrack = mappedTrackIdx;
                    auto* reloadedTr = s.track();
                    auto* reloadedVol = reloadedTr ? reloadedTr->getVolumePlugin() : nullptr;
                    int rCh = -1, rCc = -1;
                    const bool persisted = savedLearn && reloadedVol && reloadedVol->volParam
                                        && s.edit->getParameterControlMappings().getParameterMapping(*reloadedVol->volParam, rCh, rCc)
                                        && rCc == 74 && rCh == 1;
                    ok &= check(persisted, "MIDI Learn mapping survives project save and reload");

                    if (reloadedVol && reloadedVol->volParam) {
                        s.clearMidiMapping(*reloadedVol->volParam);
                        ok &= check(s.midiMappingLabel(*reloadedVol->volParam).isEmpty(),
                                    "clearMidiMapping removes parameter CC binding");
                    }
                    // Re-open untitled so saveAs test below remains valid
                    s.open(untitledFile);
                }
            }

            // NI Display Protocol (Komplete Kontrol S49 MK2 / Maschine MK3 480x272 RGB565)
            {
                std::vector<uint16_t> prev((size_t)(NiDisplayProtocol::kWidth * NiDisplayProtocol::kHeight), 0);
                std::vector<uint16_t> curr = prev;
                curr[10 * NiDisplayProtocol::kWidth + 5] = NiDisplayProtocol::colourToRgb565(0, 210, 168);
                auto dirty = NiDisplayProtocol::computeDirtyRect(prev, curr);
                std::vector<uint8_t> packet;
                const bool encoded = NiDisplayProtocol::encodeFrame(1, dirty, curr, packet);
                const bool validHeader = encoded && packet.size() == NiDisplayProtocol::frameByteSize(dirty.w, dirty.h)
                                      && packet[0] == 0x84 && packet[2] == 1 && packet[3] == 0x60
                                      && (dirty.x & 1) == 0 && (dirty.w & 1) == 0;
                ok &= check(validHeader, "NI 480x272 RGB565 display protocol encodes dirty rect with valid header and alignment");

                Image leftImg(Image::ARGB, NiDisplayProtocol::kWidth, NiDisplayProtocol::kHeight, true);
                Image rightImg(Image::ARGB, NiDisplayProtocol::kWidth, NiDisplayProtocol::kHeight, true);
                NiControllerSnapshot snap;
                snap.projectName = "S49Test";
                snap.trackName = "Synth Lead";
                snap.bpm = 128.0;
                snap.params[0] = { "Cutoff", "4.2 kHz", 0.65f, true };
                KompleteKontrolS49::renderLeftScreen(leftImg, snap, "Komplete Kontrol S49 MK2");
                KompleteKontrolS49::renderRightScreen(rightImg, snap);
                std::vector<uint16_t> left565, right565;
                NiDisplayProtocol::imageToRgb565(leftImg, left565);
                NiDisplayProtocol::imageToRgb565(rightImg, right565);
                ok &= check(left565.size() == (size_t)(480 * 272) && right565.size() == (size_t)(480 * 272),
                            "Komplete Kontrol S49 MK2 dual-screen renderer produces valid 480x272 RGB565 frames");
            }

            // Catch MIDI routing: toggle MIDI input on specific channels (including layering & turn off)
            {
                s.addTrack(true);
                auto* chA = s.track();
                s.addTrack(true);
                auto* chB = s.track();
                if (chA && chB) {
                    const bool enabledA = s.setCatchMidi(*chA, true);
                    const bool catchingA = s.isCatchingMidi(*chA) && s.catchMidiDeviceName(*chA).isNotEmpty();
                    const bool enabledB = s.setCatchMidi(*chB, true);
                    const bool catchingBoth = s.isCatchingMidi(*chA) && s.isCatchingMidi(*chB);
                    const bool disabledA = s.setCatchMidi(*chA, false);
                    const bool onlyB = !s.isCatchingMidi(*chA) && s.isCatchingMidi(*chB);
                    s.setCatchMidi(*chB, false);
                    const bool noneAfter = !s.isCatchingMidi(*chA) && !s.isCatchingMidi(*chB);
                    ok &= check(enabledA && catchingA && enabledB && catchingBoth && disabledA && onlyB && noneAfter,
                                "Catch MIDI toggles live MIDI routing per channel, supports layering, and cleanly turns off");
                }

                // MIDI activity indicator state (lock-free monitor ignores clock/active-sense, tracks notes & CC)
                const auto beforeCount = s.midiActivity().eventCount;
                s.recordMidiActivity(MidiMessage::midiClock());
                const bool clockIgnored = s.midiActivity().eventCount == beforeCount;
                s.recordMidiActivity(MidiMessage::noteOn(1, 60, (uint8)100));
                const auto noteSnap = s.midiActivity();
                s.recordMidiActivity(MidiMessage::controllerEvent(1, 74, 64));
                const auto ccSnap = s.midiActivity();
                ok &= check(clockIgnored && noteSnap.eventCount == beforeCount + 1 && noteSnap.summary() == "C4 v100"
                            && ccSnap.eventCount == beforeCount + 2 && ccSnap.summary() == "CC74 64",
                            "MIDI activity monitor ignores clock and tracks NoteOn/CC events lock-free");
            }

            const auto savedFile = dir.getChildFile("NamedSong").getChildFile("NamedSong.tracktionedit");
            ok &= check(s.saveAs(savedFile) && !s.isUntitled() && savedFile.existsAsFile(),
                        "saveAs persists untitled session to a named project");
        }
    }

    s.edit->getTransport().stop(false, true);
    s.selectedClip = nullptr;
    s.selectedAutomation = {};
    s.playlist.reset();
    s.replaceEdit(nullptr);
    dm.deviceManager.closeAudioDevice();
    dm.removeHostedAudioDeviceInterface();
    return ok;
}

} // namespace minidaw
