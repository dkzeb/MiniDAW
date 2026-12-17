#include "ui/editors/PianoRoll.h"
#include "core/EditTool.h"
#include "core/MusicTheory.h"
#include "core/TimeUtils.h"
#include "engine/Session.h"
#include "ui/theme/Theme.h"

#include <cctype>
#include <cmath>

namespace minidaw {

using namespace juce;

PianoRoll::PianoRoll(Session& session, te::MidiClip::Ptr c) : s(session), clip(c) {
    updateSize();
    setWantsKeyboardFocus(true);
}

void PianoRoll::stopKeyPreview() {
    if (previewPitch < 0) return;
    if (auto* t = dynamic_cast<te::AudioTrack*>(clip->getTrack()))
        t->injectLiveMidiMessage(MidiMessage::noteOff(1, previewPitch), {});
    previewPitch = -1;
    repaint();
}

void PianoRoll::startKeyPreview(int pitch) {
    pitch = jlimit(0, topNote, pitch);
    if (pitch == previewPitch) return;
    stopKeyPreview();
    previewPitch = pitch;
    if (auto* t = dynamic_cast<te::AudioTrack*>(clip->getTrack()))
        t->injectLiveMidiMessage(MidiMessage::noteOn(1, pitch, 0.8f), {});
    repaint();
}

UndoManager* PianoRoll::um() {
    return &s.edit->getUndoManager();
}

Rectangle<int> PianoRoll::noteRect(te::MidiNote& n) const {
    return {
        keys + roundToInt(n.getStartBeat().inBeats() * beatWidth),
        (topNote - n.getNoteNumber()) * noteHeight,
        jmax(4, roundToInt(n.getLengthBeats().inBeats() * beatWidth)),
        jmax(4, noteHeight - 1)
    };
}

double PianoRoll::snapBeat(int x) const {
    return jmax(0.0, std::floor((x - keys) / beatWidth * 4) / 4);
}

te::MidiNote* PianoRoll::noteAt(Point<int> p) {
    te::MidiNote* hit = nullptr;
    for (auto* n : clip->getSequence().getNotes())
        if (noteRect(*n).contains(p)) hit = n;
    return hit;
}

void PianoRoll::extendClipTo(double beat) {
    auto end = s.edit->tempoSequence.toTime(s.edit->tempoSequence.toBeats(clip->getPosition().getStart()) + bd(beat));
    if (end > clip->getPosition().getEnd()) clip->setLength(end - clip->getPosition().getStart(), true);
}

void PianoRoll::prune() {
    auto notes = clip->getSequence().getNotes();
    for (int i = sel.size(); --i >= 0;)
        if (!notes.contains(sel[i])) sel.remove(i);
}

int PianoRoll::pitchOnGrid(int pitch) const {
    pitch = jlimit(0, 127, pitch);
    if (!scaleLock) return pitch;
    const int scale = s.scaleKey();
    if (MusicTheory::inScale(scale, pitch)) return pitch;
    if (pitch > 0 && MusicTheory::inScale(scale, pitch - 1)) return pitch - 1;
    return jmin(127, pitch + 1);
}

te::MidiNote* PianoRoll::addAt(double beat, int pitch, double length) {
    auto* n = clip->getSequence().addNote(pitchOnGrid(pitch), bp(beat), bd(length), 100, 0, um());
    extendClipTo(beat + length);
    return n;
}

void PianoRoll::brushAt(Point<int> p) {
    if (p.x < keys) return;
    int cx = (int)std::floor((p.x - keys) / beatWidth * 4), cy = p.y / noteHeight;
    if (cx == lastCellX && cy == lastCellY) return;
    lastCellX = cx;
    lastCellY = cy;
    double beat = jmax(0.0, cx / 4.0);
    int pitch = pitchOnGrid(topNote - cy);
    for (auto* n : clip->getSequence().getNotes())
        if (n->getNoteNumber() == pitch && std::abs(n->getStartBeat().inBeats() - beat) < 1e-6) return;
    addAt(beat, pitch, .25);
}

void PianoRoll::cutAt(te::MidiNote& n, double beat) {
    double start = n.getStartBeat().inBeats(), length = n.getLengthBeats().inBeats();
    if (beat <= start + 1e-6 || beat >= start + length - 1e-6) return;
    int pitch = n.getNoteNumber(), velocity = n.getVelocity();
    double rest = start + length - beat;
    n.setStartAndLength(bp(start), bd(beat - start), um());
    clip->getSequence().addNote(pitch, bp(beat), bd(rest), velocity, 0, um());
}

void PianoRoll::applyNoteAction(int id) {
    if (id >= 10 && id <= 13) { quantizeDivisions = 1 << (id - 10); return; }
    if (id >= 21 && id <= 24) { quantizeStrength = (id - 20) * .25; return; }
    if (id >= 30 && id <= 33) { quantizeSwing = (id - 30) * .1; return; }
    if (id != 1 && id != 2 && (id < 40 || id > 43)) return;
    prune();
    auto notes = sel.isEmpty() ? clip->getSequence().getNotes() : sel;
    if (notes.isEmpty()) return;
    const double step = 1.0 / quantizeDivisions;
    auto& random = Random::getSystemRandom();
    int semitones = 0;
    if (id >= 40) {
        constexpr int shifts[] { -12, -1, 1, 12 };
        semitones = shifts[id - 40];
        for (auto* note : notes) {
            if (!isPositiveAndBelow(note->getNoteNumber() + semitones, 128)) {
                AlertWindow::showMessageBoxAsync(MessageBoxIconType::InfoIcon, "Transpose", "The selected notes would exceed MIDI's pitch range.");
                return;
            }
        }
    }
    um()->beginNewTransaction(id == 1 ? "Quantize MIDI notes" : id == 2 ? "Humanize MIDI notes" : "Transpose MIDI notes");
    for (auto* note : notes) {
        if (semitones) {
            note->setNoteNumber(note->getNoteNumber() + semitones, um());
            continue;
        }
        const double start = note->getStartBeat().inBeats();
        const auto length = note->getLengthBeats();
        double position = start;
        if (id == 1) {
            position = MusicTheory::quantizedMidiStart(start, step, quantizeStrength, quantizeSwing);
        } else {
            position += (random.nextDouble() - .5) * .05;
            note->setVelocity(jlimit(1, 127, note->getVelocity() + random.nextInt(9) - 4), um());
        }
        position = jmax(0.0, position);
        note->setStartAndLength(bp(position), length, um());
    }
    updateSize();
    repaint();
    if (viewChanged) viewChanged();
}

double PianoRoll::totalBeats() const {
    double b = 32.0;
    for (auto* n : clip->getSequence().getNotes())
        b = jmax(b, n->getStartBeat().inBeats() + n->getLengthBeats().inBeats() + 8.0);
    return b;
}

void PianoRoll::updateSize() {
    setSize(jmax(1000, keys + roundToInt(totalBeats() * beatWidth)), (topNote + 1) * noteHeight);
}

void PianoRoll::centreOnNotes(Viewport& v) {
    int lo = 127, hi = 0;
    for (auto* n : clip->getSequence().getNotes()) {
        lo = jmin(lo, n->getNoteNumber());
        hi = jmax(hi, n->getNoteNumber());
    }
    int pitch = hi >= lo ? (lo + hi) / 2 : 60;
    v.setViewPosition(0, jmax(0, (topNote - pitch) * noteHeight - v.getHeight() / 2));
}

void PianoRoll::paint(Graphics& g) {
    g.fillAll(Palette::bg);
    g.setFont(10.0f);
    auto clipArea = g.getClipBounds();
    const auto scale = s.scaleKey();
    for (int p = 0; p <= topNote; ++p) {
        int y = (topNote - p) * noteHeight;
        if (y + noteHeight < clipArea.getY() || y > clipArea.getBottom()) continue;
        bool black = (p % 12 == 1 || p % 12 == 3 || p % 12 == 6 || p % 12 == 8 || p % 12 == 10);
        auto stripe = black ? Palette::recessed : Palette::panel;
        if (scale != 0 && MusicTheory::inScale(scale, p))
            stripe = stripe.interpolatedWith(Palette::accent, .11f);
        g.setColour(stripe);
        g.fillRect(0, y, getWidth(), noteHeight - 1);
        g.setColour(p == previewPitch ? Palette::accent : (black ? Colours::black : Palette::ink));
        g.fillRect(0, y, keys - 1, noteHeight - 1);
        if (noteHeight >= 9 || p % 12 == 0 || p == previewPitch) {
            g.setColour((black && p != previewPitch) ? Palette::ink : Palette::bg);
            g.drawText(MidiMessage::getMidiNoteName(p, true, true, 3), 3, y, 55, noteHeight, Justification::centredLeft);
        }
    }
    g.saveState();
    g.reduceClipRegion(keys, 0, jmax(0, getWidth() - keys), getHeight());
    const double step = beatWidth * .25;
    for (int i = jmax(0, (int)((clipArea.getX() - keys) / step));; ++i) {
        int x = keys + roundToInt(i * step);
        if (x >= clipArea.getRight()) break;
        g.setColour(i % 16 == 0 ? Palette::border.brighter(.3f) : i % 4 == 0 ? Palette::border : Palette::border.darker(.38f));
        g.drawVerticalLine(x, 0, (float)getHeight());
    }
    g.restoreState();
    for (auto* n : clip->getSequence().getNotes()) {
        auto r = noteRect(*n);
        if (!r.intersects(clipArea)) continue;
        g.setColour(Palette::accent.withAlpha(.35f + .65f * n->getVelocity() / 127));
        g.fillRoundedRectangle(r.toFloat(), 2);
        if (sel.contains(n)) {
            g.setColour(Colours::white);
            g.drawRoundedRectangle(r.toFloat(), 2, 1.5f);
        }
    }
    if (!box.isEmpty()) {
        g.setColour(Colours::white.withAlpha(.15f));
        g.fillRect(box);
        g.setColour(Colours::white.withAlpha(.8f));
        g.drawRect(box);
    }
}

void PianoRoll::showScaleOptions(Component& anchor) {
    PopupMenu menu;
    menu.addSectionHeader(s.scaleKey() ? MusicTheory::scaleName(s.scaleKey()) : "Choose the project key from Transport");
    menu.addItem(1, "Snap drawn and moved notes to scale", s.scaleKey() != 0, scaleLock);
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&anchor), [safe = SafePointer<PianoRoll>(this)](int id) {
        if (safe && id == 1) safe->scaleLock = !safe->scaleLock;
    });
}

