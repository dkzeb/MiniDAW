#pragma once

class BrowserPanel : public Component, private ListBoxModel, private Timer {
    Session& s;
    TextEditor search;
    ListBox list {"Browser", this};
    TextButton dockButton {"<->"}, hideButton {"x"};
    int activeTab=0; // 0 Plugins, 1 Files, 2 Sounds
    std::set<String> collapsed;
    StringArray favourites;
    std::unique_ptr<te::Edit> preview;
    File previewFile;
    String previewStatus="Select an audio file to preview";
    bool previewTempoSync=true;
    static constexpr auto audioFiles="*.wav;*.flac;*.aif;*.aiff;*.ogg;*.mp3";
    static bool isPreset(const File& file) {return file.hasFileExtension("minidawpreset;trkpreset");}
    File library() const {
        return File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("MiniDAW Sounds");
    }
    File selectedFile() const {
        int row=list.getSelectedRow();
        return isPositiveAndBelow(row,(int)rows.size())?rows[(size_t)row].file:File();
    }
    void toggleFavourite(File file) {
        auto path=file.getFullPathName();
        if(favourites.contains(path)) favourites.removeString(path);
        else favourites.add(path);
        Array<var> values;
        for(auto& value:favourites) values.add(value);
        s.engine.getPropertyStorage().getPropertiesFile().setValue("browserFavourites",JSON::toString(var(values),true));
        rebuild();
    }
    void audition() {
        const auto file=selectedFile();
        const bool same=preview && previewFile==file;
        stopPreview();
        if(same || !file.existsAsFile() || (isPreset(file) || file.hasFileExtension("mid;midi"))) return;
        auto& current=s.edit->getTransport();
        if(current.isPlaying() || current.isRecording()) {
            previewStatus="Stop the project to preview";repaint();return;
        }
        if(!s.engine.getDeviceManager().deviceManager.getCurrentAudioDevice()) {
            previewStatus="No audio device";repaint();return;
        }
        if(te::AudioFile(s.engine,file).getLength()<=0.0) {
            previewStatus="Unable to open audio";repaint();return;
        }
        bool matched=false;
        preview=te::Edit::createEditForPreviewingFile(s.engine,file,s.edit.get(),previewTempoSync,false,&matched,{});
        if(!preview || preview->getLength().inSeconds()<=0.0) {
            stopPreview();previewStatus="Unable to preview this file";repaint();return;
        }
        previewFile=file;
        if(auto volume=preview->getMasterVolumePlugin()) volume->setVolumeDb(-12.0f);
        previewStatus=matched?"Preview - tempo matched":"Preview - original tempo";
        preview->getTransport().play(false);
        startTimer(100);
        repaint();
    }
    void timerCallback() override {
        auto& transport=preview->getTransport();
        if(!transport.isPlaying() || transport.getPosition().inSeconds()>=preview->getLength().inSeconds()) stopPreview();
    }

    struct Row {
        bool isGroup=false, expanded=true, backlog=false;
        int indent=0;
        String id, label, sub, typeId;
        PluginDescription desc;
        File file;
    };
    std::vector<Row> rows;
    Rectangle<int> tabRect(int i) const {int w=(getWidth()-24)/3;return {12+i*w,32,w,26};}
    Rectangle<int> previewPlayRect() const {return {14,getHeight()-38,24,24};}
    Rectangle<int> previewAddRect() const {return {getWidth()-40,getHeight()-38,26,24};}

