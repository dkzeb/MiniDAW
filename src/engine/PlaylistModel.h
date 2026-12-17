#pragma once

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <utility>
#include <vector>

namespace minidaw {

namespace te = tracktion;

// Layout is independent of audio routing: clips remain on their engine source
// tracks, while lane IDs below only describe their placement in the playlist.
class PlaylistModel : private juce::ValueTree::Listener {
public:
    using Points = std::vector<std::pair<double, double>>;

    explicit PlaylistModel(te::Edit& editRef);
    ~PlaylistModel() override;

    juce::UndoManager* undo();

    int numLanes() const;
    juce::ValueTree lane(int index) const;
    juce::String laneID(int index) const;
    int laneIndex(const juce::String& id) const;
    int addLane(juce::String name = {}, juce::UndoManager* manager = nullptr);
    int insertLaneAt(int index, juce::String name = {}, juce::UndoManager* manager = nullptr);
    bool moveLane(int fromIndex, int toIndex, juce::UndoManager* manager = nullptr);
    void renameLane(int index, const juce::String& name);
    void ensureFreeLanesAtEnd(int minFree = 8);

    // FL-style sub-tracks (group with track above) & collapsible parent tracks
    bool isSubLane(int index) const;
    void setSubLane(int index, bool sub, juce::UndoManager* manager = nullptr);
    bool isCollapsed(int index) const;
    void setCollapsed(int index, bool collapsed, juce::UndoManager* manager = nullptr);
    bool hasSubLanes(int index) const;
    int parentLaneOf(int index) const;
    bool isLaneHidden(int index) const;

    int sourceLane(te::AudioTrack& track, juce::UndoManager* manager);
    void ensureMediaLanes(juce::UndoManager* manager);
    int laneOf(te::Clip& clip) const;
    bool laneFreeFrom(int index, double fromTime) const;
    int firstFreeLane(double fromTime, int preferred = 0);
    void assign(te::Clip& clip, int index, juce::UndoManager* manager);

    juce::Array<te::Clip*> mediaClips() const;
    te::AudioTrack* source(te::Clip& clip) const;
    bool route(te::Clip& clip, te::AudioTrack& target);
    te::Clip::Ptr duplicate(te::Clip& clip, double at, int targetLane);

    bool laneMuted(int index) const;
    void applyLaneMutes();

    juce::ValueTree automationClips() const;
    juce::ValueTree selectedTarget(const juce::ValueTree& clip) const;
    te::AutomatableParameter* parameter(const juce::ValueTree& value) const;
    void bind(juce::ValueTree clip, te::AutomatableParameter& param);
    juce::ValueTree createAutomation(te::AutomatableParameter& param, int laneIndex, double start, double length);

    static void addPoint(juce::ValueTree clip, double sourceTime, double value, juce::UndoManager* manager);
    static Points points(juce::ValueTree clip);
    static double evaluate(const Points& points, double sourceTime, double defaultValue, bool stepped);
    static double evaluate(juce::ValueTree clip, double sourceTime);

    juce::ValueTree duplicateAutomation(juce::ValueTree original, double at, int destination);
    void removeAutomation(juce::ValueTree clip);
    bool splitAutomation(juce::ValueTree clip, double at);

    void compileAutomation();
    void invalidateAutomation();

private:
    te::Edit& edit;
    juce::ValueTree root, laneList, automationList, targets;
    bool needsCompile = true;

    static juce::String uid();

    void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier&) override { needsCompile = true; }
    void valueTreeChildAdded(juce::ValueTree&, juce::ValueTree&) override { needsCompile = true; }
    void valueTreeChildRemoved(juce::ValueTree&, juce::ValueTree&, int) override { needsCompile = true; }
    void valueTreeChildOrderChanged(juce::ValueTree&, int, int) override { needsCompile = true; }
};

} // namespace minidaw
