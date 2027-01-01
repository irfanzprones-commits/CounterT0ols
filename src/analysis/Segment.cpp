#include "Segment.hpp"

#include <algorithm>

namespace gdfwr::fw {

TrialReport SegmentSimulator::runTrial(const TrialRequest& rq) {
    if (!rq.toCompletion && rq.horizonTick < end_) return inner_.runTrial(rq);   // stops before the segment does
    TrialRequest own = rq;
    if (own.toCompletion) {      // "to the end": horizon and rejoin were to be ignored
        own.toCompletion = false;
        own.rejoinAfterTick = -1;
        own.stopAtMismatch = false;
        own.toSegmentEnd = true;
    }
    own.horizonTick = end_;
    own.hardLimitTick = std::max(own.hardLimitTick, end_ + 1);
    TrialReport r = inner_.runTrial(own);
    // (a run that stopped at a mismatch ends before `end_`; only a run that lived through tick `end_` has reached the end)
    if (!r.pending && r.end == Termination::Horizon && r.endTick == end_) {
        r.end = Termination::LevelEnd;
        r.endVia = kSegmentEndVia;
    }
    return r;
}

}  // namespace gdfwr::fw
