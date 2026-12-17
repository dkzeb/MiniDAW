#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace minidaw {

inline juce::Rectangle<int> clampWindowBoundsToArea(juce::Rectangle<int> bounds, juce::Rectangle<int> area) {
    if (area.isEmpty()) return bounds;
    const int w = juce::jmin(bounds.getWidth(), area.getWidth());
    const int h = juce::jmin(bounds.getHeight(), area.getHeight());
    const int x = juce::jlimit(area.getX(), juce::jmax(area.getX(), area.getRight() - w), bounds.getX());
    const int y = juce::jlimit(area.getY(), juce::jmax(area.getY(), area.getBottom() - h), bounds.getY());
    return { x, y, w, h };
}

} // namespace minidaw