    void addGroup(const String& id,const String& name,bool backlog,std::vector<Row>& children) {
        if(children.empty() && !backlog) return;
        bool exp=!collapsed.count(id);
        rows.push_back({true,exp,backlog,0,id,name,{},{},{},{}});
        if(exp) for(auto& c:children) rows.push_back(std::move(c));
    }
    void rebuild() {
        rows.clear();
        auto q=search.getText().trim().toLowerCase();
        auto match=[&](const String& t) {return q.isEmpty() || t.toLowerCase().contains(q);};
        if(activeTab==0) {
            std::vector<Row> builtin, inst, fx;
            if(match("4osc synth")) builtin.push_back({false,true,false,1,{},"4OSC Synth","Built-in",te::FourOscPlugin::xmlTypeName,{},{}});
            if(match("sampler")) builtin.push_back({false,true,false,1,{},"Sampler","Built-in",te::SamplerPlugin::xmlTypeName,{},{}});
            for(auto& d:s.engine.getPluginManager().knownPluginList.getTypes()) {
                if(!match(d.name+" "+d.pluginFormatName)) continue;
                Row r{false,true,false,1,{},d.name,d.pluginFormatName,te::ExternalPlugin::xmlTypeName,d,{}};
                if(d.isInstrument) inst.push_back(std::move(r)); else fx.push_back(std::move(r));
            }
            addGroup("builtin","Built-in",false,builtin);
            addGroup("inst","Instruments",false,inst);
            addGroup("fx","Effects",false,fx);
        } else if(activeTab==1) {
            auto scan=[&](const File& dir,const String& gid,const String& gname) {
                if(!dir.isDirectory()) return;
                std::vector<Row> items;
                for(auto& f:dir.findChildFiles(File::findFiles,true,"*.wav;*.flac;*.aif;*.aiff;*.ogg;*.mp3;*.mid;*.midi"))
                    if(match(f.getFileName())) items.push_back({false,true,false,1,{},f.getFileNameWithoutExtension(),f.getFileExtension().toUpperCase(),{},{},f});
                addGroup(gid,gname,false,items);
            };
            if(s.file!=File()) scan(s.file.getSiblingFile("Media"),"media","Project Media");
            scan(File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("MiniDAW Playlist Projects"),"proj","User Library");
        } else {
            auto addFiles=[&](const String& group,const String& heading,const Array<File>& files) {
                std::vector<Row> children;
                for(auto& f:files)
                    if(f.existsAsFile() && match(heading+" "+f.getFileName()))
                        children.push_back({false,true,false,1,{},f.getFileNameWithoutExtension(),f.getFileExtension().toUpperCase(),{},{},f});
                addGroup(group,heading,false,children);
            };
            Array<File> favouriteFiles;
            for(auto& path:favourites) favouriteFiles.add(File(path));
            addFiles("favourites","Favorites",favouriteFiles);
            auto root=library();
            addFiles("library","Local sounds",root.findChildFiles(File::findFiles,false,audioFiles));
            auto factory=File::getSpecialLocation(File::currentExecutableFile).getParentDirectory()
                .getChildFile("../share/minidaw/Sounds");
            if(!factory.isDirectory()) factory=File(MINIDAW_BUILD_SOUNDS);
            for(auto category:factory.findChildFiles(File::findDirectories,false))
                addFiles(category.getFullPathName(),"Factory "+category.getFileName(),
                    category.findChildFiles(File::findFiles,false,category.getFileName()=="Presets"?"*.minidawpreset":audioFiles));
            auto presets=root.getChildFile("Presets");
            addFiles("presets","Presets",presets.findChildFiles(File::findFiles,false,"*.minidawpreset;*.trkpreset"));
            for(auto folder:presets.findChildFiles(File::findDirectories,false))
                addFiles(folder.getFullPathName(),folder.getFileName(),folder.findChildFiles(File::findFiles,true,"*.minidawpreset;*.trkpreset"));
            for(auto* category:{"Drums","Bass","Synths","Keys","Guitar","Orchestral","Vocals","FX","Loops"}) {
                auto dir=root.getChildFile(category);
                addFiles(category,category,dir.findChildFiles(File::findFiles,true,audioFiles));
            }
        }
        list.updateContent();
        repaint();
    }
    void triggerRow(int idx) {
        if(idx<0 || idx>=(int)rows.size()) return;
        auto& r=rows[(size_t)idx];
        if(r.isGroup) {
            if(collapsed.count(r.id)) collapsed.erase(r.id); else collapsed.insert(r.id);
            rebuild();return;
        }
        if(r.backlog) return;
        if(activeTab==0 && onAddPlugin) onAddPlugin(r.typeId,r.desc);
        else if(r.file.existsAsFile()) {
            if(isPreset(r.file) && onPreset) onPreset(r.file);
            else if(onImportFile) onImportFile(r.file);
        }
    }
public:
    bool dockRight=false;
    std::function<void()> onToggleDock, onHide;
    std::function<void(const String&,const PluginDescription&)> onAddPlugin;
    std::function<void(const File&)> onImportFile,onPreset;
    File presetFolder() const {return library().getChildFile("Presets");}
    void stopPreview() {
        stopTimer();
        if(preview) preview->getTransport().stop(false,false);
        preview.reset();previewFile=File();
        previewStatus="Select an audio file to preview";
        repaint();
    }

