#pragma once

#include "core/EditTool.h"
#include "core/TimeUtils.h"
#include "engine/Session.h"
#include "ui/theme/Theme.h"
#include "ui/theme/Widgets.h"

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <cmath>
#include <functional>
#include <memory>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace minidaw {

class Timeline : public juce::Component, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget, private juce::ChangeListener {
    Session& s;
    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache cache {32};
    struct Thumb {juce::File file;std::unique_ptr<juce::AudioThumbnail> thumbnail;};
    std::vector<Thumb> thumbs;
    double dragX=0,dragY=0,originalStart=0,originalLength=0,originalOffset=0,originalSpeed=1.0,originalNumBeats=0.0,originalFade=0.0;
    double loopDragAnchor=0.0, loopOrigStart=0.0, loopOrigEnd=0.0;
    bool loopDragMoved=false;
    bool shiftDuplicateArmed=false, shiftToggleOnClick=false;
    te::Clip* shiftClickClip=nullptr;
    juce::ValueTree shiftClickAuto;
    struct CopiedMedia { te::ClipCopy copy; te::EditItemID trackID; double relStart=0.0; int relLane=0; };
    struct CopiedAuto { juce::ValueTree state; double relStart=0.0; int relLane=0; };
    std::vector<CopiedMedia> clipboardMedia;
    std::vector<CopiedAuto> clipboardAutos;
    float originalGainDB=0.0f;
    te::ClipPosition original;
    int dragMode=0; // 1 move, 2 trim start, 3 trim end, 4 box select, 5 brush, 6 fade in, 7 fade out, 8 clip gain, 9 pan, 10 loop in, 11 loop out, 12 loop move, 13 loop draw
    te::EditItemID hoveredClipID;
    int originLane=0,lastBrushStep=-1,lastBrushLane=-1;
    double brushStep=1.0;
    te::Clip::Ptr brushClip;
    juce::ValueTree brushAuto;
    juce::Point<int> boxOrigin;
    juce::Rectangle<int> selectBox;
    std::vector<std::tuple<te::Clip*,double,int>> dragClips;
    std::vector<std::tuple<juce::ValueTree,double,int>> dragAutos;
    ZoomScrollBar hScroll {false}, vScroll {true};
    bool syncingScroll=false;
    juce::Rectangle<int> mediaViewportBounds() const {
        const int sb=14;
        return { header, ruler, juce::jmax(0, getWidth()-header-sb), juce::jmax(0, getHeight()-ruler-sb) };
    }
public:
    static int visibleClipCenterX(juce::Rectangle<int> clipRect, juce::Rectangle<int> viewport) {
        auto vis=clipRect.getIntersection(viewport);
        return vis.isEmpty() ? clipRect.getCentreX() : vis.getCentreX();
    }
    static double effectiveSpeedRatio(const te::AudioClipBase& clip, double bpm, double fallbackSourceLen = 0.0) {
        double sourceLen = clip.getSourceLength().inSeconds();
        if (sourceLen <= 0.0) sourceLen = fallbackSourceLen;
        if (clip.getAutoTempo() && sourceLen > 0.0 && bpm > 0.0) {
            const double numBeats = clip.getLoopInfo().getNumBeats();
            if (numBeats > 0.0) {
                const double effDur = numBeats * 60.0 / bpm;
                if (effDur > 1e-4) return juce::jlimit(0.01, 32.0, sourceLen / effDur);
            }
        }
        return juce::jlimit(0.01, 32.0, clip.getSpeedRatio());
    }
    static te::TimeRange makeLoopRange(double anchorSec, double currentSec, double minLength = 0.05) {
        const double a = juce::jmax(0.0, anchorSec);
        const double b = juce::jmax(0.0, currentSec);
        const double lo = juce::jmin(a, b);
        const double hi = juce::jmax(lo + minLength, juce::jmax(a, b));
        return { tp(lo), tp(hi) };
    }
    void setLoopIn(double seconds, bool enableLoop = true) {
        if (!s.edit) return;
        auto& tr = s.edit->getTransport();
        const double inSec = juce::jmax(0.0, seconds);
        double outSec = tr.getLoopRange().getEnd().inSeconds();
        if (outSec <= inSec + 0.05) {
            const auto beatDur = s.edit->tempoSequence.toTime(bp(4)).inSeconds();
            outSec = inSec + juce::jmax(0.5, beatDur);
        }
        tr.setLoopRange({ tp(inSec), tp(outSec) });
        if (enableLoop) tr.looping = true;
        if (changed) changed();
        repaint();
    }
    void setLoopOut(double seconds, bool enableLoop = true) {
        if (!s.edit) return;
        auto& tr = s.edit->getTransport();
        const double outSec = juce::jmax(0.05, seconds);
        double inSec = tr.getLoopRange().getStart().inSeconds();
        if (inSec >= outSec - 0.05) {
            const auto beatDur = s.edit->tempoSequence.toTime(bp(4)).inSeconds();
            inSec = juce::jmax(0.0, outSec - juce::jmax(0.5, beatDur));
            if (inSec >= outSec - 0.05) inSec = 0.0;
        }
        tr.setLoopRange({ tp(inSec), tp(outSec) });
        if (enableLoop) tr.looping = true;
        if (changed) changed();
        repaint();
    }
    void toggleLoop() {
        if (!s.edit) return;
        auto& tr = s.edit->getTransport();
        tr.looping = !tr.looping;
        if (changed) changed();
        repaint();
    }
    juce::ReferenceCountedArray<te::Clip> effectiveSelectedClips() const {
        juce::ReferenceCountedArray<te::Clip> out;
        if (!s.edit) return out;
        for (auto* c : selectedClips)
            if (c && c->getTrack() != nullptr && &c->edit == s.edit.get() && !out.contains(c))
                out.add(c);
        if (out.isEmpty() && s.selectedClip != nullptr
            && s.selectedClip->getTrack() != nullptr && &s.selectedClip->edit == s.edit.get())
            out.add(s.selectedClip.get());
        return out;
    }
    juce::Array<juce::ValueTree> effectiveSelectedAutos() const {
        juce::Array<juce::ValueTree> out;
        for (auto a : selectedAutos)
            if (a.isValid()) out.addIfNotAlreadyThere(a);
        if (out.isEmpty() && s.selectedAutomation.isValid())
            out.add(s.selectedAutomation);
        return out;
    }
    int totalSelectedCount() const {
        return effectiveSelectedClips().size() + effectiveSelectedAutos().size();
    }
    void selectAll() {
        if (!s.playlist) return;
        selectedClips.clear();
        selectedAutos.clear();
        s.selectedClip = nullptr;
        s.selectedAutomation = {};
        for (auto* c : s.playlist->mediaClips()) {
            selectedClips.add(c);
            if (!s.selectedClip) s.selectedClip = c;
        }
        for (auto a : s.playlist->automationClips()) {
            selectedAutos.add(a);
            if (!s.selectedAutomation.isValid() && !s.selectedClip) s.selectedAutomation = a;
        }
        if (changed) changed();
        repaint();
    }
    bool hasClipboard() const {
        return !clipboardMedia.empty() || !clipboardAutos.empty();
    }
    bool copySelection() {
        if (!s.playlist) return false;
        auto clips = effectiveSelectedClips();
        auto autos = effectiveSelectedAutos();
        if (clips.isEmpty() && autos.isEmpty()) return false;
        double minTime = 1e18;
        int minLane = 1000000;
        for (auto* c : clips) {
            minTime = juce::jmin(minTime, c->getPosition().getStart().inSeconds());
            minLane = juce::jmin(minLane, s.playlist->laneOf(*c));
        }
        for (auto a : autos) {
            minTime = juce::jmin(minTime, (double)a["start"]);
            minLane = juce::jmin(minLane, juce::jmax(0, s.playlist->laneIndex(a["lane"].toString())));
        }
        clipboardMedia.clear();
        clipboardAutos.clear();
        for (auto* c : clips) {
            if (auto* owner = s.playlist->source(*c)) {
                clipboardMedia.push_back({
                    te::ClipCopy::fromClip(*c),
                    owner->itemID,
                    c->getPosition().getStart().inSeconds() - minTime,
                    s.playlist->laneOf(*c) - minLane
                });
            }
        }
        for (auto a : autos) {
            clipboardAutos.push_back({
                a.createCopy(),
                (double)a["start"] - minTime,
                juce::jmax(0, s.playlist->laneIndex(a["lane"].toString())) - minLane
            });
        }
        return hasClipboard();
    }
    bool pasteAt(double targetTime, int targetLane) {
        if (!s.playlist || !s.edit || !hasClipboard()) return false;
        s.edit->getUndoManager().beginNewTransaction("Paste playlist clip(s)");
        selectedClips.clear();
        selectedAutos.clear();
        s.selectedClip = nullptr;
        s.selectedAutomation = {};
        auto tracks = te::getAudioTracks(*s.edit);
        for (const auto& item : clipboardMedia) {
            te::AudioTrack* owner = nullptr;
            for (auto* t : tracks)
                if (t->itemID == item.trackID) { owner = t; break; }
            if (!owner) owner = s.track();
            if (!owner) continue;
            const int destLane = juce::jmax(0, targetLane + item.relLane);
            while (destLane >= s.playlist->numLanes()) s.playlist->addLane({}, s.playlist->undo());
            auto freshCopy = item.copy;
            freshCopy = freshCopy.withNewItemID(*s.edit);
            if (te::Clip::Ptr inserted = te::insertClipCopy(*owner, freshCopy)) {
                inserted->setStart(tp(juce::jmax(0.0, targetTime + item.relStart)), false, true);
                s.playlist->assign(*inserted, destLane, s.playlist->undo());
                selectedClips.add(inserted.get());
                if (!s.selectedClip) s.selectedClip = inserted;
            }
        }
        for (const auto& item : clipboardAutos) {
            const int destLane = juce::jmax(0, targetLane + item.relLane);
            while (destLane >= s.playlist->numLanes()) s.playlist->addLane({}, s.playlist->undo());
            auto inserted = s.playlist->duplicateAutomation(item.state, juce::jmax(0.0, targetTime + item.relStart), destLane);
            if (inserted.isValid()) {
                selectedAutos.add(inserted);
                if (!s.selectedAutomation.isValid() && !s.selectedClip) s.selectedAutomation = inserted;
            }
        }
        s.playlist->applyLaneMutes();
        s.playlist->compileAutomation();
        if (changed) changed();
        repaint();
        return !selectedClips.isEmpty() || !selectedAutos.isEmpty();
    }
    bool duplicateSelection() {
        if (!s.playlist || !s.edit) return false;
        auto clips = effectiveSelectedClips();
        auto autos = effectiveSelectedAutos();
        if (clips.isEmpty() && autos.isEmpty()) return false;
        double minStart = 1e18, maxEnd = 0.0;
        for (auto* c : clips) {
            minStart = juce::jmin(minStart, c->getPosition().getStart().inSeconds());
            maxEnd = juce::jmax(maxEnd, c->getPosition().getEnd().inSeconds());
        }
        for (auto a : autos) {
            const double st = a["start"];
            minStart = juce::jmin(minStart, st);
            maxEnd = juce::jmax(maxEnd, st + (double)a["length"]);
        }
        const double shift = juce::jmax(0.05, maxEnd - minStart);
        s.edit->getUndoManager().beginNewTransaction("Duplicate playlist clip(s)");
        selectedClips.clear();
        selectedAutos.clear();
        s.selectedClip = nullptr;
        s.selectedAutomation = {};
        for (auto* c : clips) {
            const int lane = s.playlist->laneOf(*c);
            const double newStart = c->getPosition().getStart().inSeconds() + shift;
            if (auto dup = s.playlist->duplicate(*c, newStart, lane)) {
                selectedClips.add(dup.get());
                if (!s.selectedClip) s.selectedClip = dup;
            }
        }
        for (auto a : autos) {
            const int lane = juce::jmax(0, s.playlist->laneIndex(a["lane"].toString()));
            const double newStart = (double)a["start"] + shift;
            auto dup = s.playlist->duplicateAutomation(a, newStart, lane);
            if (dup.isValid()) {
                selectedAutos.add(dup);
                if (!s.selectedAutomation.isValid() && !s.selectedClip) s.selectedAutomation = dup;
            }
        }
        s.playlist->applyLaneMutes();
        s.playlist->compileAutomation();
        if (changed) changed();
        repaint();
        return !selectedClips.isEmpty() || !selectedAutos.isEmpty();
    }
private:
    int hitLoopControl(juce::Point<int> p) const {
        if (!s.edit || p.y < 0 || p.y >= ruler || p.x < header || p.x >= getWidth() - sb) return 0;
        const auto range = s.edit->getTransport().getLoopRange();
        if (range.getLength().inSeconds() <= 0.001) return 0;
        const int x0 = timeToX(range.getStart().inSeconds());
        const int x1 = timeToX(range.getEnd().inSeconds());
        if (p.y <= 22) {
            if (std::abs(p.x - x0) <= 7) return 10;
            if (std::abs(p.x - x1) <= 7) return 11;
        }
        if (p.y <= 15 && p.x > x0 + 7 && p.x < x1 - 7) return 12;
        return 0;
    }
    void showRulerMenu(double clickedSec) {
        if (!s.edit) return;
        juce::PopupMenu menu;
        const bool looping = s.edit->getTransport().looping;
        menu.addSectionHeader("Active Loop Region");
        menu.addItem(1, "Set Loop In here (I)");
        menu.addItem(2, "Set Loop Out here (O)");
        menu.addItem(3, looping ? "Disable Loop (L)" : "Enable Loop (L)", true, looping);
        menu.addItem(4, "Loop selected clip", s.selectedClip != nullptr || s.selectedAutomation.isValid());
        menu.showMenuAsync(juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<Timeline>(this), clickedSec](int id) {
            if (!safe || !safe->s.edit) return;
            if (id == 1) safe->setLoopIn(clickedSec, true);
            else if (id == 2) safe->setLoopOut(clickedSec, true);
            else if (id == 3) safe->toggleLoop();
            else if (id == 4) {
                auto& tr = safe->s.edit->getTransport();
                if (safe->s.selectedClip) tr.setLoopRange(safe->s.selectedClip->getEditTimeRange());
                else if (safe->s.selectedAutomation.isValid()) {
                    auto c = safe->s.selectedAutomation;
                    tr.setLoopRange({ tp(c["start"]), tp((double)c["start"] + (double)c["length"]) });
                }
                tr.looping = true;
                if (safe->changed) safe->changed();
                safe->repaint();
            }
        });
    }
    struct AudioHandles {
        juce::Point<int> fadeIn, fadeOut, gain;
        int fadeInX=0, fadeOutX=0;
        bool valid=false;
    };
    AudioHandles audioHandlesFor(juce::Rectangle<int> r, te::AudioClipBase& audio) const {
        AudioHandles h;
        auto body=r.reduced(4);body.removeFromTop(19);
        if(r.getWidth()<24 || body.getHeight()<12) return h;
        const int fiPx=juce::roundToInt(audio.getFadeIn().inSeconds()*pixelsPerSecond);
        const int foPx=juce::roundToInt(audio.getFadeOut().inSeconds()*pixelsPerSecond);
        h.fadeInX=juce::jlimit(r.getX(),r.getRight(),r.getX()+fiPx);
        h.fadeOutX=juce::jlimit(r.getX(),r.getRight(),r.getRight()-foPx);
        const int topY=body.getY()+5;
        h.fadeIn={ juce::jlimit(r.getX()+6, r.getRight()-6, h.fadeInX), topY };
        h.fadeOut={ juce::jlimit(r.getX()+6, r.getRight()-6, h.fadeOutX), topY };
        const int cx=visibleClipCenterX(r, mediaViewportBounds());
        const float norm=juce::jlimit(0.0f,1.0f,(audio.getGainDB()+24.0f)/48.0f);
        const int gainY=juce::roundToInt(juce::jmap(norm, 0.0f, 1.0f, (float)(body.getBottom()-5), (float)(body.getY()+5)));
        h.gain={ cx, juce::jlimit(body.getY()+5, body.getBottom()-5, gainY) };
        h.valid=true;
        return h;
    }
    int hitAudioHandle(juce::Point<int> p, juce::Rectangle<int> r, te::AudioClipBase& audio) const {
        auto h=audioHandlesFor(r,audio);
        if(!h.valid) return 0;
        if(p.getDistanceSquaredFrom(h.gain)<=49) return 8;
        if(p.getDistanceSquaredFrom(h.fadeIn)<=49) return 6;
        if(p.getDistanceSquaredFrom(h.fadeOut)<=49) return 7;
        return 0;
    }
    struct MeterSlot {
        te::LevelMeasurer* source=nullptr;
        std::unique_ptr<te::LevelMeasurer::Client> client;
        float db=-100.0f;
    };
    std::vector<MeterSlot> meters;
    std::vector<std::pair<double,float>> livePeaks;
    bool wasRecording=false;
    int dropLane=-1;
    double dropTime=-1.0;
    int panStartX=0, panStartY=0;
    double panOrigOffset=0, panOrigScrollY=0;

    float sampleMeter(te::LevelMeasurer* src) {
        if(!src) return -100.0f;
        for(auto& m:meters) if(m.source==src) {
            float db=m.client->getAndClearAudioLevel(0).dB;
            m.db=juce::jmax(db,m.db-4.5f);
            return m.db;
        }
        auto client=std::make_unique<te::LevelMeasurer::Client>();
        src->addClient(*client);
        float db=client->getAndClearAudioLevel(0).dB;
        meters.push_back({src,std::move(client),db});
        return db;
    }
    void clearMeters() {
        for(auto& m:meters) if(m.source && m.client) m.source->removeClient(*m.client);
        meters.clear();livePeaks.clear();wasRecording=false;
    }
    float laneMeterDb(int laneIndex) {
        if(!s.playlist) return -100.0f;
        auto id=s.playlist->laneID(laneIndex);
        float best=-100.0f;
        for(auto* t:te::getAudioTracks(*s.edit)) {
            if(s.playlist->laneIndex(t->state["minidawDefaultLane"].toString())==laneIndex) {
                for(auto* in:s.edit->getAllInputDevices())
                    if(in->isRecordingEnabled(t->itemID)) best=juce::jmax(best,sampleMeter(&in->getInputDevice().levelMeasurer));
            }
            bool onLane=s.playlist->laneIndex(t->state["minidawDefaultLane"].toString())==laneIndex;
            if(!onLane) for(auto* c:t->getClips()) if(s.playlist->laneOf(*c)==laneIndex) {onLane=true;break;}
            if(onLane) if(auto* lm=t->getLevelMeterPlugin()) best=juce::jmax(best,sampleMeter(&lm->measurer));
        }
        return best;
    }

    int visibleLaneCount() const {
        if (!s.playlist) return 0;
        int count = 0;
        for (int i = 0; i < s.playlist->numLanes(); ++i)
            if (!s.playlist->isLaneHidden(i)) ++count;
        return count;
    }
    int laneAtY(int y) const {
        if (!s.playlist) return -1;
        const int visRow = (int)std::floor((y - ruler + scrollY) / rowHeight);
        if (visRow < 0) return -1;
        int cur = 0;
        for (int i = 0; i < s.playlist->numLanes(); ++i) {
            if (s.playlist->isLaneHidden(i)) continue;
            if (cur == visRow) return i;
            ++cur;
        }
        return s.playlist->numLanes();
    }
    int laneY(int lane) const {
        if (!s.playlist) return ruler;
        int visRow = 0;
        for (int i = 0; i < lane && i < s.playlist->numLanes(); ++i)
            if (!s.playlist->isLaneHidden(i)) ++visRow;
        return ruler + visRow * rowHeight - juce::roundToInt(scrollY);
    }
    double maxScrollY() const {
        double total = (double)visibleLaneCount() * rowHeight;
        return juce::jmax(0.0, total - (getHeight() - ruler - sb));
    }
    void syncScrollbars() {
        if(syncingScroll || !s.playlist) return;
        syncingScroll=true;
        int gw=juce::jmax(1,getWidth()-header-sb),gh=juce::jmax(1,getHeight()-ruler-sb);
        double totalSec=60.0;
        for(auto* c:s.playlist->mediaClips()) totalSec=juce::jmax(totalSec,c->getPosition().getEnd().inSeconds()+16.0);
        for(auto a:s.playlist->automationClips()) totalSec=juce::jmax(totalSec,(double)a["start"]+(double)a["length"]+16.0);
        double viewSec=gw/pixelsPerSecond;
        totalSec=juce::jmax(totalSec,offset+viewSec);
        hScroll.setRange(totalSec,offset,viewSec,gw/400.0);

        double totalLanes=juce::jmax(1.0,(double)visibleLaneCount());
        double viewLanes=gh/(double)rowHeight;
        double startLane=scrollY/(double)rowHeight;
        vScroll.setRange(juce::jmax(totalLanes,startLane+viewLanes),startLane,viewLanes,gh/180.0);
        syncingScroll=false;
    }
    void selectSingle(te::Clip* c,juce::ValueTree a) {
        selectedClips.clear();selectedAutos.clear();
        s.selectedClip=c;s.selectedAutomation=a;
        if(c) selectedClips.add(c);
        if(a.isValid()) selectedAutos.add(a);
    }
    te::MidiClip* createMidiClipAt(double start,int lane) {
        s.ensureMidiSource();
        auto* t=s.track();if(!t) return nullptr;
        auto startBeat=s.edit->tempoSequence.toBeats(tp(start));
        auto end=s.edit->tempoSequence.toTime(startBeat+bd(4));
        auto c=t->insertMIDIClip("MIDI clip",{tp(start),end},nullptr);
        if(!c) return nullptr;
        s.playlist->assign(*c,lane,s.playlist->undo());
        return c.get();
    }
    void brushAt(juce::Point<int> p) {
        if(p.x<header || p.y<ruler) return;
        int lane=juce::jlimit(0,s.playlist->numLanes()-1,laneAtY(p.y));
        double stepLen=juce::jmax(.25,brushStep);
        double t=xToTime(p.x);
        int step=juce::jmax(0,(int)std::floor(t/stepLen));
        if(step==lastBrushStep && lane==lastBrushLane) return;
        lastBrushStep=step;lastBrushLane=lane;
        double at=step*stepLen;
        if(brushAuto.isValid()) {
            for(auto a:s.playlist->automationClips()) if(a["lane"].toString()==s.playlist->laneID(lane) && std::abs((double)a["start"]-at)<stepLen*.5) return;
            auto copy=s.playlist->duplicateAutomation(brushAuto,at,lane);
            selectSingle(nullptr,copy);
        } else if(brushClip) {
            for(auto* c:s.playlist->mediaClips()) if(s.playlist->laneOf(*c)==lane && std::abs(c->getPosition().getStart().inSeconds()-at)<stepLen*.5) return;
            auto copy=s.playlist->duplicate(*brushClip,at,lane);
            selectSingle(copy.get(),{});
        } else {
            for(auto* c:s.playlist->mediaClips()) if(s.playlist->laneOf(*c)==lane && std::abs(c->getPosition().getStart().inSeconds()-at)<stepLen*.5) return;
            if(auto* c=createMidiClipAt(at,lane)) {
                c->setLength(td(stepLen),true);
                brushClip=c;selectSingle(c,{});
            }
        }
        s.playlist->applyLaneMutes();s.playlist->compileAutomation();
    }