void PianoRoll::showNoteActions(Component& anchor) {
    PopupMenu menu, grid, amount, shuffle, transpose;
    static constexpr const char* divisions[] { "1/4", "1/8", "1/16", "1/32" };
    for (int i = 0; i < 4; ++i) grid.addItem(10 + i, divisions[i], true, quantizeDivisions == (1 << i));
    for (int i = 1; i <= 4; ++i) amount.addItem(20 + i, String(i * 25) + "%", true, quantizeStrength == i * .25);
    for (int i = 0; i < 4; ++i) shuffle.addItem(30 + i, String(i * 10) + "%", true, quantizeSwing == i * .1);
    transpose.addItem(40, "Down an octave");
    transpose.addItem(41, "Down a semitone");
    transpose.addItem(42, "Up a semitone");
    transpose.addItem(43, "Up an octave");
    menu.addSectionHeader(sel.isEmpty() ? "All notes in clip" : "Selected notes");
    menu.addItem(1, "Apply quantize");
    menu.addSubMenu("Grid", grid);
    menu.addSubMenu("Strength", amount);
    menu.addSubMenu("Swing (delay odd steps)", shuffle);
    menu.addSeparator();
    menu.addSubMenu("Transpose", transpose);
    menu.addItem(2, "Humanize timing and velocity");
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&anchor),
                       [safe = SafePointer<PianoRoll>(this)](int id) {
        if (safe) safe->applyNoteAction(id);
    });
}

