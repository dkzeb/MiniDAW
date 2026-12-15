#pragma once

class MidiControllerLane : public Component, private ValueTree::Listener {
    te::MidiClip& clip;
    ComboBox controller;
    Label instructions {{},"Click to set a value. Right-click a point to remove it."};
    Rectangle<int> graph() const { return getLocalBounds().withTrimmedTop(36).reduced(12); }
    int type() const { return controller.getSelectedId()-1; }
    double start() const { return clip.getContentBeatAtTime(clip.getPosition().getStart()).inBeats(); }
    double span() const {
        return jmax(.001,clip.getContentBeatAtTime(clip.getPosition().getEnd()).inBeats()-start());
    }
    void valueTreePropertyChanged(ValueTree&,const Identifier&) override { repaint(); }
    void valueTreeChildAdded(ValueTree&,ValueTree&) override { repaint(); }
    void valueTreeChildRemoved(ValueTree&,ValueTree&,int) override { repaint(); }
public:
    explicit MidiControllerLane(te::MidiClip& midi): clip(midi) {
        for(int i=0;i<128;++i) controller.addItem("CC "+String(i),i+1);
        controller.setSelectedId(2,dontSendNotification);
        controller.onChange=[this] {repaint();};
        addAndMakeVisible(controller);addAndMakeVisible(instructions);
        clip.state.addListener(this);
    }
    ~MidiControllerLane() override { clip.state.removeListener(this); }
    void resized() override {
        controller.setBounds(12,4,110,24);
        instructions.setBounds(130,4,jmax(0,getWidth()-142),24);
    }
    void paint(Graphics& g) override {
        auto area=graph();g.setColour(panel);g.fillRect(area);
        g.setColour(border);
        for(int i=0;i<5;++i) g.drawHorizontalLine(area.getY()+i*area.getHeight()/4,(float)area.getX(),(float)area.getRight());
        const auto first=start(),length=span();
        g.setColour(accent);
        for(auto* event:clip.getSequence().getControllerEvents()) {
            if(event->getType()!=type()) continue;
            const auto frac=(event->getBeatPosition().inBeats()-first)/length;
            if(frac<0.0 || frac>=1.0) continue;
            const float x=(float)(area.getX()+frac*area.getWidth());
            const float y=(float)(area.getBottom()-area.getHeight()*(event->getControllerValue()>>7)/127.0);
            g.drawVerticalLine(roundToInt(x),y,(float)area.getBottom());
            g.fillEllipse(x-3.0f,y-3.0f,6.0f,6.0f);
        }
    }
    void mouseDown(const MouseEvent& e) override {
        auto area=graph();
        if(!area.contains(e.getPosition()) || type()<0) return;
        auto& events=clip.getSequence();
        auto& undo=clip.edit.getUndoManager();
        const auto first=start(),length=span();
        const auto clicked=first+length*(e.x-area.getX())/area.getWidth();
        const auto beat=jlimit(first,first+length-.000001,std::round(clicked*4.0)/4.0);
        if(e.mods.isPopupMenu()) {
            te::MidiControllerEvent* nearest=nullptr;
            double distance=length*7.0/area.getWidth();
            for(auto* event:events.getControllerEvents()) {
                const auto delta=std::abs(event->getBeatPosition().inBeats()-clicked);
                if(event->getType()==type() && delta<distance) {nearest=event;distance=delta;}
            }
            if(nearest) {undo.beginNewTransaction("Delete MIDI controller");events.removeControllerEvent(*nearest,&undo);}
            return;
        }
        undo.beginNewTransaction("Set MIDI controller");
        const int value=jlimit(0,127,roundToInt(127.0*(area.getBottom()-1-e.y)/jmax(1,area.getHeight()-1)))<<7;
        if(auto* existing=events.getControllerEventAt(bp(beat),type());existing && existing->getBeatPosition()==bp(beat)) existing->setControllerValue(value,&undo);
        else events.addControllerEvent(bp(beat),type(),value,&undo);
    }
};
