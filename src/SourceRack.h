#pragma once

class SourceRack : public Component, private ListBoxModel {
    Session& s;
    ListBox list {"Sources",this};
    TextButton instrument {"+ Instrument"},audio {"+ Audio source"},bus {"+ Mixer bus"};
public:
    std::function<void(int)> selected,editInstrument;
    std::function<void()> changed;
    explicit SourceRack(Session& session):s(session) {
        for(auto* c:std::initializer_list<Component*>{&list,&instrument,&audio,&bus}) addAndMakeVisible(c);
        list.setRowHeight(58);
        instrument.onClick=[this] {s.edit->getUndoManager().beginNewTransaction("Add instrument source");s.addTrack(true);if(changed) changed();refresh();};
        audio.onClick=[this] {s.edit->getUndoManager().beginNewTransaction("Add audio source");s.addTrack(false);if(changed) changed();refresh();};
        bus.onClick=[this] {s.edit->getUndoManager().beginNewTransaction("Add mixer bus");s.addBus();if(changed) changed();refresh();};
        setSize(600,380);
    }
    ~SourceRack() override {list.setModel(nullptr);}
    void refresh() {list.updateContent();list.repaint();}
    void paint(Graphics& g) override {
        g.fillAll(bg);g.setColour(ink.withAlpha(.6f));g.setFont(11.0f);
        g.drawText("Select a source for new MIDI/audio clips. Double-click an instrument to open its editor.",12,4,getWidth()-24,29,Justification::centredLeft);
    }
    void resized() override {instrument.setBounds(12,40,130,28);audio.setBounds(150,40,140,28);bus.setBounds(298,40,130,28);list.setBounds(10,80,getWidth()-20,getHeight()-90);}
private:
    int getNumRows() override {return te::getAudioTracks(*s.edit).size();}
    void paintListBoxItem(int index,Graphics& g,int width,int height,bool highlighted) override {
        auto tracks=te::getAudioTracks(*s.edit);if(!isPositiveAndBelow(index,tracks.size())) return;
        auto* track=tracks[index];bool synth=false;for(auto* p:track->pluginList.getPlugins()) synth|=p->isSynth();
        g.fillAll(highlighted?Colour(0xff304c58):panel);g.setColour(synth?Colour(0xff7fb7e7):track->state["minidawRole"].toString()=="bus"?Colour(0xffdbaa70):accent);
        g.setFont(13.0f);g.drawText(String(index+1).paddedLeft('0',2)+"  "+track->getName(),10,3,width-20,25,Justification::centredLeft);
        g.setColour(ink.withAlpha(.6f));g.setFont(11.0f);
        g.drawText((synth?"Instrument":track->state["minidawRole"].toString()=="bus"?"Mixer bus":"Audio source")+String("  →  ")+track->getOutput().getOutputName(),10,29,width-20,height-30,Justification::centredLeft);
    }
    void selectedRowsChanged(int index) override {if(index>=0 && selected) selected(index);}
    void listBoxItemDoubleClicked(int index,const MouseEvent&) override {if(editInstrument) editInstrument(index);}
};
