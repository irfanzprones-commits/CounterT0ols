// The BIG WAVE IN A ONE-BLOCK GAP (tests/test_analysis_q.cpp): the report behind v0.5.11-alpha.2. Every click read 1 at 1x, 2x, 3x and 4x although the wave was flown loosely
// over the whole height of the gap.
//
// Units are thousandths of a game unit. A block is 30 units and the big wave's hit box is taken as 10, which leaves 20 units of free travel; the wave moves the x speed of the
// speed portal up or down every tick (1.298 units at 1x, 1.614 at 2x, 1.950 at 3x, 2.400 at 4x). These are the toy's numbers, NOT measurements of Geometry Dash.
//
// `turnable()` is the truth the library is compared with. It does not use the search: it tries EVERY tick for the clicks that follow the moved one.
#pragma once
#include <functional>
#include <vector>

#include "analysis_helpers.hpp"

namespace bigwave {
using namespace gdfwr::fw;
using namespace th;

inline constexpr int kRoom = 20000;
inline constexpr int kSpeeds[4] = {1298, 1614, 1950, 2400};      // 1x, 2x, 3x, 4x
inline constexpr int kFullLeg[4] = {15, 12, 10, 8};              // the whole ticks that fit between floor and ceiling

// press at tick 0 (the wave leaves the floor), then one click at the end of every leg
inline std::vector<InputEvent> macro(const std::vector<int>& legs) {
    std::vector<InputEvent> in;
    int t = 0;
    for (size_t k = 0; k <= legs.size(); k++) {
        in.push_back(k % 2 == 0 ? press(t, uint32_t(k)) : release(t, uint32_t(k)));
        if (k < legs.size()) t += legs[k];
    }
    return in;
}

// A straight gap. It ends one tick before the stretch after the last click would hit a wall.
inline toy::Level level(int speed, const std::vector<InputEvent>& in) {
    toy::Level l;
    l.wave = true;
    l.waveSpeed = speed;
    l.startMode = 4;
    int y = 0, t = 0;
    for (size_t k = 1; k < in.size(); k++) {
        y += (in[k - 1].edge == Edge::Press ? speed : -speed) * (in[k].tick - t);
        t = in[k].tick;
    }
    const bool up = in.back().edge == Edge::Press;
    l.endX = t + (up ? (kRoom - y) / speed : y / speed) - 1;
    l.corridor.assign(size_t(l.endX) + 2, {0, kRoom});
    return l;
}

// May click `i` be made at its recorded tick + tau, with the clicks before it as recorded: is there ANY choice of ticks for the next four clicks (the partner and three
// more) that keeps the wave alive up to the last of them?
inline bool turnable(const toy::Game& g, std::vector<InputEvent> in, size_t i, int tau) {
    in[i].tick += tau;
    if (i > 0 && in[i].tick <= in[i - 1].tick) return false;
    const size_t last = i + 4 < in.size() ? i + 4 : in.size() - 1;
    std::function<bool(size_t)> from = [&](size_t k) -> bool {
        for (int t = in[k - 1].tick + 1; t <= in[k - 1].tick + 40; t++) {
            in[k].tick = t;
            const std::vector<InputEvent> flown(in.begin(), in.begin() + long(k) + 1);
            if (g.runFull(flown, t).died) return false;      // it hit a wall before this tick: every later tick does too
            if (k == last || from(k + 1)) return true;
        }
        return false;
    };
    return from(i + 1);
}

}  // namespace bigwave
