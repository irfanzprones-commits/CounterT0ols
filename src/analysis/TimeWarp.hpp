// TIME WARP (v0.5.2). A window is MEASURED in physics ticks (one tick = one physics step, core/StepClock.hpp). This says how long those ticks last in real time.
//
// The rule: a tick at time warp w weighs 1/w frames of 1/240 s. A window over the ticks [first, last] is the SUM of the weights of its ticks, so a warp that changes
// inside the window is integrated tick by tick. The warp of each tick is read from the baseline (the verified run of the unchanged macro) at the START of the tick.
// A moved run is not asked: the number says how long the passing ticks of the RECORDED run last.
//
// BELOW 1x the rule is the definition the owner asked for, but it is not confirmed against the game. Other physics mods compute the step count as
// round(dt * 240 / min(timeWarp, 1)) with dt already scaled by the warp, which means 240 steps per real second below 1x, i.e. a weight of 1, not 1/w.
// tickWeight() is the only place to change if a measurement in the game shows that.
#pragma once
#include <algorithm>
#include <charconv>
#include <climits>
#include <cstdint>
#include <string>
#include <vector>

#include "Sample.hpp"
#include "core/StepClock.hpp"

namespace gdfwr::fw {

// From `tick` on (up to the next span) the time warp is `warp`.
struct WarpSpan {
    int32_t tick = 0;
    float warp = 1.f;
    bool operator==(const WarpSpan&) const = default;
};
// Spans in tick order, the first at tick 0. EMPTY = time warp 1 everywhere.
using WarpTimeline = std::vector<WarpSpan>;

inline double tickWeight(float warp) { return isWarped(saneWarp(warp)) ? 1.0 / double(saneWarp(warp)) : 1.0; }

// samples[t] = the state at the start of tick t.
inline WarpTimeline warpTimeline(const std::vector<Sample>& samples) {
    WarpTimeline out;
    bool any = false;
    for (size_t t = 0; t < samples.size(); t++) {
        float w = saneWarp(samples[t].timeWarp);
        if (!isWarped(w)) w = 1.f;
        any = any || w != 1.f;
        if (out.empty() || out.back().warp != w) out.push_back({int32_t(t), w});
    }
    if (!any) out.clear();
    return out;
}

// A range of ticks in ticks and in real time.
struct WindowTime {
    int ticks = 0;
    double frames = 0;                 // frames of 1/240 s of real time; exactly `ticks` when no tick is warped
    bool warped = false;               // at least one tick of the range has a time warp other than 1
    float warpMin = 1.f, warpMax = 1.f;
    double ms() const { return frames * 1000.0 / 240.0; }
};

// The ticks [first, last], both included.
inline WindowTime windowTime(const WarpTimeline& tl, int first, int last) {
    WindowTime out;
    if (last < first) return out;
    out.ticks = last - first + 1;
    out.frames = double(out.ticks);    // the unwarped ticks are never added one by one: 1x stays an exact integer
    bool seen = false;
    for (size_t i = 0; i < tl.size(); i++) {
        const long long from = i == 0 ? LLONG_MIN : (long long)tl[i].tick;
        const long long to = i + 1 < tl.size() ? (long long)tl[i + 1].tick - 1 : LLONG_MAX;
        const long long n = std::min<long long>(to, last) - std::max<long long>(from, first) + 1;
        if (n <= 0) continue;
        const float w = tl[i].warp;
        out.warpMin = seen ? std::min(out.warpMin, w) : w;
        out.warpMax = seen ? std::max(out.warpMax, w) : w;
        seen = true;
        if (isWarped(w)) {
            out.frames += double(n) * (tickWeight(w) - 1.0);
            out.warped = true;
        }
    }
    return out;
}

// A real-time width for the screen: one decimal, two below one frame. Locale independent.
inline std::string framesText(double frames) {
    char b[48];
    const auto res = std::to_chars(b, b + sizeof b, frames, std::chars_format::fixed, frames < 1.0 ? 2 : 1);
    return std::string(b, res.ptr);
}
// The whole number of frames that decides the counter line, the colour and the sound of a warped window (halves go up, never below 1).
inline int framesClass(double frames) { return std::max(1, int(frames + 0.5 + 1e-6)); }

}  // namespace gdfwr::fw
