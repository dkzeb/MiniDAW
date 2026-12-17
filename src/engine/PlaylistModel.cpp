#include "engine/PlaylistModel.h"
#include "core/TimeUtils.h"

#include <algorithm>

namespace minidaw {

using namespace juce;

String PlaylistModel::uid() {
    return Uuid().toString();
}

PlaylistModel::PlaylistModel(te::Edit& e) : edit(e) {
    root = e.state.getOrCreateChildWithName("MINIDAW_PLAYLIST", nullptr);
    root.setProperty("schema", 1, nullptr);
    laneList = root.getOrCreateChildWithName("LANES", nullptr);
    automationList = root.getOrCreateChildWithName("AUTOMATION_CLIPS", nullptr);
    targets = root.getOrCreateChildWithName("AUTOMATION_TARGETS", nullptr);
    ensureMediaLanes(nullptr);
    while (laneList.getNumChildren() < 24) addLane({}, nullptr);
    root.addListener(this);
}

PlaylistModel::~PlaylistModel() {
    root.removeListener(this);
}

UndoManager* PlaylistModel::undo() {
    return &edit.getUndoManager();
}

int PlaylistModel::numLanes() const {
    return laneList.getNumChildren();
}

ValueTree PlaylistModel::lane(int index) const {
    return laneList.getChild(index);
}

String PlaylistModel::laneID(int index) const {
    return lane(index)["id"].toString();
}

int PlaylistModel::laneIndex(const String& id) const {
    for (int i = 0; i < numLanes(); ++i)
        if (laneID(i) == id) return i;
    return -1;
}

int PlaylistModel::addLane(String name, UndoManager* manager) {
    if (name.isEmpty()) name = "Track " + String(numLanes() + 1);
    ValueTree value("LANE");
    value.setProperty("id", uid(), nullptr);
    value.setProperty("name", name, nullptr);
    laneList.addChild(value, -1, manager);
    return numLanes() - 1;
}

int PlaylistModel::insertLaneAt(int index, String name, UndoManager* manager) {
    index = jlimit(0, numLanes(), index);
    if (name.isEmpty()) name = "Track " + String(numLanes() + 1);
    ValueTree value("LANE");
    value.setProperty("id", uid(), nullptr);
    value.setProperty("name", name, nullptr);
    laneList.addChild(value, index, manager);
    return index;
}

bool PlaylistModel::moveLane(int fromIndex, int toIndex, UndoManager* manager) {
    if (!isPositiveAndBelow(fromIndex, numLanes()) || !isPositiveAndBelow(toIndex, numLanes()) || fromIndex == toIndex)
        return false;
    laneList.moveChild(fromIndex, toIndex, manager);
    if (toIndex == 0) lane(0).removeProperty("subLane", manager);
    return true;
}

void PlaylistModel::renameLane(int index, const String& name) {
    lane(index).setProperty("name", name, undo());
}

void PlaylistModel::ensureFreeLanesAtEnd(int minFree) {
    constexpr int maxAutoLanes = 256;
    int lastOccupied = -1;
    for (auto* c : mediaClips())
        lastOccupied = jmax(lastOccupied, laneOf(*c));
    for (auto a : automationList)
        lastOccupied = jmax(lastOccupied, laneIndex(a["lane"].toString()));
    const int target = jmin(maxAutoLanes, jmax(24, lastOccupied + 1 + jmax(1, minFree)));
    while (numLanes() < target)
        addLane({}, nullptr);
}

bool PlaylistModel::isSubLane(int index) const {
    return index > 0 && isPositiveAndBelow(index, numLanes()) && (bool)lane(index).getProperty("subLane", false);
}

void PlaylistModel::setSubLane(int index, bool sub, UndoManager* manager) {
    if (index <= 0 || !isPositiveAndBelow(index, numLanes())) return;
    if (sub) lane(index).setProperty("subLane", true, manager);
    else lane(index).removeProperty("subLane", manager);
}

bool PlaylistModel::isCollapsed(int index) const {
    return isPositiveAndBelow(index, numLanes()) && (bool)lane(index).getProperty("collapsed", false);
}

void PlaylistModel::setCollapsed(int index, bool collapsed, UndoManager* manager) {
    if (!isPositiveAndBelow(index, numLanes())) return;
    if (collapsed) lane(index).setProperty("collapsed", true, manager);
    else lane(index).removeProperty("collapsed", manager);
}

bool PlaylistModel::hasSubLanes(int index) const {
    return !isSubLane(index) && isPositiveAndBelow(index + 1, numLanes()) && isSubLane(index + 1);
}

int PlaylistModel::parentLaneOf(int index) const {
    if (!isSubLane(index)) return index;
    for (int i = index - 1; i >= 0; --i)
        if (!isSubLane(i)) return i;
    return 0;
}

bool PlaylistModel::isLaneHidden(int index) const {
    if (!isSubLane(index)) return false;
    return isCollapsed(parentLaneOf(index));
}

int PlaylistModel::sourceLane(te::AudioTrack& track, UndoManager* manager) {
    auto id = track.state["minidawDefaultLane"].toString();
    int index = laneIndex(id);
    if (index < 0) {
        for (int i = 0; i < numLanes(); ++i) {
            const auto ln = lane(i)["name"].toString();
            if (lane(i)["source"].toString().isEmpty() && (ln.startsWith("Track ") || ln.startsWith("Lane "))) {
                bool occupied = false;
                for (auto* c : mediaClips()) occupied |= c->state["minidawLane"].toString() == laneID(i);
                for (auto c : automationList) occupied |= c["lane"].toString() == laneID(i);
                if (!occupied) { index = i; break; }
            }
        }
        if (index < 0) index = addLane(track.getName(), manager);
        lane(index).setProperty("source", track.itemID.toString(), manager);
        lane(index).setProperty("name", track.getName(), manager);
        track.state.setProperty("minidawDefaultLane", laneID(index), manager);
    }
    return index;
}

void PlaylistModel::ensureMediaLanes(UndoManager* manager) {
    for (auto* track : te::getAudioTracks(edit)) {
        const auto role = track->state["minidawRole"].toString();
        if ((role == "bus" || role == "mixer" || role == "send") && track->getClips().isEmpty()) continue;
        int fallback = sourceLane(*track, manager);
        for (auto* c : track->getClips())
            if (laneIndex(c->state["minidawLane"].toString()) < 0)
                c->state.setProperty("minidawLane", laneID(fallback), manager);
    }
}

int PlaylistModel::laneOf(te::Clip& c) const {
    int result = laneIndex(c.state["minidawLane"].toString());
    if (result < 0)
        if (auto* t = c.getTrack())
            result = laneIndex(t->state["minidawDefaultLane"].toString());
    return jmax(0, result);
}

bool PlaylistModel::laneFreeFrom(int index, double fromTime) const {
    if (index < 0 || index >= numLanes()) return false;
    auto id = laneID(index);
    for (auto* c : mediaClips())
        if (laneOf(*c) == index && c->getPosition().getEnd().inSeconds() > fromTime + 1e-4)
            return false;
    for (auto a : automationList)
        if (a["lane"].toString() == id && (double)a["start"] + (double)a["length"] > fromTime + 1e-4)
            return false;
    return true;
}

int PlaylistModel::firstFreeLane(double fromTime, int preferred) {
    if (laneFreeFrom(preferred, fromTime)) return preferred;
    for (int i = 0; i < numLanes(); ++i)
        if (laneFreeFrom(i, fromTime)) return i;
    return addLane({}, undo());
}

void PlaylistModel::assign(te::Clip& c, int index, UndoManager* manager) {
    c.state.setProperty("minidawLane", laneID(jlimit(0, numLanes() - 1, index)), manager);
}

Array<te::Clip*> PlaylistModel::mediaClips() const {
    Array<te::Clip*> clips;
    for (auto* track : te::getAudioTracks(edit))
        clips.addArray(track->getClips());
    return clips;
}

te::AudioTrack* PlaylistModel::source(te::Clip& c) const {
    return dynamic_cast<te::AudioTrack*>(c.getTrack());
}

bool PlaylistModel::route(te::Clip& c, te::AudioTrack& target) {
    if (c.getTrack() == &target) return true;
    bool synth = false, audio = true;
    for (auto* p : target.pluginList.getPlugins()) {
        synth |= p->isSynth();
        if (p->isSynth() && !p->takesAudioInput()) audio = false;
    }
    if (dynamic_cast<te::MidiClip*>(&c)) {
        auto* out = target.getOutput().getOutputDevice(true);
        if (!synth && !(out && out->isMidi())) return false;
    } else if (!audio) {
        return false;
    }
    auto laneProp = c.state["minidawLane"];
    if (!c.moveTo(target)) return false;
    c.state.setProperty("minidawLane", laneProp, undo());
    return true;
}

te::Clip::Ptr PlaylistModel::duplicate(te::Clip& c, double at, int targetLane) {
    auto* owner = source(c);
    if (!owner) return {};
    auto copy = te::ClipCopy::fromClip(c).withNewItemID(edit);
    te::Clip::Ptr result = te::insertClipCopy(*owner, copy);
    if (result) {
        result->setStart(tp(jmax(0.0, at)), false, true);
        assign(*result, targetLane, undo());
    }
    return result;
}

bool PlaylistModel::laneMuted(int index) const {
    bool anySolo = false;
    for (auto l : laneList) anySolo |= (bool)l["solo"];
    auto l = lane(index);
    const bool sub = isSubLane(index);
    auto parent = sub ? lane(parentLaneOf(index)) : ValueTree();
    const bool muted = (bool)l["muted"] || (parent.isValid() && (bool)parent["muted"]);
    const bool soloed = (bool)l["solo"] || (parent.isValid() && (bool)parent["solo"]);
    return muted || (anySolo && !soloed);
}

void PlaylistModel::applyLaneMutes() {
    for (auto* c : mediaClips()) {
        if (!c->state.hasProperty("minidawOwnMute"))
            c->state.setProperty("minidawOwnMute", c->isMuted(), nullptr);
        bool muted = (bool)c->state["minidawOwnMute"] || laneMuted(laneOf(*c));
        c->state.setProperty(te::IDs::mute, muted, nullptr);
    }
}

ValueTree PlaylistModel::automationClips() const {
    return automationList;
}

ValueTree PlaylistModel::selectedTarget(const ValueTree& clip) const {
    for (auto t : targets)
        if (t["plugin"] == clip["plugin"] && t["parameter"] == clip["parameter"])
            return t;
    return {};
}

te::AutomatableParameter* PlaylistModel::parameter(const ValueTree& value) const {
    auto pluginID = value["plugin"].toString(), paramID = value["parameter"].toString();
    for (auto* plugin : te::getAllPlugins(edit, true))
        if (plugin->itemID.toString() == pluginID)
            for (auto* param : plugin->getAutomatableParameters())
                if (param->paramID == paramID) return param;
    return nullptr;
}

void PlaylistModel::bind(ValueTree clip, te::AutomatableParameter& param) {
    auto* plugin = param.getPlugin();
    if (!plugin) return;
    clip.setProperty("plugin", plugin->itemID.toString(), undo());
    clip.setProperty("parameter", param.paramID, undo());
    clip.setProperty("name", plugin->getName() + " / " + param.getParameterName(), undo());
    if (!selectedTarget(clip).isValid()) {
        ValueTree target("TARGET");
        target.setProperty("plugin", plugin->itemID.toString(), nullptr);
        target.setProperty("parameter", param.paramID, nullptr);
        target.setProperty("baseline", param.getCurrentValue(), nullptr);
        target.setProperty("beats", param.getCurve().timeBase == te::AutomationCurve::TimeBase::beats, nullptr);
        ValueTree base("BASE");
        auto curve = param.getCurve().state.createCopy();
        if (!curve.isValid()) curve = ValueTree("AUTOMATIONCURVE");
        base.addChild(curve, -1, nullptr);
        target.addChild(base, -1, nullptr);
        targets.addChild(target, -1, undo());
    }
    needsCompile = true;
}

ValueTree PlaylistModel::createAutomation(te::AutomatableParameter& param, int laneIndex, double start, double length) {
    ValueTree clip("AUTOMATION_CLIP");
    clip.setProperty("id", uid(), nullptr);
    clip.setProperty("lane", laneID(laneIndex), nullptr);
    clip.setProperty("start", jmax(0.0, start), nullptr);
    clip.setProperty("length", jmax(.02, length), nullptr);
    clip.setProperty("offset", 0.0, nullptr);
    double value = param.valueRange.convertTo0to1(param.getCurrentValue());
    clip.setProperty("default", value, nullptr);
    addPoint(clip, 0, value, nullptr);
    addPoint(clip, length, value, nullptr);
    automationList.addChild(clip, -1, undo());
    bind(clip, param);
    return clip;
}

void PlaylistModel::addPoint(ValueTree clip, double sourceTime, double value, UndoManager* manager) {
    ValueTree point("POINT");
    point.setProperty("time", sourceTime, nullptr);
    point.setProperty("value", jlimit(0.0, 1.0, value), nullptr);
    clip.addChild(point, -1, manager);
}

PlaylistModel::Points PlaylistModel::points(ValueTree clip) {
    Points result;
    for (auto p : clip)
        if (p.hasType("POINT"))
            result.emplace_back((double)p["time"], (double)p["value"]);
    std::stable_sort(result.begin(), result.end());
    return result;
}

double PlaylistModel::evaluate(const Points& pts, double sourceTime, double defaultValue, bool stepped) {
    if (pts.empty()) return defaultValue;
    if (sourceTime <= pts.front().first) return pts.front().second;
    for (size_t i = 1; i < pts.size(); ++i) {
        if (sourceTime < pts[i].first) {
            auto a = pts[i - 1], b = pts[i];
            if (stepped || b.first <= a.first) return a.second;
            return a.second + (b.second - a.second) * (sourceTime - a.first) / (b.first - a.first);
        }
    }
    return pts.back().second;
}

double PlaylistModel::evaluate(ValueTree clip, double sourceTime) {
    return evaluate(points(clip), sourceTime, clip.getProperty("default", .5), clip["stepped"]);
}

ValueTree PlaylistModel::duplicateAutomation(ValueTree original, double at, int destination) {
    auto copy = original.createCopy();
    copy.setProperty("id", uid(), nullptr);
    copy.setProperty("start", at, nullptr);
    copy.setProperty("lane", laneID(destination), nullptr);
    automationList.addChild(copy, -1, undo());
    return copy;
}

void PlaylistModel::removeAutomation(ValueTree clip) {
    automationList.removeChild(clip, undo());
}

bool PlaylistModel::splitAutomation(ValueTree c, double at) {
    if (!c.isValid()) return false;
    double start = c["start"], end = start + (double)c["length"];
    if (at <= start + 1e-4 || at >= end - 1e-4) return false;
    auto tail = duplicateAutomation(c, at, laneIndex(c["lane"].toString()));
    tail.setProperty("length", end - at, undo());
    tail.setProperty("offset", (double)c["offset"] + at - start, undo());
    c.setProperty("length", at - start, undo());
    needsCompile = true;
    return true;
}

void PlaylistModel::compileAutomation() {
    if (!needsCompile) return;
    needsCompile = false;
    // Derived DSP curves deliberately bypass UndoManager. Only clip metadata
    // is user-authored; undo/redo recompiles it without creating extra steps.
    for (auto target : targets) {
        auto* p = parameter(target);
        if (!p) continue;
        auto backup = target.getChildWithName("BASE").getChild(0);
        te::AutomationCurve base(edit, (bool)target["beats"] ? te::AutomationCurve::TimeBase::beats : te::AutomationCurve::TimeBase::time, {}, backup);
        auto baseline = (float)target["baseline"];
        std::vector<ValueTree> clips;
        std::vector<double> times { 0.0 };
        for (int i = 0; i < base.getNumPoints(); ++i)
            times.push_back(base.getPointTime(i).inSeconds());
        for (auto c : automationList) {
            if (c["plugin"] == target["plugin"] && c["parameter"] == target["parameter"]
                && !(bool)c["muted"] && !laneMuted(laneIndex(c["lane"].toString()))) {
                clips.push_back(c);
                double start = c["start"], end = start + (double)c["length"], offset = c["offset"];
                for (auto t : { jmax(0.0, start - .00001), start, jmax(start, end - .00001), end })
                    times.push_back(t);
                for (auto point : c) {
                    if (point.hasType("POINT")) {
                        double t = start + (double)point["time"] - offset;
                        if (t > start && t < end) {
                            times.push_back(t);
                            if ((bool)c["stepped"]) times.push_back(jmax(start, t - .00001));
                        }
                    }
                }
            }
        }
        auto& out = p->getCurve();
        if (clips.empty() && (bool)target["restored"]) continue;
        out.clear(nullptr);
        if (clips.empty()) {
            for (int i = 0; i < base.getNumPoints(); ++i)
                out.addPoint(base.getPointTime(i), base.getPointValue(i), base.getPointCurve(i), nullptr);
            if (base.getNumPoints() == 0) out.addPoint(tp(0), baseline, 0, nullptr);
            target.setProperty("restored", true, nullptr);
            continue;
        }
        target.setProperty("restored", false, nullptr);
        std::stable_sort(clips.begin(), clips.end(), [](auto a, auto b) { return (double)a["start"] < (double)b["start"]; });
        std::sort(times.begin(), times.end());
        times.erase(std::unique(times.begin(), times.end()), times.end());
        for (auto t : times) {
            ValueTree winner;
            for (auto c : clips)
                if (t >= (double)c["start"] && t < (double)c["start"] + (double)c["length"])
                    winner = c;
            float value = base.getValueAt(tp(t), baseline);
            if (winner.isValid())
                value = p->valueRange.convertFrom0to1((float)evaluate(winner, t - (double)winner["start"] + (double)winner["offset"]));
            out.addPoint(tp(t), value, 0, nullptr);
        }
    }
    needsCompile = false;
}

void PlaylistModel::invalidateAutomation() {
    needsCompile = true;
}

} // namespace minidaw
