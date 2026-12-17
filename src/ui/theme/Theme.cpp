#include "ui/theme/Theme.h"

#include <cmath>

namespace minidaw {

using namespace juce;

Colour Palette::channelColour(int index) {
    constexpr uint32 colours[] { 0xff28c5ae, 0xffeeb259, 0xffa48be3, 0xff39c7aa, 0xff9279cf, 0xfff1a94d };
    return Colour(colours[index % 6]);
}

void drawVectorIcon(Graphics& g, Rectangle<float> r, const String& id, Colour col) {
    g.setColour(col);
    float cx = r.getCentreX(), cy = r.getCentreY();
    if (id == "Select") {
        Path p;
        p.startNewSubPath(cx - 4, cy - 6);
        p.lineTo(cx - 4, cy + 5);
        p.lineTo(cx - 1, cy + 2);
        p.lineTo(cx + 2, cy + 6);
        p.lineTo(cx + 4, cy + 5);
        p.lineTo(cx + 1, cy + 1);
        p.lineTo(cx + 5, cy + 1);
        p.closeSubPath();
        g.fillPath(p);
    } else if (id == "Pen") {
        g.drawLine(cx - 4, cy + 4, cx + 4, cy - 4, 2.0f);
        Path tip;
        tip.addTriangle(cx - 5, cy + 5, cx - 4, cy + 2, cx - 2, cy + 4);
        g.fillPath(tip);
    } else if (id == "Brush") {
        g.drawLine(cx - 4, cy + 4, cx + 1, cy - 1, 2.0f);
        g.fillEllipse(cx, cy - 5, 5, 5);
    } else if (id == "Cut") {
        g.drawEllipse(cx - 6, cy + 1, 4, 4, 1.4f);
        g.drawEllipse(cx + 2, cy + 1, 4, 4, 1.4f);
        g.drawLine(cx - 3, cy + 2, cx + 3, cy - 5, 1.5f);
        g.drawLine(cx + 3, cy + 2, cx - 3, cy - 5, 1.5f);
    } else if (id == "Undo" || id == "Redo") {
        float dir = id == "Undo" ? -1.0f : 1.0f;
        Path p;
        p.addCentredArc(cx, cy + 1, 5, 4, 0, dir < 0 ? -1.6f : 0.3f, dir < 0 ? 1.3f : 2.4f, true);
        g.strokePath(p, PathStrokeType(1.6f));
        Path a;
        a.addTriangle(cx + dir * 5, cy - 2, cx + dir * 2, cy - 5, cx + dir * 2, cy + 1);
        g.fillPath(a);
    } else if (id == "Rewind") {
        g.fillRect(cx - 5, cy - 5, 2.0f, 10.0f);
        Path p;
        p.addTriangle(cx - 2, cy, cx + 5, cy - 5, cx + 5, cy + 5);
        g.fillPath(p);
    } else if (id == "Stop") {
        g.fillRoundedRectangle(cx - 4.5f, cy - 4.5f, 9.0f, 9.0f, 1.5f);
    } else if (id == "Play") {
        Path p;
        p.addTriangle(cx - 4, cy - 5.5f, cx - 4, cy + 5.5f, cx + 5.5f, cy);
        g.fillPath(p);
    } else if (id == "Rec") {
        g.fillEllipse(cx - 5.5f, cy - 5.5f, 11.0f, 11.0f);
    } else if (id == "Loop") {
        g.drawRoundedRectangle(cx - 6, cy - 4, 12, 8, 3.5f, 1.6f);
        Path a;
        a.addTriangle(cx + 6, cy, cx + 3, cy - 3, cx + 3, cy + 3);
        g.fillPath(a);
    } else if (id == "Click") {
        Path t;
        t.startNewSubPath(cx - 5, cy + 5);
        t.lineTo(cx + 5, cy + 5);
        t.lineTo(cx + 2, cy - 5);
        t.lineTo(cx - 2, cy - 5);
        t.closeSubPath();
        g.strokePath(t, PathStrokeType(1.4f));
        g.drawLine(cx, cy + 4, cx + 4, cy - 4, 1.6f);
    } else if (id == "Link") {
        g.drawRoundedRectangle(cx - 6, cy - 3, 7, 6, 3.0f, 1.5f);
        g.drawRoundedRectangle(cx - 1, cy - 3, 7, 6, 3.0f, 1.5f);
    } else if (id == "Settings") {
        g.drawEllipse(cx - 4.5f, cy - 4.5f, 9, 9, 2.0f);
        for (int i = 0; i < 6; ++i) {
            float a = i * MathConstants<float>::pi / 3.0f;
            g.drawLine(cx + std::cos(a) * 4.5f, cy + std::sin(a) * 4.5f, cx + std::cos(a) * 6.8f, cy + std::sin(a) * 6.8f, 2.0f);
        }
    } else if (id == "Playlist") {
        g.fillRoundedRectangle(cx - 6.5f, cy - 5.0f, 8.0f, 2.5f, 1.0f);
        g.fillRoundedRectangle(cx - 2.5f, cy - 1.2f, 9.0f, 2.5f, 1.0f);
        g.fillRoundedRectangle(cx - 6.5f, cy + 2.5f, 11.0f, 2.5f, 1.0f);
    } else if (id == "Piano") {
        g.drawRoundedRectangle(cx - 6.5f, cy - 5.0f, 13.0f, 10.0f, 1.5f, 1.4f);
        g.drawLine(cx - 2.2f, cy - 5.0f, cx - 2.2f, cy + 5.0f, 1.1f);
        g.drawLine(cx + 2.2f, cy - 5.0f, cx + 2.2f, cy + 5.0f, 1.1f);
        g.fillRect(cx - 3.4f, cy - 5.0f, 2.4f, 5.5f);
        g.fillRect(cx + 1.0f, cy - 5.0f, 2.4f, 5.5f);
    } else if (id == "Mixer") {
        for (int i = -1; i <= 1; ++i) {
            float x = cx + i * 4.5f;
            g.drawLine(x, cy - 5.5f, x, cy + 5.5f, 1.4f);
            float ky = cy + (i == 0 ? -2.0f : i < 0 ? 2.0f : 0.0f);
            g.fillRoundedRectangle(x - 2.0f, ky - 1.5f, 4.0f, 3.0f, 1.0f);
        }
    } else if (id == "Browser") {
        Path p;
        p.startNewSubPath(cx - 6.5f, cy - 4.5f);
        p.lineTo(cx - 1.5f, cy - 4.5f);
        p.lineTo(cx, cy - 2.5f);
        p.lineTo(cx + 6.5f, cy - 2.5f);
        p.lineTo(cx + 6.5f, cy + 5.0f);
        p.lineTo(cx - 6.5f, cy + 5.0f);
        p.closeSubPath();
        g.strokePath(p, PathStrokeType(1.4f));
    } else if (id == "Rack") {
        g.drawRoundedRectangle(cx - 6.5f, cy - 5.0f, 13.0f, 4.2f, 1.2f, 1.3f);
        g.drawRoundedRectangle(cx - 6.5f, cy + 0.8f, 13.0f, 4.2f, 1.2f, 1.3f);
        g.fillEllipse(cx + 2.5f, cy - 3.8f, 2.0f, 2.0f);
        g.fillEllipse(cx + 2.5f, cy + 2.0f, 2.0f, 2.0f);
    }
}

Theme::Theme() {
    setColour(ResizableWindow::backgroundColourId, Palette::bg);
    setColour(TextButton::buttonColourId, Palette::raised);
    setColour(TextButton::buttonOnColourId, Colour(0xff1f8f6b));
    setColour(TextButton::textColourOffId, Palette::ink);
    setColour(TextButton::textColourOnId, Colours::white);
    setColour(Label::textColourId, Palette::ink);
    setColour(Slider::thumbColourId, Palette::accent);
    setColour(Slider::trackColourId, Palette::accent.darker());
    setColour(ComboBox::backgroundColourId, Colour(0xff182229));
    setColour(ComboBox::outlineColourId, Colour(0xff2a3943));
    setColour(ComboBox::textColourId, Palette::ink);
    setColour(PopupMenu::backgroundColourId, Palette::panel);
    setColour(PopupMenu::highlightedBackgroundColourId, Colour(0xff1f8f6b));
    setColour(TextEditor::backgroundColourId, Colour(0xff10171c));
    setColour(TextEditor::outlineColourId, Palette::border);
    setColour(AlertWindow::backgroundColourId, Palette::panel);
}

void Theme::drawButtonBackground(Graphics& g, Button& b, const Colour& base, bool hover, bool down) {
    auto r = b.getLocalBounds().toFloat().reduced(.5f);
    auto c = b.getToggleState() ? findColour(TextButton::buttonOnColourId) : base;
    if (down) c = c.brighter(.15f);
    else if (hover) c = c.brighter(.08f);
    if (!b.isEnabled()) c = c.withAlpha(.4f);
    g.setColour(c);
    g.fillRoundedRectangle(r, 5.0f);
    g.setColour(b.getToggleState() ? Palette::accent.withAlpha(.7f) : Palette::border);
    g.drawRoundedRectangle(r, 5.0f, 1.0f);
}

void Theme::drawToggleButton(Graphics& g, ToggleButton& b, bool hover, bool down) {
    auto r = b.getLocalBounds().toFloat().reduced(1.0f);
    bool on = b.getToggleState();
    auto name = b.getButtonText();
    Colour onCol = name == "Arm" ? Colour(0xffc94242)
                 : name == "Solo" ? Colour(0xffc48f36)
                 : name == "Mute" ? Colour(0xff8c5a32)
                                  : Colour(0xff1f8f6b);
    Colour fill = on ? onCol : Colour(0xff1b262e);
    if (down) fill = fill.brighter(.15f);
    else if (hover) fill = fill.brighter(.08f);
    g.setColour(fill);
    g.fillRoundedRectangle(r, 5.0f);
    g.setColour(on ? onCol.brighter(.35f) : Palette::border);
    g.drawRoundedRectangle(r, 5.0f, 1.0f);
    if (name.isNotEmpty()) {
        g.setColour(on ? Colours::white : Palette::ink.withAlpha(.85f));
        g.setFont(FontOptions(12.0f, on ? Font::bold : Font::plain));
        g.drawText(name, b.getLocalBounds(), Justification::centred);
    }
}

void Theme::drawLinearSlider(Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                             Slider::SliderStyle style, Slider& s) {
    ignoreUnused(minPos, maxPos);
    if (style == Slider::LinearHorizontal || style == Slider::LinearBar) {
        float cy = y + h * .5f;
        g.setColour(Colour(0xff24323b));
        g.fillRoundedRectangle((float)x, cy - 2.0f, (float)w, 4.0f, 2.0f);
        g.setColour(Palette::accent);
        g.fillRoundedRectangle((float)x, cy - 2.0f, jmax(0.0f, pos - x), 4.0f, 2.0f);
        g.setColour(Colours::white);
        g.fillEllipse(pos - 5.5f, cy - 5.5f, 11.0f, 11.0f);
        g.setColour(Palette::accent.darker(.3f));
        g.drawEllipse(pos - 5.5f, cy - 5.5f, 11.0f, 11.0f, 1.5f);
    } else if (style == Slider::LinearVertical) {
        float cx = x + w * .5f;
        g.setColour(Colour(0xff24323b));
        g.fillRoundedRectangle(cx - 2.0f, (float)y, 4.0f, (float)h, 2.0f);
        g.setColour(Colour(0xffb4bec5));
        g.fillRoundedRectangle(cx - 6.0f, pos - 7.5f, 12.0f, 15.0f, 2.0f);
        g.setColour(Palette::bg.withAlpha(.65f));
        g.drawHorizontalLine(roundToInt(pos), cx - 5.0f, cx + 5.0f);
    } else {
        LookAndFeel_V4::drawLinearSlider(g, x, y, w, h, pos, minPos, maxPos, style, s);
    }
}

void Theme::drawRotarySlider(Graphics& g, int x, int y, int w, int h, float position, float start, float end, Slider&) {
    const auto centre = Rectangle<float>((float)x, (float)y, (float)w, (float)h).getCentre();
    const float radius = jmin(w, h) * .35f;
    const float angle = start + position * (end - start);
    Path arc;
    arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, start, end, true);
    g.setColour(Palette::border);
    g.strokePath(arc, PathStrokeType(2.0f));
    arc.clear();
    arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, (start + end) * .5f, angle, true);
    g.setColour(Palette::accent);
    g.strokePath(arc, PathStrokeType(2.0f));
    g.setColour(Palette::ink);
    g.drawLine(Line<float>(centre.getPointOnCircumference(radius * .43f, angle),
                           centre.getPointOnCircumference(radius * .85f, angle)), 1.6f);
}

void Theme::drawComboBox(Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box) {
    auto r = Rectangle<float>(0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f);
    g.setColour(box.findColour(ComboBox::backgroundColourId));
    g.fillRoundedRectangle(r, 5.0f);
    g.setColour(box.findColour(ComboBox::outlineColourId));
    g.drawRoundedRectangle(r, 5.0f, 1.0f);
    Path p;
    float ax = w - 14.0f, ay = h * .5f - 2.0f;
    p.addTriangle(ax, ay, ax + 7.0f, ay, ax + 3.5f, ay + 4.5f);
    g.setColour(Palette::ink.withAlpha(.7f));
    g.fillPath(p);
}

void Theme::fillTextEditorBackground(Graphics& g, int w, int h, TextEditor& e) {
    g.setColour(e.findColour(TextEditor::backgroundColourId));
    g.fillRoundedRectangle(0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f, 5.0f);
}

void Theme::drawTextEditorOutline(Graphics& g, int w, int h, TextEditor& e) {
    g.setColour(e.hasKeyboardFocus(true) ? Palette::accent : e.findColour(TextEditor::outlineColourId));
    g.drawRoundedRectangle(0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f, 5.0f, 1.0f);
}

} // namespace minidaw
