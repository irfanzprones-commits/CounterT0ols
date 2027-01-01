#include "Range.hpp"

#include <algorithm>
#include <cstdio>

#include "Original.hpp"
#include "Session.hpp"

namespace gdfwr {

int recordedSegmentEnd(const GdfwrFile& f) {
    if (f.header.origin != Origin::Recorded || f.header.rec != RecStatus::Partial || f.level.endTick <= 0) return kNoSegmentEnd;
    return f.level.endTick - 1;   // the tick of Stop is the number of steps taken: the last one taken is the one before
}

int tickAtPercent(const std::vector<float>& pct, double percent) {
    for (size_t t = 0; t < pct.size(); t++)
        if (pct[t] >= 0.f && double(pct[t]) >= percent) return int(t);
    return -1;
}

std::vector<Event> eventsUpTo(std::vector<Event> events, int end) {
    events.erase(std::find_if(events.begin(), events.end(), [end](const Event& e) { return e.editedTick > end; }), events.end());
    return events;
}

AnalysisRange analysisRange(const GdfwrFile& f, const RealTrace* real, double startPercent, double endPercent) {
    AnalysisRange r;
    r.endTick = recordedSegmentEnd(f);
    const bool wantStart = startPercent > 0.0;
    const bool wantEnd = endPercent > 0.0 && endPercent < 100.0;
    if (!wantStart && !wantEnd) return r;
    if (wantStart && wantEnd && startPercent >= endPercent) { r.error = "\"Analyze from %\" must be lower than \"Analyze up to %\"."; return r; }
    const uint64_t hash = computeMacroHash(f.macro);
    // the level the playback ran on is not looked at here: Analyze checks that itself before it uses the playback as evidence
    const bool usable = real && real->any() && real->macroHash == hash && !real->percent.empty();
    if (!usable) {
        r.error = "\"Analyze from %\" / \"Analyze up to %\" are read from a real playback of this macro, and there is none. Press Replay, let it run, then press Analyze again.";
        return r;
    }
    if (wantEnd) {
        const int t = tickAtPercent(real->percent, endPercent);
        if (t >= 0) r.endTick = std::min(r.endTick, t);
    }
    if (wantStart) {
        const int t = tickAtPercent(real->percent, startPercent);
        if (t < 0) {
            char b[200];
            std::snprintf(b, sizeof b, "The last Replay of this macro never reached %.1f%%, so there is nothing to analyse from there.", startPercent);
            r.error = b;
            return r;
        }
        r.startTick = t;
    }
    if (r.startTick > r.endTick) r.error = "\"Analyze from %\" lies after the end of the analysed part.";
    return r;
}

}  // namespace gdfwr
