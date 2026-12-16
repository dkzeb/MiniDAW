#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <cmath>
#include <iostream>
#include <ctime>
#include "PowerInhibitor.h"
#include "EqualiserEditor.h"
#include "Updater.h"

namespace te = tracktion;
using namespace juce;
static auto tp(double s) { return te::TimePosition::fromSeconds(s); }
static auto td(double s) { return te::TimeDuration::fromSeconds(s); }
static auto bp(double b) { return te::BeatPosition::fromBeats(b); }
static auto bd(double b) { return te::BeatDuration::fromBeats(b); }
static const Colour bg(0xff101518), panel(0xff181f24), ink(0xffe7edef), accent(0xff2bd5ad);
static const Colour border(0xff2e3b43), raised(0xff232c33), recessed(0xff10171b);

static Colour channelColour(int index) {
    constexpr uint32 colours[] {0xff28c5ae,0xffeeb259,0xffa48be3,0xff39c7aa,0xff9279cf,0xfff1a94d};
    return Colour(colours[index % 6]);
}

struct Theme : LookAndFeel_V4 {
    Theme() {
        setColour(ResizableWindow::backgroundColourId, bg);
        setColour(TextButton::buttonColourId, raised);
        setColour(TextButton::buttonOnColourId, Colour(0xff1f8f6b));
        setColour(TextButton::textColourOffId, ink);
        setColour(TextButton::textColourOnId, Colours::white);
        setColour(Label::textColourId, ink);
        setColour(Slider::thumbColourId, accent);
        setColour(Slider::trackColourId, accent.darker());
        setColour(ComboBox::backgroundColourId, Colour(0xff182229));
        setColour(ComboBox::outlineColourId, Colour(0xff2a3943));
        setColour(ComboBox::textColourId, ink);
        setColour(PopupMenu::backgroundColourId, panel);
        setColour(PopupMenu::highlightedBackgroundColourId, Colour(0xff1f8f6b));
        setColour(TextEditor::backgroundColourId, Colour(0xff10171c));
        setColour(TextEditor::outlineColourId, border);
        setColour(AlertWindow::backgroundColourId, panel);
    }
    void drawButtonBackground(Graphics& g,Button& b,const Colour& base,bool hover,bool down) override {
        auto r=b.getLocalBounds().toFloat().reduced(.5f);
        auto c=b.getToggleState()?findColour(TextButton::buttonOnColourId):base;
        if(down) c=c.brighter(.15f); else if(hover) c=c.brighter(.08f);
        if(!b.isEnabled()) c=c.withAlpha(.4f);
        g.setColour(c);g.fillRoundedRectangle(r,5.0f);
        g.setColour(b.getToggleState()?accent.withAlpha(.7f):border);
        g.drawRoundedRectangle(r,5.0f,1.0f);
    }
    void drawToggleButton(Graphics& g,ToggleButton& b,bool hover,bool down) override {
        auto r=b.getLocalBounds().toFloat().reduced(1.0f);
        bool on=b.getToggleState();
        auto name=b.getButtonText();
        Colour onCol=name=="Arm"?Colour(0xffc94242):name=="Solo"?Colour(0xffc48f36):name=="Mute"?Colour(0xff8c5a32):Colour(0xff1f8f6b);
        Colour fill=on?onCol:Colour(0xff1b262e);
        if(down) fill=fill.brighter(.15f); else if(hover) fill=fill.brighter(.08f);
        g.setColour(fill);g.fillRoundedRectangle(r,5.0f);
        g.setColour(on?onCol.brighter(.35f):border);
        g.drawRoundedRectangle(r,5.0f,1.0f);
        if(name.isNotEmpty()) {
            g.setColour(on?Colours::white:ink.withAlpha(.85f));
            g.setFont(FontOptions(12.0f,on?Font::bold:Font::plain));
            g.drawText(name,b.getLocalBounds(),Justification::centred);
        }
    }
    void drawLinearSlider(Graphics& g,int x,int y,int w,int h,float pos,float minPos,float maxPos,Slider::SliderStyle style,Slider& s) override {
        ignoreUnused(minPos,maxPos);
        if(style==Slider::LinearHorizontal || style==Slider::LinearBar) {
            float cy=y+h*.5f;
            g.setColour(Colour(0xff24323b));g.fillRoundedRectangle((float)x,cy-2.0f,(float)w,4.0f,2.0f);
            g.setColour(accent);g.fillRoundedRectangle((float)x,cy-2.0f,jmax(0.0f,pos-x),4.0f,2.0f);
            g.setColour(Colours::white);g.fillEllipse(pos-5.5f,cy-5.5f,11.0f,11.0f);
            g.setColour(accent.darker(.3f));g.drawEllipse(pos-5.5f,cy-5.5f,11.0f,11.0f,1.5f);
        } else if(style==Slider::LinearVertical) {
            float cx=x+w*.5f;
            g.setColour(Colour(0xff24323b));g.fillRoundedRectangle(cx-2.0f,(float)y,4.0f,(float)h,2.0f);
            g.setColour(Colour(0xffb4bec5));g.fillRoundedRectangle(cx-6.0f,pos-7.5f,12.0f,15.0f,2.0f);
            g.setColour(bg.withAlpha(.65f));g.drawHorizontalLine(roundToInt(pos),cx-5.0f,cx+5.0f);
        } else {
            LookAndFeel_V4::drawLinearSlider(g,x,y,w,h,pos,minPos,maxPos,style,s);
        }
    }
    void drawRotarySlider(Graphics& g,int x,int y,int w,int h,float position,float start,float end,Slider&) override {
        const auto centre=Rectangle<float>((float)x,(float)y,(float)w,(float)h).getCentre();
        const float radius=jmin(w,h)*.35f;
        const float angle=start+position*(end-start);
        Path arc;
        arc.addCentredArc(centre.x,centre.y,radius,radius,0.0f,start,end,true);
        g.setColour(border);g.strokePath(arc,PathStrokeType(2.0f));
        arc.clear();
        arc.addCentredArc(centre.x,centre.y,radius,radius,0.0f,(start+end)*.5f,angle,true);
        g.setColour(accent);g.strokePath(arc,PathStrokeType(2.0f));
        g.setColour(ink);
        g.drawLine(Line<float>(centre.getPointOnCircumference(radius*.43f,angle),
                              centre.getPointOnCircumference(radius*.85f,angle)),1.6f);
    }
    void drawComboBox(Graphics& g,int w,int h,bool,int,int,int,int,ComboBox& box) override {
        auto r=Rectangle<float>(0.5f,0.5f,(float)w-1.0f,(float)h-1.0f);
        g.setColour(box.findColour(ComboBox::backgroundColourId));g.fillRoundedRectangle(r,5.0f);
        g.setColour(box.findColour(ComboBox::outlineColourId));g.drawRoundedRectangle(r,5.0f,1.0f);
        Path p;float ax=w-14.0f,ay=h*.5f-2.0f;
        p.addTriangle(ax,ay,ax+7.0f,ay,ax+3.5f,ay+4.5f);
        g.setColour(ink.withAlpha(.7f));g.fillPath(p);
    }
    void fillTextEditorBackground(Graphics& g,int w,int h,TextEditor& e) override {
        g.setColour(e.findColour(TextEditor::backgroundColourId));
        g.fillRoundedRectangle(0.5f,0.5f,(float)w-1.0f,(float)h-1.0f,5.0f);
    }
    void drawTextEditorOutline(Graphics& g,int w,int h,TextEditor& e) override {
        g.setColour(e.hasKeyboardFocus(true)?accent:e.findColour(TextEditor::outlineColourId));
        g.drawRoundedRectangle(0.5f,0.5f,(float)w-1.0f,(float)h-1.0f,5.0f,1.0f);
    }
};



// Owns the editor before the plugin reference is released.
class PluginEditorWindow : public DocumentWindow {
public:
    te::Plugin::Ptr plugin;
    PluginEditorWindow(te::Plugin::Ptr p, std::unique_ptr<Component> editor)
        : DocumentWindow(p->getName(), panel, closeButton), plugin(p) {
        setUsingNativeTitleBar(true);
        setContentOwned(editor.release(), true);
        centreWithSize(getWidth(), getHeight());
        setResizable(true, false);
        setVisible(true);
    }
    void closeButtonPressed() override { setVisible(false); }
    ~PluginEditorWindow() override { clearContentComponent(); }
};

class ParameterPanel : public Component {
    te::Plugin::Ptr plugin;
    OwnedArray<Label> labels;
    OwnedArray<Slider> sliders;
public:
    explicit ParameterPanel(te::Plugin::Ptr p) : plugin(p) {
        for (auto* param : p->getAutomatableParameters()) {
            auto* label = labels.add(new Label({}, param->getParameterName()));
            addAndMakeVisible(label);
            auto* slider = sliders.add(new Slider(Slider::LinearHorizontal, Slider::TextBoxRight));
            auto range = param->getValueRange();
            if (range.getLength() <= 0) continue;
            slider->setRange(range.getStart(), range.getEnd());
            slider->setValue(param->getCurrentValue(), dontSendNotification);
            slider->textFromValueFunction = [param](double v) { return param->valueToString((float)v); };
            slider->onDragStart = [param] { param->getEdit().getUndoManager().beginNewTransaction("Plugin parameter"); };
            slider->onValueChange = [param, slider] { param->setParameter((float)slider->getValue(), sendNotification); };
            addAndMakeVisible(slider);
        }
        setSize(600, jmax(100, labels.size() * 32));
    }
    void resized() override {
        for (int i=0; i<labels.size(); ++i) {
            labels[i]->setBounds(8, i*32, 200, 30);
            sliders[i]->setBounds(210, i*32, getWidth()-220, 30);
        }
    }
};

class MiniDAWProperties : public te::PropertyStorage {
public:
    MiniDAWProperties():te::PropertyStorage("MiniDAW Playlist") {}
    File getAppPrefsFolder() override {
        auto override=SystemStats::getEnvironmentVariable("MINIDAW_STATE_DIR",{});
        if(override.isEmpty()) return te::PropertyStorage::getAppPrefsFolder();
        File folder(override);folder.createDirectory();return folder;
    }
    String getApplicationVersion() override {return MINIDAW_VERSION;}
};
class DeviceBehaviour : public te::EngineBehaviour {
    bool offline;
public:
    explicit DeviceBehaviour(bool noDevices):offline(noDevices) {}
    bool autoInitialiseDeviceManager() override {return false;}
    int getNumberOfCPUsToUseForAudio() override {return jmin(2,SystemStats::getNumCpus());}
};
class NativeUIBehaviour : public te::UIBehaviour {
    bool offline;
public:
    explicit NativeUIBehaviour(bool headless):offline(headless) {}
    void runTaskWithProgressBar(te::ThreadPoolJobWithProgress& task) override {
        struct Progress : ThreadWithProgressWindow {
            te::ThreadPoolJobWithProgress& job;
            explicit Progress(te::ThreadPoolJobWithProgress& j):ThreadWithProgressWindow(j.getJobName(),true,false),job(j) {}
            void run() override {while(job.runJob()!=ThreadPoolJob::jobHasFinished) setProgress(job.getCurrentTaskProgress());}
        };
        struct Runner : Thread {
            te::ThreadPoolJobWithProgress& job;
            explicit Runner(te::ThreadPoolJobWithProgress& j):Thread(j.getJobName()),job(j) {startThread();}
            ~Runner() override {job.signalJobShouldExit();waitForThreadToExit(10000);}
            void run() override {while(!threadShouldExit() && job.runJob()!=ThreadPoolJob::jobHasFinished) {}}
        };
        if(offline) {Runner runner(task);while(runner.isThreadRunning()) MessageManager::getInstance()->runDispatchLoopUntil(10);}
        else {Progress progress(task);progress.runThread();}
    }
    void showWarningMessage(const String& text) override {
        std::cerr<<"Engine warning: "<<text<<std::endl;
        if(!offline) AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,"MiniDAW",text);
    }
};
#include "PlaylistModel.h"

class Session {
public:
    te::Engine engine;
    std::unique_ptr<te::Edit> edit;
    std::unique_ptr<PlaylistModel> playlist;
    File file;
    int selectedTrack = 0, selectedLane=0, tool=0;
    te::Clip::Ptr selectedClip;
    ValueTree selectedAutomation;
    String message;
    explicit Session(bool offline=false):engine(std::make_unique<MiniDAWProperties>(),std::make_unique<NativeUIBehaviour>(offline),std::make_unique<DeviceBehaviour>(offline)) {
        if(!offline) {
            auto& dm=engine.getDeviceManager();dm.initialise(2,2);
            auto& properties=engine.getPropertyStorage().getPropertiesFile();
            if(!properties.getBoolValue("outputsConfigured",false)) {
                for(int i=1;i<dm.getNumWaveOutDevices();++i) if(auto* output=dm.getWaveOutDevice(i)) dm.setDeviceEnabled(*output,false);
                auto setup=dm.deviceManager.getAudioDeviceSetup();
                setup.useDefaultOutputChannels=false;setup.outputChannels.clear();setup.outputChannels.setRange(0,2,true);
                auto error=dm.deviceManager.setAudioDeviceSetup(setup,true);
                if(error.isNotEmpty()) message=error;
                properties.setValue("outputsConfigured",true);
            }
            {
                auto setup=dm.deviceManager.getAudioDeviceSetup();
                bool fix=setup.inputChannels.countNumberOfSetBits()==0;
                if(setup.outputDeviceName.containsIgnoreCase("PipeWire") && !setup.inputDeviceName.containsIgnoreCase("PipeWire")) {
                    setup.inputDeviceName=setup.outputDeviceName;fix=true;
                }
                if(setup.sampleRate<44100.0) {setup.sampleRate=48000.0;fix=true;}
                if(fix) {
                    setup.useDefaultInputChannels=false;setup.inputChannels.clear();setup.inputChannels.setRange(0,2,true);
                    auto error=dm.deviceManager.setAudioDeviceSetup(setup,true);
                    if(error.isNotEmpty()) {
                        setup.inputChannels.clear();setup.inputChannels.setBit(0,true);
                        error=dm.deviceManager.setAudioDeviceSetup(setup,true);
                    }
                    if(error.isNotEmpty() && message.isEmpty()) message=error;
                }
            }
        }
        engine.getPluginManager().setUsesSeparateProcessForScanning(true);
    }
    te::AudioTrack* track() const {
        if (!edit) return nullptr;
        auto tracks = te::getAudioTracks(*edit);
        return isPositiveAndBelow(selectedTrack, tracks.size()) ? tracks[selectedTrack] : nullptr;
    }
    bool open(const File& f) {
        if(f.getParentDirectory().createDirectory().failed()) {message="Cannot create project directory";return false;}
        auto candidate = f.existsAsFile() ? te::loadEditFromFile(engine, f) : te::createEmptyEdit(engine, f);
        if (!candidate) { message="Project could not be opened; previous session preserved"; return false; }
        selectedClip = nullptr;selectedAutomation={};playlist.reset();
        if (edit) edit->getTransport().stop(false, false);
        edit = std::move(candidate);
        file = f;
        edit->editFileRetriever = [f] { return f; };
        edit->filePathResolver = [f](const String& path) {return f.getParentDirectory().getChildFile(path);};
        if(!f.existsAsFile() && !save()) return false;
        edit->playInStopEnabled = true;
        selectedTrack = 0;selectedLane=0;
        playlist=std::make_unique<PlaylistModel>(*edit);
        if (te::getAudioTracks(*edit).isEmpty()) addTrack(false);
        enableInputs();
        if (!f.existsAsFile()) edit->getTransport().setLoopRange({tp(0), tp(8)});
        engine.getPropertyStorage().getPropertiesFile().setValue("lastProject",f.getFullPathName());
        playlist->ensureMediaLanes(nullptr);playlist->applyLaneMutes();playlist->compileAutomation();
        message = file.getFileNameWithoutExtension();
        return true;
    }
    bool monoAudioInputs() const {
        return engine.getPropertyStorage().getPropertiesFile().getBoolValue("monoAudioInputs", true);
    }
    void setMonoAudioInputs(bool mono) {
        engine.getPropertyStorage().getPropertiesFile().setValue("monoAudioInputs", mono);
        enableInputs();
    }
    void enableInputs() {
        auto& dm = engine.getDeviceManager();
        for (auto& m : dm.getMidiInDevices()) {
            m->setMonitorMode(te::InputDevice::MonitorMode::automatic);
            m->setEnabled(true);
        }
        const bool wantMono = monoAudioInputs();
        for (int i = dm.getNumWaveInDevices(); --i >= 0;)
            if (auto* w = dm.getWaveInDevice(i))
                if (!w->isTrackDevice() && w->isStereoPair() == wantMono) {
                    w->setStereoPair(!wantMono);
                    i = jmin(i, dm.getNumWaveInDevices());
                }
        for (int i=0; i<dm.getNumWaveInDevices(); ++i)
            if (auto* w = dm.getWaveInDevice(i)) {
                w->setEnabled(true);
                w->setRecordTriggerDb(-100.0f);
                // No software audio monitoring until explicitly enabled by the user.
                w->setMonitorMode(te::InputDevice::MonitorMode::off);
            }
        edit->getTransport().ensureContextAllocated();
    }
    void addTrack(bool midi) {
        auto n = te::getAudioTracks(*edit).size();
        edit->ensureNumberOfAudioTracks(n+1);
        selectedTrack = n;
        track()->setName((midi ? "MIDI " : "Audio ") + String(n+1));
        if (midi) addPlugin(te::FourOscPlugin::xmlTypeName);
        if(playlist) selectedLane=playlist->sourceLane(*track(),&edit->getUndoManager());
    }
    void setMeterAt(te::BeatPosition beat,const String& signature) {
        auto& seq=edit->tempoSequence;
        auto& previous=seq.getTimeSigAt(beat);
        if(previous.getStringTimeSig()==signature) return;
        auto& undo=edit->getUndoManager();
        undo.beginNewTransaction("Change time signature");
        if(previous.getStartBeat()==beat) {
            previous.setStringTimeSig(signature);
            return;
        }
        // The engine insertion helper rounds to a quarter note. Preserve exact bar starts.
        auto tree=previous.state.createCopy();
        auto parent=previous.state.getParent();
        tree.setProperty(te::IDs::startBeat,beat.inBeats(),nullptr);
        tree.setProperty(te::IDs::numerator,signature.upToFirstOccurrenceOf("/",false,false).getIntValue(),nullptr);
        tree.setProperty(te::IDs::denominator,signature.fromFirstOccurrenceOf("/",false,false).getIntValue(),nullptr);
        parent.addChild(tree,parent.indexOf(previous.state)+1,&undo);
    }
    static bool supportsLocalPreset(const String& type) {
        return type==te::FourOscPlugin::xmlTypeName || type==te::EqualiserPlugin::xmlTypeName
            || type==te::CompressorPlugin::xmlTypeName || type==te::DelayPlugin::xmlTypeName
            || type==te::ReverbPlugin::xmlTypeName;
    }
    bool loadLocalPreset(const File& file) {
        if(!track() || !file.existsAsFile() || file.getSize()>1024*1024) return false;
        auto xml=XmlDocument::parse(file);
        if(!xml) return false;
        auto root=ValueTree::fromXml(*xml);
        ValueTree state;
        if(xml->hasTagName("MINIDAW_PRESET") && xml->getIntAttribute("version")==1)
            state=root.getChildWithName(te::IDs::PLUGIN).createCopy();
        else if(file.hasFileExtension("trkpreset")) {
            if(root.hasType(te::IDs::PLUGIN)) state=root.createCopy();
            else if(root.hasType("PRESET") && root.getNumChildren()==1 && root.getChild(0).hasType(te::IDs::PLUGIN))
                state=root.getChild(0).createCopy();
        }
        if(!state.isValid() || !supportsLocalPreset(state[te::IDs::type].toString())) return false;
        te::EditItemID::remapIDs(state,nullptr,*edit);
        if(auto plugin=edit->getPluginCache().createNewPlugin(state)) {
            auto* target=track();
            if(plugin->isSynth()) {
                for(auto* existing:target->pluginList.getPlugins()) if(existing->isSynth()) existing->deleteFromParent();
            }
            target->pluginList.insertPlugin(plugin,plugin->isSynth()?0:target->pluginList.indexOf(target->getVolumePlugin()),nullptr);
            return true;
        }
        return false;
    }
    int scaleKey() const { return jlimit(0,24,(int)edit->state.getProperty("minidawScale",0)); }
    static String scaleName(int selection) {
        static constexpr const char* roots[] {"C","C#","D","Eb","E","F","F#","G","Ab","A","Bb","B"};
        if(selection==0) return "Scale";
        const int index=selection-1;
        return String(roots[index%12])+(index<12?" Maj":" Min");
    }
    static bool inScale(int selection,int pitch) {
        if(selection==0) return true;
        constexpr int major=(1<<0)|(1<<2)|(1<<4)|(1<<5)|(1<<7)|(1<<9)|(1<<11);
        constexpr int minor=(1<<0)|(1<<2)|(1<<3)|(1<<5)|(1<<7)|(1<<8)|(1<<10);
        const int index=selection-1;
        const int interval=(pitch-index%12+12)%12;
        return ((index<12?major:minor)&(1<<interval))!=0;
    }
    void addPlugin(const String& type, const PluginDescription& desc = {}) {
        if (auto* t = track())
            if (auto p = edit->getPluginCache().createNewPlugin(type, desc)) {
                if(auto* external=dynamic_cast<te::ExternalPlugin*>(p.get()); external && !external->getAudioPluginInstance()) {message="Plugin could not be loaded: "+desc.name;return;}
                if(p->isSynth()) for(auto* existing:t->pluginList.getPlugins()) if(existing->isSynth()) existing->deleteFromParent();
                t->pluginList.insertPlugin(p, (type==te::FourOscPlugin::xmlTypeName || type==te::SamplerPlugin::xmlTypeName || desc.isInstrument) ? 0 : t->pluginList.indexOf(t->getVolumePlugin()), nullptr);
            }
    }
    double projectLength() const {double length=edit->getLength().inSeconds();if(playlist) for(auto c:playlist->automationClips()) length=jmax(length,(double)c["start"]+(double)c["length"]);return length;}
    void addBus() {
        auto count=te::getAudioTracks(*edit).size();edit->ensureNumberOfAudioTracks(count+1);selectedTrack=count;
        track()->setName("Mixer bus "+String(count+1));track()->state.setProperty("minidawRole","bus",&edit->getUndoManager());
    }
    bool save() {
        if(playlist) {playlist->ensureMediaLanes(nullptr);playlist->applyLaneMutes();playlist->compileAutomation();}
        edit->flushState();
        TemporaryFile temporary(file);
        auto xml=edit->state.createXml();
        bool ok=xml && xml->writeTo(temporary.getFile());
        if(ok && file.existsAsFile()) ok=file.copyFileTo(file.withFileExtension("tracktionedit.backup"));
        if(ok) ok=temporary.overwriteTargetFileWithTemporary();
        if(ok) te::EditFileOperations(*edit).deleteTempVersion();
        message = ok ? "Saved: " + file.getFileName() : "ERROR: project could not be saved";
        return ok;
    }
    bool importFile(const File& source) {
        if (!track() || !source.existsAsFile()) return false;
        auto media = file.getParentDirectory().getChildFile("Media");
        if (media.createDirectory().failed()) { message="Cannot create Media directory"; return false; }
        auto dest = media.getNonexistentChildFile(source.getFileNameWithoutExtension(), source.getFileExtension());
        if (!source.copyFileTo(dest)) { message="Cannot copy media into project"; return false; }
        auto pos = edit->getTransport().getPosition();
        edit->getUndoManager().beginNewTransaction("Import media");
        if (source.hasFileExtension("mid;midi")) {
            ensureMidiSource();
            MidiFile midi;
            FileInputStream stream(dest);
            if (!midi.readFrom(stream)) { message="Invalid MIDI file"; return false; }
            midi.convertTimestampTicksToSeconds();
            auto length = jmax(1.0, midi.getLastTimestamp());
            auto c = track()->insertMIDIClip(source.getFileNameWithoutExtension(), {pos, pos+td(length)}, nullptr);
            if (!c) return false;
            for (int i=0; i<midi.getNumTracks(); ++i)
                c->getSequence().importMidiSequence(*midi.getTrack(i), edit.get(), tp(0), &edit->getUndoManager());
            selectedClip = c;
        } else {
            ensureAudioSource();
            te::AudioFile af(engine, dest);
            if (!af.isValid()) { message="Unsupported or unreadable audio file"; return false; }
            selectedClip = track()->insertWaveClip(source.getFileNameWithoutExtension(), dest,
                {{pos, pos+td(af.getLength())}, {}}, false);
        }
        if(selectedClip && playlist) {playlist->assign(*selectedClip,selectedLane,&edit->getUndoManager());selectedAutomation={};}
        message="Imported " + source.getFileName();
        return selectedClip != nullptr;
    }
    void ensureMidiSource() {
        auto usable=[](te::AudioTrack* t) {if(!t) return false;for(auto* p:t->pluginList.getPlugins()) if(p->isSynth()) return true;auto* device=t->getOutput().getOutputDevice(true);return device && device->isMidi();};
        if(usable(track())) return;
        auto tracks=te::getAudioTracks(*edit);
        for(int i=0;i<tracks.size();++i) if(usable(tracks[i])) {selectedTrack=i;return;}
        int lane=selectedLane;addTrack(true);selectedLane=lane;
    }
    void ensureAudioSource() {
        auto usable=[](te::AudioTrack* t) {if(!t) return false;for(auto* p:t->pluginList.getPlugins()) if(p->isSynth() && !p->takesAudioInput()) return false;return true;};
        if(usable(track())) return;
        auto tracks=te::getAudioTracks(*edit);for(int i=0;i<tracks.size();++i) if(usable(tracks[i]) && tracks[i]->state["minidawRole"].toString()!="bus") {selectedTrack=i;return;}
        int lane=selectedLane;addTrack(false);selectedLane=lane;
    }
    te::MidiClip* newMidiClip() {
        ensureMidiSource();
        auto pos = edit->getTransport().getPosition();
        auto startBeat = edit->tempoSequence.toBeats(pos);
        auto end = edit->tempoSequence.toTime(startBeat+bd(16));
        auto c = track()->insertMIDIClip("MIDI clip", {pos,end}, nullptr);
        selectedClip = c;selectedAutomation={};
        if(c && playlist) playlist->assign(*c,selectedLane,&edit->getUndoManager());
        return c.get();
    }
    void undo(bool redo) {
        edit->getUndoManager().beginNewTransaction();
        selectedClip = nullptr;selectedAutomation={};
        std::vector<std::pair<String,ValueTree>> pluginStates;
        for(auto* plugin:te::getAllPlugins(*edit,true)) pluginStates.emplace_back(plugin->itemID.toString(),plugin->state.createCopy());
        if (redo) edit->getUndoManager().redo(); else edit->getUndoManager().undo();
        // ValueTree properties are authoritative. Reconcile only the plugins whose
        // state changed; do not overwrite unrelated native-editor changes.
        for(auto* plugin:te::getAllPlugins(*edit,true)) for(auto& before:pluginStates)
            if(before.first==plugin->itemID.toString() && !plugin->state.isEquivalentTo(before.second)) {
                plugin->restorePluginStateFromValueTree(plugin->state.createCopy());break;
            }
        if(playlist) {playlist->invalidateAutomation();playlist->compileAutomation();}
    }
};

