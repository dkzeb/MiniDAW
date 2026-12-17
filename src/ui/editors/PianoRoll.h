#pragma once

#include <JuceHeader.h>
#include <tracktion_engine/tracktion_engine.h>
#include <functional>
#include <utility>
#include <vector>

namespace minidaw {

namespace te = tracktion;
class Session;

class PianoRoll : public juce::Component {
public:
    double beatWidth = 50;
    int noteHeight = 12;
    std::function<void()> toolChanged, viewChanged;

    PianoRoll(Session& session, te::MidiClip::Ptr c);

    double totalBeats() const;
    void updateSize();
    void centreOnNotes(juce::Viewport& v);
    void showScaleOptions(juce::Component& anchor);
    void showNoteActions(juce::Component& anchor);
    void paintVelocity(juce::Graphics& g, juce::Rectangle<int> bounds, int horizontalScroll);
    bool copySelectedNotes();
    bool pasteNotes();
    bool duplicateSelectedNotes();
    void selectAllNotes();

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& k) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;

private:
    static constexpr int keys = 60, topNote = 127;

    Session& s;
    te::MidiClip::Ptr clip;
    te::MidiNote* dragging = nullptr;
    te::BeatPosition oldStart;
    te::BeatDuration oldLength;
    int oldPitch = 60;
    juce::Point<int> down;
    int mode = 0; // 1 move selection, 2 resize, 3 brush, 4 box select, 5 pan, 6 key preview
    int previewPitch = -1, panOrigX = 0, panOrigY = 0;
    juce::Array<te::MidiNote*> sel;
    std::vector<std::pair<double, int>> origin;
    juce::Rectangle<int> box;
    int lastCellX = -1, lastCellY = -1;
    bool scaleLock = false;
    bool shiftDuplicateArmed = false, shiftToggleOnClick = false;
    te::MidiNote* shiftClickNote = nullptr;
    struct CopiedNote { int pitch = 60; double relBeat = 0.0; double length = 0.25; int velocity = 100; };
    std::vector<CopiedNote> clipboard;
    double clipboardSpan = 0.0;
    int quantizeDivisions = 4;
    double quantizeStrength = 1.0, quantizeSwing = 0.0;

    void stopKeyPreview();
    void startKeyPreview(int pitch);
    juce::UndoManager* um();
    juce::Rectangle<int> noteRect(te::MidiNote& n) const;
    double snapBeat(int x) const;
    te::MidiNote* noteAt(juce::Point<int> p);
    void extendClipTo(double beat);
    void prune();
    int pitchOnGrid(int pitch) const;
    te::MidiNote* addAt(double beat, int pitch, double length);
    void brushAt(juce::Point<int> p);
    void cutAt(te::MidiNote& n, double beat);
    void applyNoteAction(int id);
};

} // namespace minidaw
