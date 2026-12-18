#include "ui/theme/Widgets.h"
#include "ui/theme/Theme.h"

namespace minidaw {

using namespace juce;

ToolSwitch::ToolSwitch(int& shared) : tool(shared) {
    const char* names[] = { "Select", "Pen", "Brush", "Cut" };
    const char* tips[] = {
        "Select / box-select (V, or Ctrl+drag in any tool)",
        "Pen: insert (P, Ctrl+drag = box select)",
        "Brush: paint repeated (B, Ctrl+drag = box select)",
        "Cut: split at click (C, Ctrl+drag = box select)"
    };
    for (int i = 0; i < 4; ++i) {
        auto* b = buttons.add(new TextButton(names[i]));
        addAndMakeVisible(b);
        b->setTooltip(tips[i]);
        b->setClickingTogglesState(true);
        b->setRadioGroupId(7001);
        b->setConnectedEdges((i > 0 ? Button::ConnectedOnLeft : 0) | (i < 3 ? Button::ConnectedOnRight : 0));
        b->onClick = [this, i] { tool = i; if (changed) changed(); };
    }
    sync();
}

void ToolSwitch::sync() {
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setToggleState(i == tool, dontSendNotification);
}

void ToolSwitch::paintOverChildren(Graphics& g) {
    const char* names[] = { "Select", "Pen", "Brush", "Cut" };
    for (int i = 0; i < 4; ++i) {
        auto b = buttons[i]->getBounds().toFloat();
        drawVectorIcon(g, b, names[i], i == tool ? Colours::white : Colour(0xffdce7ed));
    }
}

void ToolSwitch::resized() {
    int w = getWidth() / 4;
    for (int i = 0; i < 4; ++i) {
        buttons[i]->setBounds(i * w, 0, w, getHeight());
        buttons[i]->setButtonText({});
    }
}

ZoomScrollBar::ZoomScrollBar(bool isVertical) : vertical(isVertical) {}

std::pair<int, int> ZoomScrollBar::thumbBounds() const {
    int len = jmax(1, vertical ? getHeight() : getWidth());
    double total = jmax(totalSpan, viewStart + viewSpan, minSpan);
    double s = jlimit(0.0, 1.0, viewStart / total);
    double e = jlimit(s, 1.0, (viewStart + viewSpan) / total);
    int p0 = roundToInt(s * len), p1 = jmax(p0 + 20, roundToInt(e * len));
    if (p1 > len) { p0 = jmax(0, len - (p1 - p0)); p1 = len; }
    return { p0, p1 };
}

int ZoomScrollBar::hitZone(int pos) const {
    auto [p0, p1] = thumbBounds();
    if (pos < p0 || pos > p1) return 0;
    if (pos < p0 + 7) return 2;
    if (pos > p1 - 7) return 3;
    return 1;
}

void ZoomScrollBar::setRange(double total, double start, double span, double minVisible) {
    const double newTotal = jmax(total, minVisible);
    const double newStart = jmax(0.0, start);
    const double newSpan = jmax(minVisible, span);
    const double newMin = jmax(1e-4, minVisible);
    if (std::abs(newTotal - totalSpan) < 1e-6
        && std::abs(newStart - viewStart) < 1e-6
        && std::abs(newSpan - viewSpan) < 1e-6
        && std::abs(newMin - minSpan) < 1e-6)
        return;
    totalSpan = newTotal;
    viewStart = newStart;
    viewSpan = newSpan;
    minSpan = newMin;
    repaint();
}

void ZoomScrollBar::paint(Graphics& g) {
    g.fillAll(Colour(0xff141d23));
    auto [p0, p1] = thumbBounds();
    Rectangle<float> r = vertical ? Rectangle<float>(2, (float)p0, (float)getWidth() - 4, (float)(p1 - p0))
                                  : Rectangle<float>((float)p0, 2, (float)(p1 - p0), (float)getHeight() - 4);
    g.setColour(Colour(dragMode || hovered ? 0xff496374 : 0xff354a57));
    g.fillRoundedRectangle(r, 4);
    g.setColour(Colour(0xff6b8da3));
    if (vertical) {
        g.fillRoundedRectangle(r.withHeight(6), 3);
        g.fillRoundedRectangle(r.withTop(r.getBottom() - 6), 3);
        g.setColour(Colours::white.withAlpha(.65f));
        g.fillRect(r.getCentreX() - 3, r.getY() + 2.5f, 6.0f, 1.0f);
        g.fillRect(r.getCentreX() - 3, r.getBottom() - 3.5f, 6.0f, 1.0f);
    } else {
        g.fillRoundedRectangle(r.withWidth(6), 3);
        g.fillRoundedRectangle(r.withLeft(r.getRight() - 6), 3);
        g.setColour(Colours::white.withAlpha(.65f));
        g.fillRect(r.getX() + 2.5f, r.getCentreY() - 3, 1.0f, 6.0f);
        g.fillRect(r.getRight() - 3.5f, r.getCentreY() - 3, 1.0f, 6.0f);
    }
}

void ZoomScrollBar::mouseMove(const MouseEvent& e) {
    hovered = true;
    int z = hitZone(vertical ? e.y : e.x);
    setMouseCursor(z >= 2 ? (vertical ? MouseCursor::UpDownResizeCursor : MouseCursor::LeftRightResizeCursor)
                          : MouseCursor::NormalCursor);
    repaint();
}

void ZoomScrollBar::mouseExit(const MouseEvent&) {
    hovered = false;
    setMouseCursor(MouseCursor::NormalCursor);
    repaint();
}

void ZoomScrollBar::mouseDown(const MouseEvent& e) {
    int pos = vertical ? e.y : e.x;
    downPos = pos;
    dragMode = hitZone(pos);
    if (dragMode == 0) {
        int len = jmax(1, vertical ? getHeight() : getWidth());
        double total = jmax(totalSpan, viewStart + viewSpan, minSpan);
        double center = pos / (double)len * total;
        double newStart = jlimit(0.0, jmax(0.0, total - viewSpan), center - viewSpan * .5);
        viewStart = newStart;
        origStart = newStart;
        origSpan = viewSpan;
        dragMode = 1;
        if (onChange) onChange(viewStart, viewSpan);
        repaint();
        return;
    }
    origStart = viewStart;
    origSpan = viewSpan;
    repaint();
}

void ZoomScrollBar::mouseDrag(const MouseEvent& e) {
    if (!dragMode) return;
    int pos = vertical ? e.y : e.x;
    int len = jmax(1, vertical ? getHeight() : getWidth());
    double total = jmax(totalSpan, origStart + origSpan, minSpan);
    double delta = (pos - downPos) * total / len;
    double newStart = origStart, newSpan = origSpan;
    if (dragMode == 1) {
        newStart = jlimit(0.0, jmax(0.0, total - origSpan), origStart + delta);
    } else if (dragMode == 2) {
        double origEnd = origStart + origSpan;
        newStart = jlimit(0.0, origEnd - minSpan, origStart + delta);
        newSpan = jmax(minSpan, origEnd - newStart);
    } else {
        newSpan = jlimit(minSpan, jmax(minSpan, total - origStart), origSpan + delta);
    }
    viewStart = newStart;
    viewSpan = newSpan;
    if (onChange) onChange(viewStart, viewSpan);
    repaint();
}

void ZoomScrollBar::mouseUp(const MouseEvent&) {
    dragMode = 0;
    repaint();
}

void ZoomScrollBar::mouseDoubleClick(const MouseEvent&) {
    if (onReset) onReset();
}

class PanelWindow::Host : public Component {
public:
    Host(PanelWindow& ownerWindow, const String& titleText, Component* rawContent, bool owns)
        : owner(ownerWindow), title(titleText), content(rawContent), ownsContent(owns) {
        addAndMakeVisible(pinBtn);
        pinBtn.setClickingTogglesState(true);
        pinBtn.setTooltip("Keep this window always on top of other MiniDAW windows");
        pinBtn.onClick = [this] {
            owner.setAlwaysOnTop(pinBtn.getToggleState());
            repaint(0, 0, getWidth(), barHeight);
        };
        if (content) addAndMakeVisible(content);
    }

