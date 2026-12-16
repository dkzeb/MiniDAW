#pragma once

static bool runPlaylistTests(Session& s,const File& dir) {
    auto check=[](bool pass,const char* label) {std::cout<<(pass?"PASS ":"FAIL ")<<label<<std::endl;return pass;};
    bool ok=true;
    auto legacy=s.edit->state.createCopy();legacy.removeChild(legacy.getChildWithName("MINIDAW_PLAYLIST"),nullptr);
    auto legacyFile=dir.getChildFile("Legacy.tracktionedit");legacy.createXml()->writeTo(legacyFile);
    int oldSources=te::getAudioTracks(*s.edit).size();s.open(legacyFile);s.selectedTrack=1;
    ok &= check(s.playlist->numLanes()>=4 && te::getAudioTracks(*s.edit).size()==oldSources,"legacy migration creates layout without extra audio channels");
    auto* midi=dynamic_cast<te::MidiClip*>(s.track()->getClips()[0]);if(!midi) return false;
    auto sourceID=midi->getTrack()->itemID;int oldLane=s.playlist->laneOf(*midi);double oldStart=midi->getPosition().getStart().inSeconds();
    s.edit->getUndoManager().clearUndoHistory();s.edit->getUndoManager().beginNewTransaction("Move playlist clip");
    midi->setStart(tp(2),false,true);s.playlist->assign(*midi,3,s.playlist->undo());
    ok &= check(midi->getTrack()->itemID==sourceID && s.playlist->laneOf(*midi)==3,"vertical MIDI move preserves instrument and insert routing");
    s.undo(false);
    ok &= check(s.playlist->laneOf(*midi)==oldLane && std::abs(midi->getPosition().getStart().inSeconds()-oldStart)<.00001,"playlist move undo restores lane and position together");
    s.undo(true);
    ok &= check(s.playlist->laneOf(*midi)==3 && std::abs(midi->getPosition().getStart().inSeconds()-2)<.00001,"playlist move redo");
    auto* copy=dynamic_cast<te::MidiClip*>(s.playlist->duplicate(*midi,4,0).get());
    ok &= check(copy && copy->itemID!=midi->itemID && copy->getTrack()->itemID==sourceID,"duplicate has new identity and retains source");
    if(copy) {
        int originalNotes=midi->getSequence().getNumNotes();copy->getSequence().addNote(72,bp(0),bd(.5),90,0,s.playlist->undo());
        ok &= check(midi->getSequence().getNumNotes()==originalNotes,"duplicate MIDI notes edit independently");
        s.addTrack(true);auto* alternate=s.track();
        ok &= check(s.playlist->route(*copy,*alternate) && copy->getTrack()==alternate && s.playlist->laneOf(*copy)==0,"explicit source reassignment is independent of playlist lane");
    }
    if(copy) ok &= check(!s.playlist->route(*copy,*te::getAudioTracks(*s.edit)[0]),"MIDI cannot be silently rerouted into an audio-only source");
    s.selectedTrack=te::getAudioTracks(*s.edit).size()-1;s.selectedLane=0;s.edit->getTransport().setPosition(tp(0));
    ok &= check(s.importFile(dir.getChildFile("Track 1_Take_1.wav")),"recorded audio imported into playlist");
    auto* wave=dynamic_cast<te::WaveAudioClip*>(s.selectedClip.get());if(!wave) return false;
    ok &= check(s.selectedTrack==0 && s.playlist->laneOf(*wave)==0,"audio import from instrument selection chooses audio source and keeps lane");
    s.playlist->assign(*midi,0,s.playlist->undo());
    ok &= check(s.playlist->laneOf(*wave)==s.playlist->laneOf(*midi) && wave->getTrack()!=midi->getTrack(),"audio and MIDI share a lane but keep separate routing");
    s.playlist->lane(0).setProperty("muted",true,s.playlist->undo());s.playlist->applyLaneMutes();
    ok &= check(wave->isMuted() && midi->isMuted(),"lane mute reaches audio and MIDI on different sources");
    s.playlist->lane(0).setProperty("muted",false,s.playlist->undo());s.playlist->applyLaneMutes();
    ok &= check(!wave->isMuted() && !midi->isMuted(),"unmuting lane restores media clips");
    auto* gain=s.track()->getVolumePlugin()->volParam.get();float baseline=gain->getCurrentValue();
    s.edit->getUndoManager().beginNewTransaction("Create automation clip");
    auto automation=s.playlist->createAutomation(*gain,2,0,2);
    automation.getChild(0).setProperty("value",.05,s.playlist->undo());automation.getChild(1).setProperty("value",.85,s.playlist->undo());
    s.playlist->compileAutomation();
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(1),0)-.45)<.0001,"automation clip compiles an interpolated native parameter curve");
    WavAudioFormat wav;te::Renderer::Parameters params(*s.edit);Array<te::Track*> tracks;tracks.add(te::getAudioTracks(*s.edit)[0]);
    params.tracksToDo=te::toBitSet(tracks);params.destFile=dir.getChildFile("automation-render.wav");params.audioFormat=&wav;
    params.sampleRateForAudio=48000;params.bitDepth=24;params.time={tp(0),tp(2)};params.useMasterPlugins=true;
    auto out=te::Renderer::renderToFile("Playlist automation regression",params);
    AudioFormatManager fm;fm.registerBasicFormats();std::unique_ptr<AudioFormatReader> reader(fm.createReaderFor(out));
    bool audibleAutomation=false;
    if(reader && reader->lengthInSamples>=90000) {
        AudioBuffer<float> data((int)reader->numChannels,(int)reader->lengthInSamples);reader->read(&data,0,data.getNumSamples(),0,true,true);
        float early=data.getRMSLevel(0,4800,7200),late=data.getRMSLevel(0,72000,7200);
        std::cout<<"Automation render RMS early="<<early<<" late="<<late<<std::endl;audibleAutomation=late>early*2 && late>.001;
    }
    ok &= check(audibleAutomation,"automation changes actual rendered audio, not only the UI");
    s.edit->getUndoManager().beginNewTransaction("Move automation clip");automation.setProperty("start",4.0,s.playlist->undo());automation.setProperty("lane",s.playlist->laneID(1),s.playlist->undo());s.playlist->compileAutomation();
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(1),0)-baseline)<.0001 && std::abs(gain->getCurve().getValueAt(tp(5),0)-.45)<.0001,"moving automation moves its sound and restores baseline outside the clip");
    s.undo(false);
    ok &= check((double)automation["start"]==0 && std::abs(gain->getCurve().getValueAt(tp(1),0)-.45)<.0001,"automation move undo recompiles DSP without a second history");
    s.undo(true);
    auto overlay=s.playlist->createAutomation(*gain,1,5,.5);for(auto p:overlay) if(p.hasType("POINT")) p.setProperty("value",.2,s.playlist->undo());
    s.playlist->compileAutomation();
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(5.25),0)-.2)<.0001 && std::abs(gain->getCurve().getValueAt(tp(5.75),0)-.75)<.0002,"automation overlap uses latest start then resumes underlying curve");
    automation.setProperty("stepped",true,s.playlist->undo());s.playlist->compileAutomation();
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(4.5),0)-.05)<.0001,"step automation holds its previous value");
    automation.setProperty("stepped",false,s.playlist->undo());
    s.edit->getUndoManager().beginNewTransaction("Mute playlist lane");s.playlist->lane(1).setProperty("muted",true,s.playlist->undo());s.playlist->compileAutomation();
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(5.25),0)-baseline)<.0001,"muting an automation lane restores parameter baseline");
    s.undo(false);
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(5.25),0)-.2)<.0001,"lane mute undo restores automation");
    auto autoCopy=s.playlist->duplicateAutomation(automation,7,2);autoCopy.setProperty("offset",1.0,s.playlist->undo());autoCopy.setProperty("length",1.0,s.playlist->undo());s.playlist->compileAutomation();
    ok &= check(autoCopy["id"]!=automation["id"] && std::abs(gain->getCurve().getValueAt(tp(7),0)-.45)<.0001,"automation copy and source-offset trim preserve the curve");
    auto* pan=s.track()->getVolumePlugin()->panParam.get();s.playlist->bind(autoCopy,*pan);s.playlist->compileAutomation();
    ok &= check(std::abs(pan->getCurve().getValueAt(tp(7),0)+.1)<.0001 && std::abs(gain->getCurve().getValueAt(tp(7),0)-baseline)<.0001,"automation retarget restores old parameter and drives the new one");
    s.playlist->bind(autoCopy,*gain);s.playlist->compileAutomation();
    auto autoID=automation["id"].toString();auto mediaID=wave->itemID.toString();s.selectedClip=nullptr;s.selectedAutomation={};
    int sourcesBeforeBus=te::getAudioTracks(*s.edit).size(),lanesBeforeBus=s.playlist->numLanes();s.addBus();s.playlist->ensureMediaLanes(nullptr);
    ok &= check(te::getAudioTracks(*s.edit).size()==sourcesBeforeBus+1 && s.playlist->numLanes()==lanesBeforeBus,"mixer bus can be added without a playlist lane");
    s.playlist->compileAutomation();
    s.file=dir.getChildFile("Playlist.tracktionedit");auto projectFile=s.file;s.edit->editFileRetriever=[projectFile] {return projectFile;};s.edit->filePathResolver=[projectFile](const String& path) {return projectFile.getParentDirectory().getChildFile(path);};
    s.playlist->lane(0).setProperty("colourIndex",3,s.playlist->undo());
    s.playlist->lane(0).setProperty("icon","Mixer",s.playlist->undo());
    s.edit->state.setProperty("minidawScale",13,&s.edit->getUndoManager());
    ok &= check(s.save(),"playlist project saved");auto file=s.file;s.open(file);
    bool foundAuto=false,foundMedia=false;
    for(auto c:s.playlist->automationClips()) if(c["id"].toString()==autoID) foundAuto=(double)c["start"]==4 && s.playlist->parameter(c)!=nullptr;
    for(auto* c:s.playlist->mediaClips()) if(c->itemID.toString()==mediaID) foundMedia=s.playlist->laneOf(*c)==0 && c->getSourceFileReference().getFile().existsAsFile();
    ok &= check(foundAuto && foundMedia,"playlist lanes, media, automation binding and points survive reload");
    gain=te::getAudioTracks(*s.edit)[0]->getVolumePlugin()->volParam.get();
    ok &= check(std::abs(gain->getCurve().getValueAt(tp(5.25),0)-.2)<.0001,"reloaded automation still drives native DSP curve");
    // Lane 0 has wave ending before 10s, lane 1 has midi, lane 2 has autoCopy ending at 8s.
    ok &= check(!s.playlist->laneFreeFrom(0,0.5) && s.playlist->laneFreeFrom(0,8.0),"lane is free only when no clip extends past start time");
    ok &= check(s.playlist->firstFreeLane(0.0,0)==3,"firstFreeLane picks first open lane from start time");
    ok &= check((int)s.playlist->lane(0)["colourIndex"]==3 && s.playlist->lane(0)["icon"].toString()=="Mixer"
                && s.scaleKey()==13 && Session::inScale(13,63) && !Session::inScale(13,64),
                "playlist lane styling and project scale survive reload");
    ok &= check(std::abs(quantizedMidiStart(.28,.25,1.0,.2)-.3)<1e-8
                && std::abs(quantizedMidiStart(.28,.25,.5,.2)-.29)<1e-8
                && std::abs(quantizedMidiStart(.97,.25,1.0,0)-1.0)<1e-8,
                "MIDI quantize applies nearest grid, strength and swing");
    auto& tempo=s.edit->tempoSequence;
    s.setMeterAt(bp(0),"9/8");
    auto nextBar=tempo.toBeats(te::tempo::BarsAndBeats{1,bd(0),9});
    s.setMeterAt(nextBar,"3/4");
    ok &= check(std::abs(nextBar.inBeats()-9.0)<1e-8
                && tempo.getTimeSigAt(nextBar).getStringTimeSig()=="3/4"
                && tempo.getTimeSigAt(nextBar-bd(.01)).getStringTimeSig()=="9/8",
                "odd-meter changes preserve the engine's bar boundary");
    s.undo(false);
    ok &= check(tempo.getTimeSigAt(nextBar).getStringTimeSig()=="9/8","meter insertion is undoable");
    s.undo(false);

    s.selectedTrack=0;
    auto eq=s.edit->getPluginCache().createNewPlugin(te::EqualiserPlugin::xmlTypeName,{});
    ValueTree preset("MINIDAW_PRESET");
    preset.setProperty("version",1,nullptr);
    auto presetFile=dir.getChildFile("Test.minidawpreset");
    if(eq) preset.addChild(eq->state.createCopy(),-1,nullptr);
    auto count=s.track()->pluginList.size();
    ok &= check(eq && preset.createXml()->writeTo(presetFile) && s.loadLocalPreset(presetFile)
                && s.track()->pluginList.size()==count+1,"local built-in preset inserts a new plugin");

    auto tracktionPreset=dir.getChildFile("Test.trkpreset");
    ValueTree wrappedPreset("PRESET");
    if(eq) wrappedPreset.addChild(eq->state.createCopy(),-1,nullptr);
    ok &= check(eq && wrappedPreset.createXml()->writeTo(tracktionPreset)
                && s.loadLocalPreset(tracktionPreset) && s.track()->pluginList.size()==count+2,
                "supported single-plugin Tracktion XML preset imports");
    bool ccOutput=false,ccUndo=false;
    for(auto* candidate:s.playlist->mediaClips()) {
        auto* midiClip=dynamic_cast<te::MidiClip*>(candidate);
        if(!midiClip) continue;
        auto& events=midiClip->getSequence();
        auto& undo=s.edit->getUndoManager();
        undo.beginNewTransaction("Test MIDI CC lane");
        const auto beat=midiClip->getContentBeatAtTime(midiClip->getPosition().getStart())+bd(.25);
        auto* event=events.addControllerEvent(beat,74,93<<7,&undo);
        if(event) {
            auto sequence=events.exportToPlaybackMidiSequence(*midiClip,te::MidiList::TimeBase::beats,false);
            for(auto* playback:sequence)
                ccOutput|=playback->message.isControllerOfType(74) && playback->message.getControllerValue()==93;
            undo.undo();
            ccUndo=events.getControllerEventAt(beat,74)==nullptr;
        }
        break;
    }
    ok &= check(ccOutput && ccUndo,"MIDI CC values reach playback and undo removes the event");

    auto factory=File::getSpecialLocation(File::currentExecutableFile).getParentDirectory()
        .getChildFile("../share/minidaw/Sounds");
    if(!factory.isDirectory()) factory=File(MINIDAW_BUILD_SOUNDS);
    bool factoryPresets=true;
    for(const auto* name:{"Starter EQ","Starter Delay","Starter Reverb"})
        factoryPresets &= s.loadLocalPreset(factory.getChildFile("Presets/"+String(name)+".minidawpreset"));
    ok &= check(factoryPresets,"all three shipped factory presets load");
    bool allLoopsMatched=true;
    const auto targetBpm=s.edit->tempoSequence.getTempo(0)->getBpm();
    for(int bpm:{90,120,150}) {
        auto loop=factory.getChildFile("Loops/Four Beat Drums "+String(bpm)+" BPM.wav");
        bool matched=false;
        auto audition=te::Edit::createEditForPreviewingFile(s.engine,loop,s.edit.get(),true,false,&matched,{});
        const auto length=audition?audition->getTransport().getLoopRange().getLength().inSeconds():0.0;
        allLoopsMatched &= loop.existsAsFile() && matched && std::abs(length-240.0/targetBpm)<.02;
    }
    ok &= check(allLoopsMatched,"90, 120 and 150 BPM tagged factory loops match session tempo");

    bool synced=false;
    const auto previewSource=dir.getChildFile("render.wav");
    auto preview=te::Edit::createEditForPreviewingFile(s.engine,previewSource,s.edit.get(),false,false,&synced,{});
    bool audible=false;
    if(preview && preview->getLength().inSeconds()>0.0) {
        WavAudioFormat format;
        te::Renderer::Parameters params(*preview);
        params.tracksToDo=te::toBitSet(te::getAllTracks(*preview));
        params.destFile=dir.getChildFile("preview-render.wav");params.audioFormat=&format;
        params.sampleRateForAudio=48000;params.useMasterPlugins=true;params.time={tp(0),tp(1.0)};
        auto output=te::Renderer::renderToFile("Preview regression",params);
        AudioFormatManager readerFormats;readerFormats.registerBasicFormats();
        if(std::unique_ptr<AudioFormatReader> reader{readerFormats.createReaderFor(output)}) {
            AudioBuffer<float> data(1,48000);reader->read(&data,0,data.getNumSamples(),0,true,false);
            audible=data.getMagnitude(0,data.getNumSamples())>.0001f;
        }
    }
    ok &= check(audible && !synced && !s.edit->getTransport().isPlaying(),"browser preview source renders audibly in its own edit");

    const auto stretchModes=te::TimeStretcher::getPossibleModes(s.engine,true);
    bool stretchOk=te::TimeStretcher::checkModeIsAvailable(te::TimeStretcher::signalsmithDefault)==te::TimeStretcher::signalsmithDefault
                   && stretchModes.contains(te::TimeStretcher::getNameOfMode(te::TimeStretcher::signalsmithDefault));
   #if TRACKTION_ENABLE_TIMESTRETCH_RUBBERBAND
    stretchOk &= te::TimeStretcher::checkModeIsAvailable(te::TimeStretcher::rubberbandMelodic)==te::TimeStretcher::rubberbandMelodic
              && stretchModes.contains(te::TimeStretcher::getNameOfMode(te::TimeStretcher::rubberbandMelodic));
   #endif
    ok &= check(stretchOk,"Time-stretch modes are available");

    bool stemOk=false;
    if(auto* stemTrack=te::getAudioTracks(*s.edit).getFirst()) {
        WavAudioFormat stemFmt;
        te::Renderer::Parameters stemParams(*s.edit);
        stemParams.tracksToDo=te::toBitSet(Array<te::Track*>{stemTrack});
        stemParams.destFile=dir.getChildFile("stem-track-1.wav");
        stemParams.audioFormat=&stemFmt;stemParams.sampleRateForAudio=48000;
        stemParams.useMasterPlugins=false;stemParams.time={tp(0),tp(1.0)};
        auto stemOut=te::Renderer::renderToFile("Stem render regression",stemParams);
        stemOk=stemOut.existsAsFile() && stemOut.getSize()>1024;
    }
    ok &= check(stemOk,"per-track stem WAV render succeeds");
    ok &= check(Updater::isNewerVersion("v0.4.3","0.4.2")
                && !Updater::isNewerVersion("v0.4.2","0.4.2")
                && Updater::isNewerVersion("v1.0.0","0.9.9"),
                "in-app updater semver comparison works");

    // Leave a useful project to inspect: mixed media, automation and separate sources.
    return ok;
}