void PianoRoll::paintVelocity(Graphics& g, Rectangle<int> bounds, int horizontalScroll) {
    g.setColour(Palette::panel);
    g.fillRect(bounds);
    const int baseline = bounds.getBottom() - 5;
    const int range = jmax(1, bounds.getHeight() - 12);
    g.setColour(Palette::border);
    g.drawHorizontalLine(bounds.getY(), 0, (float)bounds.getWidth());
    g.drawHorizontalLine(baseline - range / 2, keys, (float)bounds.getWidth());
    g.setColour(Palette::ink.withAlpha(.66f));
    g.setFont(10.0f);
    g.drawText("Velocity", 6, bounds.getY() + 3, keys - 10, 15, Justification::centredLeft);
    g.drawText("127", 6, bounds.getY() + 18, keys - 10, 12, Justification::centredRight);
    g.drawText("0", 6, baseline - 12, keys - 10, 12, Justification::centredRight);
    g.saveState();
    g.reduceClipRegion(keys, bounds.getY(), jmax(0, bounds.getWidth() - keys), bounds.getHeight());
    for (auto* note : clip->getSequence().getNotes()) {
        const int x = noteRect(*note).getX() - horizontalScroll;
        if (x < keys || x >= bounds.getRight()) continue;
        const int height = jmax(1, range * note->getVelocity() / 127);
        g.setColour(Palette::accent);
        g.fillRect(x, baseline - height, 2, height);
    }
    g.restoreState();
}

