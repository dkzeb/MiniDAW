#pragma once

// A live view of the Edit's existing UndoManager. No second command stack.
class HistoryPanel : public Component, private ListBoxModel, private ChangeListener {
    UndoManager& manager;
    std::function<void(int,bool)> travel;
    ListBox list {"Project history",this};
    Label hint {{},"Double-click an entry to undo/redo through it. History lasts for this open session."};
    StringArray undoNames, redoNames;
public:
    HistoryPanel(UndoManager& um,std::function<void(int,bool)> callback):manager(um),travel(std::move(callback)) {
        addAndMakeVisible(list);addAndMakeVisible(hint);list.setRowHeight(29);
        manager.addChangeListener(this);reload();setSize(620,450);
    }
    ~HistoryPanel() override {manager.removeChangeListener(this);list.setModel(nullptr);}
    void resized() override {hint.setBounds(8,4,getWidth()-16,42);list.setBounds(8,50,getWidth()-16,getHeight()-58);}
private:
    int getNumRows() override {return undoNames.size()+redoNames.size()+2;}
    void paintListBoxItem(int row,Graphics& g,int width,int height,bool selected) override {
        g.fillAll(selected?Colour(0xff304c58):panel);g.setColour(ink);g.setFont(13.0f);
        String text;
        if(row==0) text="UNDO  /  newest first";
        else if(row<=undoNames.size()) text=String(row)+".  "+(undoNames[row-1].isEmpty()?"Project property change":undoNames[row-1]);
        else if(row==undoNames.size()+1) text="REDO  /  next first";
        else {int i=row-undoNames.size()-2;text=String(i+1)+".  "+(redoNames[i].isEmpty()?"Project property change":redoNames[i]);}
        g.drawText(text,8,0,width-16,height,Justification::centredLeft);
    }
    void listBoxItemDoubleClicked(int row,const MouseEvent&) override {
        if(row>0 && row<=undoNames.size()) travel(row,false);
        else if(row>undoNames.size()+1) travel(row-undoNames.size()-1,true);
        reload();
    }
    void changeListenerCallback(ChangeBroadcaster*) override {reload();}
    void reload() {undoNames=manager.getUndoDescriptions();redoNames=manager.getRedoDescriptions();list.updateContent();list.repaint();}
};
class HistoryWindow : public DocumentWindow {
public:
    explicit HistoryWindow(HistoryPanel* content):DocumentWindow("MiniDAW / Edit history",panel,closeButton) {
        setUsingNativeTitleBar(true);setContentOwned(content,true);setResizable(true,false);centreWithSize(640,500);setVisible(true);
    }
    void closeButtonPressed() override {setVisible(false);}
};