class Workstation;
#include "Tools.h"
#include "Timeline.h"
#include "WaveEditor.h"
#include "ChannelRack.h"

static double quantizedMidiStart(double start,double step,double strength,double swing) {
    const auto cell=(int64)std::floor(start/step);
    auto gridAt=[step,swing](int64 i) {return (i+(i%2!=0?swing:0.0))*step;};
    const double current=gridAt(cell),next=gridAt(cell+1),prior=gridAt(cell-1);
    auto target=std::abs(start-current)<=std::abs(start-next)?current:next;
    if(std::abs(start-prior)<std::abs(start-target)) target=prior;
    return start+(target-start)*strength;
}

class PianoRoll : public Component {
    Session& s;
    te::MidiClip::Ptr clip;
    te::MidiNote* dragging=nullptr;
    te::BeatPosition oldStart;
    te::BeatDuration oldLength;
    int oldPitch=60;
    Point<int> down;
    int mode=0; // 1 move selection, 2 resize, 3 brush, 4 box select
    Array<te::MidiNote*> sel;
    std::vector<std::pair<double,int>> origin;
    Rectangle<int> box;
    int lastCellX=-1,lastCellY=-1;
    static constexpr int keys=60, topNote=127;
    UndoManager* um() {return &s.edit->getUndoManager();}
    Rectangle<int> noteRect(te::MidiNote& n) const {
        return {keys+roundToInt(n.getStartBeat().inBeats()*beatWidth), (topNote-n.getNoteNumber())*noteHeight,
                jmax(4,roundToInt(n.getLengthBeats().inBeats()*beatWidth)),jmax(4,noteHeight-1)};
    }
    double snapBeat(int x) const {return jmax(0.0,std::floor((x-keys)/beatWidth*4)/4);}
    te::MidiNote* noteAt(Point<int> p) {
        te::MidiNote* hit=nullptr;
        for(auto* n:clip->getSequence().getNotes()) if(noteRect(*n).contains(p)) hit=n;
        return hit;
    }
    void extendClipTo(double beat) {
        auto end=s.edit->tempoSequence.toTime(s.edit->tempoSequence.toBeats(clip->getPosition().getStart())+bd(beat));
        if(end>clip->getPosition().getEnd()) clip->setLength(end-clip->getPosition().getStart(),true);
    }
    void prune() {auto notes=clip->getSequence().getNotes();for(int i=sel.size();--i>=0;) if(!notes.contains(sel[i])) sel.remove(i);}
    bool scaleLock=false;
    int pitchOnGrid(int pitch) const {
        pitch=jlimit(0,127,pitch);
        if(!scaleLock) return pitch;
        const int scale=s.scaleKey();
        if(Session::inScale(scale,pitch)) return pitch;
        if(pitch>0 && Session::inScale(scale,pitch-1)) return pitch-1;
        return jmin(127,pitch+1);
    }
    te::MidiNote* addAt(double beat,int pitch,double length) {
        auto* n=clip->getSequence().addNote(pitchOnGrid(pitch),bp(beat),bd(length),100,0,um());
        extendClipTo(beat+length);return n;
    }
    void brushAt(Point<int> p) {
        if(p.x<keys) return;
        int cx=(int)std::floor((p.x-keys)/beatWidth*4),cy=p.y/noteHeight;
        if(cx==lastCellX && cy==lastCellY) return;
        lastCellX=cx;lastCellY=cy;
        double beat=jmax(0.0,cx/4.0);int pitch=pitchOnGrid(topNote-cy);
        for(auto* n:clip->getSequence().getNotes()) if(n->getNoteNumber()==pitch && std::abs(n->getStartBeat().inBeats()-beat)<1e-6) return;
        addAt(beat,pitch,.25);
    }
    void cutAt(te::MidiNote& n,double beat) {
        double start=n.getStartBeat().inBeats(),length=n.getLengthBeats().inBeats();
        if(beat<=start+1e-6 || beat>=start+length-1e-6) return;
        int pitch=n.getNoteNumber(),velocity=n.getVelocity();double rest=start+length-beat;
        n.setStartAndLength(bp(start),bd(beat-start),um());
        clip->getSequence().addNote(pitch,bp(beat),bd(rest),velocity,0,um());
    }
    int quantizeDivisions=4;
    double quantizeStrength=1.0,quantizeSwing=0.0;
    void applyNoteAction(int id) {
        if(id>=10 && id<=13) {quantizeDivisions=1<<(id-10);return;}
        if(id>=21 && id<=24) {quantizeStrength=(id-20)*.25;return;}
        if(id>=30 && id<=33) {quantizeSwing=(id-30)*.1;return;}
        if(id!=1 && id!=2 && (id<40 || id>43)) return;
        prune();
        auto notes=sel.isEmpty()?clip->getSequence().getNotes():sel;
        if(notes.isEmpty()) return;
        const double step=1.0/quantizeDivisions;
        auto& random=Random::getSystemRandom();
        int semitones=0;
        if(id>=40) {
            constexpr int shifts[] {-12,-1,1,12};
            semitones=shifts[id-40];
            for(auto* note:notes)
                if(!isPositiveAndBelow(note->getNoteNumber()+semitones,128)) {
                    AlertWindow::showMessageBoxAsync(MessageBoxIconType::InfoIcon,"Transpose","The selected notes would exceed MIDI's pitch range.");
                    return;
                }
        }
        um()->beginNewTransaction(id==1?"Quantize MIDI notes":id==2?"Humanize MIDI notes":"Transpose MIDI notes");
        for(auto* note:notes) {
            if(semitones) { note->setNoteNumber(note->getNoteNumber()+semitones,um()); continue; }
            const double start=note->getStartBeat().inBeats();
            const auto length=note->getLengthBeats();
            double position=start;
            if(id==1) {
                position=quantizedMidiStart(start,step,quantizeStrength,quantizeSwing);
            } else {
                position+=(random.nextDouble()-.5)*.05;
                note->setVelocity(jlimit(1,127,note->getVelocity()+random.nextInt(9)-4),um());
            }
            position=jmax(0.0,position);
            note->setStartAndLength(bp(position),length,um());
        }
        updateSize();repaint();if(viewChanged) viewChanged();
    }
public:
    double beatWidth=50;
    int noteHeight=12;
    std::function<void()> toolChanged,viewChanged;
    explicit PianoRoll(Session& session,te::MidiClip::Ptr c):s(session),clip(c) {
        updateSize();setWantsKeyboardFocus(true);
    }
    double totalBeats() const {
        double b=32.0;
        for(auto* n:clip->getSequence().getNotes()) b=jmax(b,n->getStartBeat().inBeats()+n->getLengthBeats().inBeats()+8.0);
        return b;
    }
    void updateSize() {setSize(jmax(1000,keys+roundToInt(totalBeats()*beatWidth)),(topNote+1)*noteHeight);}
    void centreOnNotes(Viewport& v) {
        int lo=127,hi=0;for(auto* n:clip->getSequence().getNotes()) {lo=jmin(lo,n->getNoteNumber());hi=jmax(hi,n->getNoteNumber());}
        int pitch=hi>=lo?(lo+hi)/2:60;
        v.setViewPosition(0,jmax(0,(topNote-pitch)*noteHeight-v.getHeight()/2));
    }
    void paint(Graphics& g) override {
        g.fillAll(bg); g.setFont(10.0f);
        auto clipArea=g.getClipBounds();
        const auto scale=s.scaleKey();
        for(int p=0;p<=topNote;++p) {
            int y=(topNote-p)*noteHeight;
            if(y+noteHeight<clipArea.getY() || y>clipArea.getBottom()) continue;
            bool black=(p%12==1 || p%12==3 || p%12==6 || p%12==8 || p%12==10);
            auto stripe=black?recessed:panel;
            if(scale!=0 && Session::inScale(scale,p)) stripe=stripe.interpolatedWith(accent,.11f);
            g.setColour(stripe);g.fillRect(0,y,getWidth(),noteHeight-1);
            g.setColour(black?Colours::black:ink);g.fillRect(0,y,keys-1,noteHeight-1);
            if(noteHeight>=9 || p%12==0) {g.setColour(black?ink:bg);g.drawText(MidiMessage::getMidiNoteName(p,true,true,3),3,y,55,noteHeight,Justification::centredLeft);}
        }
        g.saveState();
        g.reduceClipRegion(keys,0,jmax(0,getWidth()-keys),getHeight());
        const double step=beatWidth*.25;
        for(int i=jmax(0,(int)((clipArea.getX()-keys)/step));;++i) {
            int x=keys+roundToInt(i*step);
            if(x>=clipArea.getRight()) break;
            g.setColour(i%16==0?border.brighter(.3f):i%4==0?border:border.darker(.38f));
            g.drawVerticalLine(x,0,(float)getHeight());
        }
        g.restoreState();
        for(auto* n:clip->getSequence().getNotes()) {
            auto r=noteRect(*n);if(!r.intersects(clipArea)) continue;
            g.setColour(accent.withAlpha(.35f+.65f*n->getVelocity()/127));
            g.fillRoundedRectangle(r.toFloat(),2);
            if(sel.contains(n)) {g.setColour(Colours::white);g.drawRoundedRectangle(r.toFloat(),2,1.5f);}
        }
        if(!box.isEmpty()) {g.setColour(Colours::white.withAlpha(.15f));g.fillRect(box);g.setColour(Colours::white.withAlpha(.8f));g.drawRect(box);}
    }
    void showScaleOptions(Component& anchor) {
        PopupMenu menu;
        menu.addSectionHeader(s.scaleKey()?Session::scaleName(s.scaleKey()):"Choose the project key from Transport");
        menu.addItem(1,"Snap drawn and moved notes to scale",s.scaleKey()!=0,scaleLock);
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&anchor),[safe=SafePointer<PianoRoll>(this)](int id) {
            if(safe && id==1) safe->scaleLock=!safe->scaleLock;
        });
    }
    void showNoteActions(Component& anchor) {
        PopupMenu menu, grid, amount, shuffle, transpose;
        static constexpr const char* divisions[] {"1/4","1/8","1/16","1/32"};
        for(int i=0;i<4;++i) grid.addItem(10+i,divisions[i],true,quantizeDivisions==(1<<i));
        for(int i=1;i<=4;++i) amount.addItem(20+i,String(i*25)+"%",true,quantizeStrength==i*.25);
        for(int i=0;i<4;++i) shuffle.addItem(30+i,String(i*10)+"%",true,quantizeSwing==i*.1);
        transpose.addItem(40,"Down an octave");transpose.addItem(41,"Down a semitone");
        transpose.addItem(42,"Up a semitone");transpose.addItem(43,"Up an octave");
        menu.addSectionHeader(sel.isEmpty()?"All notes in clip":"Selected notes");
        menu.addItem(1,"Apply quantize");menu.addSubMenu("Grid",grid);
        menu.addSubMenu("Strength",amount);menu.addSubMenu("Swing (delay odd steps)",shuffle);
        menu.addSeparator();menu.addSubMenu("Transpose",transpose);menu.addItem(2,"Humanize timing and velocity");
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&anchor),
                           [safe=SafePointer<PianoRoll>(this)](int id) {
            if(safe) safe->applyNoteAction(id);
        });
    }
    void paintVelocity(Graphics& g,Rectangle<int> bounds,int horizontalScroll) {
        g.setColour(panel);g.fillRect(bounds);
        const int baseline=bounds.getBottom()-5;
        const int range=jmax(1,bounds.getHeight()-12);
        g.setColour(border);g.drawHorizontalLine(bounds.getY(),0,(float)bounds.getWidth());
        g.drawHorizontalLine(baseline-range/2,keys,(float)bounds.getWidth());
        g.setColour(ink.withAlpha(.66f));g.setFont(10.0f);
        g.drawText("Velocity",6,bounds.getY()+3,keys-10,15,Justification::centredLeft);
        g.drawText("127",6,bounds.getY()+18,keys-10,12,Justification::centredRight);
        g.drawText("0",6,baseline-12,keys-10,12,Justification::centredRight);
        g.saveState();
        g.reduceClipRegion(keys,bounds.getY(),jmax(0,bounds.getWidth()-keys),bounds.getHeight());
        for(auto* note:clip->getSequence().getNotes()) {
            const int x=noteRect(*note).getX()-horizontalScroll;
            if(x<keys || x>=bounds.getRight()) continue;
            const int height=jmax(1,range*note->getVelocity()/127);
            g.setColour(accent);
            g.fillRect(x,baseline-height,2,height);
        }
        g.restoreState();
    }
    void mouseDown(const MouseEvent& e) override {
        grabKeyboardFocus();dragging=nullptr;mode=0;box={};lastCellX=lastCellY=-1;prune();
        s.edit->getUndoManager().beginNewTransaction("Edit MIDI note");
        auto* hit=noteAt(e.getPosition());
        if(e.mods.isRightButtonDown()) {
            if(hit) {sel.removeFirstMatchingValue(hit);clip->getSequence().removeNote(*hit,um());}
            repaint();return;
        }
        if(e.x<keys) return;
        if(e.mods.isCommandDown()) {
            if(!e.mods.isShiftDown()) sel.clear();
            mode=4;down=e.getPosition();repaint();return;
        }
        double beat=snapBeat(e.x);
        if(s.tool==toolCut) {if(hit) cutAt(*hit,beat);repaint();return;}
        if(s.tool==toolBrush) {mode=3;brushAt(e.getPosition());repaint();return;}
        if(hit) {
            if(e.mods.isShiftDown()) {if(sel.contains(hit)) sel.removeFirstMatchingValue(hit);else sel.add(hit);}
            else if(!sel.contains(hit)) {sel.clear();sel.add(hit);}
            dragging=hit;oldStart=hit->getStartBeat();oldLength=hit->getLengthBeats();oldPitch=hit->getNoteNumber();down=e.getPosition();
            origin.clear();for(auto* n:sel) origin.push_back({n->getStartBeat().inBeats(),n->getNoteNumber()});
            mode=e.x>noteRect(*hit).getRight()-8?2:1;repaint();return;
        }
        if(s.tool==toolPen) {
            auto* n=addAt(beat,topNote-e.y/noteHeight,1);
            if(n) {sel.clear();sel.add(n);dragging=n;oldStart=n->getStartBeat();oldLength=n->getLengthBeats();oldPitch=n->getNoteNumber();down=e.getPosition();mode=2;}
            updateSize();repaint();if(viewChanged) viewChanged();return;
        }
        if(!e.mods.isShiftDown()) sel.clear();
        mode=4;down=e.getPosition();repaint();
    }
    void mouseDrag(const MouseEvent& e) override {
        if(mode==3) {brushAt(e.getPosition());updateSize();repaint();if(viewChanged) viewChanged();return;}
        if(mode==4) {
            box=Rectangle<int>(down,e.getPosition());
            if(!e.mods.isShiftDown()) sel.clear();
            for(auto* n:clip->getSequence().getNotes()) if(noteRect(*n).intersects(box)) sel.addIfNotAlreadyThere(n);
            repaint();return;
        }
        if(!dragging) return;
        auto delta=std::round((e.x-down.x)/beatWidth*4)/4;
        if(mode==2) dragging->setStartAndLength(oldStart,bd(jmax(.25,oldLength.inBeats()+delta)),um());
        else if(mode==1) {
            double lowest=1e9;for(auto& o:origin) lowest=jmin(lowest,o.first);
            delta=jmax(delta,-lowest);int dp=-roundToInt((double)(e.y-down.y)/noteHeight);
            for(int i=0;i<sel.size() && i<(int)origin.size();++i) {
                sel[i]->setStartAndLength(bp(origin[(size_t)i].first+delta),sel[i]->getLengthBeats(),um());
                sel[i]->setNoteNumber(pitchOnGrid(origin[(size_t)i].second+dp),um());
            }
        }
        repaint();
    }
    void mouseUp(const MouseEvent&) override {
        if(mode==1 || mode==2) for(auto* n:sel) extendClipTo(n->getStartBeat().inBeats()+n->getLengthBeats().inBeats());
        mode=0;box={};dragging=nullptr;updateSize();repaint();if(viewChanged) viewChanged();
    }
    bool keyPressed(const KeyPress& k) override {
        auto c=CharacterFunctions::toLowerCase(k.getTextCharacter());
        if(k.getKeyCode()==KeyPress::deleteKey || k.getKeyCode()==KeyPress::backspaceKey) {
            prune();if(sel.isEmpty()) return true;
            s.edit->getUndoManager().beginNewTransaction("Delete MIDI notes");
            for(auto* n:sel) clip->getSequence().removeNote(*n,um());
            sel.clear();repaint();return true;
        }
        if(k.getModifiers().isCommandDown() && c=='a') {sel.clear();for(auto* n:clip->getSequence().getNotes()) sel.add(n);repaint();return true;}
        if(k.getModifiers().isAnyModifierKeyDown()) return false;
        int t=c=='v'?toolSelect:c=='p'?toolPen:c=='b'?toolBrush:c=='c'?toolCut:-1;
        if(t<0) return false;
        s.tool=t;if(toolChanged) toolChanged();return true;
    }
    void mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& w) override {
        if(e.mods.isAltDown()) {
            if(auto* n=noteAt(e.getPosition())) {
                s.edit->getUndoManager().beginNewTransaction("Note velocity");
                n->setVelocity(jlimit(1,127,n->getVelocity()+(w.deltaY>0?5:-5)),um());repaint();
            }
            return;
        }
        if(e.mods.isCtrlDown() && e.mods.isShiftDown()) {
            noteHeight=jlimit(6,28,roundToInt(noteHeight*std::pow(1.25,w.deltaY*4)));
            updateSize();repaint();if(viewChanged) viewChanged();return;
        }
        if(e.mods.isCtrlDown()) {
            beatWidth=jlimit(15.0,300.0,beatWidth*std::pow(1.3,w.deltaY*4));
            updateSize();repaint();if(viewChanged) viewChanged();return;
        }
        Component::mouseWheelMove(e,w);
        if(viewChanged) viewChanged();
    }
};