bool PianoRoll::copySelectedNotes() {
    prune();
    if (sel.isEmpty()) return false;
    double minBeat = 1e18, maxEnd = 0.0;
    for (auto* n : sel) {
        const double st = n->getStartBeat().inBeats();
        minBeat = jmin(minBeat, st);
        maxEnd = jmax(maxEnd, st + n->getLengthBeats().inBeats());
    }
    clipboard.clear();
    for (auto* n : sel) {
        clipboard.push_back({
            n->getNoteNumber(),
            n->getStartBeat().inBeats() - minBeat,
            n->getLengthBeats().inBeats(),
            n->getVelocity()
        });
    }
    clipboardSpan = jmax(0.25, maxEnd - minBeat);
    return !clipboard.empty();
}

bool PianoRoll::pasteNotes() {
    if (clipboard.empty()) return false;
    prune();
    double insertBeat = 0.0;
    if (!sel.isEmpty()) {
        for (auto* n : sel)
            insertBeat = jmax(insertBeat, n->getStartBeat().inBeats() + n->getLengthBeats().inBeats());
    } else {
        const auto pos = s.edit->getTransport().getPosition();
        const auto clipStart = clip->getPosition().getStart();
        if (pos >= clipStart) {
            const auto rel = s.edit->tempoSequence.toBeats(pos) - s.edit->tempoSequence.toBeats(clipStart);
            insertBeat = jmax(0.0, std::round(rel.inBeats() * 4.0) / 4.0);
        }
    }
    um()->beginNewTransaction("Paste MIDI notes");
    sel.clear();
    for (const auto& item : clipboard) {
        const double beat = jmax(0.0, insertBeat + item.relBeat);
        if (auto* added = clip->getSequence().addNote(item.pitch, bp(beat), bd(item.length), item.velocity, 0, um())) {
            sel.add(added);
            extendClipTo(beat + item.length);
        }
    }
    updateSize();
    repaint();
    if (viewChanged) viewChanged();
    return !sel.isEmpty();
}

