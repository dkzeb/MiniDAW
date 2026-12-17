#include "ui/editors/AutomationEditor.h"
#include "core/EditTool.h"
#include "core/TimeUtils.h"
#include "engine/PlaylistModel.h"
#include "engine/Session.h"
#include "ui/theme/Theme.h"

#include <cmath>

namespace minidaw {

using namespace juce;

AutomationEditor::AutomationEditor(Session& session, ValueTree c)
    : s(session), clip(c), tools(s.tool) {
    setWantsKeyboardFocus(true);
    clip.addListener(this);
    addAndMakeVisible(tools);
    addAndMakeVisible(stepped);
    stepped.setToggleState(clip["stepped"], dontSendNotification);
    stepped.onClick = [this] {
        s.edit->getUndoManager().beginNewTransaction("Automation shape");
        clip.setProperty("stepped", stepped.getToggleState(), s.playlist->undo());
        update();
    };
    tools.changed = [this] { if (toolChanged) toolChanged(); };
    setSize(900, 430);
}

AutomationEditor::~AutomationEditor() {
    clip.removeListener(this);
}

Rectangle<int> AutomationEditor::area() const {
    return getLocalBounds().withTrimmedTop(88).withTrimmedBottom(30).reduced(48, 4);
}

double AutomationEditor::localTime(int x) const {
    auto a = area();
    return jlimit(0.0, (double)clip["length"], (x - a.getX()) * (double)clip["length"] / jmax(1, a.getWidth()));
}

double AutomationEditor::sourceTime(int x) const {
    double absolute = (double)clip["start"] + localTime(x);
    auto beat = s.edit->tempoSequence.toBeats(tp(absolute)).inBeats();
    double snapped = s.edit->tempoSequence.toTime(bp(std::round(beat * 4) / 4)).inSeconds() - (double)clip["start"];
    return (double)clip["offset"] + jlimit(0.0, (double)clip["length"], snapped);
}

double AutomationEditor::value(int y) const {
    auto a = area();
    return jlimit(0.0, 1.0, 1.0 - (y - a.getY()) / (double)jmax(1, a.getHeight()));
}

Point<float> AutomationEditor::point(ValueTree p) const {
    auto a = area();
    return {
        (float)(a.getX() + ((double)p["time"] - (double)clip["offset"]) / (double)clip["length"] * a.getWidth()),
        (float)(a.getBottom() - (double)p["value"] * a.getHeight())
    };
}

void AutomationEditor::update() {
    s.playlist->compileAutomation();
    repaint();
}

void AutomationEditor::prune() {
    for (int i = sel.size(); --i >= 0;)
        if (sel[i].getParent() != clip) sel.remove(i);
}

void AutomationEditor::brushAt(Point<int> p) {
    if (!area().expanded(6).contains(p) || std::abs(p.x - lastBrushX) < 6) return;
    lastBrushX = p.x;
    double t = (double)clip["offset"] + localTime(p.x), v = value(p.y);
    for (auto pt : clip) {
        if (pt.hasType("POINT") && std::abs((double)pt["time"] - t) < 0.01) {
            pt.setProperty("value", v, s.playlist->undo());
            update();
            return;
        }
    }
    PlaylistModel::addPoint(clip, t, v, s.playlist->undo());
    update();
}

void AutomationEditor::resized() {
    tools.setBounds(14, 36, 240, 26);
    stepped.setBounds(getWidth() - 140, 10, 130, 28);
}

void AutomationEditor::paint(Graphics& g) {
    g.fillAll(Palette::bg);
    g.setColour(Palette::ink);
    g.setFont(14.0f);
    g.drawText(clip["name"].toString(), 14, 8, getWidth() - 170, 26, Justification::centredLeft);
    g.setColour(Palette::ink.withAlpha(.5f));
    g.setFont(11.0f);
    g.drawText("V select/box   P pen   B brush   C cut/delete   Del delete selected", 264, 38, getWidth() - 278, 22, Justification::centredLeft);

    auto a = area();
    g.setColour(Palette::panel);
    g.fillRect(a);
    g.setFont(10.0f);
    for (int i = 0; i <= 4; ++i) {
        int y = a.getY() + i * a.getHeight() / 4;
        g.setColour(Colour(0xff344450));
        g.drawHorizontalLine(y, (float)a.getX(), (float)a.getRight());
        g.setColour(Palette::ink.withAlpha(.6f));
        g.drawText(String(100 - i * 25) + "%", 2, y - 8, 40, 16, Justification::centredRight);
    }
    for (int i = 0; i <= 8; ++i) {
        int x = a.getX() + i * a.getWidth() / 8;
        g.setColour(Colour(0xff344450));
        g.drawVerticalLine(x, (float)a.getY(), (float)a.getBottom());
        g.setColour(Palette::ink.withAlpha(.6f));
        g.drawText(String(i * (double)clip["length"] / 8, 2) + "s", x - 25, a.getBottom() + 5, 50, 18, Justification::centred);
    }

    auto samples = PlaylistModel::points(clip);
    Path path;
    for (int x = a.getX(); x <= a.getRight(); x += 2) {
        auto v = PlaylistModel::evaluate(samples, (double)clip["offset"] + localTime(x), clip["default"], clip["stepped"]);
        float y = (float)(a.getBottom() - v * a.getHeight());
        if (x == a.getX()) path.startNewSubPath((float)x, y);
        else path.lineTo((float)x, y);
    }
    g.setColour(Colour(0xffdbaa70));
    g.strokePath(path, PathStrokeType(2));

    for (auto p : clip) {
        if (p.hasType("POINT")) {
            auto pos = point(p);
            if (!a.toFloat().expanded(3).contains(pos)) continue;
            bool selected = p == dragging || sel.contains(p);
            g.setColour(selected ? Colours::white : Colour(0xffdbaa70));
            g.fillEllipse(pos.x - 4, pos.y - 4, 8, 8);
        }
    }
    if (!box.isEmpty()) {
        g.setColour(Colours::white.withAlpha(.15f));
        g.fillRect(box);
        g.setColour(Colours::white.withAlpha(.8f));
        g.drawRect(box);
    }
}

void AutomationEditor::mouseDown(const MouseEvent& e) {
    grabKeyboardFocus();
    dragging = {};
    mode = 0;
    box = {};
    lastBrushX = -999;
    prune();
    if (!area().expanded(6).contains(e.getPosition())) return;
    s.edit->getUndoManager().beginNewTransaction("Edit automation points");
    ValueTree hit;
    for (auto p : clip)
        if (p.hasType("POINT") && point(p).getDistanceFrom(e.position) < 9) { hit = p; break; }
    if (e.mods.isPopupMenu() || s.tool == toolCut) {
        if (hit.isValid()) {
            sel.removeFirstMatchingValue(hit);
            clip.removeChild(hit, s.playlist->undo());
            update();
        }
        return;
    }
    if (s.tool == toolBrush) { mode = 3; brushAt(e.getPosition()); return; }
    if (hit.isValid()) {
        if (e.mods.isShiftDown()) {
            if (sel.contains(hit)) sel.removeFirstMatchingValue(hit);
            else sel.add(hit);
        } else if (!sel.contains(hit)) {
            sel.clear();
            sel.add(hit);
        }
        dragging = hit;
        down = e.getPosition();
        origin.clear();
        for (auto p : sel) origin.emplace_back((double)p["time"], (double)p["value"]);
        mode = 1;
        update();
        return;
    }
    if (s.tool == toolPen) {
        PlaylistModel::addPoint(clip, sourceTime(e.x), value(e.y), s.playlist->undo());
        dragging = clip.getChild(clip.getNumChildren() - 1);
        sel.clear();
        sel.add(dragging);
        down = e.getPosition();
        origin.clear();
        origin.emplace_back((double)dragging["time"], (double)dragging["value"]);
        mode = 1;
        update();
        return;
    }
    if (!e.mods.isShiftDown()) sel.clear();
    down = e.getPosition();
    mode = 2;
    repaint();
}

void AutomationEditor::mouseDrag(const MouseEvent& e) {
    if (mode == 3) { brushAt(e.getPosition()); return; }
    if (mode == 2) {
        box = Rectangle<int>(down, e.getPosition());
        if (!e.mods.isShiftDown()) sel.clear();
        for (auto p : clip)
            if (p.hasType("POINT") && box.toFloat().contains(point(p)))
                sel.addIfNotAlreadyThere(p);
        repaint();
        return;
    }
    if (mode != 1 || !dragging.isValid()) return;
    if (sel.size() <= 1) {
        dragging.setProperty("time", sourceTime(e.x), s.playlist->undo());
        dragging.setProperty("value", value(e.y), s.playlist->undo());
    } else {
        auto a = area();
        double dt = (e.x - down.x) * (double)clip["length"] / jmax(1, a.getWidth());
        double dv = -(e.y - down.y) / (double)jmax(1, a.getHeight());
        double off = clip["offset"], len = clip["length"];
        for (int i = 0; i < sel.size() && i < (int)origin.size(); ++i) {
            sel[i].setProperty("time", jlimit(off, off + len, origin[(size_t)i].first + dt), s.playlist->undo());
            sel[i].setProperty("value", jlimit(0.0, 1.0, origin[(size_t)i].second + dv), s.playlist->undo());
        }
    }
    update();
}

void AutomationEditor::mouseUp(const MouseEvent&) {
    dragging = {};
    mode = 0;
    box = {};
    repaint();
}

bool AutomationEditor::keyPressed(const KeyPress& k) {
    auto c = CharacterFunctions::toLowerCase(k.getTextCharacter());
    if (k.getKeyCode() == KeyPress::deleteKey || k.getKeyCode() == KeyPress::backspaceKey) {
        prune();
        if (sel.isEmpty()) return true;
        s.edit->getUndoManager().beginNewTransaction("Delete automation points");
        for (auto p : sel) clip.removeChild(p, s.playlist->undo());
        sel.clear();
        update();
        return true;
    }
    if (k.getModifiers().isAnyModifierKeyDown()) return false;
    int t = c == 'v' ? toolSelect : c == 'p' ? toolPen : c == 'b' ? toolBrush : c == 'c' ? toolCut : -1;
    if (t < 0) return false;
    s.tool = t;
    tools.sync();
    if (toolChanged) toolChanged();
    return true;
}

} // namespace minidaw