#include "AutomationEditor.h"
#include "MidiControllerLane.h"

class PianoEditor : public Component, private ValueTree::Listener {
    struct PianoViewport : Viewport {
        std::function<void()> changed;
        void visibleAreaChanged(const Rectangle<int>&) override { if(changed) changed(); }
    };
    struct VelocityLane : Component {
        explicit VelocityLane(PianoEditor& editor): owner(editor) {}
        void paint(Graphics& g) override {
            if(owner.roll) owner.roll->paintVelocity(g,getLocalBounds(),owner.view.getViewPositionX());
        }
        PianoEditor& owner;
    };
    Session& session;
    te::MidiClip::Ptr midiClip;
    TextButton automationTab {"Automation"};
    ComboBox automationClips;
    TextButton addBinding {"Add binding"};
    MidiControllerLane controllers {*midiClip};
    std::vector<ValueTree> automationChoices;
    std::unique_ptr<AutomationEditor> automation;
    bool showAutomation=false;
    void addParameterBinding() {
        auto* track=midiClip->getTrack();
        if(!track) return;
        PopupMenu menu;
        std::vector<std::pair<te::Plugin::Ptr,int>> choices;
        for(te::Plugin::Ptr plugin:track->pluginList.getPlugins()) {
            PopupMenu sub;
            const auto& params=plugin->getAutomatableParameters();
            for(int i=0;i<params.size();++i) {
                choices.emplace_back(plugin,i);sub.addItem((int)choices.size(),params[i]->getParameterName());
            }
            if(sub.getNumItems()) menu.addSubMenu(plugin->getName(),sub);
        }
        if(choices.empty()) menu.addItem(1,"No automatable inserts on this source",false);
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&addBinding),
                           [safe=SafePointer<PianoEditor>(this),choices=std::move(choices)](int id) {
            if(!safe || !isPositiveAndBelow(id-1,(int)choices.size())) return;
            const auto& [plugin,index]=choices[(size_t)id-1];
            if(plugin->getOwnerTrack()!=safe->midiClip->getTrack()) return;
            const auto& params=plugin->getAutomatableParameters();
            if(!isPositiveAndBelow(index,params.size())) return;
            auto& s=safe->session;
            const auto time=safe->midiClip->getPosition().time;
            s.edit->getUndoManager().beginNewTransaction("Create parameter binding");
            auto clip=s.playlist->createAutomation(*params[index],s.playlist->laneOf(*safe->midiClip),
                time.getStart().inSeconds(),time.getLength().inSeconds());
            s.playlist->compileAutomation();
            safe->toggleAutomation();
            safe->toggleAutomation();
            for(int i=0;i<(int)safe->automationChoices.size();++i)
                if(safe->automationChoices[(size_t)i]==clip)
                    safe->automationClips.setSelectedItemIndex(i,sendNotificationSync);
        });
    }
    void selectAutomation() {
        automation.reset();
        const int index=automationClips.getSelectedItemIndex();
        controllers.setVisible(showAutomation && index==0);
        if(isPositiveAndBelow(index-1,(int)automationChoices.size())) {
            automation=std::make_unique<AutomationEditor>(session,automationChoices[(size_t)index-1]);
            automation->toolChanged=[this] {tools.sync();if(toolChanged) toolChanged();};
            addAndMakeVisible(*automation);
        }
        resized();
    }
    void toggleAutomation() {
        showAutomation=!showAutomation;
        automationTab.setButtonText(showAutomation?"Notes":"Automation");
        for(auto* c:std::initializer_list<Component*>{&view,&velocity,&tools,&quantizeBtn,&scaleBtn,&hint,&hScroll,&vScroll})
            c->setVisible(!showAutomation);
        automationClips.setVisible(showAutomation);
        addBinding.setVisible(showAutomation);
        if(showAutomation) {
            automationChoices.clear();automationClips.clear(dontSendNotification);
            automationClips.addItem("MIDI CC",1);
            const auto lane=session.playlist->laneID(session.playlist->laneOf(*midiClip));
            const auto time=midiClip->getPosition().time;
            for(auto clip:session.playlist->automationClips()) {
                const double start=clip["start"],end=start+(double)clip["length"];
                if(clip["lane"].toString()!=lane || start>=time.getEnd().inSeconds() || end<=time.getStart().inSeconds()) continue;
                automationChoices.push_back(clip);
                automationClips.addItem(clip["name"].toString(),1+(int)automationChoices.size());
            }
            automationClips.setSelectedItemIndex(automationChoices.empty()?0:1,dontSendNotification);
        }
        selectAutomation();
    }
    PianoViewport view;
    VelocityLane velocity {*this};
    ValueTree clipState;
    ToolSwitch tools;
    TextButton quantizeBtn {"MIDI tools"}, scaleBtn {"Scale lock"};
    ZoomScrollBar hScroll {false}, vScroll {true};
    PianoRoll* roll=nullptr;
    bool syncing=false;
    void valueTreePropertyChanged(ValueTree&,const Identifier&) override { velocity.repaint(); }
    void valueTreeChildAdded(ValueTree&,ValueTree&) override { velocity.repaint(); }
    void valueTreeChildRemoved(ValueTree&,ValueTree&,int) override { velocity.repaint(); }
    Label hint {{},"V select  P pen  B brush  C cut  Del delete  Alt+wheel vel  Scrollbar = XY zoom"};
    void syncScrollbars() {
        if(syncing || !roll) return;
        syncing=true;
        double vw=jmax(1,view.getWidth()-60),vh=jmax(1,view.getHeight());
        double startBeat=view.getViewPositionX()/roll->beatWidth,spanBeats=vw/roll->beatWidth;
        hScroll.setRange(jmax(roll->totalBeats(),startBeat+spanBeats),startBeat,spanBeats,vw/300.0);
        double startNote=view.getViewPositionY()/(double)roll->noteHeight,spanNotes=vh/(double)roll->noteHeight;
        vScroll.setRange(128.0,startNote,spanNotes,vh/28.0);
        syncing=false;
    }
public:
    std::function<void()> toolChanged;
    void showNoteActions() {if(showAutomation) toggleAutomation();roll->showNoteActions(quantizeBtn);}
    void refreshScale() {roll->repaint();}
    bool editsClip(const te::MidiClip* clip) const {return midiClip.get()==clip;}
    PianoEditor(Session& s,te::MidiClip::Ptr clip):session(s),midiClip(clip),clipState(clip->state),tools(s.tool) {
        addAndMakeVisible(automationTab);
        addChildComponent(automationClips);addChildComponent(controllers);addChildComponent(addBinding);
        addBinding.onClick=[this] {addParameterBinding();};
        automationClips.setTextWhenNothingSelected("No overlapping automation");
        automationClips.onChange=[this] {selectAutomation();};
        automationTab.onClick=[this] {toggleAutomation();};
        clipState.addListener(this);
        addAndMakeVisible(velocity);
        view.changed=[this] { velocity.repaint(); };
        roll=new PianoRoll(s,clip);
        view.setViewedComponent(roll,true);view.setScrollBarsShown(false,false);
        addAndMakeVisible(view);addAndMakeVisible(tools);addAndMakeVisible(quantizeBtn);addAndMakeVisible(scaleBtn);addAndMakeVisible(hint);
        addAndMakeVisible(hScroll);addAndMakeVisible(vScroll);
        quantizeBtn.onClick=[this] {roll->showNoteActions(quantizeBtn);};
        scaleBtn.onClick=[this] {roll->showScaleOptions(scaleBtn);};
        hint.setColour(Label::textColourId,ink.withAlpha(.6f));hint.setFont(FontOptions(11.0f));
        tools.changed=[this] {if(toolChanged) toolChanged();};
        roll->toolChanged=[this] {tools.sync();if(toolChanged) toolChanged();};
        roll->viewChanged=[this] {syncScrollbars();velocity.repaint();};
        hScroll.onChange=[this](double start,double span) {
            if(syncing || !roll) return;
            syncing=true;
            double vw=jmax(1,view.getWidth()-60);
            roll->beatWidth=jlimit(15.0,300.0,vw/jmax(1.0,span));
            roll->updateSize();
            view.setViewPosition(roundToInt(start*roll->beatWidth),view.getViewPositionY());
            velocity.repaint();
            syncing=false;
        };
        hScroll.onReset=[this] {if(!roll) return;roll->beatWidth=50;roll->updateSize();view.setViewPosition(0,view.getViewPositionY());syncScrollbars();velocity.repaint();};
        vScroll.onChange=[this](double start,double span) {
            if(syncing || !roll) return;
            syncing=true;
            double vh=jmax(1,view.getHeight());
            roll->noteHeight=jlimit(6,28,roundToInt(vh/jmax(4.0,span)));
            roll->updateSize();
            view.setViewPosition(view.getViewPositionX(),roundToInt(start*roll->noteHeight));
            syncing=false;
        };
        vScroll.onReset=[this] {if(!roll) return;roll->noteHeight=12;roll->updateSize();roll->centreOnNotes(view);syncScrollbars();};
        setSize(1040,650);resized();roll->centreOnNotes(view);syncScrollbars();
    }
    ~PianoEditor() override {
        view.changed={};
        clipState.removeListener(this);
    }
    void paint(Graphics& g) override {
        g.fillAll(bg);
        g.setColour(Colour(0xff141d23));g.fillRect(getWidth()-14,getHeight()-14,14,14);
    }
    void resized() override {
        tools.setBounds(8,6,220,26);quantizeBtn.setBounds(236,6,104,26);scaleBtn.setBounds(346,6,96,26);
        automationTab.setBounds(getWidth()-106,6,98,26);
        automationClips.setBounds(8,6,jmin(400,getWidth()-120),26);
        if(showAutomation) {
            auto content=getLocalBounds().withTrimmedTop(38);
            controllers.setBounds(content);
            addBinding.setBounds(420,6,104,26);
            if(automation) automation->setBounds(content);
            return;
        }
        hint.setBounds(450,6,jmax(0,getWidth()-564),26);
        constexpr int scrollbar=14, toolbar=38, velocityHeight=58;
        const int bottom=getHeight()-scrollbar-velocityHeight;
        view.setBounds(0,toolbar,getWidth()-scrollbar,bottom-toolbar);
        velocity.setBounds(0,bottom,getWidth()-scrollbar,velocityHeight);
        hScroll.setBounds(60,getHeight()-scrollbar,jmax(1,getWidth()-60-scrollbar),scrollbar);
        vScroll.setBounds(getWidth()-scrollbar,toolbar,scrollbar,jmax(1,bottom-toolbar));
        syncScrollbars();
    }
};

#include "Mixer.h"
#include "History.h"
#include "TransportDisplay.h"
#include "SourceRack.h"
#include "BrowserPanel.h"