    ~Host() override {
        if (content) {
            removeChildComponent(content);
            if (ownsContent) delete content;
        }
    }

    Component* getPanelContent() const noexcept { return content; }

    void setPinned(bool pinned) {
        pinBtn.setToggleState(pinned, dontSendNotification);
        owner.setAlwaysOnTop(pinned);
        repaint(0, 0, getWidth(), barHeight);
    }

    bool isPinned() const noexcept { return pinBtn.getToggleState(); }

    void paint(Graphics& g) override {
        g.fillAll(Palette::bg);
        g.setColour(Palette::panel);
        g.fillRect(0, 0, getWidth(), barHeight);
        g.setColour(Palette::border);
        g.drawHorizontalLine(barHeight - 1, 0.0f, (float)getWidth());
        g.setColour(pinBtn.getToggleState() ? Palette::accent : Palette::ink.withAlpha(0.65f));
        g.setFont(FontOptions(11.0f, Font::bold));
        g.drawText(title, 10, 0, jmax(40, getWidth() - 96), barHeight, Justification::centredLeft);
    }

    void resized() override {
        pinBtn.setBounds(getWidth() - 74, 2, 68, barHeight - 4);
        if (content)
            content->setBounds(0, barHeight, getWidth(), jmax(1, getHeight() - barHeight));
    }

private:
    static constexpr int barHeight = 24;
    PanelWindow& owner;
    String title;
    Component* content = nullptr;
    bool ownsContent = false;
    ToggleButton pinBtn { "On Top" };
};

PanelWindow::PanelWindow(const String& name, Component& nonOwnedContent,
                         int width, int height, int minWidth, int minHeight,
                         int maxWidth, int maxHeight, int buttons, bool addNow)
    : DocumentWindow(name, Palette::panel, buttons, false) {
    setUsingNativeTitleBar(true);
    auto h = std::make_unique<Host>(*this, name, &nonOwnedContent, false);
    host = h.get();
    setContentOwned(h.release(), false);
    setResizable(true, false);
    setResizeLimits(minWidth, minHeight, maxWidth, maxHeight);
    centreWithSize(width, height);
    if (addNow) addToDesktop();
}

PanelWindow::PanelWindow(const String& name, std::unique_ptr<Component> ownedContent,
                         int width, int height, int minWidth, int minHeight,
                         int maxWidth, int maxHeight, int buttons)
    : DocumentWindow(name, Palette::panel, buttons) {
    setUsingNativeTitleBar(true);
    auto h = std::make_unique<Host>(*this, name, ownedContent.release(), true);
    host = h.get();
    setContentOwned(h.release(), true);
    setResizable(true, false);
    setResizeLimits(minWidth, minHeight, maxWidth, maxHeight);
    centreWithSize(width, height);
    setVisible(true);
}

Component* PanelWindow::panelContent() const noexcept {
    return host ? host->getPanelContent() : nullptr;
}

void PanelWindow::setPinned(bool pinned) {
    if (host) host->setPinned(pinned);
}

bool PanelWindow::isPinned() const noexcept {
    return host && host->isPinned();
}

void PanelWindow::closeButtonPressed() {
    setVisible(false);
    if (closing) closing();
}

} // namespace minidaw
