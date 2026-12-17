#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace minidaw {

namespace te = tracktion;

inline te::TimePosition tp(double seconds) { return te::TimePosition::fromSeconds(seconds); }
inline te::TimeDuration td(double seconds) { return te::TimeDuration::fromSeconds(seconds); }
inline te::BeatPosition bp(double beats) { return te::BeatPosition::fromBeats(beats); }
inline te::BeatDuration bd(double beats) { return te::BeatDuration::fromBeats(beats); }

} // namespace minidaw