class Workstation : public Component, private KeyListener, private Timer, private ValueTree::Listener, private AsyncUpdater {
public:
    Session s;
    Timeline timeline {s};
    Mixer mixer {s};
    ToolSwitch tools {s.tool};
    BrowserPanel browser {s};
private:
    struct Arrangement : Component, DragAndDropContainer {
        explicit Arrangement(Workstation& workstation): owner(workstation) { setWantsKeyboardFocus(true); }
        void resized() override { owner.layoutArrangement(); }
        void paint(Graphics& g) override { owner.paintArrangement(g); }
        Workstation& owner;
    };
    Arrangement arrangement {*this};
    struct Inspector : Component {
        explicit Inspector(Workstation& workstation): owner(workstation) {}
        void resized() override { owner.layoutInspector(); }
        void paint(Graphics& g) override { owner.paintInspector(g); }
        Workstation& owner;
    };
    struct BrowserHost : Component, DragAndDropContainer {
        explicit BrowserHost(BrowserPanel& content): browser(content) {}
        void resized() override { if(browser.getParentComponent()==this) browser.setBounds(getLocalBounds()); }
        BrowserPanel& browser;
    };
    struct PanelWindow : DocumentWindow {
        PanelWindow(const String& name,Component& content,int width,int height,int minWidth,int minHeight)
            : DocumentWindow(name,panel,allButtons,false) {
            setUsingNativeTitleBar(true);
            setContentNonOwned(&content,false);
            setResizable(true,false);
            setResizeLimits(minWidth,minHeight,1800,1400);
            centreWithSize(width,height);
            addToDesktop();
        }
        std::function<void()> closing;
        void closeButtonPressed() override { setVisible(false);if(closing) closing(); }
    };
    Inspector inspector {*this};
    BrowserHost browserHost {browser};
    OwnedArray<TextButton> actions;
    struct RecordButton : public TextButton {
        std::function<void()> onRightClick;
        RecordButton():TextButton("REC") {}
        void mouseDown(const MouseEvent& e) override {if(e.mods.isPopupMenu() && onRightClick) {onRightClick();return;} TextButton::mouseDown(e);}
    };
    TextButton play {"Play"}, stop {"Stop"}, rewind {"|<"};
    RecordButton record;
    OwnedArray<TextButton> menus;
    TextButton addTrackMenu {"+ Add"}, clipTools {"Clip"}, trackTools {"..."}, mixerButton {"Mixer"}, pianoButton {"Piano roll"};
    TextButton arrangementButton {""}, rackButton {""}, patternButton {"Step"};
    TextButton timeSigBtn {"4/4"}, keySigBtn {"C Maj"}, gridBtn {"1/16"}, browserBtn {"Browser"};
    TextButton undoBtn {""}, redoBtn {""}, settingsBtn {""}, linkBtn {""}, eqBtn {"EQ"}, compBtn {"Compressor"}, delayBtn {"Delay"}, reverbBtn {"Reverb"};
    te::LevelMeasurer::Client masterClient;
    float masterL=-100.0f, masterR=-100.0f;
    TransportDisplay clock {s};
    ToggleButton loop {"Loop"}, click {"Click"}, snap {"Snap"}, stretch {"Stretch"}, economy {"Eco"}, arm {"Arm"}, monitor {"Monitor"}, mute {"Mute"}, solo {"Solo"};
    Label title, status, trackTitle, gainLabel {{},"GAIN dB"}, panLabel {{},"PAN"}, bpmLabel {{},"BPM"};
    Slider gain {Slider::LinearHorizontal,Slider::TextBoxRight}, pan {Slider::LinearHorizontal,Slider::TextBoxRight}, bpm {Slider::IncDecButtons,Slider::TextBoxLeft};
    ComboBox inputs,sourceSelector;
    TextEditor trackName;
    Viewport pluginViewport;
    Component pluginContainer;
    OwnedArray<TextButton> pluginButtons;
    OwnedArray<ToggleButton> bypassButtons;
    OwnedArray<TextButton> removeButtons;
    OwnedArray<PluginEditorWindow> windows;
    std::unique_ptr<DocumentWindow> pianoWindow, waveWindow, patternWindow;
    std::unique_ptr<HistoryWindow> historyWindow;
    std::unique_ptr<DocumentWindow> mixerWindow,automationWindow,rackWindow;
    std::unique_ptr<PanelWindow> inspectorWindow,browserWindow;
    std::shared_ptr<te::EditRenderer::Handle> render;
    WavAudioFormat wavFormat;
    bool syncing=false, dirty=false, rendering=false, browserVisible=true, fullscreenMode=false;
    PowerInhibitor powerInhibitor;
    Updater updater;
    Rectangle<int> savedWindowBounds;
    static constexpr int arrangementTop=10;
    Time lastAutosave=Time::getCurrentTime();
    File chooserFolder;
    std::unique_ptr<FileChooser> chooser;
    static constexpr int inspectorHeight=176, browserWidth=230;
public:
    explicit Workstation(File initial = {}) {
        setWantsKeyboardFocus(true);
        chooserFolder=File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("MiniDAW Playlist Projects");
        chooserFolder.createDirectory();
        auto previous=File(s.engine.getPropertyStorage().getPropertiesFile().getValue("lastProject"));
        auto first=initial!=File() ? initial : previous.existsAsFile() ? previous : chooserFolder.getNonexistentChildFile("Untitled",{},false).getChildFile("Untitled.tracktionedit");
        first.getParentDirectory().createDirectory();
        if(!s.open(first)) s.open(chooserFolder.getNonexistentChildFile("Recovered session",{},false).getChildFile("Session.tracktionedit"));
        s.edit->state.addListener(this);
        for(auto* c:std::initializer_list<Component*>{&play,&stop,&record,&rewind,&undoBtn,&redoBtn,&settingsBtn,&linkBtn,&timeSigBtn,&keySigBtn,&loop,&click,&economy,&title,&clock,&bpm,&bpmLabel,&arrangementButton,&mixerButton,&pianoButton,&rackButton,&patternButton,&browserBtn,&arrangement})
            addAndMakeVisible(c);
        for(auto* c:std::initializer_list<Component*>{&timeline,&browser,&tools,&addTrackMenu,&clipTools,&gridBtn,&snap,&stretch,&status,&inspector})
            arrangement.addAndMakeVisible(c);
        for(auto* c:std::initializer_list<Component*>{&eqBtn,&compBtn,&delayBtn,&reverbBtn,&trackTools,&trackTitle,&gain,&pan,&gainLabel,&panLabel,&arm,&monitor,&mute,&solo,&inputs,&sourceSelector,&trackName,&pluginViewport})
            inspector.addAndMakeVisible(c);
        arrangement.addKeyListener(this);
        arrangementButton.setTooltip("Playlist / Arrangement (F5)");
        arrangementButton.onClick=[this] {showArrangement();};
        pianoButton.setButtonText({});pianoButton.setTooltip("Piano roll (F7)");
        mixerButton.setButtonText({});mixerButton.setTooltip("Mixer window (F9)");
        browserBtn.setButtonText({});browserBtn.setTooltip("Show or hide Browser");
        rackButton.setTooltip("Source & Instrument Rack");
        rackButton.onClick=[this] {showRack();};
        patternButton.setTooltip("Channel Rack / Step Sequencer (F8)");
        patternButton.onClick=[this] {openChannelRack();};
        play.setButtonText({});stop.setButtonText({});rewind.setButtonText({});record.setButtonText({});
        loop.setButtonText({});click.setButtonText({});
        linkBtn.setTooltip("MIDI clock output and timecode input");
        linkBtn.onClick=[this] {showSyncMenu();};
        undoBtn.setTooltip("Undo (Ctrl+Z)");redoBtn.setTooltip("Redo (Ctrl+Shift+Z)");
        undoBtn.onClick=[this] {closeEditors();s.undo(false);syncInspector();};
        redoBtn.onClick=[this] {closeEditors();s.undo(true);syncInspector();};
        settingsBtn.setTooltip("Audio / MIDI devices...");
        settingsBtn.onClick=[this] {audioSettings();};
        eqBtn.onClick=[this] {toggleQuickEffect(te::EqualiserPlugin::xmlTypeName);};
        compBtn.onClick=[this] {toggleQuickEffect(te::CompressorPlugin::xmlTypeName);};
        delayBtn.onClick=[this] {toggleQuickEffect(te::DelayPlugin::xmlTypeName);};
        reverbBtn.onClick=[this] {toggleQuickEffect(te::ReverbPlugin::xmlTypeName);};
        if(auto* wo=s.engine.getDeviceManager().getWaveOutDevice(0)) wo->levelMeasurer.addClient(masterClient);
        browserBtn.setClickingTogglesState(true);browserBtn.setToggleState(true,dontSendNotification);
        browserBtn.onClick=[this] {setBrowserVisible(browserWindow?!browserWindow->isVisible():browserBtn.getToggleState());};
        timeSigBtn.onClick=[this] {showMeterMenu();};
        keySigBtn.onClick=[this] {showProjectKeyMenu();};
        gridBtn.onClick=[this] {showGridMenu();};
        browser.onToggleDock=[this] {if(browserWindow) floatBrowser(false);else {browser.dockRight=!browser.dockRight;browser.refresh();layoutArrangement();}};
        browser.onHide=[this] {setBrowserVisible(false);};
        browser.onAddPlugin=[this](const String& type,const PluginDescription& d) {if(!s.track()) return;transaction("Add plugin");s.addPlugin(type,d);syncInspector();};
        browser.onPreset=[this](const File& file) {
            transaction("Load local preset");
            s.message=s.loadLocalPreset(file)?"Loaded preset: "+file.getFileNameWithoutExtension():"Unable to load MiniDAW preset";
            syncInspector();
        };
        browser.onImportFile=[this](const File& f) {transaction("Import from browser");s.importFile(f);syncInspector();};
        title.setFont(FontOptions(12.0f));
        rewind.setTooltip("Return to start (Home)");
        rewind.onClick=[this] {s.edit->getTransport().setPosition(tp(0));timeline.offset=0;refresh();};
        addTrackMenu.onClick=[this] {showCategory(2,&addTrackMenu);};
        clipTools.onClick=[this] {showClipMenu(&clipTools);};
        trackTools.onClick=[this] {showTrackMenu(&trackTools);};
        mixerButton.onClick=[this] {showMixer();};pianoButton.onClick=[this] {openPiano();};
        timeline.trackCommand=[this](int command) {
            if(command==0) {showLaneMenu();return;}
            auto lane=s.playlist->lane(s.selectedLane);if(!lane.isValid()) return;
            transaction(command==1?"Mute playlist lane":"Solo playlist lane");
            lane.setProperty(command==1?"muted":"solo",!(bool)lane[command==1?"muted":"solo"],s.playlist->undo());
            s.playlist->applyLaneMutes();s.playlist->compileAutomation();refresh();
        };
        timeline.clipMenu=[this] {showClipMenu();};
        timeline.pluginDropped=[this](const String& typeId,const String& ident,int lane,double at) {
            PluginDescription desc;
            if(ident.isNotEmpty())
                for(auto& d:s.engine.getPluginManager().knownPluginList.getTypes())
                    if(d.createIdentifierString()==ident) {desc=d;break;}
            bool isInst=(typeId==te::FourOscPlugin::xmlTypeName || typeId==te::SamplerPlugin::xmlTypeName || desc.isInstrument);
            transaction(isInst?"Drop instrument into playlist":"Drop plugin on track");
            if(isInst) {
                s.addTrack(false);
                if(auto* t=s.track()) {
                    t->setName(desc.name.isNotEmpty()?desc.name:typeId==te::SamplerPlugin::xmlTypeName?"Sampler":"4OSC");
                    t->state.setProperty("minidawDefaultLane",s.playlist->laneID(lane),s.playlist->undo());
                }
                s.addPlugin(typeId,desc);
                s.selectedLane=lane;
                s.edit->getTransport().setPosition(tp(at));
                s.newMidiClip();
            } else {
                s.addPlugin(typeId,desc);
            }
            syncInspector();
        };
        record.setColour(TextButton::buttonColourId,Colour(0xff773f4b));
        play.setColour(TextButton::buttonColourId,Colour(0xff277d68));
        play.onClick=[this] { browser.stopPreview();auto& t=s.edit->getTransport(); if(t.isPlaying()) t.stop(false,false); else {s.playlist->compileAutomation();s.playlist->applyLaneMutes();t.play(false);} refresh(); };
        stop.onClick=[this] { browser.stopPreview();auto& t=s.edit->getTransport(); bool rec=t.isRecording(); t.stop(false,rec); if(rec && s.playlist) {s.edit->dispatchPendingUpdatesSynchronously();s.playlist->ensureMediaLanes(s.playlist->undo());s.playlist->applyLaneMutes();s.save();} refresh(); };
        record.setTooltip("Record directly into playlist (R). Right-click: choose what to record");
        record.onClick=[this] { recordNow(); };
        record.onRightClick=[this] { showRecordMenu(); };
        loop.onClick=[this] { s.edit->getTransport().looping=loop.getToggleState(); timeline.repaint(); };
        click.onClick=[this] { s.edit->clickTrackEnabled=click.getToggleState(); };
        snap.setToggleState(true,dontSendNotification);
        snap.onClick=[this] { timeline.snap=snap.getToggleState(); };
        stretch.setTooltip("Time-stretch audio clips when dragging right handle");
        stretch.onClick=[this] { timeline.stretch=stretch.getToggleState(); timeline.repaint(); };
        tools.changed=[this] { timeline.repaint(); };
        economy.setToggleState(true,dontSendNotification);
        economy.onClick=[this] { refresh(); };
        bpm.setRange(30,300,.1); bpm.setValue(s.edit->tempoSequence.getTempo(0)->getBpm(),dontSendNotification);
        bpm.onValueChange=[this] { if(!syncing) {transaction("Tempo");s.edit->tempoSequence.getTempo(0)->setBpm(bpm.getValue());} };
        gain.setRange(-60,12,.1); pan.setRange(-1,1,.01);
        gain.onDragStart=pan.onDragStart=[this] { s.edit->getUndoManager().beginNewTransaction("Mixer"); };
        gain.onValueChange=[this] { if(!syncing) if(auto* t=s.track()) if(auto* v=t->getVolumePlugin()) v->setVolumeDb((float)gain.getValue()); };
        pan.onValueChange=[this] { if(!syncing) if(auto* t=s.track()) if(auto* v=t->getVolumePlugin()) v->setPan((float)pan.getValue()); };
        trackName.onReturnKey=[this] { if(auto* t=s.track()) { transaction("Rename track");t->setName(trackName.getText()); timeline.repaint(); } };
        trackName.onFocusLost=trackName.onReturnKey;
        mute.onClick=[this] { if(auto* t=s.track()) {transaction("Track mute");t->setMute(mute.getToggleState());} timeline.repaint(); };
        solo.onClick=[this] { if(auto* t=s.track()) {transaction("Track solo");t->setSolo(solo.getToggleState());} timeline.repaint(); };
        arm.onClick=[this] { if(auto* t=s.track()) for(auto* in:s.edit->getAllInputDevices()) if(te::isOnTargetTrack(*in,*t,0)) in->setRecordingEnabled(t->itemID,arm.getToggleState()); timeline.repaint(); };
        monitor.onClick=[this] { if(auto* t=s.track()) for(auto* in:s.edit->getAllInputDevices()) if(te::isOnTargetTrack(*in,*t,0)) in->getInputDevice().setMonitorMode(monitor.getToggleState()?te::InputDevice::MonitorMode::on:te::InputDevice::MonitorMode::off); };
        inputs.onChange=[this] { assignInput(); };
        sourceSelector.onChange=[this] {
            if(syncing) return;
            int source=sourceSelector.getSelectedId()-1;if(!isPositiveAndBelow(source,te::getAudioTracks(*s.edit).size())) return;
            if(s.selectedClip) {transaction("Route playlist clip");if(!s.playlist->route(*s.selectedClip,*te::getAudioTracks(*s.edit)[source])) {s.message="That source cannot play this clip type";syncInspector();return;}}
            s.selectedTrack=source;syncInspector();
        };
        pluginViewport.setViewedComponent(&pluginContainer,false);
        pluginViewport.setScrollBarsShown(true,false);
        timeline.changed=[this] {
            if(s.selectedAutomation.isValid()) if(auto* p=s.playlist->parameter(s.selectedAutomation)) if(auto* track=p->getTrack()) {int i=te::getAudioTracks(*s.edit).indexOf(dynamic_cast<te::AudioTrack*>(track));if(i>=0) s.selectedTrack=i;}
            syncInspector();refresh();
        };
        timeline.editMidi=[this] { openPiano(); };
        timeline.editWave=[this] { openWave(); };
        timeline.editAutomation=[this] {openAutomation();};
        addAction("New",[this] { chooseProject(false); });
        addAction("Open",[this] { chooseProject(true); });
        addAction("Save",[this] { if(s.save()) dirty=false; refresh(); });
        addAction("Import",[this] { importDialog(); });
        addAction("+ Audio",[this] { transaction("Add audio track");s.addTrack(false);syncInspector(); });
        addAction("+ Instrument",[this] { transaction("Add instrument track");s.addTrack(true);syncInspector(); });
        addAction("+ MIDI clip",[this] { transaction("Add MIDI clip");s.newMidiClip();openPiano(); });
        addAction("Split",[this] { split(); });
        addAction("Delete",[this] { deleteClip(); });
        addAction("Undo",[this] { closeEditors();s.undo(false);syncInspector(); });
        addAction("Redo",[this] { closeEditors();s.undo(true);syncInspector(); });
        addAction("Export WAV",[this] { exportDialog(false); });
        addAction("Audio / MIDI",[this] { audioSettings(); });
        addAction("Scan plugins",[this] { scanPlugins(); });
        addAction("+ Insert / instrument",[this] { pluginMenu(); });
        addAction("Loop selection",[this] { if(s.selectedClip) s.edit->getTransport().setLoopRange(s.selectedClip->getEditTimeRange());else if(s.selectedAutomation.isValid()) {auto c=s.selectedAutomation;s.edit->getTransport().setLoopRange({tp(c["start"]),tp((double)c["start"]+(double)c["length"])});}s.edit->getTransport().looping=true;refresh(); });
        addAction("Freeze / thaw",[this] { if(auto* t=s.track()) { auto r=t->setFrozen(!t->isFrozen(te::Track::individualFreeze),te::Track::individualFreeze);s.message=r.wasOk()?"Track freeze updated":r.getErrorMessage();refresh();} });
        addAction("MIDI export",[this] { exportDialog(true); });
        addAction("Zoom +",[this] {timeline.pixelsPerSecond=jmin(400.0,timeline.pixelsPerSecond*1.5);timeline.repaint();});
        addAction("Zoom -",[this] {timeline.pixelsPerSecond=jmax(4.0,timeline.pixelsPerSecond/1.5);timeline.repaint();});
        addAction("+ Send bus",[this] {createSendBus();});
        addAction("Automation",[this] {automationMenu();});
        addAction("Clip fades",[this] {if(auto* c=dynamic_cast<te::AudioClipBase*>(s.selectedClip.get())) {transaction("Clip fades");c->setFadeIn(td(.01));c->setFadeOut(td(.05));refresh();}});
        addAction("Refresh I/O",[this] {s.enableInputs();syncInspector();});
        addAction("Output routing",[this] {outputMenu();});
        addAction("Delete track",[this] {
            if(!s.track()) return;detachSessionUI();transaction("Delete track");
            s.edit->deleteTrack(s.track());s.selectedTrack=jmax(0,s.selectedTrack-1);
            if(te::getAudioTracks(*s.edit).isEmpty()) s.addTrack(false);syncInspector();
        });
        addAction("History",[this] {
            if(historyWindow) {historyWindow->setVisible(true);constrainWindowToWorkspace(historyWindow.get());historyWindow->toFront(true);return;}
            historyWindow=std::make_unique<HistoryWindow>(new HistoryPanel(s.edit->getUndoManager(),[this](int count,bool redo) {
                closeEditors();s.selectedClip=nullptr;
                s.edit->getUndoManager().beginNewTransaction();
                for(int i=0;i<count;++i) s.undo(redo);
                syncInspector();
            }));
            constrainWindowToWorkspace(historyWindow.get());
        });
        addAction("+ Lane",[this] {transaction("Add playlist lane");s.selectedLane=s.playlist->addLane({},s.playlist->undo());refresh();});
        addAction("Automation clip",[this] {automationMenu();});
        addAction("Duplicate clip",[this] {duplicateClip();});
        addAction("Instrument rack",[this] {showRack();});
        addAction("Mixer bus",[this] {transaction("Add mixer bus");s.addBus();syncInspector();});
        const StringArray categories {"File","Edit","Add","View","Options","Help"};
        for(int i=0;i<categories.size();++i) {
            auto* button=menus.add(new TextButton(categories[i]));addAndMakeVisible(button);
            button->onClick=[this,i,button] {showCategory(i,button);};
        }
        mixer.selected=[this] {s.selectedClip=nullptr;s.selectedAutomation={};syncInspector();};
        mixer.contextMenu=[this] {showTrackMenu();};
        syncInspector(); setSize(1160,760); startTimer(500);
        MessageManager::callAsync([safe=SafePointer<Workstation>(this)] {if(safe) safe->offerRecovery();});
        if(initial==File())
            Timer::callAfterDelay(1500,[safe=SafePointer<Workstation>(this)] {if(safe) safe->checkForUpdates(false);});
    }
    ~Workstation() override {
        powerInhibitor.setActive(false);
        stopTimer();cancelPendingUpdate();browser.stopPreview();render.reset();
        if(auto* wo=s.engine.getDeviceManager().getWaveOutDevice(0)) wo->levelMeasurer.removeClient(masterClient);
        arrangement.removeKeyListener(this);browserWindow.reset();inspectorWindow.reset();rackWindow.reset();mixerWindow.reset();closeEditors();historyWindow.reset(); s.edit->state.removeListener(this);s.edit->getTransport().stop(false,false);
        if(dirty) te::EditFileOperations(*s.edit).saveTempVersion(true);
    }
    void paint(Graphics& g) override {
        g.fillAll(bg);
        // 1. Top menu bar
        g.setColour(panel);g.fillRect(0,0,getWidth(),28);
        g.setColour(border);g.drawHorizontalLine(28,0,(float)getWidth());
        Path logo;
        logo.startNewSubPath(12,17);logo.lineTo(16,12);logo.lineTo(19,18);logo.lineTo(24,7);logo.lineTo(28,17);logo.lineTo(32,13);logo.lineTo(35,17);
        g.setColour(accent);g.strokePath(logo,PathStrokeType(1.7f,PathStrokeType::curved,PathStrokeType::rounded));
        g.setColour(ink);g.setFont(FontOptions(12.0f,Font::bold));g.drawText("MiniDAW",43,0,57,28,Justification::centredLeft);

        // 2-5. Transport group cards
        auto drawCard=[&](Rectangle<int> r) {
            g.setColour(panel);g.fillRoundedRectangle(r.toFloat(),5.0f);
            g.setColour(border);g.drawRoundedRectangle(r.toFloat().reduced(.5f),5.0f,1.0f);
        };
        drawCard({10,33,318,48});
        drawCard({336,33,204,48});
        drawCard({548,33,156,48});
        int g5x=712, g5w=jmax(180,getWidth()-g5x-10);
        drawCard({g5x,33,g5w,48});

        // Master L/R meter inside group 5
        int mx=g5x+14, mw=jmax(60,g5w-120);
        g.setFont(10.0f);g.setColour(ink.withAlpha(.55f));
        g.drawText("L",mx-10,43,10,12,Justification::centredLeft);
        g.drawText("R",mx-10,59,10,12,Justification::centredLeft);
        auto drawBar=[&](int y,float db) {
            g.setColour(Colour(0xff0f1519));g.fillRoundedRectangle((float)mx,(float)y,(float)mw,10.0f,3.0f);
            float norm=jlimit(0.0f,1.0f,(db+60.0f)/60.0f);
            if(norm>0.01f) {
                g.setColour(db>0.0f?Colours::salmon:db>-6.0f?Colour(0xffdbaa70):accent);
                g.fillRoundedRectangle((float)mx,(float)y,mw*norm,10.0f,3.0f);
            }
        };
        drawBar(44,masterL);drawBar(60,masterR);

    }
    void paintArrangement(Graphics& g) {
        g.fillAll(bg);
        auto drawCard=[&](Rectangle<int> r) {
            g.setColour(panel);g.fillRoundedRectangle(r.toFloat(),6.0f);
            g.setColour(border);g.drawRoundedRectangle(r.toFloat().reduced(.5f),6.0f,1.0f);
        };
        const int contentTop=arrangementTop;
        const int width=arrangement.getWidth(), height=arrangement.getHeight();
        int mainX=(browserVisible && !browserWindow && !browser.dockRight)?10+browserWidth+8:10;
        int mainR=(browserVisible && !browserWindow && browser.dockRight)?width-browserWidth-18:width-10;
        int mainW=jmax(320,mainR-mainX);
        int inspY=height-28-(inspectorWindow?0:inspectorHeight);
        int arrH=jmax(180,inspY-contentTop-8);
        drawCard({mainX,contentTop,mainW,arrH});
        g.setColour(Colour(0xff202d36));g.drawHorizontalLine(contentTop+36,(float)mainX+1,(float)(mainX+mainW-1));
        g.setColour(accent);g.setFont(FontOptions(12.0f,Font::bold));
        g.drawText("Playlist",mainX+12,contentTop+4,110,28,Justification::centredLeft);

    }
    void paintInspector(Graphics& g) {
        auto body=inspector.getLocalBounds().toFloat().reduced(.5f);
        g.setColour(panel);g.fillRoundedRectangle(body,6.0f);
        g.setColour(border);g.drawRoundedRectangle(body,6.0f,1.0f);
        g.drawHorizontalLine(28,1.0f,body.getRight());
        g.setColour(accent);g.setFont(FontOptions(12.0f,Font::bold));
        g.drawText("Track Inspector",12,2,130,24,Justification::centredLeft);
        g.setColour(ink.withAlpha(.55f));g.setFont(10.0f);
        g.drawText("INSERTS",inspector.getWidth()/2+12,2,140,24,Justification::centredLeft);
    }
    void paintOverChildren(Graphics& g) override {
        drawVectorIcon(g,undoBtn.getBounds().toFloat(),"Undo",ink.withAlpha(undoBtn.isEnabled()?.9f:.3f));
        drawVectorIcon(g,redoBtn.getBounds().toFloat(),"Redo",ink.withAlpha(redoBtn.isEnabled()?.9f:.3f));
        drawVectorIcon(g,rewind.getBounds().toFloat(),"Rewind",ink);
        drawVectorIcon(g,stop.getBounds().toFloat(),"Stop",ink);
        drawVectorIcon(g,play.getBounds().toFloat(),"Play",Colours::white);
        drawVectorIcon(g,record.getBounds().toFloat(),"Rec",s.edit->getTransport().isRecording()?Colours::white:Colour(0xffe04848));
        drawVectorIcon(g,loop.getBounds().toFloat(),"Loop",loop.getToggleState()?Colours::white:ink);
        drawVectorIcon(g,click.getBounds().toFloat(),"Click",click.getToggleState()?Colours::white:ink);
        drawVectorIcon(g,linkBtn.getBounds().toFloat(),"Link",ink.withAlpha(.75f));
        drawVectorIcon(g,settingsBtn.getBounds().toFloat(),"Settings",ink.withAlpha(.85f));
        drawVectorIcon(g,arrangementButton.getBounds().toFloat(),"Playlist",accent);
        drawVectorIcon(g,pianoButton.getBounds().toFloat(),"Piano",pianoWindow && pianoWindow->isVisible()?accent:ink);
        drawVectorIcon(g,mixerButton.getBounds().toFloat(),"Mixer",mixerWindow && mixerWindow->isVisible()?accent:ink);
        drawVectorIcon(g,browserBtn.getBounds().toFloat(),"Browser",(browserWindow?browserWindow->isVisible():browserVisible)?accent:ink.withAlpha(.55f));
        drawVectorIcon(g,rackButton.getBounds().toFloat(),"Rack",rackWindow && rackWindow->isVisible()?accent:ink);
    }
    void resized() override {
        for(int i=0;i<menus.size();++i) menus[i]->setBounds(100+i*56,2,52,24);
        arrangementButton.setBounds(446,2,28,24);
        pianoButton.setBounds(478,2,28,24);
        mixerButton.setBounds(510,2,28,24);
        browserBtn.setBounds(542,2,28,24);
        rackButton.setBounds(574,2,28,24);
        patternButton.setBounds(606,2,44,24);
        title.setBounds(656,2,jmax(100,getWidth()-668),24);title.setJustificationType(Justification::centredRight);

        // Group 2: Undo/Redo + Transport + Loop + Click
        undoBtn.setBounds(18,43,26,28);redoBtn.setBounds(46,43,26,28);
        rewind.setBounds(78,43,28,28);stop.setBounds(109,43,42,28);play.setBounds(154,43,44,28);record.setBounds(201,43,42,28);
        loop.setBounds(248,43,38,28);click.setBounds(289,43,32,28);

        // Group 3: BPM + Time Sig + Key + Link
        bpmLabel.setBounds(342,35,40,14);bpm.setBounds(344,47,76,26);
        timeSigBtn.setBounds(424,44,40,26);keySigBtn.setBounds(468,44,48,26);linkBtn.setBounds(519,44,22,26);

        // Group 4: Timecode
        clock.setBounds(550,35,152,44);

        // Group 5: Master Meter + Eco + Settings
        int g5r=getWidth()-16;
        settingsBtn.setBounds(g5r-32,43,28,28);
        economy.setBounds(g5r-88,43,50,28);

        arrangement.setBounds(getLocalBounds().withTrimmedTop(88));
    }
    void layoutArrangement() {
        const int contentTop=arrangementTop;
        const int width=arrangement.getWidth(), height=arrangement.getHeight();
        int totalH=height-contentTop-28;
        int mainX=(browserVisible && !browserWindow && !browser.dockRight)?10+browserWidth+8:10;
        int mainR=(browserVisible && !browserWindow && browser.dockRight)?width-browserWidth-18:width-10;
        int mainW=jmax(320,mainR-mainX);
        if(browserVisible && !browserWindow) {
            int bx=browser.dockRight?width-browserWidth-10:10;
            browser.setBounds(bx,contentTop,browserWidth,totalH);
        }

        int inspY=height-28-(inspectorWindow?0:inspectorHeight);
        int arrH=jmax(180,inspY-contentTop-8);

        // Arrangement internal header bar
        int ty=contentTop+6;
        tools.setBounds(mainX+116,ty,136,24);
        snap.setBounds(mainX+260,ty,46,24);gridBtn.setBounds(mainX+309,ty,42,24);
        stretch.setBounds(mainX+355,ty,58,24);
        addTrackMenu.setBounds(mainX+420,ty,54,24);clipTools.setBounds(mainX+478,ty,46,24);

        timeline.setBounds(mainX+4,contentTop+38,mainW-8,jmax(100,arrH-42));

        if(!inspectorWindow) inspector.setBounds(mainX,inspY,mainW,inspectorHeight);
        status.setBounds(10,height-24,width-20,20);
        arrangement.repaint();
    }
    void layoutInspector() {
        constexpr int mainX=0, inspY=0;
        const int mainW=inspector.getWidth();
        int col1=mainX+12, colW=jmax(180,mainW/2-24), col2=mainX+mainW/2+12;
        trackTitle.setBounds(mainX+140,inspY+3,jmax(80,colW-130),22);
        sourceSelector.setBounds(col1,inspY+34,colW/2-4,24);
        trackName.setBounds(col1+colW/2+2,inspY+34,colW/2-4,24);
        inputs.setBounds(col1,inspY+64,colW-36,24);
        trackTools.setBounds(col1+colW-32,inspY+64,30,24);
        int bw=(colW-18)/4;
        arm.setBounds(col1,inspY+94,bw,24);monitor.setBounds(col1+bw+6,inspY+94,bw,24);
        mute.setBounds(col1+(bw+6)*2,inspY+94,bw,24);solo.setBounds(col1+(bw+6)*3,inspY+94,bw,24);
        gainLabel.setBounds(col1,inspY+124,54,22);gain.setBounds(col1+54,inspY+124,colW-54,22);
        panLabel.setBounds(col1,inspY+148,54,22);pan.setBounds(col1+54,inspY+148,colW-54,22);

        // Right column of Track Inspector: Quick FX toggles + Inserts
        int qx=col2, qw=jmax(80,mainW/2-24);
        int fxW=jmin(110,qw/3);
        eqBtn.setBounds(qx,inspY+34,fxW,24);
        compBtn.setBounds(qx,inspY+64,fxW,24);
        delayBtn.setBounds(qx,inspY+94,fxW,24);
        reverbBtn.setBounds(qx,inspY+124,fxW,24);
        int px=qx+fxW+10, pw=jmax(120,qw-fxW-10);
        if(actions.size()>14) actions[14]->setBounds(px,inspY+34,pw,24);
        pluginViewport.setBounds(px,inspY+64,pw,jmax(0,inspector.getHeight()-72));
        pluginContainer.setSize(jmax(100,pw-16),jmax(pluginViewport.getHeight(),pluginButtons.size()*32));
        for(int i=0;i<pluginButtons.size();++i) {
            bypassButtons[i]->setBounds(0,i*32,26,26);pluginButtons[i]->setBounds(30,i*32,jmax(40,pw-78),26);removeButtons[i]->setBounds(jmax(72,pw-44),i*32,26,26);
        }
    }
    bool keyPressed(const KeyPress& k, Component*) override { return keyPressed(k); }
    bool keyPressed(const KeyPress& k) override {
        if(dynamic_cast<TextEditor*>(Component::getCurrentlyFocusedComponent())) return false;
        if(k.getKeyCode()==KeyPress::F5Key) {showArrangement();return true;}
        if(k.getKeyCode()==KeyPress::F9Key) {showMixer();return true;}
        if(k.getKeyCode()==KeyPress::F7Key) {openPiano();return true;}
        if(k.getKeyCode()==KeyPress::F8Key) {openChannelRack();return true;}
        if(k.getKeyCode()==KeyPress::F11Key) {setFullscreenMode(!fullscreenMode);return true;}
        if(k==KeyPress::spaceKey) { play.onClick();return true; }
        if(k.getModifiers().isCommandDown() && k.getTextCharacter()=='s') {s.save();dirty=false;return true;}
        if(k.getKeyCode()==KeyPress::deleteKey || k.getKeyCode()==KeyPress::backspaceKey) {deleteClip();return true;}
        if(k.getModifiers().isCommandDown() && (k.getTextCharacter()=='z' || k.getTextCharacter()==26)) {closeEditors();s.undo(k.getModifiers().isShiftDown());syncInspector();return true;}
        if(k.getTextCharacter()=='r') {recordNow();return true;}
        if(k==KeyPress::homeKey) {s.edit->getTransport().setPosition(tp(0));timeline.offset=0;refresh();return true;}
        if(!k.getModifiers().isAnyModifierKeyDown()) {
            auto ch=CharacterFunctions::toLowerCase(k.getTextCharacter());
            int t=ch=='v'?toolSelect:ch=='p'?toolPen:ch=='b'?toolBrush:ch=='c'?toolCut:-1;
            if(t>=0) {s.tool=t;tools.sync();timeline.repaint();return true;}
        }
        return false;
    }
    void captureSmoke(const File& dir) {
        dir.createDirectory();
        s.selectedTrack=0;s.edit->getTransport().setPosition(tp(0));
        if(s.track()->getClips().isEmpty()) s.importFile(dir.getChildFile("render.wav"));
        if(s.playlist->automationClips().getNumChildren()>0 && !s.track()->getClips().isEmpty()) {
            auto* audio=dynamic_cast<te::WaveAudioClip*>(s.track()->getClips()[0]);
            if(audio && s.track()->getClips().size()==1) {transaction("Demo audio placement");s.playlist->duplicate(*audio,4,2);}
        }
        s.selectedTrack=1;syncInspector();
        if(s.track() && !s.track()->getClips().isEmpty()) s.selectedClip=s.track()->getClips()[0];
        refresh();
        auto saveImage=[](Component& component,const File& dest) {
            auto image=component.createComponentSnapshot(component.getLocalBounds());
            dest.deleteFile();FileOutputStream stream(dest);PNGImageFormat png;png.writeImageToStream(image,stream);
        };
        saveImage(*this,dir.getChildFile("transport.png"));
        showArrangement();
        saveImage(arrangement,dir.getChildFile("workspace.png"));
        auto fullBounds=getBounds();
        setSize(960,618);
        saveImage(arrangement,dir.getChildFile("workspace-small.png"));
        setBounds(fullBounds);
        floatBrowser(true);
        saveImage(*browserWindow,dir.getChildFile("browser.png"));
        floatBrowser(false);
        floatInspector(true);
        saveImage(*inspectorWindow,dir.getChildFile("track-inspector.png"));
        floatInspector(false);
        showMixer();if(mixerWindow) {saveImage(*mixerWindow,dir.getChildFile("mixer.png"));mixerWindow->setVisible(false);}
        openPiano();if(pianoWindow) {saveImage(*pianoWindow,dir.getChildFile("piano-roll.png"));pianoWindow->setVisible(false);}
        showRack();if(rackWindow) {saveImage(*rackWindow,dir.getChildFile("source-rack.png"));rackWindow->setVisible(false);}
        if(s.playlist->automationClips().getNumChildren()>0) {
            s.selectedClip=nullptr;s.selectedAutomation=s.playlist->automationClips().getChild(0);openAutomation();
            if(automationWindow) {saveImage(*automationWindow,dir.getChildFile("automation-editor.png"));automationWindow->setVisible(false);}
        }
        s.edit->getTransport().setPosition(tp(3661.234));refresh();saveImage(clock,dir.getChildFile("timecode-hour.png"));
        s.edit->getTransport().setPosition(tp(0));refresh();
        s.message="UI smoke capture complete";refresh();
        Timer::callAfterDelay(1200,[safe=SafePointer<Workstation>(this),dir] {
            if(!safe) return;
            auto image=safe->arrangement.createComponentSnapshot(safe->arrangement.getLocalBounds());auto file=dir.getChildFile("workspace.png");file.deleteFile();FileOutputStream stream(file);PNGImageFormat png;png.writeImageToStream(image,stream);
            safe->showMixer();
        });
    }
    void transaction(const String& name) { s.edit->getUndoManager().beginNewTransaction(name); }
    void refresh() {
        auto& t=s.edit->getTransport();
        if(actions.size()>10) {
            undoBtn.setEnabled(s.edit->getUndoManager().canUndo());redoBtn.setEnabled(s.edit->getUndoManager().canRedo());
            actions[9]->setEnabled(undoBtn.isEnabled());actions[10]->setEnabled(redoBtn.isEnabled());
            actions[9]->setTooltip("Undo: "+s.edit->getUndoManager().getUndoDescription());actions[10]->setTooltip("Redo: "+s.edit->getUndoManager().getRedoDescription());
        }
        masterL=jmax(masterClient.getAndClearAudioLevel(0).dB,masterL-4.5f);
        masterR=jmax(masterClient.getAndClearAudioLevel(1).dB,masterR-4.5f);
        repaint(712,33,jmax(100,getWidth()-722),48);
        play.setButtonText({});record.setButtonText({});
        loop.setToggleState(t.looping,dontSendNotification);click.setToggleState(s.edit->clickTrackEnabled,dontSendNotification);
        auto seconds=t.getPosition().inSeconds();
        if(t.isPlaying() && seconds>timeline.xToTime(timeline.getWidth()-20)) timeline.offset=seconds;
        if(t.isPlaying() && seconds<timeline.offset) timeline.offset=seconds;
        clock.repaint();
        timeSigBtn.setButtonText(s.edit->tempoSequence.getTimeSigAt(t.getPosition()).getStringTimeSig());
        keySigBtn.setButtonText(Session::scaleName(s.scaleKey()));
        title.setText(s.file.getFileNameWithoutExtension()+(dirty?"  *":""),dontSendNotification);
        clipTools.setEnabled(s.selectedClip!=nullptr || s.selectedAutomation.isValid());pianoButton.setEnabled(dynamic_cast<te::MidiClip*>(s.selectedClip.get())!=nullptr);
        status.setText((rendering ? "Rendering...  " : "")+s.message+(dirty?"  /  unsaved":"")+"  |  "+s.file.getFullPathName(),dontSendNotification);
        timeline.repaint();
        mixer.updateMeters(jmax(masterL,masterR));
        startTimer(t.isPlaying()?(economy.getToggleState()?100:50):500);
    }
private:
    void addAction(const String& label,std::function<void()> callback) {
        auto* b=actions.add(new TextButton(label));b->onClick=std::move(callback);inspector.addChildComponent(b);b->setVisible(actions.size()==15);
    }
    void menuCommand(PopupMenu& menu,int index,const String& name={}) {
        menu.addItem(index+1,name.isEmpty()?actions[index]->getButtonText():name,actions[index]->isEnabled());
    }
    void present(PopupMenu menu,Component* anchor=nullptr) {
        auto state=s.edit->state;auto options=PopupMenu::Options();if(anchor) options=options.withTargetComponent(anchor);
        menu.showMenuAsync(options,[safe=SafePointer<Workstation>(this),state](int id) {
            if(!safe || !id || safe->s.edit->state!=state) return;
            if(id==1003) {safe->showArrangement();return;}
            if(id==1004) {safe->setFullscreenMode(!safe->fullscreenMode);return;}
            if(id==1005) {safe->s.setMonoAudioInputs(!safe->s.monoAudioInputs());safe->syncInspector();return;}
            if(id==1001) {safe->showMixer();return;}
            if(id==1002) {safe->openPiano();return;}
            if(id==1006) {safe->openChannelRack();return;}
            if(id==1100) {safe->openAutomation();return;}
            if(id==1101) {safe->showSourceMenu();return;}
            if(id==1102) {safe->renameLane();return;}
            if(id==1103) {safe->automationMenu(true);return;}
            if(id==1201) {safe->setBrowserVisible(safe->browserWindow?!safe->browserWindow->isVisible():!safe->browserVisible);return;}
            if(id==1202) {
                if(safe->browserWindow) safe->floatBrowser(false);
                else {safe->browser.dockRight=!safe->browser.dockRight;safe->browser.refresh();safe->layoutArrangement();}
                return;
            }
            if(id==1203) {safe->floatBrowser(true);return;}
            if(id==1204) {safe->floatInspector(true);return;}
            if(id==1205) {safe->floatInspector(false);return;}
            if(id==1301 || id==1305) {
                safe->toggleClipEffect(id==1301?te::ClipEffect::EffectType::normalise:te::ClipEffect::EffectType::reverse);
                return;
            }
            if(id==1302) {
                safe->openPiano();
                if(safe->pianoWindow)
                    if(auto* editor=dynamic_cast<PianoEditor*>(safe->pianoWindow->getContentComponent())) editor->showNoteActions();
                return;
            }
            if(id==1303) {
                AlertWindow::showMessageBoxAsync(MessageBoxIconType::InfoIcon,"MiniDAW User Guide",
                    "Start with File > New Project or import audio/MIDI. Right-click Record to select and arm an input. Use Space to play and Stop to keep recorded clips.\n\n"
                    "F5 opens Playlist, F7 opens the selected MIDI clip and F9 opens Mixer. V selects, P draws, B paints and C cuts. Use the grid control to change clip snap.\n\n"
                    "Select a lane or clip before editing. The Playlist inspector handles inserts and recording sources. Save via Ctrl+S or export via File > Export.");
                return;
            }
            if(id==1306) {safe->openWave();return;}
            if(id==1307) {safe->exportStemsDialog();return;}
            if(id==1308) {safe->checkForUpdates(true);return;}
            if(id>=1400 && id<1420) {
                if(auto* ab=dynamic_cast<te::AudioClipBase*>(safe->s.selectedClip.get())) {
                    auto modes=te::TimeStretcher::getPossibleModes(safe->s.engine,true);
                    int idx=id-1400;
                    if(isPositiveAndBelow(idx,modes.size())) {
                        safe->transaction("Time-stretch mode");
                        ab->setTimeStretchMode(te::TimeStretcher::getModeFromName(safe->s.engine,modes[idx]));
                        safe->refresh();
                    }
                }
                return;
            }
            if(id==1304) {
                if(auto* ab=dynamic_cast<te::AudioClipBase*>(safe->s.selectedClip.get())) {
                    safe->transaction("Reset audio stretch");
                    double oldSpeed=ab->getSpeedRatio();
                    ab->setSpeedRatio(1.0);
                    ab->setLength(td(ab->getPosition().getLength().inSeconds()*oldSpeed),true);
                    safe->refresh();
                }
                return;
            }
            if(isPositiveAndBelow(id-1,safe->actions.size())) safe->actions[id-1]->onClick();
        });
    }
    void showCategory(int category,Component* anchor) {
        PopupMenu menu;
        if(category==0) {
            menuCommand(menu,0,"New project...");menuCommand(menu,1,"Open project...");menuCommand(menu,2,"Save project    Ctrl+S");
            menu.addSeparator();menuCommand(menu,3,"Import audio / MIDI...");
            PopupMenu exportMenu;menuCommand(exportMenu,11,"Stereo WAV...");exportMenu.addItem(1307,"Stems (WAV per track)...");menuCommand(exportMenu,17,"MIDI file...");menu.addSubMenu("Export",exportMenu);
        }
        if(category==1) {
            menuCommand(menu,9,"Undo  "+s.edit->getUndoManager().getUndoDescription());menuCommand(menu,10,"Redo  "+s.edit->getUndoManager().getRedoDescription());menu.addSeparator();menuCommand(menu,26,"History...");
            menu.addSeparator();menu.addItem(1302,"MIDI note tools...",dynamic_cast<te::MidiClip*>(s.selectedClip.get())!=nullptr);
        }
        if(category==2) {menuCommand(menu,27,"Empty playlist lane");menu.addSeparator();menuCommand(menu,4,"Audio source + lane");menuCommand(menu,5,"Instrument source (4OSC) + lane");menuCommand(menu,6,"MIDI clip on selected lane");menuCommand(menu,28,"Automation clip...");menuCommand(menu,31,"Mixer bus (no lane)");}
        if(category==3) {
            menu.addItem(1201,"Browser",true,browserWindow?browserWindow->isVisible():browserVisible);
            menu.addItem(1202,browserWindow?"Dock Browser":browser.dockRight?"Dock Browser Left":"Dock Browser Right");
            menu.addItem(1203,"Floating Browser",true,browserWindow && browserWindow->isVisible());
            menu.addItem(1204,"Floating Track Inspector",true,inspectorWindow && inspectorWindow->isVisible());
            if(inspectorWindow) menu.addItem(1205,"Dock Track Inspector");
            menu.addSeparator();
            menu.addItem(1003,"Focus Playlist    F5");
            menu.addItem(1001,"Mixer window    F9",true,mixerWindow && mixerWindow->isVisible());
            menu.addItem(1002,"Piano roll    F7",dynamic_cast<te::MidiClip*>(s.selectedClip.get())!=nullptr);
            menuCommand(menu,30,"Instrument / source rack...");menu.addSeparator();
            menu.addItem(1004,"Fullscreen mode (keep awake)    F11",true,fullscreenMode);
            menu.addSeparator();menuCommand(menu,18,"Zoom in");menuCommand(menu,19,"Zoom out");
        }
        if(category==4) {menuCommand(menu,12,"Audio / MIDI devices...");menuCommand(menu,13,"Plugin scanner...");menuCommand(menu,23,"Refresh inputs");menu.addSeparator();menu.addItem(1005,"Mono audio inputs",true,s.monoAudioInputs());}
        if(category==5) {
            menu.addItem(1303,"User Guide / Manual...");
            menu.addItem(1308,"Check for updates...");
            menu.addSeparator();
            menu.addItem(1309,String("MiniDAW v")+MINIDAW_VERSION,false);
        }
        present(std::move(menu),anchor);
    }
    void showProjectKeyMenu() {
        PopupMenu menu,major,minor;
        menu.addItem(1,"Chromatic",true,s.scaleKey()==0);
        for(int i=1;i<=12;++i) {
            major.addItem(i+1,Session::scaleName(i),true,s.scaleKey()==i);
            minor.addItem(i+13,Session::scaleName(i+12),true,s.scaleKey()==i+12);
        }
        menu.addSubMenu("Major",major);menu.addSubMenu("Natural minor",minor);
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&keySigBtn),
                           [safe=SafePointer<Workstation>(this),state=s.edit->state](int id) mutable {
            if(!safe || !isPositiveAndBelow(id-1,25) || state!=safe->s.edit->state) return;
            safe->transaction("Change project key");
            state.setProperty("minidawScale",id-1,&safe->s.edit->getUndoManager());
            if(safe->pianoWindow)
                if(auto* editor=dynamic_cast<PianoEditor*>(safe->pianoWindow->getContentComponent())) editor->refreshScale();
            safe->refresh();
        });
    }
    void showSyncMenu() {
        auto& manager=s.engine.getDeviceManager();
        PopupMenu menu, timecode;
        auto& transport=s.edit->getTransport();
        const bool stopped=!transport.isPlaying() && !transport.isRecording();
        auto current=s.edit->getCurrentMidiTimecodeSource();
        StringArray inputs;
        timecode.addItem(5000,"Off",stopped,!s.edit->isTimecodeSyncEnabled());
        for(auto& port:manager.getMidiInDevices())
            if(port && port->isEnabled()) {
                inputs.add(port->getDeviceID());
                timecode.addItem(5000+inputs.size(),port->getName(),stopped,
                    s.edit->isTimecodeSyncEnabled() && current==port);
            }
        menu.addSubMenu("Follow MIDI timecode",timecode);
        menu.addSeparator();menu.addSectionHeader("Send MIDI clock");
        StringArray ports;
        for(int i=0;i<manager.getNumMidiOutDevices();++i)
            if(auto* port=manager.getMidiOutDevice(i)) {
                ports.add(port->getDeviceID());
                menu.addItem(ports.size(),port->getName(),port->isEnabled(),port->isSendingClock());
            }
        if(ports.isEmpty()) menu.addItem(1,"No MIDI outputs",false);
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&linkBtn),
                           [safe=SafePointer<Workstation>(this),ports,inputs,state=s.edit->state](int id) {
            if(!safe || safe->s.edit->state!=state) return;
            auto& manager=safe->s.engine.getDeviceManager();
            if(id>=5000) {
                auto& edit=*safe->s.edit;
                if(edit.getTransport().isPlaying() || edit.getTransport().isRecording()) return;
                if(id==5000) edit.enableTimecodeSync(false);
                else if(isPositiveAndBelow(id-5001,inputs.size()))
                    if(auto port=manager.findMidiInputDeviceForID(inputs[id-5001]);port && port->isEnabled()) {
                        safe->browser.stopPreview();
                        if(edit.isTimecodeSyncEnabled()) edit.setCurrentMidiTimecodeSource(port);
                        else {edit.setCurrentMidiTimecodeSource(port);edit.enableTimecodeSync(true);}
                    }
                safe->refresh();
                return;
            }
            if(!isPositiveAndBelow(id-1,ports.size())) return;
            for(int i=0;i<manager.getNumMidiOutDevices();++i)
                if(auto* port=manager.getMidiOutDevice(i);port && port->getDeviceID()==ports[id-1] && port->isEnabled())
                    port->setSendingClock(!port->isSendingClock());
        });
    }
    void showMeterMenu() {
        static constexpr const char* meters[] {"2/4","3/4","4/4","5/4","7/4","6/8","9/8","12/8"};
        auto& seq=s.edit->tempoSequence;
        auto bar=seq.toBarsAndBeats(s.edit->getTransport().getPosition());
        bar.beats=bd(0);
        const auto beat=seq.toBeats(bar);
        auto state=s.edit->state;
        PopupMenu menu;menu.addSectionHeader("Time signature from bar "+String(bar.bars+1));
        for(int i=0;i<8;++i) menu.addItem(i+1,meters[i],true,seq.getTimeSigAt(beat).getStringTimeSig()==meters[i]);
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&timeSigBtn),
                           [safe=SafePointer<Workstation>(this),state,beat](int id) {
            if(!safe || !isPositiveAndBelow(id-1,8) || safe->s.edit->state!=state) return;
            safe->s.setMeterAt(beat,meters[id-1]);
            safe->refresh();
        });
    }
    void showGridMenu() {
        static constexpr const char* labels[] {"1/4","1/8","1/16","1/32","1/4T","1/8T","1/16T","1/32T"};
        static constexpr int divisions[] {1,2,4,8,3,6,12,24};
        PopupMenu menu;
        for(int i=0;i<8;++i)
            menu.addItem(i+1,labels[i],true,timeline.gridDivisions==divisions[i]);
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&gridBtn),
                          [safe=SafePointer<Workstation>(this)](int id) {
            if(!safe || !isPositiveAndBelow(id-1,8)) return;
            safe->timeline.gridDivisions=divisions[id-1];
            safe->gridBtn.setButtonText(labels[id-1]);
            safe->timeline.repaint();
        });
    }
    void showInputMenu() {
        PopupMenu menu;for(int i=0;i<inputs.getNumItems();++i) menu.addItem(i+1,inputs.getItemText(i),true,inputs.getSelectedItemIndex()==i);
        auto state=s.edit->state;auto trackID=s.track()->itemID;
        menu.showMenuAsync(PopupMenu::Options(),[safe=SafePointer<Workstation>(this),state,trackID](int id) {
            if(!safe || !id || safe->s.edit->state!=state || !safe->s.track() || safe->s.track()->itemID!=trackID) return;
            safe->inputs.setSelectedItemIndex(id-1,sendNotification);
        });
    }
    void showTrackMenu(Component* anchor=nullptr) {
        PopupMenu menu;menu.addSectionHeader(s.track()?s.track()->getName():"Source / mixer channel");
        menuCommand(menu,6,"New MIDI clip");menuCommand(menu,14,"Add instrument / insert...");menu.addSeparator();
        menuCommand(menu,20,"Create send / return bus");menuCommand(menu,24,"Output routing...");menuCommand(menu,21,"Create automation clip...");menuCommand(menu,16,"Freeze / thaw");
        menu.addSeparator();menuCommand(menu,25,"Delete track");present(std::move(menu),anchor);
    }
    static ValueTree findClipEffect(te::AudioClipBase& clip,te::ClipEffect::EffectType effect) {
        const auto type=te::ClipEffect::create(effect)[te::IDs::type];
        for(auto node:clip.state.getChildWithName(te::IDs::EFFECTS))
            if(node[te::IDs::type]==type) return node;
        return {};
    }
    void toggleClipEffect(te::ClipEffect::EffectType effect) {
        auto* clip=dynamic_cast<te::AudioClipBase*>(s.selectedClip.get());
        if(!clip || !clip->canHaveEffects() || s.edit->getTransport().isRecording() || rendering) return;
        auto& undo=s.edit->getUndoManager();
        transaction(effect==te::ClipEffect::EffectType::normalise?"Toggle clip normalization":"Toggle clip reverse");
        auto node=findClipEffect(*clip,effect);
        if(node.isValid()) node.getParent().removeChild(node,&undo);
        else {
            if(!clip->state.getChildWithName(te::IDs::EFFECTS).isValid()) clip->enableEffects(true,false);
            clip->addEffect(te::ClipEffect::create(effect));
        }
        refresh();
    }
    void showClipMenu(Component* anchor=nullptr) {
        if(!s.selectedClip && !s.selectedAutomation.isValid()) return;
        if(s.selectedAutomation.isValid()) {
            PopupMenu menu;menu.addSectionHeader(s.selectedAutomation["name"].toString());menu.addItem(1100,"Edit automation curve...");
            menu.addItem(1103,"Retarget parameter...");menuCommand(menu,29,"Duplicate");menuCommand(menu,15,"Loop this clip");menuCommand(menu,7,"Split at playhead");menu.addSeparator();menuCommand(menu,8,"Delete automation clip");present(std::move(menu),anchor);return;
        }
        PopupMenu menu;menu.addSectionHeader(s.selectedClip->getName());menuCommand(menu,29,"Duplicate");menu.addItem(1101,"Route to instrument / mixer channel...");
        menu.addItem(1002,"Open piano roll",dynamic_cast<te::MidiClip*>(s.selectedClip.get())!=nullptr);
        menuCommand(menu,7,"Split at playhead");menuCommand(menu,15,"Loop this clip");
        if(auto* ab=dynamic_cast<te::AudioClipBase*>(s.selectedClip.get())) {
            menuCommand(menu,22,"Apply short fades");
            if(dynamic_cast<te::WaveAudioClip*>(ab)) menu.addItem(1306,"Wave editor / warp markers...");
            PopupMenu stretchMenu;
            auto modes=te::TimeStretcher::getPossibleModes(s.engine,true);
            auto curMode=te::TimeStretcher::getNameOfMode(ab->getTimeStretchMode());
            for(int i=0;i<modes.size();++i) stretchMenu.addItem(1400+i,modes[i],true,modes[i]==curMode);
            menu.addSubMenu("Time-stretch mode",stretchMenu);
            if(std::abs(ab->getSpeedRatio()-1.0)>0.01) menu.addItem(1304,"Reset stretch (1.0x)");
            menu.addItem(1301,"Normalize source to 0 dBFS",ab->canHaveEffects(),findClipEffect(*ab,te::ClipEffect::EffectType::normalise).isValid());
            menu.addItem(1305,"Reverse source",ab->canHaveEffects(),findClipEffect(*ab,te::ClipEffect::EffectType::reverse).isValid());
        }
        menu.addSeparator();menuCommand(menu,8,"Delete clip");present(std::move(menu),anchor);
    }
