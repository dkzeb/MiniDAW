#include "core/MusicTheory.h"

#include <cmath>

namespace minidaw {

juce::String MusicTheory::scaleName(int selection) {
    static constexpr const char* roots[] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    if (selection == 0) return "Scale";
    const int index = selection - 1;
    return juce::String(roots[index % 12]) + (index < 12 ? " Maj" : " Min");
}

bool MusicTheory::inScale(int selection, int pitch) {
    if (selection == 0) return true;
    constexpr int major = (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11);
    constexpr int minor = (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10);
    const int index = selection - 1;
    const int interval = (pitch - index % 12 + 12) % 12;
    return ((index < 12 ? major : minor) & (1 << interval)) != 0;
}

double MusicTheory::quantizedMidiStart(double start, double step, double strength, double swing) {
    const auto cell = (juce::int64)std::floor(start / step);
    auto gridAt = [step, swing](juce::int64 i) { return (i + (i % 2 != 0 ? swing : 0.0)) * step; };
    const double current = gridAt(cell);
    const double next = gridAt(cell + 1);
    const double prior = gridAt(cell - 1);
    auto target = std::abs(start - current) <= std::abs(start - next) ? current : next;
    if (std::abs(start - prior) < std::abs(start - target)) target = prior;
    return start + (target - start) * strength;
}

} // namespace minidaw
