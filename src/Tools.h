#pragma once

// Shared editing tools for the playlist and the piano roll.
enum EditTool {toolSelect=0,toolPen=1,toolBrush=2,toolCut=3};

inline void drawVectorIcon(Graphics& g,Rectangle<float> r,const String& id,Colour col) {
    g.setColour(col);
    float cx=r.getCentreX(), cy=r.getCentreY();
    if(id=="Select") {
        Path p;p.startNewSubPath(cx-4,cy-6);p.lineTo(cx-4,cy+5);p.lineTo(cx-1,cy+2);p.lineTo(cx+2,cy+6);p.lineTo(cx+4,cy+5);p.lineTo(cx+1,cy+1);p.lineTo(cx+5,cy+1);p.closeSubPath();
        g.fillPath(p);
    } else if(id=="Pen") {
        g.drawLine(cx-4,cy+4,cx+4,cy-4,2.0f);
        Path tip;tip.addTriangle(cx-5,cy+5,cx-4,cy+2,cx-2,cy+4);g.fillPath(tip);
    } else if(id=="Brush") {
        g.drawLine(cx-4,cy+4,cx+1,cy-1,2.0f);
        g.fillEllipse(cx,cy-5,5,5);
    } else if(id=="Cut") {
        g.drawEllipse(cx-6,cy+1,4,4,1.4f);g.drawEllipse(cx+2,cy+1,4,4,1.4f);
        g.drawLine(cx-3,cy+2,cx+3,cy-5,1.5f);g.drawLine(cx+3,cy+2,cx-3,cy-5,1.5f);
    } else if(id=="Undo" || id=="Redo") {
        float dir=id=="Undo"?-1.0f:1.0f;
        Path p;p.addCentredArc(cx,cy+1,5,4,0,dir<0?-1.6f:0.3f,dir<0?1.3f:2.4f,true);
        g.strokePath(p,PathStrokeType(1.6f));
        Path a;a.addTriangle(cx+dir*5,cy-2,cx+dir*2,cy-5,cx+dir*2,cy+1);g.fillPath(a);
    } else if(id=="Rewind") {
        g.fillRect(cx-5,cy-5,2.0f,10.0f);
        Path p;p.addTriangle(cx-2,cy,cx+5,cy-5,cx+5,cy+5);g.fillPath(p);
    } else if(id=="Stop") {
        g.fillRoundedRectangle(cx-4.5f,cy-4.5f,9.0f,9.0f,1.5f);
    } else if(id=="Play") {
        Path p;p.addTriangle(cx-4,cy-5.5f,cx-4,cy+5.5f,cx+5.5f,cy);g.fillPath(p);
    } else if(id=="Rec") {
        g.fillEllipse(cx-5.5f,cy-5.5f,11.0f,11.0f);
    } else if(id=="Loop") {
        g.drawRoundedRectangle(cx-6,cy-4,12,8,3.5f,1.6f);
        Path a;a.addTriangle(cx+6,cy,cx+3,cy-3,cx+3,cy+3);g.fillPath(a);
    } else if(id=="Click") {
        Path t;t.startNewSubPath(cx-5,cy+5);t.lineTo(cx+5,cy+5);t.lineTo(cx+2,cy-5);t.lineTo(cx-2,cy-5);t.closeSubPath();
        g.strokePath(t,PathStrokeType(1.4f));
        g.drawLine(cx,cy+4,cx+4,cy-4,1.6f);
    } else if(id=="Link") {
        g.drawRoundedRectangle(cx-6,cy-3,7,6,3.0f,1.5f);
        g.drawRoundedRectangle(cx-1,cy-3,7,6,3.0f,1.5f);
    } else if(id=="Settings") {
        g.drawEllipse(cx-4.5f,cy-4.5f,9,9,2.0f);
        for(int i=0;i<6;++i) {
            float a=i*MathConstants<float>::pi/3.0f;
            g.drawLine(cx+std::cos(a)*4.5f,cy+std::sin(a)*4.5f,cx+std::cos(a)*6.8f,cy+std::sin(a)*6.8f,2.0f);
        }
    } else if(id=="Playlist") {
        g.fillRoundedRectangle(cx-6.5f,cy-5.0f,8.0f,2.5f,1.0f);
        g.fillRoundedRectangle(cx-2.5f,cy-1.2f,9.0f,2.5f,1.0f);
        g.fillRoundedRectangle(cx-6.5f,cy+2.5f,11.0f,2.5f,1.0f);
    } else if(id=="Piano") {
        g.drawRoundedRectangle(cx-6.5f,cy-5.0f,13.0f,10.0f,1.5f,1.4f);
        g.drawLine(cx-2.2f,cy-5.0f,cx-2.2f,cy+5.0f,1.1f);
        g.drawLine(cx+2.2f,cy-5.0f,cx+2.2f,cy+5.0f,1.1f);
        g.fillRect(cx-3.4f,cy-5.0f,2.4f,5.5f);
        g.fillRect(cx+1.0f,cy-5.0f,2.4f,5.5f);
    } else if(id=="Mixer") {
        for(int i=-1;i<=1;++i) {
            float x=cx+i*4.5f;
            g.drawLine(x,cy-5.5f,x,cy+5.5f,1.4f);
            float ky=cy+(i==0?-2.0f:i<0?2.0f:0.0f);
            g.fillRoundedRectangle(x-2.0f,ky-1.5f,4.0f,3.0f,1.0f);
        }
    } else if(id=="Browser") {
        Path p;p.startNewSubPath(cx-6.5f,cy-4.5f);p.lineTo(cx-1.5f,cy-4.5f);p.lineTo(cx,cy-2.5f);p.lineTo(cx+6.5f,cy-2.5f);p.lineTo(cx+6.5f,cy+5.0f);p.lineTo(cx-6.5f,cy+5.0f);p.closeSubPath();
        g.strokePath(p,PathStrokeType(1.4f));
    } else if(id=="Rack") {
        g.drawRoundedRectangle(cx-6.5f,cy-5.0f,13.0f,4.2f,1.2f,1.3f);
        g.drawRoundedRectangle(cx-6.5f,cy+0.8f,13.0f,4.2f,1.2f,1.3f);
        g.fillEllipse(cx+2.5f,cy-3.8f,2.0f,2.0f);
        g.fillEllipse(cx+2.5f,cy+2.0f,2.0f,2.0f);
    }
}