public:
    void showArrangement(bool takeFocus=true) {
        if(auto* top=getTopLevelComponent()) {
            top->setVisible(true);
            if(takeFocus) {
                top->toFront(true);
                arrangement.grabKeyboardFocus();
            }
        }
    }
    static BorderSize<int> peerFrameSize(const Component* c,BorderSize<int> fallback={32,0,0,0}) {
        if(c) if(auto* peer=c->getPeer()) if(auto f=peer->getFrameSizeIfPresent()) return *f;
        return fallback;
    }
    Rectangle<int> fullscreenDisplayArea() const {
        auto* top=getTopLevelComponent();
        auto bounds=top?top->getScreenBounds():Rectangle<int>();
        if(auto* display=bounds.isEmpty()?Desktop::getInstance().getDisplays().getPrimaryDisplay():Desktop::getInstance().getDisplays().getDisplayForRect(bounds))
            return display->userBounds.getLargestIntegerWithin();
        return {};
    }
    Rectangle<int> fullscreenWorkspaceArea() const {
        auto area=fullscreenDisplayArea();
        if(area.isEmpty()) return area;
        if(auto* top=getTopLevelComponent()) {
            const int topY=top->getScreenBounds().getY()+88;
            return area.withTop(jlimit(area.getY(),area.getBottom(),topY));
        }
        return area;
    }
    void constrainWindowToWorkspace(DocumentWindow* win) const {
        if(!fullscreenMode || !win) return;
        auto area=fullscreenWorkspaceArea();
        if(area.isEmpty()) return;
        auto frame=peerFrameSize(win);
        auto usable=Rectangle<int>(
            area.getX()+frame.getLeft(),
            area.getY()+frame.getTop(),
            jmax(200,area.getWidth()-frame.getLeft()-frame.getRight()),
            jmax(160,area.getHeight()-frame.getTop()-frame.getBottom()));
        win->setBounds(clampWindowBoundsToArea(win->getBounds(),usable));
    }
    void constrainAllSecondaryWindows() const {
        for(auto* w:std::initializer_list<DocumentWindow*>{
                mixerWindow.get(),rackWindow.get(),automationWindow.get(),
                pianoWindow.get(),waveWindow.get(),patternWindow.get(),historyWindow.get(),
                inspectorWindow.get(),browserWindow.get()})
            constrainWindowToWorkspace(w);
        for(auto* w:windows) constrainWindowToWorkspace(w);
    }
    void setFullscreenMode(bool enabled) {
        if(fullscreenMode==enabled) return;
        auto* mainWin=getTopLevelComponent();
        if(enabled) {
            if(mainWin) savedWindowBounds=mainWin->getBounds();
            fullscreenMode=true;
            powerInhibitor.setActive(true);
            auto area=fullscreenDisplayArea();
            if(!area.isEmpty() && mainWin) {
                auto frame=peerFrameSize(mainWin);
                mainWin->setBounds(
                    area.getX()+frame.getLeft(),
                    area.getY()+frame.getTop(),
                    jmax(940,area.getWidth()-frame.getLeft()-frame.getRight()),
                    jmax(580,area.getHeight()-frame.getTop()-frame.getBottom()));
            }
            constrainAllSecondaryWindows();
            s.message="Fullscreen mode on (sleep/screensaver inhibited)";
        } else {
            fullscreenMode=false;
            powerInhibitor.setActive(false);
            if(mainWin && !savedWindowBounds.isEmpty())
                mainWin->setBounds(savedWindowBounds);
            s.message="Fullscreen mode off";
        }
        refresh();
    }
