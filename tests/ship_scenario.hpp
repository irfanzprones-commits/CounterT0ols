// Shared by the ship tests: a straight-fly macro (hold / release in a steady rhythm) in the toy ship, with a corridor built around the recorded path.
#pragma once
#include "analysis_helpers.hpp"

namespace ship {
using namespace th;

inline constexpr int kPress0 = 10, kHalf = 6, kPulses = 14;

// press 10, release 16, then press / release every 12 ticks: the speed swings between +6 and -6 and the height repeats
inline std::vector<InputEvent> straightFly() {
    std::vector<InputEvent> v{press(kPress0, 0), release(kPress0 + kHalf, 1)};
    for (int k = 0; k < kPulses; k++) {
        const int p = kPress0 + 3 * kHalf + k * 4 * kHalf;
        v.push_back(press(p, uint32_t(v.size())));
        v.push_back(release(p + 2 * kHalf, uint32_t(v.size())));
    }
    return v;
}

// The corridor is the recorded path widened by `room` on both sides; [tightLo, tightHi) is widened by `tightRoom` only.
inline toy::Level level(int room, int tightLo = -1, int tightHi = -1, int tightRoom = 0, int endX = 340, toy::Level base = {}) {
    base.ship = true;
    base.startMode = 1;
    base.endX = endX;
    base.corridor.clear();
    toy::Game g;
    g.lvl = base;
    TrialRequest rq;
    rq.id = 1;
    const auto in = straightFly();
    rq.inputs = &in;
    rq.wantTrace = true;
    rq.toCompletion = true;
    const TrialReport r = g.runTrial(rq);
    base.corridor.assign(size_t(endX) + 1, toy::Wall{INT_MIN / 2, INT_MAX / 2});
    for (size_t x = 0; x < r.samples.size() && x < base.corridor.size(); x++) {
        const int y = int(r.samples[x].y1);        // the state at the start of tick x is what the step of tick x - 1 was checked against
        const int m = (int(x) >= tightLo && int(x) < tightHi) ? tightRoom : room;
        base.corridor[x] = {y - m, y + m};
    }
    return base;
}
}  // namespace ship