class ToolSwitch : public Component {
    int& tool;
    OwnedArray<TextButton> buttons;
public:
    std::function<void()> changed;
    explicit ToolSwitch(int& shared):tool(shared) {
        const char* names[]={"Select","Pen","Brush","Cut"};
        const char* tips[]={"Select / box-select (V, or Ctrl+drag in any tool)","Pen: insert (P, Ctrl+drag = box select)","Brush: paint repeated (B, Ctrl+drag = box select)","Cut: split at click (C, Ctrl+drag = box select)"};
        for(int i=0;i<4;++i) {
            auto* b=buttons.add(new TextButton(names[i]));addAndMakeVisible(b);b->setTooltip(tips[i]);
            b->setClickingTogglesState(true);b->setRadioGroupId(7001);
            b->setConnectedEdges((i>0?Button::ConnectedOnLeft:0)|(i<3?Button::ConnectedOnRight:0));
            b->onClick=[this,i] {tool=i;if(changed) changed();};
        }
        sync();
    }
    void sync() {for(int i=0;i<buttons.size();++i) buttons[i]->setToggleState(i==tool,dontSendNotification);}
    void paintOverChildren(Graphics& g) override {
        const char* names[]={"Select","Pen","Brush","Cut"};
        for(int i=0;i<4;++i) {
            auto b=buttons[i]->getBounds().toFloat();
            drawVectorIcon(g,b,names[i],i==tool?Colours::white:Colour(0xffdce7ed));
        }
    }
    void resized() override {int w=getWidth()/4;for(int i=0;i<4;++i) {buttons[i]->setBounds(i*w,0,w,getHeight());buttons[i]->setButtonText({});}}
};