private:
    void setBrowserVisible(bool visible) {
        if(!visible) browser.stopPreview();
        browserVisible=visible;
        browserBtn.setToggleState(visible,dontSendNotification);
        browser.setVisible(visible);
        if(browserWindow) {
            browserWindow->setVisible(visible);
            if(visible) browserWindow->toFront(true);
        }
        layoutArrangement();
        repaint();
    }
    void floatBrowser(bool floating) {
        if(floating && !browserWindow) {
            browserHost.addAndMakeVisible(browser);
            browserWindow=std::make_unique<PanelWindow>("MiniDAW / Browser",browserHost,280,640,220,280);
            browserWindow->closing=[this] {setBrowserVisible(false);};
            browserHost.resized();
        } else if(!floating && browserWindow) {
            browserWindow.reset();
            arrangement.addAndMakeVisible(browser);
        }
        constrainWindowToWorkspace(browserWindow.get());
        setBrowserVisible(true);
    }
    void floatInspector(bool floating) {
        if(floating) {
            if(!inspectorWindow) inspectorWindow=std::make_unique<PanelWindow>("MiniDAW / Track Inspector",inspector,610,220,530,190);
            constrainWindowToWorkspace(inspectorWindow.get());
            inspectorWindow->setVisible(true);
            inspectorWindow->toFront(true);
        } else if(inspectorWindow) {
            inspectorWindow.reset();
            arrangement.addAndMakeVisible(inspector);
        }
        layoutArrangement();
    }
    void showMixer() {
        if(!mixerWindow) {
            struct FloatingMixer : DocumentWindow {
                explicit FloatingMixer(Component& content):DocumentWindow("MiniDAW / Mixer",panel,allButtons) {
                    setUsingNativeTitleBar(true);setContentNonOwned(&content,false);setResizable(true,false);setResizeLimits(360,270,2400,700);centreWithSize(780,280);
                }
                void closeButtonPressed() override {setVisible(false);}
            };
            mixerWindow=std::make_unique<FloatingMixer>(mixer);
        }
        constrainWindowToWorkspace(mixerWindow.get());
        mixerWindow->setVisible(true);mixerWindow->toFront(true);
    }
    void closeEditors() { automationWindow.reset();pianoWindow.reset();waveWindow.reset();patternWindow.reset();windows.clear(); }
    void detachSessionUI() {browser.stopPreview();rackWindow.reset();s.selectedAutomation={};historyWindow.reset();closeEditors();pluginButtons.clear();bypassButtons.clear();removeButtons.clear();mixer.clear();timeline.reset();s.selectedClip=nullptr;}
    void saveLocalPreset(te::Plugin& plugin) {
        auto folder=browser.presetFolder();
        if(folder.createDirectory().failed()) {s.message="Unable to create the preset folder";refresh();return;}
        plugin.flushPluginStateToValueTree();
        ValueTree preset("MINIDAW_PRESET");
        preset.setProperty("version",1,nullptr);
        preset.addChild(plugin.state.createCopy(),-1,nullptr);
        chooser=std::make_unique<FileChooser>("Save local preset",folder.getChildFile(File::createLegalFileName(plugin.getName())+".minidawpreset"),"*.minidawpreset");
        chooser->launchAsync(FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::warnAboutOverwriting,
                             [safe=SafePointer<Workstation>(this),preset](const FileChooser& fc) {
            if(!safe || fc.getResult()==File()) return;
            auto file=fc.getResult().withFileExtension(".minidawpreset");
            if(file!=fc.getResult() && file.exists()) {
                safe->s.message="A preset with that name already exists";safe->refresh();return;
            }
            safe->s.message=preset.createXml()->writeTo(file)?"Preset saved":"Unable to write preset";
            safe->browser.refresh();safe->refresh();
        });
    }
    te::Plugin* quickEffect(const String& type) {
        if(auto* track=s.track())
            for(auto* plugin:track->pluginList.getPlugins())
                if(plugin->getPluginType()==type) return plugin;
        return nullptr;
    }
    void toggleQuickEffect(const String& type) {
        if(!s.track()) return;
        transaction("Toggle channel effect");
        if(auto* plugin=quickEffect(type)) plugin->setEnabled(!plugin->isEnabled());
        else s.addPlugin(type);
        syncInspector();
    }
    void syncQuickEffects() {
        for(auto [button,type]:std::initializer_list<std::pair<TextButton*,const char*>>{
                {&eqBtn,te::EqualiserPlugin::xmlTypeName},{&compBtn,te::CompressorPlugin::xmlTypeName},
                {&delayBtn,te::DelayPlugin::xmlTypeName},{&reverbBtn,te::ReverbPlugin::xmlTypeName}}) {
            auto* plugin=quickEffect(type);
            button->setEnabled(s.track()!=nullptr);
            button->setToggleState(plugin && plugin->isEnabled(),dontSendNotification);
        }
    }
    void syncInspector() {
        syncing=true;
        if(auto* t=s.track()) {
            trackTitle.setText("CHANNEL "+String(s.selectedTrack+1),dontSendNotification);
            sourceSelector.clear(dontSendNotification);auto sources=te::getAudioTracks(*s.edit);
            for(int i=0;i<sources.size();++i) sourceSelector.addItem(String(i+1)+"  "+sources[i]->getName(),i+1);
            sourceSelector.setSelectedId(s.selectedTrack+1,dontSendNotification);
            trackName.setText(t->getName(),false);
            mute.setToggleState(t->isMuted(false),dontSendNotification);solo.setToggleState(t->isSolo(false),dontSendNotification);
            if(auto* v=t->getVolumePlugin()) {gain.setValue(v->getVolumeDb(),dontSendNotification);pan.setValue(v->getPan(),dontSendNotification);}
            inputs.clear(dontSendNotification);inputs.addItem("No input",1);
            int id=2,current=1;bool armed=false,mon=false;
            for(auto* in:s.edit->getAllInputDevices()) {
                inputs.addItem(in->getInputDevice().getName(),id);
                if(te::isOnTargetTrack(*in,*t,0)) {current=id;armed=in->isRecordingEnabled(t->itemID);mon=(in->getInputDevice().getMonitorMode()!=te::InputDevice::MonitorMode::off);}
                ++id;
            }
            inputs.setSelectedId(current,dontSendNotification);
            arm.setToggleState(armed,dontSendNotification);monitor.setToggleState(mon,dontSendNotification);
            pluginButtons.clear();bypassButtons.clear();removeButtons.clear();
            for(te::Plugin::Ptr p:t->pluginList.getPlugins()) {
                if(p.get()==t->getVolumePlugin() || p.get()==t->getLevelMeterPlugin()) continue;
                auto* b=pluginButtons.add(new TextButton(p->getName()));pluginContainer.addAndMakeVisible(b);
                b->setTooltip("Click: editor. Shift-click: reorder insert.");
                b->onClick=[this,p] {
                    if(!ModifierKeys::getCurrentModifiers().isShiftDown()) {openPlugin(p);return;}
                    PopupMenu menu;menu.addItem(1,"Move earlier");menu.addItem(2,"Move later");
                    if(Session::supportsLocalPreset(p->getPluginType())) menu.addItem(3,"Save local preset...");
                    auto state=s.edit->state;
                    menu.showMenuAsync(PopupMenu::Options(),[safe=SafePointer<Workstation>(this),p,state](int choice) {
                        if(!safe || !choice || safe->s.edit->state!=state) return;
                        if(choice==3) {safe->saveLocalPreset(*p);return;}
                        auto parent=p->state.getParent();if(!parent.isValid()) return;
                        auto index=parent.indexOf(p->state);auto dest=jlimit(0,parent.getNumChildren()-1,index+(choice==1?-1:1));
                        safe->transaction("Reorder insert");parent.moveChild(index,dest,&safe->s.edit->getUndoManager());safe->syncInspector();
                    });
                };
                auto* toggle=bypassButtons.add(new ToggleButton());toggle->setToggleState(p->isEnabled(),dontSendNotification);pluginContainer.addAndMakeVisible(toggle);
                toggle->setTooltip("Enable / bypass plugin");toggle->onClick=[this,p,toggle] {p->setEnabled(toggle->getToggleState());syncQuickEffects();};
                auto* remove=removeButtons.add(new TextButton("x"));pluginContainer.addAndMakeVisible(remove);
                remove->onClick=[this,p] {closeEditors();p->deleteFromParent();MessageManager::callAsync([safe=SafePointer<Workstation>(this)] {if(safe) safe->syncInspector();});};
            }
        }
        bpm.setValue(s.edit->tempoSequence.getTempo(0)->getBpm(),dontSendNotification);
        mixer.rebuild();
        if(rackWindow) if(auto* rack=dynamic_cast<SourceRack*>(rackWindow->getContentComponent())) rack->refresh();
        syncQuickEffects();
        syncing=false;layoutArrangement();layoutInspector();refresh();
    }
    void checkForUpdates(bool interactive) {
        if(interactive) {s.message="Checking for updates...";refresh();}
        updater.checkAsync(MINIDAW_VERSION,[safe=SafePointer<Workstation>(this),interactive](const Updater::Result& r) {
            if(!safe) return;
            if(!r.ok) {
                if(interactive) {
                    safe->s.message="Update check failed";safe->refresh();
                    AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,"Check for updates",
                        "Could not reach GitHub Releases right now.");
                }
                return;
            }
            if(!r.updateAvailable) {
                if(interactive) {
                    safe->s.message="MiniDAW is up to date (v"+r.currentVersion+")";safe->refresh();
                    AlertWindow::showMessageBoxAsync(MessageBoxIconType::InfoIcon,"Check for updates",
                        "You are running the latest version (v"+r.currentVersion+").");
                }
                return;
            }
            safe->s.message="Update available: "+r.latestTag;safe->refresh();
            AlertWindow::showAsync(MessageBoxOptions()
                .withTitle("Update available")
                .withMessage("MiniDAW "+r.latestTag+" is available (you are on v"+r.currentVersion+").")
                .withButton("Update now",1)
                .withButton("Release page",2)
                .withButton("Later",0),
                [safe,tag=r.latestTag](int choice) {
                    if(!safe) return;
                    if(choice==1) {
                        Updater::launchUpdate(tag,[safe](const String& msg) {
                            if(safe) {safe->s.message=msg;safe->refresh();}
                        });
                    } else if(choice==2) {
                        URL("https://github.com/dkzeb/MiniDAW/releases/tag/"+tag).launchInDefaultBrowser();
                    }
                });
        });
    }
    void offerRecovery() {
        if(s.file.getFileNameWithoutExtension().equalsIgnoreCase("Untitled")) return;
        auto recovery=te::EditFileOperations::getTempVersionOfEditFile(s.file);
        if(!recovery.existsAsFile() || (s.file.existsAsFile() && recovery.getLastModificationTime()<=s.file.getLastModificationTime())) return;
        AlertWindow::showAsync(MessageBoxOptions().withTitle("Recover unsaved session?").withMessage("An autosave is available for "+s.file.getFileName()+". The saved project will be preserved until you save.").withButton("Recover",1).withButton("Keep saved project",0),
            [safe=SafePointer<Workstation>(this),recovery](int result) {
                if(!safe || result!=1) return;
                auto candidate=te::loadEditFromFile(safe->s.engine,recovery);
                if(!candidate) {safe->s.message="Autosave could not be read";safe->refresh();return;}
                safe->detachSessionUI();safe->s.selectedClip=nullptr;safe->s.edit->state.removeListener(safe.getComponent());
                safe->s.edit->getTransport().stop(false,false);safe->s.playlist.reset();safe->s.edit=std::move(candidate);
                safe->s.playlist=std::make_unique<PlaylistModel>(*safe->s.edit);
                auto file=safe->s.file;safe->s.edit->editFileRetriever=[file] {return file;};
                safe->s.edit->filePathResolver=[file](const String& path) {return file.getParentDirectory().getChildFile(path);};
                safe->s.edit->state.addListener(safe.getComponent());safe->s.selectedTrack=0;safe->s.enableInputs();safe->dirty=true;safe->syncInspector();
            });
    }
    void outputMenu() {
        if(!s.track()) return;
        auto state=s.edit->state;te::AudioTrack::Ptr source=s.track();
        auto tracks=te::getAudioTracks(*s.edit);StringArray midiIDs;PopupMenu m;
        m.addItem(1,"Master / default audio");m.addItem(2,"No direct output (send only)");
        for(int i=0;i<tracks.size();++i) if(tracks[i]!=source.get() && !tracks[i]->getOutput().feedsInto(source.get()))
            m.addItem(100+i,"Track: "+tracks[i]->getName());
        auto& dm=s.engine.getDeviceManager();
        for(int i=0;i<dm.getNumMidiOutDevices();++i) if(auto* out=dm.getMidiOutDevice(i)) {midiIDs.add(out->getDeviceID());m.addItem(1000+midiIDs.size(),"MIDI: "+out->getName());}
        m.showMenuAsync(PopupMenu::Options(),[safe=SafePointer<Workstation>(this),state,source,midiIDs,tracks](int id) {
            if(!safe || !id || safe->s.edit->state!=state) return;safe->transaction("Output routing");
            if(id==1) source->getOutput().setOutputToDefaultDevice(false);
            if(id==2) source->getOutput().setOutputToNone();
            if(id>=100 && id<1000 && isPositiveAndBelow(id-100,tracks.size())) source->getOutput().setOutputToTrack(tracks[id-100]);
            if(id>1000 && isPositiveAndBelow(id-1001,midiIDs.size())) {
                auto device=midiIDs[id-1001];auto& dm=safe->s.engine.getDeviceManager();
                for(int i=0;i<dm.getNumMidiOutDevices();++i) if(auto* out=dm.getMidiOutDevice(i);out && out->getDeviceID()==device) out->setEnabled(true);
                source->getOutput().setOutputToDeviceID(device);
            }
            safe->s.message="Output: "+source->getOutput().getOutputName();safe->refresh();
        });
    }
    void createSendBus() {
        auto* source=s.track();if(!source) return;
        transaction("Create send and return bus");
        int bus=0;
        for(auto* t:te::getAudioTracks(*s.edit)) for(auto p:t->pluginList.getPlugins())
            if(auto* r=dynamic_cast<te::AuxReturnPlugin*>(p)) bus=jmax(bus,r->busNumber.get()+1);
        if(bus>=32) {s.message="Maximum 32 aux buses";refresh();return;}
        auto send=s.edit->getPluginCache().createNewPlugin(te::AuxSendPlugin::xmlTypeName,{});
        auto ret=s.edit->getPluginCache().createNewPlugin(te::AuxReturnPlugin::xmlTypeName,{});
        if(!send || !ret) return;
        auto* aux=dynamic_cast<te::AuxSendPlugin*>(send.get());aux->busNumber=bus;aux->setGainDb(-12);
        dynamic_cast<te::AuxReturnPlugin*>(ret.get())->busNumber=bus;
        source->pluginList.insertPlugin(send,source->pluginList.indexOf(source->getVolumePlugin())+1,nullptr);
        s.addTrack(false);s.track()->setName("Return "+String(bus+1));s.track()->pluginList.insertPlugin(ret,0,nullptr);
        s.message="Post-fader send created at -12 dB; edit send level in source inserts";syncInspector();
    }
    void automationMenu(bool retarget=false) {
        if(!s.track()) return;
        PopupMenu m;juce::Array<te::AutomatableParameter*> params;
        for(auto p:s.track()->pluginList.getPlugins()) {
            PopupMenu sub;
            for(auto* param:p->getAutomatableParameters()) {
                params.add(param);sub.addItem(params.size(),param->getParameterName());
            }
            if(sub.getNumItems()>0) m.addSubMenu(p->getName(),sub);
        }
        auto state=s.edit->state;
        m.showMenuAsync(PopupMenu::Options(),[safe=SafePointer<Workstation>(this),params,state,retarget](int id) {
            if(!safe || safe->s.edit->state!=state || !isPositiveAndBelow(id-1,params.size())) return;
            auto* p=params[id-1];safe->transaction(retarget?"Retarget automation clip":"Create automation clip");
            if(retarget && safe->s.selectedAutomation.isValid()) safe->s.playlist->bind(safe->s.selectedAutomation,*p);
            else {safe->s.selectedClip=nullptr;safe->s.selectedAutomation=safe->s.playlist->createAutomation(*p,safe->s.selectedLane,safe->s.edit->getTransport().getPosition().inSeconds(),8);}
            safe->s.playlist->compileAutomation();safe->openAutomation();safe->refresh();
        });
    }
    void assignInput() {
        if(syncing || !s.track()) return;
        transaction("Track input");
        auto* track=s.track();int index=inputs.getSelectedId()-2;
        auto devices=s.edit->getAllInputDevices();
        for(auto* in:devices) if(te::isOnTargetTrack(*in,*track,0)) {auto result=in->removeTarget(track->itemID,&s.edit->getUndoManager());ignoreUnused(result);}
        if(isPositiveAndBelow(index,devices.size())) {
            auto* in=devices[index];
            auto result=in->setTarget(track->itemID,false,&s.edit->getUndoManager(),0);
            if(!result) s.message=String(result.error());
            else {in->setRecordingEnabled(track->itemID,true);s.message="Input assigned; track armed";}
        }
        syncInspector();
    }
    void showRecordMenu() {
        PopupMenu menu;
        menu.addSectionHeader("Record into "+s.playlist->lane(s.selectedLane)["name"].toString());
        auto devices=s.edit->getAllInputDevices();
        for(int i=0;i<devices.size();++i) {
            auto* in=devices[i];
            bool isWave=in->getInputDevice().getDeviceType()==te::InputDevice::waveDevice;
            bool armedHere=false;
            for(auto* t:te::getAudioTracks(*s.edit)) if(in->isRecordingEnabled(t->itemID)) armedHere=true;
            menu.addItem(i+1,String(isWave?"[Audio] ":"[MIDI]  ")+in->getInputDevice().getName(),true,armedHere);
        }
        if(devices.isEmpty()) menu.addItem(-1,"No inputs available",false);
        PopupMenu laneMenu;
        for(int i=0;i<s.playlist->numLanes();++i) laneMenu.addItem(1000+i,s.playlist->lane(i)["name"].toString(),true,i==s.selectedLane);
        menu.addSeparator();
        menu.addSubMenu("Target playlist lane",laneMenu);
        menu.addItem(2001,"Audio / MIDI devices...");
        auto state=s.edit->state;
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&record),[safe=SafePointer<Workstation>(this),state](int id) {
            if(!safe || !id || safe->s.edit->state!=state) return;
            if(id==2001) {safe->audioSettings();return;}
            if(id>=1000 && id<2000) {
                safe->s.selectedLane=jlimit(0,safe->s.playlist->numLanes()-1,id-1000);
                safe->syncInspector();return;
            }
            auto devices=safe->s.edit->getAllInputDevices();
            int idx=id-1;
            if(!isPositiveAndBelow(idx,devices.size())) return;
            auto* in=devices[idx];
            safe->transaction("Select recording input");
            safe->armInput(*in);
            safe->syncInspector();
        });
    }
    bool armInput(te::InputDeviceInstance& in) {
        bool isWave=in.getInputDevice().getDeviceType()==te::InputDevice::waveDevice;
        if(isWave) s.ensureAudioSource(); else s.ensureMidiSource();
        auto* track=s.track();if(!track) return false;
        for(auto* other:s.edit->getAllInputDevices()) if(te::isOnTargetTrack(*other,*track,0)) {auto r=other->removeTarget(track->itemID,&s.edit->getUndoManager());ignoreUnused(r);}
        auto res=in.setTarget(track->itemID,false,&s.edit->getUndoManager(),0);
        if(!res) {s.message=String(res.error());return false;}
        in.setRecordingEnabled(track->itemID,true);
        track->state.setProperty("minidawDefaultLane",s.playlist->laneID(s.selectedLane),s.playlist->undo());
        s.message="Armed "+in.getInputDevice().getName()+" -> "+s.playlist->lane(s.selectedLane)["name"].toString();
        return true;
    }
    void recordNow() {
        browser.stopPreview();
        auto& transport=s.edit->getTransport();
        if(transport.isRecording()) {
            transport.stop(false,true);
            s.edit->dispatchPendingUpdatesSynchronously();
            if(s.playlist) {s.playlist->ensureMediaLanes(s.playlist->undo());s.playlist->applyLaneMutes();}
            s.save();syncInspector();return;
        }
        bool armed=false;
        for(auto* in:s.edit->getAllInputDevices()) for(auto* t:te::getAudioTracks(*s.edit)) if(in->isRecordingEnabled(t->itemID)) armed=true;
        if(!armed) {
            auto devices=s.edit->getAllInputDevices();
            if(devices.isEmpty()) {s.message="No audio or MIDI inputs available";refresh();showRecordMenu();return;}
            te::InputDeviceInstance* chosen=devices[0];
            for(auto* d:devices) if(d->getInputDevice().getDeviceType()==te::InputDevice::waveDevice) {chosen=d;break;}
            transaction("Auto-arm recording input");
            armed=armInput(*chosen);
            if(!armed) {refresh();return;}
        }
        if(s.playlist) {
            int targetLane=s.playlist->firstFreeLane(transport.getPosition().inSeconds(),s.selectedLane);
            s.selectedLane=targetLane;
            auto laneId=s.playlist->laneID(targetLane);
            for(auto* in:s.edit->getAllInputDevices()) for(auto* t:te::getAudioTracks(*s.edit)) if(in->isRecordingEnabled(t->itemID))
                t->state.setProperty("minidawDefaultLane",laneId,s.playlist->undo());
        }
        if(!s.save()) {refresh();return;}
        s.edit->dispatchPendingUpdatesSynchronously();
        auto setup=s.engine.getDeviceManager().deviceManager.getAudioDeviceSetup();
        s.message="Recording ("+setup.inputDeviceName+" @ "+String(setup.sampleRate,0)+"Hz)";
        transport.record(false);refresh();
    }
    void chooseProject(bool existing) {
        if(rendering || s.edit->getTransport().isRecording()) {s.message="Stop recording / rendering before changing project";refresh();return;}
        if(dirty && !s.save()) return;
        chooser=std::make_unique<FileChooser>(existing?"Open MiniDAW project":"New MiniDAW project",chooserFolder,"*.tracktionedit");
        chooser->launchAsync((existing?FileBrowserComponent::openMode:FileBrowserComponent::saveMode)|FileBrowserComponent::canSelectFiles|FileBrowserComponent::warnAboutOverwriting,
            [safe=SafePointer<Workstation>(this),existing](const FileChooser& fc) {
                if(!safe) return;auto f=fc.getResult();if(f==File()) return;
                if(!existing) {
                    // Each project gets its own media directory.
                    auto name=f.getFileNameWithoutExtension();
                    auto folder=f.getParentDirectory().getNonexistentChildFile(name,{},false);
                    if(folder.createDirectory().failed()) return;f=folder.getChildFile(name+".tracktionedit");
                }
                safe->detachSessionUI();safe->s.edit->state.removeListener(safe.getComponent());safe->timeline.reset();
                safe->s.open(f);safe->browser.refresh();safe->s.edit->state.addListener(safe.getComponent());safe->dirty=false;safe->syncInspector();safe->offerRecovery();
            });
    }
    void importDialog() {
        if(rendering) return;
        chooser=std::make_unique<FileChooser>("Import audio or MIDI",chooserFolder,"*.wav;*.flac;*.aif;*.aiff;*.ogg;*.mp3;*.mid;*.midi");
        chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::canSelectMultipleItems,
            [safe=SafePointer<Workstation>(this)](const FileChooser& fc) {if(safe) {for(auto f:fc.getResults()) safe->s.importFile(f);safe->syncInspector();}});
    }
    void split() {
        transaction("Split playlist clip");double at=s.edit->getTransport().getPosition().inSeconds();
        if(s.selectedClip) {if(auto* track=s.playlist->source(*s.selectedClip)) track->splitClip(*s.selectedClip,tp(at));}
        else if(s.selectedAutomation.isValid()) {s.playlist->splitAutomation(s.selectedAutomation,at);s.playlist->compileAutomation();}
        refresh();
    }
    void deleteClip() {
        closeEditors();transaction("Delete playlist clip");
        for(auto* c:timeline.selectedClips) if(c && c!=s.selectedClip.get()) c->removeFromParent();
        if(s.selectedClip) {s.selectedClip->removeFromParent();s.selectedClip=nullptr;}
        for(auto a:timeline.selectedAutos) if(a.isValid() && a!=s.selectedAutomation) s.playlist->removeAutomation(a);
        if(s.selectedAutomation.isValid()) {s.playlist->removeAutomation(s.selectedAutomation);s.selectedAutomation={};}
        timeline.selectedClips.clear();timeline.selectedAutos.clear();s.playlist->compileAutomation();
        refresh();
    }
    void duplicateClip() {
        transaction("Duplicate playlist clip");
        if(s.selectedClip) s.selectedClip=s.playlist->duplicate(*s.selectedClip,s.selectedClip->getPosition().getEnd().inSeconds(),s.selectedLane);
        else if(s.selectedAutomation.isValid()) {auto c=s.selectedAutomation;s.selectedAutomation=s.playlist->duplicateAutomation(c,(double)c["start"]+(double)c["length"],s.selectedLane);s.playlist->compileAutomation();}
        refresh();
    }
    void openAutomation() {
        if(!s.selectedAutomation.isValid()) return;
        automationWindow.reset();
        struct Window : DocumentWindow {
            explicit Window(Component* c):DocumentWindow("MiniDAW / Automation clip",panel,closeButton) {setUsingNativeTitleBar(true);setContentOwned(c,true);setResizable(true,false);setResizeLimits(600,280,1800,900);centreWithSize(900,430);setVisible(true);}
            void closeButtonPressed() override {setVisible(false);}
        };
        auto* ed=new AutomationEditor(s,s.selectedAutomation);ed->toolChanged=[this] {tools.sync();timeline.repaint();};
        automationWindow=std::make_unique<Window>(ed);
        constrainWindowToWorkspace(automationWindow.get());
    }
    void showLaneMenu() {
        PopupMenu menu;menu.addSectionHeader(s.playlist->lane(s.selectedLane)["name"].toString());
        menu.addItem(1102,"Rename lane...");PopupMenu colours;
        static constexpr const char* names[] {"Turquoise","Amber","Lavender","Green","Purple","Gold"};
        auto lane=s.playlist->lane(s.selectedLane);
        colours.addItem(1400,"Automatic",true,!lane.hasProperty("colourIndex"));
        for(int i=0;i<6;++i) colours.addColouredItem(1401+i,names[i],channelColour(i),true,(int)lane.getProperty("colourIndex",-1)==i);
        PopupMenu icons;
        icons.addItem(1410,"Lane number",true,!lane.hasProperty("icon"));
        icons.addItem(1411,"Audio",true,lane["icon"].toString()=="Mixer");
        icons.addItem(1412,"MIDI",true,lane["icon"].toString()=="Piano");
        icons.addItem(1413,"Automation",true,lane["icon"].toString()=="Playlist");
        menu.addSubMenu("Lane icon",icons);
        menu.addSubMenu("Lane colour",colours);menuCommand(menu,27,"Add empty lane");menu.addSeparator();menuCommand(menu,6,"New MIDI clip here");menuCommand(menu,28,"New automation clip...");menu.showMenuAsync(PopupMenu::Options(),[safe=SafePointer<Workstation>(this),state=s.edit->state,lane](int id) mutable {
            if(!safe || !id || safe->s.edit->state!=state) return;
            if(id>=1400 && id<=1406) {
                if(!lane.getParent().isValid()) return;
                safe->transaction("Change lane colour");
                if(id==1400) lane.removeProperty("colourIndex",safe->s.playlist->undo());
                else lane.setProperty("colourIndex",id-1401,safe->s.playlist->undo());
                safe->refresh();
            } else if(id>=1410 && id<=1413) {
                if(!lane.getParent().isValid()) return;
                safe->transaction("Change lane icon");
                static constexpr const char* names[] {"Mixer","Piano","Playlist"};
                if(id==1410) lane.removeProperty("icon",safe->s.playlist->undo());
                else lane.setProperty("icon",names[id-1411],safe->s.playlist->undo());
                safe->refresh();
            } else if(id==1102) safe->renameLane();
            else if(isPositiveAndBelow(id-1,safe->actions.size())) safe->actions[id-1]->onClick();
        });
    }
    void renameLane() {
        auto lane=s.playlist->lane(s.selectedLane);if(!lane.isValid()) return;
        auto* dialog=new AlertWindow("Rename playlist lane","Lane names do not change audio routing.",MessageBoxIconType::NoIcon);
        dialog->addTextEditor("name",lane["name"].toString());dialog->addButton("Rename",1);dialog->addButton("Cancel",0);
        auto state=s.edit->state;dialog->enterModalState(true,ModalCallbackFunction::create([safe=SafePointer<Workstation>(this),dialog,lane,state](int result) mutable {
            if(safe && result==1 && safe->s.edit->state==state) {safe->transaction("Rename playlist lane");lane.setProperty("name",dialog->getTextEditorContents("name"),safe->s.playlist->undo());safe->refresh();}
        }),true);
    }
    void showRack() {
        if(!rackWindow) {
            auto* rack=new SourceRack(s);
            rack->selected=[this](int i) {if(syncing) return;s.selectedClip=nullptr;s.selectedAutomation={};s.selectedTrack=i;syncInspector();};
            rack->changed=[this] {syncInspector();};
            rack->editInstrument=[this](int i) {s.selectedTrack=i;syncInspector();if(auto* track=s.track()) for(auto* p:track->pluginList.getPlugins()) if(p->isSynth()) {openPlugin(p);break;}};
            struct Window : DocumentWindow {
                explicit Window(Component* c):DocumentWindow("MiniDAW / Source and instrument rack",panel,closeButton) {setUsingNativeTitleBar(true);setContentOwned(c,true);setResizable(true,false);setResizeLimits(460,240,1400,900);centreWithSize(660,440);setVisible(true);}
                void closeButtonPressed() override {setVisible(false);}
            };
            rackWindow=std::make_unique<Window>(rack);
        }
        if(auto* rack=dynamic_cast<SourceRack*>(rackWindow->getContentComponent())) rack->refresh();
        constrainWindowToWorkspace(rackWindow.get());
        rackWindow->setVisible(true);rackWindow->toFront(true);
    }
    void showSourceMenu() {
        PopupMenu menu;auto tracks=te::getAudioTracks(*s.edit);for(int i=0;i<tracks.size();++i) menu.addItem(i+1,String(i+1)+"  "+tracks[i]->getName(),true,i==s.selectedTrack);
        auto state=s.edit->state;
        menu.showMenuAsync(PopupMenu::Options(),[safe=SafePointer<Workstation>(this),state](int id) {
            if(!safe || !id || safe->s.edit->state!=state) return;auto tracks=te::getAudioTracks(*safe->s.edit);if(!isPositiveAndBelow(id-1,tracks.size())) return;
            if(safe->s.selectedClip) {safe->transaction("Route playlist clip");if(!safe->s.playlist->route(*safe->s.selectedClip,*tracks[id-1])) {safe->s.message="That source cannot play this clip type";safe->refresh();return;}}
            safe->s.selectedTrack=id-1;safe->syncInspector();
        });
    }
    void openPiano() {
        if(auto* midi=dynamic_cast<te::MidiClip*>(s.selectedClip.get())) {
            if(pianoWindow)
                if(auto* editor=dynamic_cast<PianoEditor*>(pianoWindow->getContentComponent());editor && editor->editsClip(midi)) {
                    constrainWindowToWorkspace(pianoWindow.get());
                    pianoWindow->setVisible(true);pianoWindow->toFront(true);return;
                }
            pianoWindow.reset();
            struct Closeable : DocumentWindow {
                Closeable(Component* c):DocumentWindow("MiniDAW / Piano roll",panel,closeButton) {setUsingNativeTitleBar(true);setContentOwned(c,true);setResizable(true,false);setResizeLimits(640,400,2000,1200);centreWithSize(1040,650);setVisible(true);}
                void closeButtonPressed() override {setVisible(false);}
            };
            auto* ed=new PianoEditor(s,midi);ed->toolChanged=[this] {tools.sync();timeline.repaint();};
            pianoWindow=std::make_unique<Closeable>(ed);
            constrainWindowToWorkspace(pianoWindow.get());
        }
    }
    void openWave() {
        if(auto* wave=dynamic_cast<te::WaveAudioClip*>(s.selectedClip.get())) {
            if(waveWindow)
                if(auto* editor=dynamic_cast<WaveEditor*>(waveWindow->getContentComponent());editor && editor->editsClip(wave)) {
                    constrainWindowToWorkspace(waveWindow.get());
                    waveWindow->setVisible(true);waveWindow->toFront(true);return;
                }
            waveWindow.reset();
            struct Closeable : DocumentWindow {
                Closeable(Component* c):DocumentWindow("MiniDAW / Wave editor",panel,closeButton) {setUsingNativeTitleBar(true);setContentOwned(c,true);setResizable(true,false);setResizeLimits(640,300,2000,1200);centreWithSize(960,420);setVisible(true);}
                void closeButtonPressed() override {setVisible(false);}
            };
            auto* ed=new WaveEditor(s,*wave);ed->changed=[this] {timeline.repaint();};
            waveWindow=std::make_unique<Closeable>(ed);
            constrainWindowToWorkspace(waveWindow.get());
        }
    }
    void openChannelRack() {
        if(patternWindow) {
            if(auto* rack=dynamic_cast<ChannelRack*>(patternWindow->getContentComponent()))
                rack->syncFromSession();
            constrainWindowToWorkspace(patternWindow.get());
            patternWindow->setVisible(true);patternWindow->toFront(true);return;
        }
        struct Closeable : DocumentWindow {
            Closeable(Component* c):DocumentWindow("MiniDAW / Channel Rack",panel,closeButton) {setUsingNativeTitleBar(true);setContentOwned(c,true);setResizable(true,false);setResizeLimits(680,260,2000,1200);centreWithSize(920,420);setVisible(true);}
            void closeButtonPressed() override {setVisible(false);}
        };
        auto* rack=new ChannelRack(s);
        rack->changed=[this] {refresh();};
        rack->openPianoRoll=[this] {openPiano();};
        patternWindow=std::make_unique<Closeable>(rack);
        constrainWindowToWorkspace(patternWindow.get());
    }
    void openPlugin(te::Plugin::Ptr p) {
        for(auto* w:windows) if(w->plugin==p) {constrainWindowToWorkspace(w);w->setVisible(true);w->toFront(true);return;}
        std::unique_ptr<Component> editor;
        if(auto* external=dynamic_cast<te::ExternalPlugin*>(p.get())) if(auto* instance=external->getAudioPluginInstance()) {
            editor.reset(instance->createEditorAndMakeActive());
            if(!editor) editor=std::make_unique<GenericAudioProcessorEditor>(*instance);
        }
        if(auto* eq=dynamic_cast<te::EqualiserPlugin*>(p.get())) {
            editor=std::make_unique<EqualiserEditor>(*eq);
        }
        if(auto* sampler=dynamic_cast<te::SamplerPlugin*>(p.get())) {
            chooser=std::make_unique<FileChooser>("Load sample (root note C4 / MIDI 60)",chooserFolder,"*.wav;*.flac;*.aif;*.ogg");
            auto state=s.edit->state;
            chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,[safe=SafePointer<Workstation>(this),p,state](const FileChooser& fc) {
                if(!safe || fc.getResult()==File() || safe->s.edit->state!=state) return;
                auto source=fc.getResult();auto media=safe->s.file.getSiblingFile("Media");media.createDirectory();
                auto dest=media.getNonexistentChildFile(source.getFileNameWithoutExtension(),source.getFileExtension());
                if(!source.copyFileTo(dest)) return;
                te::AudioFile af(safe->s.engine,dest);auto* sampler=dynamic_cast<te::SamplerPlugin*>(p.get());
                if(!af.isValid()) return;
                auto error=sampler->addSound(dest.getFullPathName(),dest.getFileNameWithoutExtension(),0,af.getLength(),0);
                if(error.isEmpty()) sampler->setSoundParams(sampler->getNumSounds()-1,60,0,127);
                safe->s.message=error.isEmpty()?"Sample loaded: "+dest.getFileName():error;safe->refresh();
            });
        }
        if(!editor) {
            auto view=std::make_unique<Viewport>();
            view->setViewedComponent(new ParameterPanel(p),true);view->setSize(620,450);editor=std::move(view);
        }
        windows.add(new PluginEditorWindow(p,std::move(editor)));
        constrainWindowToWorkspace(windows.getLast());
    }
    void pluginMenu() {
        PopupMenu m;
        const StringArray names {"4OSC instrument","Sampler instrument","4-band EQ","Compressor","Reverb","Delay","Chorus","Phaser","Low-pass filter"};
        for(int i=0;i<names.size();++i) m.addItem(i+1,names[i]);
        m.addSeparator();
        auto types=s.engine.getPluginManager().knownPluginList.getTypes();
        for(int i=0;i<types.size();++i) m.addItem(100+i,types[i].name+" ["+types[i].pluginFormatName+"]");
        m.showMenuAsync(PopupMenu::Options().withTargetComponent(actions[14]),[safe=SafePointer<Workstation>(this),types](int id) {
            if(!safe || id==0) return;
            safe->closeEditors();safe->transaction("Insert plugin");
            const char* builtins[] {te::FourOscPlugin::xmlTypeName,te::SamplerPlugin::xmlTypeName,te::EqualiserPlugin::xmlTypeName,te::CompressorPlugin::xmlTypeName,te::ReverbPlugin::xmlTypeName,te::DelayPlugin::xmlTypeName,te::ChorusPlugin::xmlTypeName,te::PhaserPlugin::xmlTypeName,te::LowPassPlugin::xmlTypeName};
            if(id<100) safe->s.addPlugin(builtins[id-1]);
            else if(isPositiveAndBelow(id-100,types.size())) safe->s.addPlugin(te::ExternalPlugin::xmlTypeName,types[id-100]);
            safe->syncInspector();
        });
    }
    void audioSettings() {
        browser.stopPreview();
        DialogWindow::LaunchOptions o;
        auto* c=new AudioDeviceSelectorComponent(s.engine.getDeviceManager().deviceManager,0,32,1,32,true,true,true,false);
        c->setSize(640,560);o.content.setOwned(c);o.dialogTitle="Audio / MIDI devices";o.dialogBackgroundColour=panel;o.useNativeTitleBar=true;o.resizable=true;
        o.launchAsync();s.message="After changing devices, reselect the track input if needed";
    }
    void scanPlugins() {
        DialogWindow::LaunchOptions o;
        auto& pm=s.engine.getPluginManager();
        auto* c=new PluginListComponent(pm.pluginFormatManager,pm.knownPluginList,
            s.engine.getTemporaryFileManager().getTempFile("MiniDAWScanCrash"),&s.engine.getPropertyStorage().getPropertiesFile(),true);
        c->setSize(760,520);o.content.setOwned(c);o.dialogTitle="Plugin scanner / VST3 + LV2";o.dialogBackgroundColour=panel;o.useNativeTitleBar=true;o.resizable=true;o.launchAsync();
    }
    void exportDialog(bool midi) {
        if(rendering || s.edit->getTransport().isRecording()) return;
        if(s.projectLength()<=0) {s.message="Add or record clips before exporting";refresh();return;}
        chooser=std::make_unique<FileChooser>(midi?"Export project MIDI":"Export stereo WAV / 48 kHz / 24 bit / 2 second tail",s.file.getSiblingFile(midi?"Mix.mid":"Mix.wav"),midi?"*.mid":"*.wav");
        chooser->launchAsync(FileBrowserComponent::saveMode|FileBrowserComponent::canSelectFiles|FileBrowserComponent::warnAboutOverwriting,
            [safe=SafePointer<Workstation>(this),midi](const FileChooser& fc) {if(safe && fc.getResult()!=File()) safe->startRender(fc.getResult(),midi);});
    }
    void startRender(File dest,bool midi) {
        s.edit->getTransport().stop(false,false);s.playlist->compileAutomation();
        te::Renderer::Parameters p(*s.edit);p.tracksToDo=te::toBitSet(te::getAllTracks(*s.edit));
        p.destFile=dest;p.audioFormat=&wavFormat;p.bitDepth=24;p.sampleRateForAudio=48000;
        p.time={tp(0),tp(s.projectLength()+(midi?0:2))};p.createMidiFile=midi;p.useMasterPlugins=true;p.canRenderInMono=false;
        rendering=true;
        // Prevent edit or plugin lifetime changes while the renderer owns the graph.
        setEnabled(false);
        render=te::EditRenderer::render(p,[safe=SafePointer<Workstation>(this)](auto result) {
            auto message=result ? "Exported: "+result->getFullPathName() : "Export failed: "+String(result.error());
            MessageManager::callAsync([safe,message] {
                if(!safe) return;
                safe->rendering=false;safe->setEnabled(true);safe->s.message=message;safe->refresh();
            });
        });refresh();
    }
    void exportStemsDialog() {
        if(rendering || s.edit->getTransport().isRecording()) return;
        if(s.projectLength()<=0) {s.message="Add or record clips before exporting";refresh();return;}
        chooser=std::make_unique<FileChooser>("Choose folder for WAV stems (48 kHz / 24 bit)",s.file.getParentDirectory());
        chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectDirectories,
            [safe=SafePointer<Workstation>(this)](const FileChooser& fc) {
                if(!safe || fc.getResult()==File()) return;
                Array<te::Track*> tracks;
                for(auto* t:te::getAudioTracks(*safe->s.edit)) if(!t->getClips().isEmpty()) tracks.add(t);
                if(tracks.isEmpty()) {safe->s.message="No non-empty tracks to export";safe->refresh();return;}
                safe->s.edit->getTransport().stop(false,false);
                safe->s.playlist->compileAutomation();
                safe->rendering=true;safe->setEnabled(false);
                safe->renderNextStem(fc.getResult(),tracks,0);
                safe->refresh();
            });
    }
    void renderNextStem(File folder,Array<te::Track*> tracks,int index) {
        if(!isPositiveAndBelow(index,tracks.size())) {
            rendering=false;setEnabled(true);
            s.message="Exported "+String(tracks.size())+" stems to "+folder.getFullPathName();
            refresh();return;
        }
        auto* track=tracks[index];
        auto stemName=File::createLegalFileName(String(index+1).paddedLeft('0',2)+" - "+track->getName());
        te::Renderer::Parameters p(*s.edit);
        p.tracksToDo=te::toBitSet(Array<te::Track*>{track});
        p.destFile=folder.getNonexistentChildFile(stemName,".wav");
        p.audioFormat=&wavFormat;p.bitDepth=24;p.sampleRateForAudio=48000;
        p.time={tp(0),tp(s.projectLength()+2)};p.createMidiFile=false;p.useMasterPlugins=false;p.canRenderInMono=false;
        render=te::EditRenderer::render(p,[safe=SafePointer<Workstation>(this),folder,tracks,index](auto result) {
            MessageManager::callAsync([safe,folder,tracks,index,result] {
                if(!safe) return;
                if(!result) {
                    safe->rendering=false;safe->setEnabled(true);
                    safe->s.message="Stem export failed: "+String(result.error());safe->refresh();return;
                }
                safe->renderNextStem(folder,tracks,index+1);
            });
        });
    }
    void timerCallback() override {
        auto& t=s.edit->getTransport();
        bool armed=false;
        for(auto* in:s.edit->getAllInputDevices()) for(auto* tr:te::getAudioTracks(*s.edit)) if(in->isRecordingEnabled(tr->itemID)) {armed=true;break;}
        bool active=t.isPlaying() || t.isRecording() || armed;
        if(t.isPlaying() || t.isRecording()) {refresh();timeline.updateLive();}
        else if(armed) timeline.updateLive();
        startTimer(active?50:500);
        if(!t.isPlaying() && !t.isRecording() && !rendering && dirty && Time::getCurrentTime()-lastAutosave>RelativeTime::seconds(30)) {
            te::EditFileOperations(*s.edit).saveTempVersion(true);lastAutosave=Time::getCurrentTime();
        }
    }
    void valueTreePropertyChanged(ValueTree&,const Identifier&) override {stateChanged();}
    void valueTreeChildAdded(ValueTree&,ValueTree&) override {stateChanged();}
    void valueTreeChildRemoved(ValueTree&,ValueTree&,int) override {stateChanged();}
    void valueTreeChildOrderChanged(ValueTree&,int,int) override {stateChanged();}
    void stateChanged() {dirty=true;triggerAsyncUpdate();}
    void handleAsyncUpdate() override {if(s.playlist) {s.playlist->ensureMediaLanes(nullptr);s.playlist->applyLaneMutes();s.playlist->compileAutomation();}refresh();}
};

