#pragma once

class ChannelStrip : public Component {
    te::Track::Ptr track;
    te::VolumeAndPanPlugin::Ptr volume;
    ReferenceCountedObjectPtr<te::LevelMeterPlugin> meter;
    te::LevelMeasurer::Client meterClient;
    Label name;
    Slider fader {Slider::LinearVertical,Slider::TextBoxBelow};
    Slider pan {Slider::RotaryHorizontalVerticalDrag,Slider::NoTextBox};
    TextButton select {"Inserts"}, options {"..."};
    ToggleButton mute {"M"}, solo {"S"};
    float level=-100;
    Colour stripColour;
public:
    ChannelStrip(te::Track::Ptr t,te::VolumeAndPanPlugin::Ptr v,ReferenceCountedObjectPtr<te::LevelMeterPlugin> m,Colour colour,std::function<void()> selected,std::function<void()> menu={})
        :track(t),volume(v),meter(m),stripColour(colour) {
        for(auto* c:std::initializer_list<Component*>{&name,&fader,&pan,&select,&options,&mute,&solo}) addAndMakeVisible(c);
        name.setText(t?t->getName():"MASTER",dontSendNotification);name.setFont(FontOptions(12.0f,Font::bold));
        fader.setRange(-60,12,.1);fader.setValue(v->getVolumeDb(),dontSendNotification);
        fader.onDragStart=[this] {volume->edit.getUndoManager().beginNewTransaction("Mixer fader");};
        fader.onValueChange=[this] {volume->setVolumeDb((float)fader.getValue());};
        pan.setRange(-1,1,.01);pan.setValue(v->getPan(),dontSendNotification);pan.onValueChange=[this] {volume->setPan((float)pan.getValue());};
        pan.setTooltip("Track pan");
        select.onClick=std::move(selected);select.setEnabled(t!=nullptr);options.onClick=std::move(menu);options.setVisible(t!=nullptr);
        mute.setEnabled(t!=nullptr);solo.setEnabled(t!=nullptr);
        mute.onClick=[this] {track->setMute(mute.getToggleState());};solo.onClick=[this] {track->setSolo(solo.getToggleState());};
        if(track) {mute.setToggleState(track->isMuted(false),dontSendNotification);solo.setToggleState(track->isSolo(false),dontSendNotification);}
        if(meter) meter->measurer.addClient(meterClient);
    }
    ~ChannelStrip() override {if(meter) meter->measurer.removeClient(meterClient);}
    void updateMeter(float master) {
        level=meter?meterClient.getAndClearAudioLevel(0).dB:track?-100.0f:master;
        repaint(76,99,15,80);
        if(!fader.isMouseButtonDown()) fader.setValue(volume->getVolumeDb(),dontSendNotification);
        if(!pan.isMouseButtonDown()) pan.setValue(volume->getPan(),dontSendNotification);
    }
    void paint(Graphics& g) override {
        auto card=getLocalBounds().toFloat().reduced(.5f);
        g.setColour(panel);g.fillRoundedRectangle(card,6.0f);
        g.setColour(border);g.drawRoundedRectangle(card,6.0f,1.0f);
        g.setColour(stripColour);g.fillRoundedRectangle(6.0f,6.0f,getWidth()-12.0f,3.0f,1.5f);

        g.setFont(9.0f);g.setColour(ink.withAlpha(.54f));
        g.drawText("L",24,72,12,16,Justification::centred);
        g.drawText("R",64,72,12,16,Justification::centred);
        const int marks[] {0,-12,-24,-36,-60};
        for(int db:marks) {
            const int y=100-db*78/60;
            g.drawText(String(db),7,y-5,23,11,Justification::centredRight);
            g.drawHorizontalLine(y,32,36);
        }

        g.setColour(recessed);g.fillRoundedRectangle(77.0f,100.0f,12.0f,78.0f,2.0f);
        auto h=78.0f*jlimit(0.0f,1.0f,(level+60)/60);
        if(h>0) {
            g.setColour(level>0?Colours::salmon:accent);
            g.fillRoundedRectangle(79.0f,178.0f-h,8.0f,h,1.0f);
        }
    }
    void resized() override {
        name.setBounds(5,11,65,21);options.setBounds(73,12,24,20);
        select.setBounds(5,35,90,22);pan.setBounds(34,58,32,38);
        fader.setBounds(30,95,44,106);
        mute.setBounds(4,204,45,24);solo.setBounds(51,204,45,24);
    }
};

class Mixer : public Component {
    Session& s;
    Viewport view;
    Component channels;
    OwnedArray<ChannelStrip> strips;
public:
    std::function<void()> selected;
    std::function<void()> contextMenu;
    explicit Mixer(Session& session):s(session) {addAndMakeVisible(view);view.setViewedComponent(&channels,false);view.setScrollBarsShown(false,true);}
    void clear() {strips.clear();}
    void rebuild() {
        strips.clear();
        auto tracks=te::getAudioTracks(*s.edit);
        for(int i=0;i<tracks.size();++i) {
            auto* t=tracks[i];
            auto* strip=strips.add(new ChannelStrip(t,t->getVolumePlugin(),t->getLevelMeterPlugin(),channelColour(i),[this,i] {s.selectedTrack=i;if(selected) selected();},[this,i] {s.selectedTrack=i;if(selected) selected();if(contextMenu) contextMenu();}));
            channels.addAndMakeVisible(strip);
        }
        auto* master=strips.add(new ChannelStrip(nullptr,s.edit->getMasterVolumePlugin(),nullptr,ink,[] {}));channels.addAndMakeVisible(master);
        resized();
    }
    void updateMeters(float master) {if(isShowing()) for(auto* strip:strips) if(strip->getBounds().intersects(view.getViewArea())) strip->updateMeter(master);}
    void resized() override {
        view.setBounds(getLocalBounds().reduced(8));channels.setSize(jmax(view.getWidth(),strips.size()*106),232);
        for(int i=0;i<strips.size();++i) strips[i]->setBounds(i*106,0,102,232);
    }
};
