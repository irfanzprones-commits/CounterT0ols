// v0.5.14: A% to B%. Which part of a macro is analysed. Pure C++, no Geode.
//
// B (the end) comes from two places and the earlier one counts:
//  - a recording that was stopped before the end of the level: the last step it is known to have survived;
//  - the setting "analysis-end-percent": the first tick at which the real playback showed that percent.
// A (the start) comes from the setting "analysis-start-percent". Clicks before it are still replayed, they are only not measured.
// Percent is the game's own level percent, read from the real playback of the same macro, so it needs one when a setting is not at its default.
#pragma once
#include <climits>
#include <string>
#include <vector>

#include "Model.hpp"
#include "Trace.hpp"

namespace gdfwr {

inline constexpr int kNoSegmentEnd = INT_MAX;
inline constexpr int kSegmentEdgeTicks = 240;   // a click this close to B is judged over less than one second: its window may read wider than it is

// The last tick of a RECORDING that was stopped before the level end (kNoSegmentEnd: a completed recording, or an imported macro).
int recordedSegmentEnd(const GdfwrFile& f);

// The first tick at which the level showed `percent` or more (-1: never). percentByTick[t] < 0 = no value for tick t.
int tickAtPercent(const std::vector<float>& percentByTick, double percent);

struct AnalysisRange {
    int startTick = 0;               // clicks from here on are measured
    int endTick = kNoSegmentEnd;     // runs are judged up to and including this tick
    std::string error;               // non-empty: nothing can be analysed, and why
    bool bounded() const { return endTick != kNoSegmentEnd; }
};
AnalysisRange analysisRange(const GdfwrFile& f, const RealTrace* real, double startPercent, double endPercent);

// The events up to and including tick `end` (a prefix, so positions in the list stay the same).
std::vector<Event> eventsUpTo(std::vector<Event> events, int end);

}  // namespace gdfwr