#include "PlaylistTests.h"

// Runs real engine operations and verifies persisted and rendered results, without a soundcard.
static bool runSelfTest(Session& s,const File& dir) {
    dir.createDirectory();
    auto& dm=s.engine.getDeviceManager();
    auto& hosted=dm.getHostedAudioDeviceInterface();
    hosted.initialise({.sampleRate=48000,.blockSize=256,.inputChannels=1,.outputChannels=2});
    hosted.prepareToPlay(48000,256);dm.rescanMidiDeviceList();
    MessageManager::getInstance()->runDispatchLoopUntil(100);dm.dispatchPendingUpdates();dm.setCpuLimitBeforeMuting(1000);
    s.open(dir.getChildFile("Test.tracktionedit"));
    auto check=[](bool pass,const char* label) {std::cout<<(pass?"PASS ":"FAIL ")<<label<<std::endl;return pass;};
    bool ok=true;
    s.addTrack(true);
    auto audioTrack=te::getAudioTracks(*s.edit)[0];auto midiTrack=s.track();
    for(auto* in:s.edit->getAllInputDevices()) {
        auto* target=in->getInputDevice().getDeviceType()==te::InputDevice::waveDevice?audioTrack:midiTrack;
        auto result=in->setTarget(target->itemID,true,nullptr,0);
        if(result) in->setRecordingEnabled(target->itemID,true);
    }
    s.edit->dispatchPendingUpdatesSynchronously();
    s.edit->getTransport().record(false);
    AudioBuffer<float> incoming(2,256);MidiBuffer events;
    for(int block=0;block<375;++block) {
        incoming.clear();events.clear();
        for(int i=0;i<256;++i) incoming.setSample(0,i,.25f*std::sin((block*256+i)*MathConstants<double>::twoPi*220/48000));
        if(block==0) events.addEvent(MidiMessage::noteOn(1,60,(uint8)100),0);
        if(block==188) events.addEvent(MidiMessage::noteOff(1,60),0);
        hosted.processBlock(incoming,events);
        if(block%16==0) {MessageManager::getInstance()->runDispatchLoopUntil(1);Thread::sleep(1);}
    }
    s.edit->getTransport().stop(false,true);
    MessageManager::getInstance()->runDispatchLoopUntil(50);
    ok &= check(!audioTrack->getClips().isEmpty(),"audio recording creates clip");
    {
        bool anyNonTrackWaveIn=false, allMono=true;
        for(int i=0;i<dm.getNumWaveInDevices();++i)
            if(auto* w=dm.getWaveInDevice(i))
                if(!w->isTrackDevice()) { anyNonTrackWaveIn=true; allMono &= !w->isStereoPair(); }
        ok &= check(anyNonTrackWaveIn && allMono,"audio inputs default to mono");
    }
    if(!audioTrack->getClips().isEmpty()) {
        auto* wave=dynamic_cast<te::WaveAudioClip*>(audioTrack->getClips()[0]);
        AudioFormatManager formats;formats.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> recorded(wave?formats.createReaderFor(wave->getSourceFileReference().getFile()):nullptr);
        ok &= check(recorded && std::abs(recorded->lengthInSamples-96000)<512,"recorded audio has expected sample count");
        if(recorded) {AudioBuffer<float> data(1,(int)recorded->lengthInSamples);recorded->read(&data,0,data.getNumSamples(),0,true,false);ok &= check(data.getMagnitude(0,data.getNumSamples())>.2f,"recorded audio contains input signal");}
    }
    bool capturedMidi=false;
    for(auto* c:midiTrack->getClips()) if(auto* mc=dynamic_cast<te::MidiClip*>(c)) capturedMidi |= mc->getSequence().getNumNotes()>0;
    ok &= check(capturedMidi,"MIDI recording captures note events");
    // Preserve the recording fixture, then test composition and rendering in a clean edit.
    s.save();s.open(dir.getChildFile("Composition.tracktionedit"));s.addTrack(true);auto* clip=s.newMidiClip();
    clip->getSequence().addNote(60,bp(0),bd(1),100,0,&s.edit->getUndoManager());
    clip->getSequence().addNote(64,bp(1),bd(1),90,0,&s.edit->getUndoManager());
    s.track()->getVolumePlugin()->setVolumeDb(-6);s.track()->getVolumePlugin()->setPan(.25f);
    s.addPlugin(te::EqualiserPlugin::xmlTypeName);
    auto* volume=s.track()->getVolumePlugin();
    s.edit->getUndoManager().clearUndoHistory();
    s.edit->getUndoManager().beginNewTransaction("Track gain");volume->setVolumeDb(-12);
    s.edit->getUndoManager().beginNewTransaction();
    ok &= check(s.edit->getUndoManager().getUndoDescription()=="Track gain","named ValueTree undo history");
    s.undo(false);
    ok &= check(std::abs(volume->getVolumeDb()+6)<.1f,"gain property undo restores value");
    s.undo(true);
    ok &= check(std::abs(volume->getVolumeDb()+12)<.1f,"gain property redo restores value");
    volume->setVolumeDb(-6);
    volume->volParam->getCurve().addPoint(tp(0),volume->getSliderPos(),0,&s.edit->getUndoManager());
    ok &= check(s.save(),"project saved");
    auto file=s.file;s.open(file);s.selectedTrack=1;
    ok &= check(te::getAudioTracks(*s.edit).size()==2,"track count survives reload");
    auto* loaded=dynamic_cast<te::MidiClip*>(s.track()->getClips()[0]);
    ok &= check(loaded && loaded->getSequence().getNumNotes()==2,"MIDI notes survive reload");
    ok &= check(std::abs(s.track()->getVolumePlugin()->getVolumeDb()+6)<.1f,"mixer state survives reload");
    ok &= check(s.track()->pluginList.getPlugins().size()>=4,"instrument and inserts survive reload");
    if(loaded) {
        s.edit->getUndoManager().beginNewTransaction("Test note");
        loaded->getSequence().addNote(67,bp(2),bd(1),100,0,&s.edit->getUndoManager());
        s.edit->getUndoManager().beginNewTransaction();s.edit->getUndoManager().undo();
        ok &= check(loaded->getSequence().getNumNotes()==2,"MIDI undo");
    }
    auto* track=s.track();auto before=track->getClips().size();
    if(loaded) track->splitClip(*loaded,tp(1));
    ok &= check(track->getClips().size()==before+1,"nondestructive clip split");
    auto& pm=s.engine.getPluginManager();
    te::ExternalPlugin* externalGain=nullptr;
    for(auto* format:pm.pluginFormatManager.getFormats()) if(format->getName()=="LV2") {
        OwnedArray<PluginDescription> descriptions;format->findAllTypesForFile(descriptions,"urn:minidaw:test-gain");
        ok &= check(!descriptions.isEmpty(),"native LV2 discovery");
        if(!descriptions.isEmpty()) {
            pm.knownPluginList.addType(*descriptions[0]);
            s.addPlugin(te::ExternalPlugin::xmlTypeName,*descriptions[0]);
            for(auto* plugin:s.track()->pluginList.getPlugins()) if(auto* ep=dynamic_cast<te::ExternalPlugin*>(plugin)) externalGain=ep;
            ok &= check(externalGain && externalGain->getAudioPluginInstance(),"LV2 instantiated as track insert");
            if(externalGain) {
                s.edit->dispatchPendingUpdatesSynchronously();
                AudioBuffer<float> silent(2,256);MidiBuffer noEvents;
                for(int i=0;i<8;++i) {silent.clear();hosted.processBlock(silent,noEvents);}
                auto* instance=externalGain->getAudioPluginInstance();
                if(instance && !instance->getParameters().isEmpty()) {
                    auto parameters=externalGain->getAutomatableParameters();
                    for(auto* param:parameters) {
                        std::cout<<"Engine parameter: "<<param->getParameterName()<<" = "<<param->getCurrentValue()<<std::endl;
                        if(param->getParameterName()=="Gain") param->setParameter(.25f,sendNotification);
                    }
                    std::cout<<"Native parameter: "<<instance->getParameters()[0]->getName(80)<<std::endl;
                    instance->getParameters()[0]->setValueNotifyingHost(.25f);
                    std::cout<<"Native immediate value: "<<instance->getParameters()[0]->getValue()<<std::endl;
                    for(int i=0;i<8;++i) {silent.clear();hosted.processBlock(silent,noEvents);}
                    MessageManager::getInstance()->runDispatchLoopUntil(50);
                    std::cout<<"LV2 parameter before save: "<<instance->getParameters()[0]->getValue()<<std::endl;
                }
            }
        }
    }
    if(externalGain) {
        s.save();auto file=s.file;s.open(file);s.selectedTrack=1;
        externalGain=nullptr;
        for(auto* plugin:s.track()->pluginList.getPlugins()) if(auto* ep=dynamic_cast<te::ExternalPlugin*>(plugin)) externalGain=ep;
        auto* instance=externalGain?externalGain->getAudioPluginInstance():nullptr;
        if(instance && !instance->getParameters().isEmpty()) std::cout<<"LV2 parameter after reload: "<<instance->getParameters()[0]->getValue()<<std::endl;
        ok &= check(instance && !instance->getParameters().isEmpty() && std::abs(instance->getParameters()[0]->getValue()-.25f)<.01f,"LV2 parameter state survives save and reload");
    }
    WavAudioFormat wav;
    te::Renderer::Parameters params(*s.edit);params.tracksToDo=te::toBitSet(te::getAllTracks(*s.edit));params.destFile=dir.getChildFile("render.wav");params.audioFormat=&wav;
    params.sampleRateForAudio=48000;params.bitDepth=24;params.time={tp(0),tp(3)};params.useMasterPlugins=true;
    auto output=te::Renderer::renderToFile("Self-test render",params);
    AudioFormatManager fm;fm.registerBasicFormats();std::unique_ptr<AudioFormatReader> reader(fm.createReaderFor(output));
    ok &= check(reader && reader->lengthInSamples>=144000,"offline WAV render length");
    if(reader) {AudioBuffer<float> data((int)reader->numChannels,(int)reader->lengthInSamples);reader->read(&data,0,data.getNumSamples(),0,true,true);ok &= check(data.getMagnitude(0,data.getNumSamples())>.0001f,"render contains actual instrument audio");}
    ok &= runPlaylistTests(s,dir);
    {
        const Rectangle<int> area(100,120,1280,720);
        const auto clamped=clampWindowBoundsToArea({-50,40,1600,900},area);
        ok &= check(clamped==area,"fullscreen window bounds clamped to workspace area");
        const auto shifted=clampWindowBoundsToArea({1200,800,400,200},area);
        ok &= check(shifted==Rectangle<int>(980,640,400,200),"fullscreen window position kept inside workspace area");
        const Rectangle<int> viewport(170,26,800,400);
        ok &= check(Timeline::visibleClipCenterX({250,40,200,60},viewport)==350,"gain handle centered on fully visible clip");
        ok &= check(Timeline::visibleClipCenterX({-300,40,1500,60},viewport)==570,"gain handle centered on visible portion of wide clip");
    }
    s.edit->getTransport().stop(false,true);
    s.selectedClip=nullptr;s.selectedAutomation={};s.playlist.reset();s.edit.reset();
    dm.deviceManager.closeAudioDevice();dm.removeHostedAudioDeviceInterface();
    return ok;
}