    explicit BrowserPanel(Session& session):s(session) {
        auto stored=JSON::parse(s.engine.getPropertyStorage().getPropertiesFile().getValue("browserFavourites"));
        if(auto* paths=stored.getArray())
            for(auto& path:*paths) favourites.add(path.toString());
        addAndMakeVisible(dockButton);addAndMakeVisible(hideButton);
        dockButton.setTooltip("Dock browser on Left / Right side");
        hideButton.setTooltip("Hide browser panel");
        dockButton.onClick=[this] {if(onToggleDock) onToggleDock();};
        hideButton.onClick=[this] {if(onHide) onHide();};

        addAndMakeVisible(search);
        search.setTextToShowWhenEmpty("Search sounds, presets, etc.",ink.withAlpha(.38f));
        search.setIndents(24,4);
        search.onTextChange=[this] {rebuild();};

        addAndMakeVisible(list);
        list.setColour(ListBox::backgroundColourId,Colour(0xff12191e));
        list.setRowHeight(24);
        refresh();
    }
    ~BrowserPanel() override {stopPreview();}
    void refresh() {
        dockButton.setButtonText(dockRight?"<- L":"R ->");
        rebuild();
    }
    int getNumRows() override {return (int)rows.size();}
    void selectedRowsChanged(int) override {stopPreview();}
    void paintListBoxItem(int row,Graphics& g,int w,int h,bool selected) override {
        if(row<0 || row>=(int)rows.size()) return;
        auto& r=rows[(size_t)row];
        g.fillAll(selected?raised.brighter(.14f):Colour(0xff12191e));
        int x=8+r.indent*14;
        if(r.isGroup) {
            Path p;
            if(r.expanded) p.addTriangle((float)x,h*.5f-2.0f,(float)x+7.0f,h*.5f-2.0f,(float)x+3.5f,h*.5f+3.0f);
            else p.addTriangle((float)x+1.0f,h*.5f-3.5f,(float)x+1.0f,h*.5f+3.5f,(float)x+6.0f,h*.5f);
            g.setColour(ink.withAlpha(.55f));g.fillPath(p);
            g.setColour(ink.withAlpha(.85f));g.drawRoundedRectangle((float)x+12.0f,h*.5f-4.5f,10.0f,8.0f,1.5f,1.2f);
            g.setFont(FontOptions(12.0f,Font::bold));g.setColour(ink);
            g.drawText(r.label,x+27,0,w-x-32,h,Justification::centredLeft);
        } else {
            g.setColour(selected?accent:ink.withAlpha(.45f));
            g.fillRoundedRectangle((float)x+2.0f,h*.5f-3.5f,7.0f,7.0f,2.0f);
            g.setFont(12.0f);g.setColour(selected?accent:ink.withAlpha(.9f));
            g.drawText(r.label,x+14,0,w-x-68,h,Justification::centredLeft);
            g.setFont(10.0f);g.setColour(ink.withAlpha(.4f));
            g.drawText(r.sub,w-54,0,48,h,Justification::centredRight);
        }
    }
    void listBoxItemClicked(int row,const MouseEvent& event) override {
        if(!isPositiveAndBelow(row,(int)rows.size())) return;
        if(rows[(size_t)row].isGroup) {if(!event.mods.isPopupMenu()) triggerRow(row);return;}
        if(!event.mods.isPopupMenu()) return;
        showLibraryMenu(rows[(size_t)row].file);
    }
    void showLibraryMenu(File file={}) {
        PopupMenu menu;
        if(file.existsAsFile()) menu.addItem(1,favourites.contains(file.getFullPathName())?"Remove favorite":"Add favorite");
        menu.addItem(2,"Match project tempo when available",true,previewTempoSync);
        menu.addItem(3,"Open local sounds folder");
        menu.showMenuAsync(PopupMenu::Options(),[safe=SafePointer<BrowserPanel>(this),file](int id) {
            if(!safe) return;
            if(id==1 && file.existsAsFile()) safe->toggleFavourite(file);
            if(id==2) {safe->stopPreview();safe->previewTempoSync=!safe->previewTempoSync;}
            if(id==3) {
                const auto folder=safe->library();
                if(folder.createDirectory().wasOk()) folder.revealToUser();
            }
        });
    }
    void listBoxItemDoubleClicked(int row,const MouseEvent&) override {triggerRow(row);}
    var getDragSourceDescription(const SparseSet<int>& selectedRows) override {
        if(selectedRows.isEmpty()) return {};
        int idx=selectedRows[0];
        if(idx<0 || idx>=(int)rows.size()) return {};
        auto& r=rows[(size_t)idx];
        if(r.isGroup || r.backlog) return {};
        if(r.file.existsAsFile() && !isPreset(r.file)) return "FILE:"+r.file.getFullPathName();
        if(activeTab==0) return "PLUGIN:"+r.typeId+"|"+r.desc.createIdentifierString();
        return {};
    }
    void mouseDown(const MouseEvent& e) override {
        if(e.mods.isPopupMenu()) {showLibraryMenu(selectedFile());return;}
        for(int i=0;i<3;++i) if(tabRect(i).contains(e.getPosition())) {stopPreview();activeTab=i;rebuild();return;}
        if(previewPlayRect().contains(e.getPosition())) {audition();return;}
        if(previewAddRect().contains(e.getPosition())) {triggerRow(list.getSelectedRow());return;}
    }
    void paint(Graphics& g) override {
        auto r=getLocalBounds().toFloat().reduced(.5f);
        g.setColour(panel);g.fillRoundedRectangle(r,7.0f);
        g.setColour(border);g.drawRoundedRectangle(r,7.0f,1.0f);

        g.setColour(ink.withAlpha(.85f));g.setFont(FontOptions(12.0f,Font::bold));
        g.drawText("Browser",12,6,110,22,Justification::centredLeft);

        // Actual underline tabs (not buttons)
        const char* names[]={"Plugins","Files","Sounds"};
        g.setColour(border);g.drawHorizontalLine(58,12.0f,(float)getWidth()-12.0f);
        for(int i=0;i<3;++i) {
            auto tr=tabRect(i);bool on=(i==activeTab);
            g.setFont(FontOptions(12.0f,on?Font::bold:Font::plain));
            g.setColour(on?ink:ink.withAlpha(.5f));
            g.drawText(names[i],tr,Justification::centred);
            if(on) {g.setColour(accent);g.fillRect(tr.getX()+4,tr.getBottom()-2,tr.getWidth()-8,2);}
        }

        // Bottom preview card
        int py=getHeight()-78;
        g.setColour(border);g.drawHorizontalLine(py,10.0f,(float)getWidth()-10.0f);
        g.setColour(recessed);g.fillRoundedRectangle(12.0f,(float)py+6.0f,(float)getWidth()-24.0f,26.0f,4.0f);
        g.setColour(ink.withAlpha(.42f));
        g.setFont(10.0f);
        auto message=previewStatus;
        if(!preview && activeTab==2 && rows.empty()) message="Right-click to open local sounds";
        else if(!preview && selectedFile().existsAsFile() && !isPreset(selectedFile()) && !selectedFile().hasFileExtension("mid;midi")
                && message=="Select an audio file to preview")
            message=previewTempoSync?"Ready - match tempo if tagged":"Ready - original tempo";
        g.drawText(message,12,py+6,getWidth()-24,26,Justification::centred,true);
        auto pr=previewPlayRect().toFloat();
        g.setColour(Colour(0xff212e37));g.fillEllipse(pr);
        g.setColour(Colour(0xff2c3d48));g.drawEllipse(pr,1.0f);
        Path tri;tri.addTriangle(pr.getCentreX()-3.0f,pr.getCentreY()-4.5f,pr.getCentreX()-3.0f,pr.getCentreY()+4.5f,pr.getCentreX()+5.0f,pr.getCentreY());
        g.setColour(ink);
        if(preview) g.fillRect(pr.withSizeKeepingCentre(8.0f,8.0f));
        else g.fillPath(tri);

        String selTitle="Select an item", selSub="Double-click to insert";
        int sr=list.getSelectedRow();
        if(sr>=0 && sr<(int)rows.size() && !rows[(size_t)sr].isGroup) {selTitle=rows[(size_t)sr].label;selSub=rows[(size_t)sr].sub;}
        g.setColour(ink);g.setFont(FontOptions(11.5f,Font::bold));
        g.drawText(selTitle,44,getHeight()-42,getWidth()-90,15,Justification::centredLeft);
        g.setColour(ink.withAlpha(.5f));g.setFont(10.0f);
        g.drawText(selSub,44,getHeight()-27,getWidth()-90,13,Justification::centredLeft);

        auto ar=previewAddRect().toFloat();
        g.setColour(Colour(0xff1f8f6b));g.fillRoundedRectangle(ar,4.0f);
        g.setColour(Colours::white);g.setFont(FontOptions(14.0f,Font::bold));
        g.drawText("+",ar,Justification::centred);
    }
    void paintOverChildren(Graphics& g) override {
        // Magnifying glass icon inside search field
        auto sb=search.getBounds().toFloat();
        g.setColour(ink.withAlpha(.45f));
        g.drawEllipse(sb.getX()+8.0f,sb.getY()+7.0f,8.0f,8.0f,1.3f);
        g.drawLine(sb.getX()+14.5f,sb.getY()+13.5f,sb.getX()+18.0f,sb.getY()+17.0f,1.3f);
    }
    void resized() override {
        dockButton.setBounds(getWidth()-70,6,38,20);
        hideButton.setBounds(getWidth()-28,6,20,20);
        search.setBounds(12,68,getWidth()-24,26);
        list.setBounds(10,102,getWidth()-20,jmax(40,getHeight()-186));
    }
};