public:
    static constexpr int header=190,ruler=46,sb=14;
    static constexpr int defaultRowHeight=48;
    int rowHeight=defaultRowHeight;
    double pixelsPerSecond=65,offset=0,scrollY=0;
    bool snap=true, stretch=false;
    int gridDivisions=4;
    juce::ReferenceCountedArray<te::Clip> selectedClips;
    juce::Array<juce::ValueTree> selectedAutos;
    std::function<void()> changed,editMidi,editWave,editAutomation,clipMenu;
    std::function<void(int)> trackCommand;
    std::function<void(const juce::String&,const juce::String&,int,double)> pluginDropped;
    explicit Timeline(Session& session):s(session) {
        formats.registerBasicFormats();
        addAndMakeVisible(hScroll);addAndMakeVisible(vScroll);
        hScroll.onChange=[this](double start,double span) {
            if(syncingScroll) return;
            int gw=juce::jmax(1,getWidth()-header-sb);
            offset=juce::jmax(0.0,start);pixelsPerSecond=juce::jlimit(4.0,400.0,gw/juce::jmax(0.5,span));
            repaint();
        };
        hScroll.onReset=[this] {pixelsPerSecond=65;offset=0;syncScrollbars();repaint();};
        vScroll.onChange=[this](double start,double span) {
            if(syncingScroll) return;
            int gh=juce::jmax(1,getHeight()-ruler-sb);
            rowHeight=juce::jlimit(38,180,juce::roundToInt(gh/juce::jmax(0.5,span)));
            scrollY=juce::jlimit(0.0,maxScrollY(),start*rowHeight);
            repaint();
        };
        vScroll.onReset=[this] {rowHeight=defaultRowHeight;scrollY=0;syncScrollbars();repaint();};
    }
    ~Timeline() override {clearMeters();for(auto& t:thumbs) t.thumbnail->removeChangeListener(this);}
    void resized() override {
        hScroll.setBounds(header,getHeight()-sb,juce::jmax(1,getWidth()-header-sb),sb);
        vScroll.setBounds(getWidth()-sb,ruler,sb,juce::jmax(1,getHeight()-ruler-sb));
        syncScrollbars();
    }
    double xToTime(double x) const {return juce::jmax(0.0,(x-header)/pixelsPerSecond+offset);}
    int timeToX(double seconds) const {return header+juce::roundToInt((seconds-offset)*pixelsPerSecond);}
    double snapped(double v) const {
        if(!snap) return juce::jmax(0.0,v);
        auto beats=s.edit->tempoSequence.toBeats(tp(v)).inBeats();
        return s.edit->tempoSequence.toTime(bp(std::round(beats*gridDivisions)/gridDivisions)).inSeconds();
    }
    juce::Rectangle<int> bounds(double start,double length,int lane) const {
        return {timeToX(start),laneY(lane)+3,juce::jmax(3,juce::roundToInt(length*pixelsPerSecond)),rowHeight-6};
    }
    juce::Rectangle<int> clipBounds(te::Clip& c,int lane) const {return bounds(c.getPosition().getStart().inSeconds(),c.getPosition().getLength().inSeconds(),lane);}
    juce::Rectangle<int> autoBounds(juce::ValueTree c,int lane) const {return bounds(c["start"],c["length"],lane);}
    juce::AudioThumbnail* thumbnail(const juce::File& file) {
        for(auto& t:thumbs) if(t.file==file) return t.thumbnail.get();
        if(thumbs.size()>=64) return nullptr;
        auto t=std::make_unique<juce::AudioThumbnail>(1024,formats,cache);t->addChangeListener(this);t->setSource(new juce::FileInputSource(file));
        auto* p=t.get();thumbs.push_back({file,std::move(t)});return p;
    }
    void reset() {clearMeters();thumbs.clear();selectedClips.clear();selectedAutos.clear();selectBox={};scrollY=0;offset=0;syncScrollbars();}
    void updateLive() {
        if(!s.playlist || !s.edit) return;
        bool rec=s.edit->getTransport().isRecording();
        if(rec && !wasRecording) livePeaks.clear();
        wasRecording=rec;
        if(rec) {
            double pos=s.edit->getTransport().getPosition().inSeconds();
            float db=-100.0f;
            for(auto* t:te::getAudioTracks(*s.edit))
                if(s.playlist->laneIndex(t->state["minidawDefaultLane"].toString())==s.selectedLane)
                    for(auto* in:s.edit->getAllInputDevices())
                        if(in->isRecordingEnabled(t->itemID)) db=juce::jmax(db,sampleMeter(&in->getInputDevice().levelMeasurer));
            float amp=db<=-60.0f?0.0f:jlimit(0.0f,1.0f,Decibels::decibelsToGain(db));
            if(livePeaks.size()<8192) livePeaks.emplace_back(pos,amp);
        }
        repaint();
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(Palette::bg);if(!s.playlist) return;
        syncScrollbars();
        int gw=getWidth()-sb,gh=getHeight()-sb;
        g.setColour(Palette::panel);g.fillRect(0,0,getWidth(),ruler);g.setFont(11.0f);
        g.saveState();g.reduceClipRegion(header,0,gw-header,gh);
        auto first=s.edit->tempoSequence.toBeats(tp(offset)).inBeats(),last=s.edit->tempoSequence.toBeats(tp(xToTime(gw))).inBeats();
        int step=last-first>300?16:last-first>100?4:1;
        for(int beat=juce::jmax(0,(int)first);beat<last+1;beat+=step) {
            auto time=s.edit->tempoSequence.toTime(bp(beat));int x=timeToX(time.inSeconds());
            auto musical=s.edit->tempoSequence.toBarsAndBeats(time);bool bar=musical.getWholeBeats()==0;
            g.setColour(juce::Colour(bar?0xff344450:0xff22313a));g.drawVerticalLine(x,ruler,(float)gh);
            if(bar) {g.setColour(Palette::ink.withAlpha(.6f));g.drawText(juce::String(musical.bars+1),x+5,1,55,22,juce::Justification::centredLeft);}
        }
        if(gridDivisions>1 && step==1 && (last-first)*gridDivisions*8<gw-header) {
            g.setColour(juce::Colour(0xff1a262e));
            for(int division=(int)std::ceil(first*gridDivisions);division<last*gridDivisions;++division) {
                if(division%gridDivisions==0) continue;
                auto time=s.edit->tempoSequence.toTime(bp((double)division/gridDivisions));
                g.drawVerticalLine(timeToX(time.inSeconds()),ruler,(float)gh);
            }
        }
        double secStep=pixelsPerSecond>=60?1:pixelsPerSecond>=20?5:pixelsPerSecond>=8?10:30;
        g.setFont(10.0f);
        for(double sec=std::ceil(offset/secStep)*secStep;sec<=xToTime(gw);sec+=secStep) {
            g.setColour(Palette::ink.withAlpha(.4f));g.drawText(juce::String(sec,0)+"s",timeToX(sec)+5,23,55,18,juce::Justification::centredLeft);
        }
        {
            const auto range = s.edit->getTransport().getLoopRange();
            if (range.getLength().inSeconds() > 0.001) {
                const bool active = s.edit->getTransport().looping;
                const int lx0 = timeToX(range.getStart().inSeconds());
                const int lx1 = timeToX(range.getEnd().inSeconds());
                const int lw = juce::jmax(2, lx1 - lx0);
                // Top active-region bar in the ruler
                g.setColour(active ? Palette::accent.withAlpha(.28f) : Palette::ink.withAlpha(.10f));
                g.fillRect(lx0, 0, lw, 14);
                g.setColour(active ? Palette::accent.withAlpha(.10f) : juce::Colours::transparentBlack);
                g.fillRect(lx0, 14, lw, ruler - 14);
                g.setColour(active ? Palette::accent : Palette::ink.withAlpha(.35f));
                g.fillRect(lx0, 0, lw, 2);
                // In / Out bracket handles
                juce::Path inFlag, outFlag;
                inFlag.addTriangle((float)lx0, 0.0f, (float)(lx0 + 8), 0.0f, (float)lx0, 14.0f);
                outFlag.addTriangle((float)lx1, 0.0f, (float)(lx1 - 8), 0.0f, (float)lx1, 14.0f);
                g.fillPath(inFlag);
                g.fillPath(outFlag);
                // Subtle vertical loop boundary lines across the lanes when loop is active
                if (active) {
                    g.setColour(Palette::accent.withAlpha(.38f));
                    g.drawVerticalLine(lx0, 0.0f, (float)gh);
                    g.drawVerticalLine(lx1, 0.0f, (float)gh);
                }
            }
        }
        g.restoreState();g.setColour(Palette::ink.withAlpha(.4f));g.drawText("PLAYLIST / BARS / SEC",10,0,175,ruler,juce::Justification::centredLeft);
        auto clips=s.playlist->mediaClips();
        for(int i=0;i<s.playlist->numLanes();++i) {
            if (s.playlist->isLaneHidden(i)) continue;
            int y=laneY(i);if(y+rowHeight<=ruler || y>=gh) continue;
            auto lane=s.playlist->lane(i);bool muted=s.playlist->laneMuted(i);
            const bool sub = s.playlist->isSubLane(i);
            const bool hasSub = s.playlist->hasSubLanes(i);
            const bool collapsed = s.playlist->isCollapsed(i);
            const int parentIdx = sub ? s.playlist->parentLaneOf(i) : i;
            g.saveState();g.reduceClipRegion(0,ruler,gw,gh-ruler);
            const auto colour=Palette::channelColour(juce::jlimit(0,5,(int)lane.getProperty("colourIndex",parentIdx%6)));
            const int cardX = sub ? 14 : 4;
            auto laneCard=juce::Rectangle<int>(cardX,y+2,header-cardX-5,rowHeight-4);
            if (sub) {
                g.setColour(colour.withAlpha(.55f));
                g.drawVerticalLine(8, (float)y, (float)(y + rowHeight / 2));
                g.drawHorizontalLine(y + rowHeight / 2, 8.0f, 14.0f);
            }
            g.setColour(i==s.selectedLane?Palette::raised.brighter(.11f):Palette::panel);
            g.fillRoundedRectangle(laneCard.toFloat(),4.0f);
            g.setColour(colour);g.fillRoundedRectangle((float)cardX,(float)y+2.0f,4.0f,rowHeight-4.0f,1.5f);
            g.setColour(Palette::ink.withAlpha(.58f));g.setFont(10.0f);
            if (hasSub) {
                g.setColour(colour);
                g.setFont(11.0f);
                g.drawText(collapsed ? ">" : "v", cardX + 5, y, 16, rowHeight, juce::Justification::centred);
            } else if(auto icon=lane["icon"].toString();icon.isNotEmpty())
                drawVectorIcon(g,juce::Rectangle<float>((float)(cardX+6),(float)y,20.0f,(float)rowHeight),icon,colour);
            else g.drawText(juce::String(i+1),cardX+5,y,20,rowHeight,juce::Justification::centred);
            g.setColour(muted ? Palette::ink.withAlpha(.45f) : Palette::ink);g.setFont(sub ? 11.0f : 12.0f);
            const int nameX = cardX + 26;
            g.drawText(lane["name"].toString(),nameX,y,juce::jmax(30, 110 - nameX),rowHeight,juce::Justification::centredLeft,true);
            const int controlY=y+(rowHeight-20)/2;
            for(int j=0;j<2;++j) {
                juce::Rectangle<int> r(112+j*20,controlY,18,20);
                g.setColour((bool)lane[j==0?"muted":"solo"]?colour.darker(.55f):Palette::raised);
                g.fillRoundedRectangle(r.toFloat(),3.0f);
                g.setColour(Palette::ink);g.drawText(j==0?"M":"S",r,juce::Justification::centred);
            }
            g.setColour(Palette::ink.withAlpha(.58f));g.drawText("...",154,controlY,20,20,juce::Justification::centred);
            const float db=laneMeterDb(i);
            const int meterHeight=rowHeight-12, meterX=header-9, meterY=y+6;
            g.setColour(Palette::recessed);g.fillRect(meterX,meterY,4,meterHeight);
            const int fill=juce::roundToInt(juce::jlimit(0.0f,1.0f,(db+60.0f)/60.0f)*meterHeight);
            g.setColour(db>0.0f?juce::Colours::salmon:colour);g.fillRect(meterX,meterY+meterHeight-fill,4,fill);
            g.setColour(Palette::border.withAlpha(.54f));g.drawHorizontalLine(y+rowHeight-1,header,(float)gw);
            g.reduceClipRegion(header,y,gw-header,rowHeight);
            for(auto* c:clips) if(s.playlist->laneOf(*c)==i) {
                auto r=clipBounds(*c,i);if(!r.intersects(getLocalBounds())) continue;
                auto* midi=dynamic_cast<te::MidiClip*>(c);auto mediaColour=colour;
                if(muted || c->isMuted()) mediaColour=mediaColour.withMultipliedAlpha(.35f);
                drawBox(g,r,c->getName(),mediaColour,s.selectedClip.get()==c || selectedClips.contains(c),dynamic_cast<te::AudioClipBase*>(c));
                auto body=r.reduced(4);body.removeFromTop(19);
                if(body.getHeight()>4) {
                    if(auto* wave=dynamic_cast<te::WaveAudioClip*>(c)) {
                        const float gainScale=juce::jlimit(0.05f,4.0f,Decibels::decibelsToGain(wave->getGainDB()));
                        if(auto* thumb=thumbnail(wave->getSourceFileReference().getFile())) {
                            const auto pos=c->getPosition();
                            const double curBpm=(s.edit && s.edit->tempoSequence.getTempo(0))
                                ? s.edit->tempoSequence.getTempo(0)->getBpm() : 120.0;
                            const double speed=effectiveSpeedRatio(*wave,curBpm,thumb->getTotalLength());
                            const double clipLen=pos.getLength().inSeconds();
                            const double offset=pos.getOffset().inSeconds();
                            g.setColour(colour);
                            if(wave->isLooping() && wave->getLoopRange().getLength().inSeconds()>0.01 && clipLen>0.001) {
                                const auto lr=wave->getLoopRange();
                                const double loopStart=lr.getStart().inSeconds();
                                const double loopLen=lr.getLength().inSeconds();
                                double t=0.0;
                                int iter=0;
                                while(t<clipLen-1e-4 && iter<512) {
                                    const double posInLoop=std::fmod(juce::jmax(0.0,offset+t),loopLen);
                                    const double segDur=juce::jmin(clipLen-t,loopLen-posInLoop);
                                    const int sx0=body.getX()+juce::roundToInt((t/clipLen)*body.getWidth());
                                    const int sx1=body.getX()+juce::roundToInt(((t+segDur)/clipLen)*body.getWidth());
                                    if(sx1>sx0 && sx1>=header && sx0<=gw) {
                                        const double srcStart=(loopStart+posInLoop)*speed;
                                        const double srcEnd=(loopStart+posInLoop+segDur)*speed;
                                        thumb->drawChannels(g,{sx0,body.getY(),sx1-sx0,body.getHeight()},srcStart,srcEnd,gainScale);
                                        if(t>1e-4) {
                                            g.setColour(Palette::ink.withAlpha(.28f));
                                            g.drawVerticalLine(sx0,(float)body.getY(),(float)body.getBottom());
                                            g.setColour(colour);
                                        }
                                    }
                                    t+=juce::jmax(1e-4,segDur);
                                    ++iter;
                                }
                            } else {
                                thumb->drawChannels(g,body,offset*speed,(offset+clipLen)*speed,gainScale);
                            }
                        }
                        auto h=audioHandlesFor(r,*wave);
                        if(h.valid) {
                            if(h.fadeInX>r.getX()+1) {
                                juce::Path fadeMask;fadeMask.startNewSubPath((float)r.getX(),(float)body.getY());fadeMask.lineTo((float)h.fadeInX,(float)body.getY());fadeMask.lineTo((float)r.getX(),(float)body.getBottom());fadeMask.closeSubPath();
                                g.setColour(Palette::bg.withAlpha(.48f));g.fillPath(fadeMask);
                                g.setColour(juce::Colours::white.withAlpha(.75f));g.drawLine((float)r.getX(),(float)body.getBottom(),(float)h.fadeInX,(float)body.getY(),1.4f);
                            }
                            if(h.fadeOutX<r.getRight()-1) {
                                juce::Path fadeMask;fadeMask.startNewSubPath((float)h.fadeOutX,(float)body.getY());fadeMask.lineTo((float)r.getRight(),(float)body.getY());fadeMask.lineTo((float)r.getRight(),(float)body.getBottom());fadeMask.closeSubPath();
                                g.setColour(Palette::bg.withAlpha(.48f));g.fillPath(fadeMask);
                                g.setColour(juce::Colours::white.withAlpha(.75f));g.drawLine((float)h.fadeOutX,(float)body.getY(),(float)r.getRight(),(float)body.getBottom(),1.4f);
                            }
                            const bool showHandles=s.selectedClip.get()==c || selectedClips.contains(c) || c->itemID==hoveredClipID;
                            if(showHandles) {
                                const float gainDb=wave->getGainDB();
                                g.setColour(juce::Colours::white.withAlpha(.22f));
                                g.drawHorizontalLine(h.gain.y,(float)juce::jmax(header,r.getX()+4),(float)juce::jmin(gw,r.getRight()-4));
                                auto drawDot=[&](juce::Point<int> pt,juce::Colour fill) {
                                    g.setColour(Palette::bg.withAlpha(.9f));g.fillEllipse((float)pt.x-5.0f,(float)pt.y-5.0f,10.0f,10.0f);
                                    g.setColour(fill);g.fillEllipse((float)pt.x-3.5f,(float)pt.y-3.5f,7.0f,7.0f);
                                };
                                drawDot(h.fadeIn,juce::Colour(0xffeeb259));
                                drawDot(h.fadeOut,juce::Colour(0xffeeb259));
                                drawDot(h.gain,juce::Colours::white);
                                if((dragMode==8 && s.selectedClip.get()==c) || std::abs(gainDb)>0.05f) {
                                    juce::String dbText=(gainDb>=0.0f?"+":"")+juce::String(gainDb,1)+" dB";
                                    g.setColour(Palette::bg.withAlpha(.8f));g.fillRoundedRectangle((float)h.gain.x+8.0f,(float)h.gain.y-8.0f,52.0f,16.0f,3.0f);
                                    g.setColour(juce::Colours::white.withAlpha(.92f));g.setFont(10.0f);
                                    g.drawText(dbText,h.gain.x+10,h.gain.y-8,48,16,juce::Justification::centredLeft);
                                }
                            }
                        }
                    } else if(midi) {
                        g.setColour(colour);for(auto* n:midi->getSequence().getNotes()) {
                            int x=timeToX(n->getEditStartTime(*midi).inSeconds()),end=timeToX(n->getEditEndTime(*midi).inSeconds());
                            g.fillRect(x,body.getBottom()-(n->getNoteNumber()-36)*body.getHeight()/60,juce::jmax(2,end-x),2);
                        }
                    }
                }
            }
            for(auto c:s.playlist->automationClips()) if(c["lane"].toString()==s.playlist->laneID(i)) {
                auto r=autoBounds(c,i);if(!r.intersects(getLocalBounds())) continue;
                auto colour=s.playlist->parameter(c)?Palette::accent:Colours::salmon;
                if(muted || (bool)c["muted"]) colour=colour.withMultipliedAlpha(.35f);
                drawBox(g,r,c["name"].toString(),colour,s.selectedAutomation==c || selectedAutos.contains(c));
                auto body=r.reduced(5);body.removeFromTop(18);
                if(body.getHeight()>4) {
                    juce::Path path;
                    int left=juce::jmax(header,body.getX()),right=juce::jmin(gw,body.getRight());
                    auto points=PlaylistModel::points(c);
                    for(int x=left;x<=right;x+=2) {
                        double t=xToTime(x)-(double)c["start"]+(double)c["offset"];
                        float yy=body.getBottom()-(float)PlaylistModel::evaluate(points,t,c.getProperty("default",.5),c["stepped"])*body.getHeight();
                        if(x==left) path.startNewSubPath((float)x,yy);else path.lineTo((float)x,yy);
                    }
                    g.setColour(colour);g.strokePath(path,juce::PathStrokeType(1.5f));
                }
            }
            for(auto* track:te::getAudioTracks(*s.edit)) if(s.playlist->laneIndex(track->state["minidawDefaultLane"].toString())==i && s.edit->getTransport().isRecording())
                for(auto* input:s.edit->getAllInputDevices()) if(input->isRecording(track->itemID)) {
                    int start=timeToX(input->getPunchInTime(track->itemID).inSeconds()),end=timeToX(s.edit->getTransport().getPosition().inSeconds());
                    int boxH=juce::jmax(12,rowHeight-16);
                    g.setColour(juce::Colours::salmon.withAlpha(.35f));g.fillRect(start,y+8,juce::jmax(2,end-start),boxH);
                    g.setColour(juce::Colours::salmon.withAlpha(.9f));
                    int cy=y+8+boxH/2;
                    for(auto& pk:livePeaks) {
                        int px=timeToX(pk.first);
                        if(px<start || px>end) continue;
                        int half=juce::jmax(1,juce::roundToInt(pk.second*(boxH*0.45f)));
                        g.drawVerticalLine(px,(float)(cy-half),(float)(cy+half));
                    }
                }
            g.restoreState();
        }
        if(!selectBox.isEmpty()) {
            g.saveState();g.reduceClipRegion(header,ruler,gw-header,gh-ruler);
            g.setColour(juce::Colours::white.withAlpha(.12f));g.fillRect(selectBox);
            g.setColour(juce::Colours::white.withAlpha(.8f));g.drawRect(selectBox);
            g.restoreState();
        }
        if(dropLane>=0 && dropTime>=0.0) {
            int dy=laneY(dropLane), dx=timeToX(dropTime);
            g.saveState();g.reduceClipRegion(header,ruler,gw-header,gh-ruler);
            g.setColour(Palette::accent.withAlpha(.22f));g.fillRoundedRectangle((float)dx,(float)dy+8.0f,120.0f,(float)juce::jmax(12,rowHeight-16),5.0f);
            g.setColour(Palette::accent);g.drawRoundedRectangle((float)dx,(float)dy+8.0f,120.0f,(float)juce::jmax(12,rowHeight-16),5.0f,2.0f);
            g.restoreState();
        }
        int x=timeToX(s.edit->getTransport().getPosition().inSeconds());if(x>=header && x<gw) {g.setColour(juce::Colours::white.withAlpha(.8f));g.drawVerticalLine(x,0,(float)gh);}
        g.setColour(juce::Colour(0xff141d23));g.fillRect(0,gh,header,sb);g.fillRect(gw,gh,sb,sb);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        dragMode=0;selectBox={};dragClips.clear();dragAutos.clear();
        if(!s.playlist || e.x>=getWidth()-sb || e.y>=getHeight()-sb) return;
        if(e.mods.isMiddleButtonDown() || e.mods.isAltDown()) {
            dragMode=9;panStartX=e.x;panStartY=e.y;panOrigOffset=offset;panOrigScrollY=scrollY;
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            return;
        }
        if(e.y<ruler) {
            if(e.x>=header) {
                const double clicked=snapped(xToTime(e.x));
                if(e.mods.isPopupMenu()) { showRulerMenu(clicked); return; }
                const int loopHit=hitLoopControl(e.getPosition());
                const auto range=s.edit->getTransport().getLoopRange();
                loopOrigStart=range.getStart().inSeconds();
                loopOrigEnd=range.getEnd().inSeconds();
                dragX=e.x;
                loopDragAnchor=clicked;
                loopDragMoved=false;
                if(loopHit>=10 && loopHit<=12) {
                    dragMode=loopHit;
                    setMouseCursor(loopHit==12 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::LeftRightResizeCursor);
                    return;
                }
                dragMode=13;
                s.edit->getTransport().setPosition(tp(clicked));
                if(changed) changed();
                repaint();
            }
            return;
        }
        int index=laneAtY(e.y);if(index<0 || index>=s.playlist->numLanes()) return;
        s.selectedLane=index;
        if(e.x<header) {
            if(e.mods.isPopupMenu() && trackCommand) {trackCommand(0);return;}
            if (s.playlist->hasSubLanes(index) && e.x >= 8 && e.x < 28) {
                s.playlist->setCollapsed(index, !s.playlist->isCollapsed(index), s.playlist->undo());
                syncScrollbars();
                if (changed) changed();
                repaint();
                return;
            }
            if(trackCommand) {
                const int controlY=(rowHeight-20)/2;
                const int y=e.y-laneY(index);
                if(e.x>=154 && e.x<174) trackCommand(0);
                else if(y>=controlY && y<controlY+20 && e.x>=112 && e.x<152)
                    trackCommand((e.x-112)/20+1);
            }
            if(changed) changed();repaint();return;
        }
        te::Clip* hitClip=nullptr;juce::ValueTree hitAuto;
        auto autos=s.playlist->automationClips();
        for(int i=autos.getNumChildren();--i>=0;) {auto c=autos.getChild(i);if(c["lane"].toString()==s.playlist->laneID(index) && autoBounds(c,index).contains(e.getPosition())) {hitAuto=c;break;}}
        if(!hitAuto.isValid()) {
            auto clips=s.playlist->mediaClips();
            for(int i=clips.size();--i>=0;) if(s.playlist->laneOf(*clips[i])==index && clipBounds(*clips[i],index).contains(e.getPosition())) {hitClip=clips[i];break;}
        }
        if(e.mods.isPopupMenu()) {
            const bool alreadySelected = (hitClip && selectedClips.contains(hitClip))
                                      || (hitAuto.isValid() && selectedAutos.contains(hitAuto));
            if (!alreadySelected) {
                selectSingle(hitClip, hitAuto);
            } else {
                if (hitClip) s.selectedClip = hitClip;
                if (hitAuto.isValid() && !s.selectedClip) s.selectedAutomation = hitAuto;
            }
            if(changed) changed();repaint();
            if(clipMenu) clipMenu();return;
        }
        if(e.mods.isCommandDown()) {
            if(!e.mods.isShiftDown()) selectSingle(nullptr,{});
            boxOrigin=e.getPosition();dragMode=4;
            if(changed) changed();repaint();return;
        }
        if(s.tool==toolCut) {
            double at=snapped(xToTime(e.x));
            if(hitAuto.isValid()) {
                s.edit->getUndoManager().beginNewTransaction("Split playlist clip");
                s.playlist->splitAutomation(hitAuto,at);s.playlist->compileAutomation();
            } else if(hitClip) {
                if(auto* track=s.playlist->source(*hitClip)) {
                    s.edit->getUndoManager().beginNewTransaction("Split playlist clip");
                    track->splitClip(*hitClip,tp(at));s.playlist->applyLaneMutes();
                }
            }
            if(changed) changed();repaint();return;
        }
        if(s.tool==toolBrush) {
            s.edit->getUndoManager().beginNewTransaction("Brush playlist clips");
            brushClip=s.selectedClip;brushAuto=s.selectedAutomation;
            if(brushAuto.isValid()) brushStep=juce::jmax(.25,(double)brushAuto["length"]);
            else if(brushClip) brushStep=juce::jmax(.25,brushClip->getPosition().getLength().inSeconds());
            else {
                auto beat=s.edit->tempoSequence.toTime(bp(1)).inSeconds();
                brushStep=juce::jmax(.25,beat*4);
            }
            dragMode=5;lastBrushStep=-1;lastBrushLane=-1;
            brushAt(e.getPosition());
            if(changed) changed();repaint();return;
        }
        if(!hitClip && !hitAuto.isValid()) {
            if(s.tool==toolPen) {
                s.edit->getUndoManager().beginNewTransaction("Insert MIDI clip");
                double start=snapped(xToTime(e.x));
                if(auto* c=createMidiClipAt(start,index)) {
                    selectSingle(c,{});
                    original=c->getPosition();originalStart=start;originalLength=original.getLength().inSeconds();
                    dragX=e.x;dragMode=3;
                }
                if(changed) changed();repaint();return;
            }
            if(!e.mods.isShiftDown()) selectSingle(nullptr,{});
            boxOrigin=e.getPosition();dragMode=4;
            if(changed) changed();repaint();return;
        }
        shiftDuplicateArmed=false; shiftToggleOnClick=false; shiftClickClip=nullptr; shiftClickAuto={};
        if(e.mods.isShiftDown()) {
            const bool alreadySelected = (hitClip && selectedClips.contains(hitClip))
                                      || (hitAuto.isValid() && selectedAutos.contains(hitAuto));
            if (alreadySelected) {
                shiftToggleOnClick=true;
                shiftClickClip=hitClip;
                shiftClickAuto=hitAuto;
            } else {
                if(hitClip) selectedClips.add(hitClip);
                if(hitAuto.isValid()) selectedAutos.add(hitAuto);
            }
            if (hitClip) s.selectedClip=hitClip;
            if (hitAuto.isValid()) s.selectedAutomation=hitAuto;
            shiftDuplicateArmed=true;
        } else if(!(hitClip && selectedClips.contains(hitClip)) && !(hitAuto.isValid() && selectedAutos.contains(hitAuto))) {
            selectSingle(hitClip,hitAuto);
        } else {
            s.selectedClip=hitClip;s.selectedAutomation=hitAuto;
        }
        s.edit->getUndoManager().beginNewTransaction("Move / trim playlist clip");
        if(hitClip) {
            if(auto* source=s.playlist->source(*hitClip)) s.selectedTrack=te::getAudioTracks(*s.edit).indexOf(source);
            original=hitClip->getPosition();originalStart=original.getStart().inSeconds();originalLength=original.getLength().inSeconds();originalOffset=original.getOffset().inSeconds();
            if(auto* ab=dynamic_cast<te::AudioClipBase*>(hitClip)) {
                originalSpeed=ab->getSpeedRatio();
                originalNumBeats=ab->getAutoTempo() ? ab->getLoopInfo().getNumBeats() : 0.0;
                originalGainDB=ab->getGainDB();
                const int handleMode=hitAudioHandle(e.getPosition(),bounds(originalStart,originalLength,index),*ab);
                if(handleMode>0) {
                    s.edit->getUndoManager().beginNewTransaction(handleMode==8?"Clip gain":"Clip fade");
                    dragX=e.x;dragY=e.y;originLane=index;dragMode=handleMode;
                    originalFade=handleMode==6?ab->getFadeIn().inSeconds():ab->getFadeOut().inSeconds();
                    if(changed) changed();repaint();return;
                }
            } else { originalSpeed=1.0; originalNumBeats=0.0; }
        } else if(hitAuto.isValid()) {
            originalStart=hitAuto["start"];originalLength=hitAuto["length"];originalOffset=hitAuto["offset"];originalSpeed=1.0;originalNumBeats=0.0;
        }
        originLane=index;dragX=e.x;dragY=e.y;
        auto r=bounds(originalStart,originalLength,index);
        dragMode=(!shiftDuplicateArmed && selectedClips.size()+selectedAutos.size()<=1 && e.x<r.getX()+8)?2:(!shiftDuplicateArmed && selectedClips.size()+selectedAutos.size()<=1 && e.x>r.getRight()-8)?3:1;
        if(dragMode==1) {
            for(auto* c:selectedClips) dragClips.emplace_back(c,c->getPosition().getStart().inSeconds(),s.playlist->laneOf(*c));
            for(auto a:selectedAutos) dragAutos.emplace_back(a,(double)a["start"],s.playlist->laneIndex(a["lane"].toString()));
        }
        if(changed) changed();repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if(dragMode==9) {
            offset=juce::jmax(0.0,panOrigOffset-(e.x-panStartX)/pixelsPerSecond);
            scrollY=juce::jlimit(0.0,maxScrollY(),panOrigScrollY-(e.y-panStartY));
            syncScrollbars();repaint();return;
        }
        if(dragMode>=10 && dragMode<=13) {
            auto& tr=s.edit->getTransport();
            const double cur=snapped(xToTime(e.x));
            if(dragMode==10) {
                const double newStart=juce::jlimit(0.0,juce::jmax(0.0,loopOrigEnd-0.05),cur);
                tr.setLoopRange({tp(newStart),tp(loopOrigEnd)});
            } else if(dragMode==11) {
                const double newEnd=juce::jmax(loopOrigStart+0.05,cur);
                tr.setLoopRange({tp(loopOrigStart),tp(newEnd)});
            } else if(dragMode==12) {
                const double len=juce::jmax(0.05,loopOrigEnd-loopOrigStart);
                const double delta=(e.x-dragX)/pixelsPerSecond;
                const double newStart=juce::jmax(0.0,snapped(loopOrigStart+delta));
                tr.setLoopRange({tp(newStart),tp(newStart+len)});
            } else if(dragMode==13) {
                if(!loopDragMoved && std::abs(e.x-dragX)<4) return;
                loopDragMoved=true;
                tr.setLoopRange(makeLoopRange(loopDragAnchor,cur));
                tr.looping=true;
            }
            repaint();
            return;
        }
        if(dragMode==5) {brushAt(e.getPosition());repaint();return;}
        if(dragMode==4) {
            selectBox=juce::Rectangle<int>(boxOrigin,e.getPosition()).getIntersection({header,ruler,getWidth()-header-sb,getHeight()-ruler-sb});
            if(!e.mods.isShiftDown()) {selectedClips.clear();selectedAutos.clear();s.selectedClip=nullptr;s.selectedAutomation={};}
            for(auto* c:s.playlist->mediaClips()) {
                int lane=s.playlist->laneOf(*c);
                if(clipBounds(*c,lane).intersects(selectBox)) {if(!selectedClips.contains(c)) selectedClips.add(c);if(!s.selectedClip) s.selectedClip=c;}
            }
            for(auto a:s.playlist->automationClips()) {
                int lane=s.playlist->laneIndex(a["lane"].toString());
                if(lane>=0 && autoBounds(a,lane).intersects(selectBox)) {selectedAutos.addIfNotAlreadyThere(a);if(!s.selectedAutomation.isValid() && !s.selectedClip) s.selectedAutomation=a;}
            }
            repaint();return;
        }
        if(!dragMode || (!s.selectedClip && !s.selectedAutomation.isValid())) return;
        double delta=(e.x-dragX)/pixelsPerSecond,start=originalStart,end=start+originalLength;
        if(dragMode==1) {
            if(shiftDuplicateArmed && (std::abs(e.x-dragX)>=3 || std::abs(e.y-dragY)>=3)) {
                shiftDuplicateArmed=false;
                shiftToggleOnClick=false;
                s.edit->getUndoManager().beginNewTransaction("Duplicate playlist clip(s)");
                std::vector<std::tuple<te::Clip*,double,int>> newDragClips;
                std::vector<std::tuple<juce::ValueTree,double,int>> newDragAutos;
                selectedClips.clear();
                selectedAutos.clear();
                s.selectedClip=nullptr;
                s.selectedAutomation={};
                for(auto& item:dragClips) {
                    if(auto* c=std::get<0>(item)) {
                        double st=std::get<1>(item); int ln=std::get<2>(item);
                        if(auto dup=s.playlist->duplicate(*c,st,ln)) {
                            selectedClips.add(dup.get());
                            if(!s.selectedClip) s.selectedClip=dup;
                            newDragClips.emplace_back(dup.get(),st,ln);
                        }
                    }
                }
                for(auto& item:dragAutos) {
                    auto a=std::get<0>(item); double st=std::get<1>(item); int ln=std::get<2>(item);
                    auto dup=s.playlist->duplicateAutomation(a,st,ln);
                    if(dup.isValid()) {
                        selectedAutos.add(dup);
                        if(!s.selectedAutomation.isValid() && !s.selectedClip) s.selectedAutomation=dup;
                        newDragAutos.emplace_back(dup,st,ln);
                    }
                }
                dragClips=std::move(newDragClips);
                dragAutos=std::move(newDragAutos);
            }
            start=std::abs(e.x-dragX)<3?originalStart:snapped(originalStart+delta);
            double dt=start-originalStart;
            int lane=juce::jmax(0,laneAtY(e.y));lane=juce::jmin(lane,s.playlist->numLanes()+1);
            int dl=lane-originLane;
            int maxLane=lane;
            for(auto& item:dragClips) maxLane=juce::jmax(maxLane,std::get<2>(item)+dl);
            for(auto& item:dragAutos) maxLane=juce::jmax(maxLane,std::get<2>(item)+dl);
            while(maxLane>=s.playlist->numLanes()) s.playlist->addLane({},s.playlist->undo());
            s.selectedLane=lane;
            for(auto& item:dragClips) if(auto* c=std::get<0>(item)) {
                c->setStart(tp(juce::jmax(0.0,std::get<1>(item)+dt)),false,true);
                s.playlist->assign(*c,juce::jmax(0,std::get<2>(item)+dl),s.playlist->undo());
            }
            for(auto& item:dragAutos) {
                auto a=std::get<0>(item);
                a.setProperty("start",juce::jmax(0.0,std::get<1>(item)+dt),s.playlist->undo());
                a.setProperty("lane",s.playlist->laneID(juce::jmax(0,std::get<2>(item)+dl)),s.playlist->undo());
            }
        } else if(s.selectedClip) {
            if(dragMode==6 || dragMode==7 || dragMode==8) {
                if(auto* ab=dynamic_cast<te::AudioClipBase*>(s.selectedClip.get())) {
                    if(dragMode==6) ab->setFadeIn(td(juce::jlimit(0.0,juce::jmax(0.0,originalLength-ab->getFadeOut().inSeconds()),originalFade+delta)));
                    else if(dragMode==7) ab->setFadeOut(td(juce::jlimit(0.0,juce::jmax(0.0,originalLength-ab->getFadeIn().inSeconds()),originalFade-delta)));
                    else ab->setGainDB(juce::jlimit(-48.0f,24.0f,originalGainDB-(float)(e.y-dragY)*0.25f));
                }
            }
            else if(dragMode==2) s.selectedClip->setStart(tp(juce::jmin(end-.02,snapped(originalStart+delta))),true,false);
            else if(stretch) {
                if(auto* ab=dynamic_cast<te::AudioClipBase*>(s.selectedClip.get())) {
                    double newLen=juce::jmax(.05,snapped(end+delta)-start);
                    auto mode = ab->getTimeStretchMode();
                    if (mode == te::TimeStretcher::disabled) mode = te::TimeStretcher::defaultMode;
                    if (originalNumBeats <= 0.0) {
                        s.setClipStretchMode(*ab, mode, true);
                        originalNumBeats = ab->getLoopInfo().getNumBeats();
                    }
                    if (originalNumBeats > 0.0 && originalLength > 0.0) {
                        auto info = ab->getLoopInfo();
                        info.setNumBeats(juce::jlimit(0.0625, 4096.0, originalNumBeats * (newLen / originalLength)));
                        ab->setLoopInfo(info);
                        ab->setTimeStretchMode(mode);
                        ab->setSyncType(te::Clip::syncBarsBeats);
                        ab->setAutoTempo(true);
                        ab->setLength(td(newLen), true);
                    } else {
                        double newSpeed=juce::jlimit(.125,8.0,originalSpeed*(originalLength/newLen));
                        ab->setTimeStretchMode(mode);
                        ab->setSpeedRatio(newSpeed);
                        ab->setLength(td(newLen),true);
                    }
                } else s.selectedClip->setLength(td(juce::jmax(.02,snapped(end+delta)-start)),true);
            } else s.selectedClip->setLength(td(juce::jmax(.02,snapped(end+delta)-start)),true);
        } else {
            auto c=s.selectedAutomation;
            if(dragMode==2) {start=juce::jmin(end-.02,snapped(originalStart+delta));c.setProperty("start",start,s.playlist->undo());c.setProperty("length",end-start,s.playlist->undo());c.setProperty("offset",originalOffset+start-originalStart,s.playlist->undo());}
            else c.setProperty("length",juce::jmax(.02,snapped(end+delta)-start),s.playlist->undo());
        }
        s.playlist->applyLaneMutes();s.playlist->compileAutomation();repaint();
    }
    void mouseUp(const juce::MouseEvent&) override {
        if(shiftToggleOnClick) {
            if(shiftClickClip) {
                selectedClips.removeObject(shiftClickClip);
                if(s.selectedClip.get()==shiftClickClip) s.selectedClip=selectedClips.isEmpty()?nullptr:selectedClips.getFirst();
            }
            if(shiftClickAuto.isValid()) {
                selectedAutos.removeFirstMatchingValue(shiftClickAuto);
                if(s.selectedAutomation==shiftClickAuto) s.selectedAutomation=selectedAutos.isEmpty()?juce::ValueTree():selectedAutos.getFirst();
            }
        }
        shiftDuplicateArmed=false;shiftToggleOnClick=false;shiftClickClip=nullptr;shiftClickAuto={};
        dragMode=0;selectBox={};dragClips.clear();dragAutos.clear();brushClip=nullptr;brushAuto={};setMouseCursor(juce::MouseCursor::NormalCursor);
        if (s.playlist) s.playlist->ensureFreeLanesAtEnd(8);
        if(changed) changed();repaint();
    }
    void mouseMove(const juce::MouseEvent& e) override {
        te::EditItemID prevHover=hoveredClipID;
        hoveredClipID={};
        if(!s.playlist || e.x<header || e.x>=getWidth()-sb || e.y>=getHeight()-sb) {setMouseCursor(juce::MouseCursor::NormalCursor);if(prevHover!=hoveredClipID) repaint();return;}
        if(e.y<ruler) {
            const int loopHit=hitLoopControl(e.getPosition());
            if(loopHit==10 || loopHit==11) setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            else if(loopHit==12) setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            else setMouseCursor(juce::MouseCursor::NormalCursor);
            if(prevHover!=hoveredClipID) repaint();
            return;
        }
        int index=laneAtY(e.y);
        if(index<0 || index>=s.playlist->numLanes()) {setMouseCursor(juce::MouseCursor::NormalCursor);if(prevHover!=hoveredClipID) repaint();return;}
        int handleHit=0;
        bool edge=false;
        for(auto a:s.playlist->automationClips()) if(a["lane"].toString()==s.playlist->laneID(index)) {
            auto r=autoBounds(a,index);
            if(r.contains(e.getPosition()) && (e.x<r.getX()+8 || e.x>r.getRight()-8)) {edge=true;break;}
        }
        if(!edge) for(auto* c:s.playlist->mediaClips()) if(s.playlist->laneOf(*c)==index) {
            auto r=clipBounds(*c,index);
            if(r.contains(e.getPosition())) {
                hoveredClipID=c->itemID;
                if(auto* ab=dynamic_cast<te::AudioClipBase*>(c)) handleHit=hitAudioHandle(e.getPosition(),r,*ab);
                if(!handleHit && (e.x<r.getX()+8 || e.x>r.getRight()-8)) edge=true;
                break;
            }
        }
        if(e.mods.isCommandDown()) setMouseCursor(juce::MouseCursor::CrosshairCursor);
        else if(handleHit==8) setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        else if(handleHit==6 || handleHit==7 || edge) setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        else setMouseCursor(juce::MouseCursor::NormalCursor);
        if(prevHover!=hoveredClipID) repaint();
    }
    void mouseExit(const juce::MouseEvent&) override {if(hoveredClipID.isValid()) {hoveredClipID={};repaint();}setMouseCursor(juce::MouseCursor::NormalCursor);}
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if(e.x<header || e.x>=getWidth()-sb || e.y>=getHeight()-sb) return;
        if(e.y<ruler) { toggleLoop(); return; }
        if(auto* ab=dynamic_cast<te::AudioClipBase*>(s.selectedClip.get())) {
            int lane=s.playlist->laneOf(*ab);
            int h=lane>=0?hitAudioHandle(e.getPosition(),clipBounds(*ab,lane),*ab):0;
            if(h==6) {s.edit->getUndoManager().beginNewTransaction("Reset fade in");ab->setFadeIn(td(0));if(changed) changed();repaint();return;}
            if(h==7) {s.edit->getUndoManager().beginNewTransaction("Reset fade out");ab->setFadeOut(td(0));if(changed) changed();repaint();return;}
            if(h==8) {s.edit->getUndoManager().beginNewTransaction("Reset clip gain");ab->setGainDB(0.0f);if(changed) changed();repaint();return;}
        }
        if(s.selectedAutomation.isValid()) {if(editAutomation) editAutomation();return;}
        if(!s.selectedClip) {s.edit->getUndoManager().beginNewTransaction("New MIDI clip");s.edit->getTransport().setPosition(tp(snapped(xToTime(e.x))));s.newMidiClip();}
        if(dynamic_cast<te::MidiClip*>(s.selectedClip.get()) && editMidi) editMidi();
        else if(dynamic_cast<te::WaveAudioClip*>(s.selectedClip.get()) && editWave) editWave();
        if(changed) changed();
    }
    void mouseWheelMove(const juce::MouseEvent& e,const juce::MouseWheelDetails& w) override {
        if(e.mods.isCtrlDown() && e.mods.isShiftDown()) {
            const double anchorRow=(scrollY+juce::jmax(0,e.y-ruler))/juce::jmax(1,rowHeight);
            rowHeight=juce::jlimit(38,180,juce::roundToInt(rowHeight*std::pow(1.25,w.deltaY*4)));
            scrollY=juce::jlimit(0.0,maxScrollY(),anchorRow*rowHeight-juce::jmax(0,e.y-ruler));
        } else if(e.mods.isCtrlDown()) {
            const double anchorTime=xToTime(e.x);
            pixelsPerSecond=juce::jlimit(4.0,400.0,pixelsPerSecond*std::pow(1.4,w.deltaY*4));
            offset=juce::jmax(0.0,anchorTime-juce::jmax(0,e.x-header)/pixelsPerSecond);
        } else if(e.mods.isShiftDown() || std::abs(w.deltaX)>.01f) {
            offset=juce::jmax(0.0,offset-(w.deltaX+w.deltaY)*20/pixelsPerSecond*65.0);
        } else {
            const double nextScroll = scrollY - w.deltaY * rowHeight * 1.5;
            if (s.playlist && w.deltaY < 0.0f && nextScroll >= maxScrollY() - rowHeight * 2.0 && s.playlist->numLanes() < 256)
                for (int k = 0; k < 4 && s.playlist->numLanes() < 256; ++k)
                    s.playlist->addLane({}, nullptr);
            scrollY = juce::jlimit(0.0, maxScrollY(), nextScroll);
        }
        syncScrollbars();repaint();
    }
    bool isInterestedInFileDrag(const juce::StringArray&) override {return true;}
    void filesDropped(const juce::StringArray& files,int x,int y) override {
        s.selectedLane=juce::jlimit(0,s.playlist->numLanes()-1,juce::jmax(0,laneAtY(y)));
        s.edit->getTransport().setPosition(tp(snapped(xToTime(x))));
        for(auto& f:files) s.importFile(juce::File(f));
        if (s.playlist) s.playlist->ensureFreeLanesAtEnd(8);
        if(changed) changed();repaint();
    }
    bool isInterestedInDragSource(const SourceDetails& d) override {
        auto desc=d.description.toString();
        return desc.startsWith("FILE:") || desc.startsWith("PLUGIN:");
    }
    void itemDragEnter(const SourceDetails& d) override {itemDragMove(d);}
    void itemDragMove(const SourceDetails& d) override {
        if(!s.playlist) return;
        dropLane=juce::jlimit(0,s.playlist->numLanes()-1,juce::jmax(0,laneAtY(d.localPosition.y)));
        dropTime=snapped(xToTime(d.localPosition.x));
        repaint();
    }
    void itemDragExit(const SourceDetails&) override {dropLane=-1;dropTime=-1.0;repaint();}
    void itemDropped(const SourceDetails& d) override {
        auto desc=d.description.toString();
        int lane=juce::jlimit(0,s.playlist->numLanes()-1,juce::jmax(0,laneAtY(d.localPosition.y)));
        double at=snapped(xToTime(d.localPosition.x));
        dropLane=-1;dropTime=-1.0;
        s.selectedLane=lane;
        if(desc.startsWith("FILE:")) {
            s.edit->getUndoManager().beginNewTransaction("Drop file into playlist");
            s.edit->getTransport().setPosition(tp(at));
            s.importFile(juce::File(desc.fromFirstOccurrenceOf("FILE:",false,false)));
        } else if(desc.startsWith("PLUGIN:")) {
            auto payload=desc.fromFirstOccurrenceOf("PLUGIN:",false,false);
            if(pluginDropped) pluginDropped(payload.upToFirstOccurrenceOf("|",false,false),payload.fromFirstOccurrenceOf("|",false,false),lane,at);
        }
        if (s.playlist) s.playlist->ensureFreeLanesAtEnd(8);
        if(changed) changed();repaint();
    }