class MiniDAWApplication : public JUCEApplication {
    Theme theme;
    struct Window : DocumentWindow {
        explicit Window(File initial={}):DocumentWindow("MiniDAW",bg,allButtons,false) {
            setUsingNativeTitleBar(true);
            auto* workstation=new Workstation(initial);
            setContentOwned(workstation,true);
            setResizable(true,false);
            setResizeLimits(940,580,4000,2400);
            if(auto* display=Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
                auto area=display->userBounds.getLargestIntegerWithin();
                const int width=jlimit(940,1280,area.getWidth()-28);
                const int height=jlimit(580,840,area.getHeight()-48);
                setBounds(area.getCentreX()-width/2,area.getCentreY()-height/2,width,height);
            }
            addToDesktop();
            setVisible(true);
        }
        void closeButtonPressed() override {JUCEApplication::getInstance()->systemRequestedQuit();}
    };
    std::unique_ptr<Window> window;
public:
    const String getApplicationName() override {return "MiniDAW";}
    const String getApplicationVersion() override {return MINIDAW_VERSION;}
    bool moreThanOneInstanceAllowed() override {return true;}
    void initialise(const String& commandLine) override {
        if(te::PluginManager::startChildProcessPluginScan(commandLine)) return;
        LookAndFeel::setDefaultLookAndFeel(&theme);
        if(commandLine.startsWith("--self-test")) {
            auto folder=File(commandLine.fromFirstOccurrenceOf("--self-test",false,false).trim().unquoted());
            {Session s(true);setApplicationReturnValue(runSelfTest(s,folder)?0:1);}quit();return;
        }
        if(commandLine.startsWith("--benchmark")) {
            auto folder=File(commandLine.fromFirstOccurrenceOf("--benchmark",false,false).trim().unquoted());folder.createDirectory();
            auto started=Time::getMillisecondCounterHiRes();window=std::make_unique<Window>(folder.getChildFile("Idle.tracktionedit"));
            auto startup=Time::getMillisecondCounterHiRes()-started;
            Timer::callAfterDelay(5000,[this,folder,startup] {
                auto cpu=std::clock();auto wall=Time::getMillisecondCounterHiRes();
                Timer::callAfterDelay(60000,[this,folder,startup,cpu,wall] {
                    auto elapsed=(Time::getMillisecondCounterHiRes()-wall)/1000;
                    auto percent=100.0*(std::clock()-cpu)/CLOCKS_PER_SEC/elapsed;
                    auto* app=dynamic_cast<Workstation*>(window->getContentComponent());
                    auto* device=app->s.engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
                    String deviceReport=device ? "Device: "+device->getTypeName()+" / "+device->getName()+"\nSample rate: "+String(device->getCurrentSampleRate())+"\nBuffer: "+String(device->getCurrentBufferSizeSamples())+"\nActive output channels: "+String(device->getActiveOutputChannels().countNumberOfSetBits())+"\n" : "No audio device opened\n";
                    String report=deviceReport+"MiniDAW empty-project benchmark\nStartup to window: "+String(startup,1)+" ms\nIdle measurement: "+String(elapsed,2)+" seconds\nCPU percent of one logical core: "+String(percent,3)+"\n";
                    StringArray lines;lines.addLines(File("/proc/self/status").loadFileAsString());
                    for(auto& line:lines) if(line.startsWith("VmRSS:") || line.startsWith("VmHWM:")) report+=line+"\n";
                    folder.getChildFile("benchmark.txt").replaceWithText(report);std::cout<<report<<std::flush;quit();
                });
            });
        } else if(commandLine.startsWith("--ui-smoke")) {
            auto folder=File(commandLine.fromFirstOccurrenceOf("--ui-smoke",false,false).trim().unquoted());
            auto project=folder.getChildFile("Playlist.tracktionedit");if(!project.existsAsFile()) project=folder.getChildFile("Composition.tracktionedit");
            window=std::make_unique<Window>(project);
            Timer::callAfterDelay(1000,[this,folder] {dynamic_cast<Workstation*>(window->getContentComponent())->captureSmoke(folder);});
        } else window=std::make_unique<Window>();
    }
    void shutdown() override {window.reset();LookAndFeel::setDefaultLookAndFeel(nullptr);}
    void systemRequestedQuit() override {quit();}
};
START_JUCE_APPLICATION(MiniDAWApplication)