// Scrollbar whose thumb ends act as draggable zoom handles.
class ZoomScrollBar : public Component {
    bool vertical;
    double viewStart=0,viewSpan=1,totalSpan=1,minSpan=0.1;
    int dragMode=0,downPos=0; // 1 pan, 2 start handle, 3 end handle
    double origStart=0,origSpan=1;
    bool hovered=false;
    std::pair<int,int> thumbBounds() const {
        int len=jmax(1,vertical?getHeight():getWidth());
        double total=jmax(totalSpan,viewStart+viewSpan,minSpan);
        double s=jlimit(0.0,1.0,viewStart/total),e=jlimit(s,1.0,(viewStart+viewSpan)/total);
        int p0=roundToInt(s*len),p1=jmax(p0+20,roundToInt(e*len));
        if(p1>len) {p0=jmax(0,len-(p1-p0));p1=len;}
        return {p0,p1};
    }
    int hitZone(int pos) const {
        auto [p0,p1]=thumbBounds();
        if(pos<p0 || pos>p1) return 0;
        if(pos<p0+7) return 2;
        if(pos>p1-7) return 3;
        return 1;
    }
public:
    std::function<void(double start,double span)> onChange;
    std::function<void()> onReset;
    explicit ZoomScrollBar(bool isVertical):vertical(isVertical) {}
    void setRange(double total,double start,double span,double minVisible) {
        totalSpan=jmax(total,minVisible);viewStart=jmax(0.0,start);viewSpan=jmax(minVisible,span);minSpan=jmax(1e-4,minVisible);
        repaint();
    }
    void paint(Graphics& g) override {
        g.fillAll(Colour(0xff141d23));
        auto [p0,p1]=thumbBounds();
        Rectangle<float> r=vertical?Rectangle<float>(2,(float)p0,(float)getWidth()-4,(float)(p1-p0))
                                   :Rectangle<float>((float)p0,2,(float)(p1-p0),(float)getHeight()-4);
        g.setColour(Colour(dragMode||hovered?0xff496374:0xff354a57));
        g.fillRoundedRectangle(r,4);
        g.setColour(Colour(0xff6b8da3));
        if(vertical) {
            g.fillRoundedRectangle(r.withHeight(6),3);
            g.fillRoundedRectangle(r.withTop(r.getBottom()-6),3);
            g.setColour(Colours::white.withAlpha(.65f));
            g.fillRect(r.getCentreX()-3,r.getY()+2.5f,6.0f,1.0f);
            g.fillRect(r.getCentreX()-3,r.getBottom()-3.5f,6.0f,1.0f);
        } else {
            g.fillRoundedRectangle(r.withWidth(6),3);
            g.fillRoundedRectangle(r.withLeft(r.getRight()-6),3);
            g.setColour(Colours::white.withAlpha(.65f));
            g.fillRect(r.getX()+2.5f,r.getCentreY()-3,1.0f,6.0f);
            g.fillRect(r.getRight()-3.5f,r.getCentreY()-3,1.0f,6.0f);
        }
    }
    void mouseMove(const MouseEvent& e) override {
        hovered=true;int z=hitZone(vertical?e.y:e.x);
        setMouseCursor(z>=2?(vertical?MouseCursor::UpDownResizeCursor:MouseCursor::LeftRightResizeCursor):MouseCursor::NormalCursor);
        repaint();
    }
    void mouseExit(const MouseEvent&) override {hovered=false;setMouseCursor(MouseCursor::NormalCursor);repaint();}
    void mouseDown(const MouseEvent& e) override {
        int pos=vertical?e.y:e.x;downPos=pos;
        dragMode=hitZone(pos);
        if(dragMode==0) {
            int len=jmax(1,vertical?getHeight():getWidth());
            double total=jmax(totalSpan,viewStart+viewSpan,minSpan);
            double center=pos/(double)len*total;
            double newStart=jlimit(0.0,jmax(0.0,total-viewSpan),center-viewSpan*.5);
            viewStart=newStart;origStart=newStart;origSpan=viewSpan;dragMode=1;
            if(onChange) onChange(viewStart,viewSpan);
            repaint();return;
        }
        origStart=viewStart;origSpan=viewSpan;repaint();
    }
    void mouseDrag(const MouseEvent& e) override {
        if(!dragMode) return;
        int pos=vertical?e.y:e.x;
        int len=jmax(1,vertical?getHeight():getWidth());
        double total=jmax(totalSpan,origStart+origSpan,minSpan);
        double delta=(pos-downPos)*total/len;
        double newStart=origStart,newSpan=origSpan;
        if(dragMode==1) {
            newStart=jlimit(0.0,jmax(0.0,total-origSpan),origStart+delta);
        } else if(dragMode==2) {
            double origEnd=origStart+origSpan;
            newStart=jlimit(0.0,origEnd-minSpan,origStart+delta);
            newSpan=jmax(minSpan,origEnd-newStart);
        } else {
            newSpan=jlimit(minSpan,jmax(minSpan,total-origStart),origSpan+delta);
        }
        viewStart=newStart;viewSpan=newSpan;
        if(onChange) onChange(viewStart,viewSpan);
        repaint();
    }
    void mouseUp(const MouseEvent&) override {dragMode=0;repaint();}
    void mouseDoubleClick(const MouseEvent&) override {if(onReset) onReset();}
};
