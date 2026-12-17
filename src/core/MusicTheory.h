#pragma once

#include <juce_core/juce_core.h>

namespace minidaw {

class MusicTheory {
public:
    static juce::String scaleName(int selection);
    static bool inScale(int selection, int pitch);
    static double quantizedMidiStart(double start, double step, double strength, double swing);
};

} // namespace minidaw