bool PianoRoll::duplicateSelectedNotes() {
    prune();
    if (sel.isEmpty()) return false;
    double minBeat = 1e18, maxEnd = 0.0;
    for (auto* n : sel) {
        const double st = n->getStartBeat().inBeats();
        minBeat = jmin(minBeat, st);
        maxEnd = jmax(maxEnd, st + n->getLengthBeats().inBeats());
    }
    const double shift = jmax(0.25, maxEnd - minBeat);
    std::vector<CopiedNote> source;
    source.reserve((size_t)sel.size());
    for (auto* n : sel)
        source.push_back({ n->getNoteNumber(), n->getStartBeat().inBeats(), n->getLengthBeats().inBeats(), n->getVelocity() });
    um()->beginNewTransaction("Duplicate MIDI notes");
    sel.clear();
    for (const auto& item : source) {
        const double beat = item.relBeat + shift;
        if (auto* added = clip->getSequence().addNote(item.pitch, bp(beat), bd(item.length), item.velocity, 0, um())) {
            sel.add(added);
            extendClipTo(beat + item.length);
        }
    }
    updateSize();
    repaint();
    if (viewChanged) viewChanged();
    return !sel.isEmpty();
}

void PianoRoll::selectAllNotes() {
    sel.clear();
    for (auto* n : clip->getSequence().getNotes()) sel.add(n);
    repaint();
}

void PianoRoll::mouseDown(const MouseEvent& e) {
    grabKeyboardFocus();
    dragging = nullptr;
    mode = 0;
    box = {};
    lastCellX = lastCellY = -1;
    prune();
    if (e.mods.isMiddleButtonDown() || (e.mods.isAltDown() && e.x >= keys)) {
        if (auto* vp = findParentComponentOfClass<Viewport>()) {
            mode = 5;
            down = e.getPosition() - vp->getViewPosition();
            panOrigX = vp->getViewPositionX();
            panOrigY = vp->getViewPositionY();
            setMouseCursor(MouseCursor::DraggingHandCursor);
        }
        return;
    }
    if (e.x < keys) {
        mode = 6;
        startKeyPreview(topNote - e.y / noteHeight);
        return;
    }
    s.edit->getUndoManager().beginNewTransaction("Edit MIDI note");
    auto* hit = noteAt(e.getPosition());
    if (e.mods.isRightButtonDown()) {
        if (hit) {
            sel.removeFirstMatchingValue(hit);
            clip->getSequence().removeNote(*hit, um());
        }
        repaint();
        return;
    }
    if (e.mods.isCommandDown()) {
        if (!e.mods.isShiftDown()) sel.clear();
        mode = 4;
        down = e.getPosition();
        repaint();
        return;
    }
    double beat = snapBeat(e.x);
    if (s.tool == toolCut) { if (hit) cutAt(*hit, beat); repaint(); return; }
    if (s.tool == toolBrush) { mode = 3; brushAt(e.getPosition()); repaint(); return; }
    if (hit) {
        shiftDuplicateArmed = false;
        shiftToggleOnClick = false;
        shiftClickNote = nullptr;
        if (e.mods.isShiftDown()) {
            if (sel.contains(hit)) {
                shiftToggleOnClick = true;
                shiftClickNote = hit;
            } else {
                sel.add(hit);
            }
            shiftDuplicateArmed = true;
        } else if (!sel.contains(hit)) {
            sel.clear();
            sel.add(hit);
        }
        dragging = hit;
        oldStart = hit->getStartBeat();
        oldLength = hit->getLengthBeats();
        oldPitch = hit->getNoteNumber();
        down = e.getPosition();
        origin.clear();
        for (auto* n : sel) origin.push_back({ n->getStartBeat().inBeats(), n->getNoteNumber() });
        mode = (!shiftDuplicateArmed && e.x > noteRect(*hit).getRight() - 8) ? 2 : 1;
        repaint();
        return;
    }
    if (s.tool == toolPen) {
        auto* n = addAt(beat, topNote - e.y / noteHeight, 1);
        if (n) {
            sel.clear();
            sel.add(n);
            dragging = n;
            oldStart = n->getStartBeat();
            oldLength = n->getLengthBeats();
            oldPitch = n->getNoteNumber();
            down = e.getPosition();
            mode = 2;
        }
        updateSize();
        repaint();
        if (viewChanged) viewChanged();
        return;
    }
    if (!e.mods.isShiftDown()) sel.clear();
    mode = 4;
    down = e.getPosition();
    repaint();
}