private:
    void drawBox(juce::Graphics& g,juce::Rectangle<int> r,const juce::String& name,juce::Colour colour,bool selected,te::AudioClipBase* audio=nullptr) {
        auto rf=r.toFloat();
        g.setColour(colour.withMultipliedAlpha(.25f));g.fillRoundedRectangle(rf,5.0f);
        auto hdr=r.withHeight(juce::jmin(18,r.getHeight())).toFloat();
        g.setColour(colour.withMultipliedAlpha(.35f));g.fillRoundedRectangle(hdr,5.0f);
        g.setColour(selected?juce::Colours::white:colour.withMultipliedAlpha(.46f));
        g.drawRoundedRectangle(rf.reduced(.5f),5.0f,selected?2.0f:1.0f);
        juce::String label=name;
        if(audio && std::abs(audio->getSpeedRatio()-1.0)>0.01) label+=" ["+juce::String(audio->getSpeedRatio(),2)+"x]";
        g.setColour(juce::Colours::white.withAlpha(.92f));g.setFont(juce::FontOptions(11.0f,juce::Font::bold));
        g.drawText(label,r.reduced(9,2).removeFromTop(15),juce::Justification::centredLeft);
        if(selected && r.getWidth()>=18) {
            float hy0=rf.getCentreY()-6.0f, hy1=rf.getCentreY()+6.0f;
            auto drawHandle=[&](float x,bool stretchHighlight) {
                g.setColour((stretchHighlight?juce::Colour(0xffdbaa70):selected?juce::Colours::white:colour).withAlpha(.65f));
                g.drawLine(x,hy0,x,hy1,1.5f);
                g.drawLine(x+(x<rf.getCentreX()?2.5f:-2.5f),hy0+2.0f,x+(x<rf.getCentreX()?2.5f:-2.5f),hy1-2.0f,1.0f);
            };
            drawHandle(rf.getX()+3.5f,false);
            drawHandle(rf.getRight()-3.5f,audio!=nullptr && stretch);
        }
    }
    void changeListenerCallback(juce::ChangeBroadcaster*) override {repaint();}
};

} // namespace minidaw
