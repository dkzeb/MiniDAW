#pragma once

#include <JuceHeader.h>

namespace minidaw {

namespace Palette {
inline const juce::Colour bg(0xff101518);
inline const juce::Colour panel(0xff181f24);
inline const juce::Colour ink(0xffe7edef);
inline const juce::Colour accent(0xff2bd5ad);
inline const juce::Colour border(0xff2e3b43);
inline const juce::Colour raised(0xff232c33);
inline const juce::Colour recessed(0xff10171b);

juce::Colour channelColour(int index);
} // namespace Palette

void drawVectorIcon(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& id, juce::Colour col);

class Theme : public juce::LookAndFeel_V4 {
public:
    Theme();

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool hover, bool down) override;
    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool hover, bool down) override;
    void drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                          juce::Slider::SliderStyle style, juce::Slider& s) override;
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float position, float start, float end,
                          juce::Slider& s) override;
    void drawComboBox(juce::Graphics& g, int w, int h, bool isButtonDown, int buttonX, int buttonY, int buttonW, int buttonH,
                      juce::ComboBox& box) override;
    void fillTextEditorBackground(juce::Graphics& g, int w, int h, juce::TextEditor& e) override;
    void drawTextEditorOutline(juce::Graphics& g, int w, int h, juce::TextEditor& e) override;
};

} // namespace minidaw