void PianoRoll::mouseDrag(const MouseEvent& e) {
    if (mode == 5) {
        if (auto* vp = findParentComponentOfClass<Viewport>()) {
            auto cur = e.getPosition() - vp->getViewPosition();
            vp->setViewPosition(jmax(0, panOrigX - (cur.x - down.x)), jmax(0, panOrigY - (cur.y - down.y)));
            if (viewChanged) viewChanged();
        }
        return;
    }
    if (mode == 6) { startKeyPreview(topNote - e.y / noteHeight); return; }
    if (mode == 3) { brushAt(e.getPosition()); updateSize(); repaint(); if (viewChanged) viewChanged(); return; }
    if (mode == 4) {
        box = Rectangle<int>(down, e.getPosition());
        if (!e.mods.isShiftDown()) sel.clear();
        for (auto* n : clip->getSequence().getNotes())
            if (noteRect(*n).intersects(box)) sel.addIfNotAlreadyThere(n);
        repaint();
        return;
    }
    if (!dragging) return;
    auto delta = std::round((e.x - down.x) / beatWidth * 4) / 4;
    if (mode == 2) {
        dragging->setStartAndLength(oldStart, bd(jmax(.25, oldLength.inBeats() + delta)), um());
    } else if (mode == 1) {
        if (shiftDuplicateArmed && (std::abs(e.x - down.x) >= 3 || std::abs(e.y - down.y) >= 3)) {
            shiftDuplicateArmed = false;
            shiftToggleOnClick = false;
            um()->beginNewTransaction("Duplicate MIDI notes");
            Array<te::MidiNote*> clones;
            for (auto* n : sel) {
                if (auto* clone = clip->getSequence().addNote(
                        n->getNoteNumber(), n->getStartBeat(), n->getLengthBeats(), n->getVelocity(), 0, um()))
                    clones.add(clone);
            }
            if (!clones.isEmpty()) {
                sel = clones;
                dragging = sel.getFirst();
                origin.clear();
                for (auto* n : sel) origin.push_back({ n->getStartBeat().inBeats(), n->getNoteNumber() });
            }
        }
        double lowest = 1e9;
        for (auto& o : origin) lowest = jmin(lowest, o.first);
        delta = jmax(delta, -lowest);
        int dp = -roundToInt((double)(e.y - down.y) / noteHeight);
        for (int i = 0; i < sel.size() && i < (int)origin.size(); ++i) {
            sel[i]->setStartAndLength(bp(origin[(size_t)i].first + delta), sel[i]->getLengthBeats(), um());
            sel[i]->setNoteNumber(pitchOnGrid(origin[(size_t)i].second + dp), um());
        }
    }
    repaint();
}

void PianoRoll::mouseUp(const MouseEvent&) {
    if (shiftToggleOnClick && shiftClickNote)
        sel.removeFirstMatchingValue(shiftClickNote);
    shiftDuplicateArmed = false;
    shiftToggleOnClick = false;
    shiftClickNote = nullptr;
    if (mode == 6) stopKeyPreview();
    if (mode == 1 || mode == 2)
        for (auto* n : sel) extendClipTo(n->getStartBeat().inBeats() + n->getLengthBeats().inBeats());
    mode = 0;
    box = {};
    dragging = nullptr;
    setMouseCursor(MouseCursor::NormalCursor);
    updateSize();
    repaint();
    if (viewChanged) viewChanged();
}

