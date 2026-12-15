#pragma once

class TransportDisplay : public Component {
    Session& s;
public:
    explicit TransportDisplay(Session& session):s(session) {}
    void paint(Graphics& g) override {
        auto seconds=jmax(0.0,s.edit->getTransport().getPosition().inSeconds());
        auto millis=(int64)std::floor(seconds*1000.0);
        auto time=String::formatted("%d:%02d:%02d.%03d",(int)(millis/3600000),
            (int)(millis/60000%60),(int)(millis/1000%60),(int)(millis%1000));
        auto musical=s.edit->tempoSequence.toBarsAndBeats(tp(seconds));
        auto bars=String::formatted("%d.%d.%d",musical.bars+1,musical.getWholeBeats()+1,
            jlimit(0,959,(int)std::floor(musical.getFractionalBeats().inBeats()*960)));
        auto r=getLocalBounds().toFloat().reduced(.5f);
        g.setColour(recessed);g.fillRoundedRectangle(r,6.0f);
        g.setColour(border);g.drawRoundedRectangle(r,6.0f,1.0f);
        g.setColour(ink);g.setFont(FontOptions(Font::getDefaultMonospacedFontName(),20.0f,Font::bold));
        g.drawText(bars,0,4,getWidth(),24,Justification::centred);
        g.setColour(ink.withAlpha(.55f));g.setFont(FontOptions(Font::getDefaultMonospacedFontName(),11.0f,Font::plain));
        g.drawText(time,0,26,getWidth(),16,Justification::centred);
    }
};
