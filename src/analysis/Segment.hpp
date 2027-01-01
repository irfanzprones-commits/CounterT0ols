// v0.5.14: a run that is judged only up to a tick (a recorded segment, or "Analyze up to %"). It sits directly on the simulator of the game and makes
// the end of the segment behave like the end of the level for everything above it: a run that is still alive after tick `end` has passed.
// What lies behind the segment is never simulated, so a death there is not seen.
#pragma once
#include <climits>

#include "Simulator.hpp"

namespace gdfwr::fw {

inline constexpr const char* kSegmentEndVia = "segment end";   // TrialReport::endVia of a run that reached the end of the segment
inline constexpr int kSegmentRouteSlack = 60;                  // route events this close to the segment end may still be on their way (Judge.cpp)

class SegmentSimulator final : public ISimulator {
public:
    SegmentSimulator(ISimulator& inner, int endTick) : inner_(inner), end_(endTick) {}

    EnvironmentInfo environment() override { return inner_.environment(); }
    std::string snapshotBlocker() const override { return inner_.snapshotBlocker(); }
    TrialReport runTrial(const TrialRequest& rq) override;

private:
    ISimulator& inner_;
    int end_;
};

}  // namespace gdfwr::fw