bool PianoRoll::keyPressed(const KeyPress& k) {
    auto c = CharacterFunctions::toLowerCase(k.getTextCharacter());
    auto isCmd = [&](char letter, int ctrlChar) {
        return k.getModifiers().isCommandDown()
            && (k.getKeyCode() == std::toupper((unsigned char)letter) || c == letter || k.getTextCharacter() == ctrlChar);
    };
    if (k == KeyPress::spaceKey) {
        auto& tr = s.edit->getTransport();
        if (tr.isPlaying()) tr.stop(false, false);
        else { s.playlist->compileAutomation(); s.playlist->applyLaneMutes(); tr.play(false); }
        return true;
    }
    if (k.getKeyCode() == KeyPress::deleteKey || k.getKeyCode() == KeyPress::backspaceKey) {
        prune();
        if (sel.isEmpty()) return true;
        s.edit->getUndoManager().beginNewTransaction("Delete MIDI notes");
        for (auto* n : sel) clip->getSequence().removeNote(*n, um());
        sel.clear();
        repaint();
        return true;
    }
    if (isCmd('a', 1)) { selectAllNotes(); return true; }
    if (isCmd('c', 3)) { copySelectedNotes(); return true; }
    if (isCmd('v', 22)) { pasteNotes(); return true; }
    if (isCmd('d', 4)) { duplicateSelectedNotes(); return true; }
    if (isCmd('z', 26)) {
        if (k.getModifiers().isShiftDown()) um()->redo();
        else um()->undo();
        sel.clear();
        updateSize();
        repaint();
        if (viewChanged) viewChanged();
        return true;
    }
    if (k.getModifiers().isAnyModifierKeyDown()) return false;
    int t = c == 'v' ? toolSelect : c == 'p' ? toolPen : c == 'b' ? toolBrush : c == 'c' ? toolCut : -1;
    if (t < 0) return false;
    s.tool = t;
    if (toolChanged) toolChanged();
    return true;
}

void PianoRoll::mouseWheelMove(const MouseEvent& e, const MouseWheelDetails& w) {
    if (e.mods.isAltDown()) {
        if (auto* n = noteAt(e.getPosition())) {
            s.edit->getUndoManager().beginNewTransaction("Note velocity");
            n->setVelocity(jlimit(1, 127, n->getVelocity() + (w.deltaY > 0 ? 5 : -5)), um());
            repaint();
        }
        return;
    }
    if (e.mods.isCtrlDown() && e.mods.isShiftDown()) {
        auto* vp = findParentComponentOfClass<Viewport>();
        int viewY = vp ? e.y - vp->getViewPositionY() : e.y;
        double anchorPitch = e.y / (double)jmax(1, noteHeight);
        noteHeight = jlimit(6, 28, roundToInt(noteHeight * std::pow(1.25, w.deltaY * 4)));
        updateSize();
        if (vp) vp->setViewPosition(vp->getViewPositionX(), jmax(0, roundToInt(anchorPitch * noteHeight - viewY)));
        repaint();
        if (viewChanged) viewChanged();
        return;
    }
    if (e.mods.isCtrlDown()) {
        auto* vp = findParentComponentOfClass<Viewport>();
        int viewX = vp ? e.x - vp->getViewPositionX() : e.x;
        double anchorBeat = (e.x - keys) / beatWidth;
        beatWidth = jlimit(15.0, 300.0, beatWidth * std::pow(1.3, w.deltaY * 4));
        updateSize();
        if (vp) vp->setViewPosition(jmax(0, roundToInt(anchorBeat * beatWidth - (viewX - keys))), vp->getViewPositionY());
        repaint();
        if (viewChanged) viewChanged();
        return;
    }
    if (e.mods.isShiftDown() || std::abs(w.deltaX) > .01f) {
        if (auto* vp = findParentComponentOfClass<Viewport>()) {
            vp->setViewPosition(jmax(0, vp->getViewPositionX() - roundToInt((w.deltaX + w.deltaY) * 120)), vp->getViewPositionY());
            if (viewChanged) viewChanged();
        }
        return;
    }
    Component::mouseWheelMove(e, w);
    if (viewChanged) viewChanged();
}

} // namespace minidaw
