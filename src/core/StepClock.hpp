// v0.5.1: THE TIME RULE. One tick = one physics step (one whole processCommands call of the play layer), at every time warp.
//
// The game's level clock (m_gameState.m_levelTime) is REAL time, not a step count. Under a time warp of 1.36 one step moves the player a full step but moves the
// level clock by 1/1.36 of a tick only, so "tick = level time * 240" gave the same number to two steps. Recording and Replay numbered ticks that way while Analyze
// numbers them by counting steps: at time warp 1 the two are the same number, at any other time warp they are not, and inputs landed on the wrong step.
//
// This counts the steps. It is told the level time and the time warp at the START of every step (observe); indexOf() then answers "which tick is this?" for any
// moment, including between two steps. The level time of the next step is the last one plus 1/(240 * timeWarp), so the count also survives a step that was not
// seen, and at time warp 1 the result is exactly the old round(levelTime * 240). A restart (level time goes back to 0) needs nothing; a checkpoint that the game
// loads must be told with rebase(), because the step number of a level time cannot be computed from the time alone after a time warp.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>

namespace gdfwr {

// Do the ticks of a stored macro count physics steps? Imports do (another bot's frames are steps). Recordings of this mod do from 0.5.1 on; up to 0.5.0 they were
// level time * 240, which is the same number only while the time warp is 1. Such a macro stays valid on a level without time warp and is refused where one appears.
// A version that cannot be read (a test build) counts as current.
inline bool ticksCountSteps(bool imported, const std::string& modVersion) {
    if (imported) return true;
    const char* s = modVersion.c_str();
    if (*s == 'v') s++;
    int major = 0, minor = 0, patch = 0;
    if (std::sscanf(s, "%d.%d.%d", &major, &minor, &patch) != 3) return true;
    return major > 0 || minor > 5 || (minor == 5 && patch >= 1);
}

// Time warp 1 within the accuracy of the game's float.
inline bool isWarped(float timeWarp) { return std::fabs(timeWarp - 1.f) > 1e-4f; }

// A time warp the game cannot mean (0, negative, not a number) counts as 1.
inline float saneWarp(float timeWarp) { return std::isfinite(timeWarp) && timeWarp > 0.f ? timeWarp : 1.f; }

inline constexpr const char* kOldTicksText =
    "This macro was recorded with version 0.5.0 or older, which numbered ticks wrongly under a time warp, and this level has one. Record it again with this version.";

class StepClock {
public:
    static constexpr double kRate = 240.0;
    static constexpr double kSame = 1e-6;   // seconds: two clock readings this close are the same moment (a step is at least some 1e-3 s)

    // The level clock of one step at this time warp, in seconds. Measured for time warp >= 1 (the game passes dt = (1/240) / timeWarp). Below 1 a whole tick is
    // assumed, which is safe whatever the game does there: indexOf() never advances by less than one step for a clock that moved.
    static double stepSeconds(float timeWarp) { return (1.0 / kRate) / std::max(1.0, double(timeWarp)); }

    // The tick of the moment at which the level clock shows `levelTime`.
    int indexOf(double levelTime) const {
        if (!has_ || levelTime < time_ - kSame) return int(std::llround(levelTime * kRate));   // no history, or a restart from the start
        if (levelTime <= time_ + kSame) return index_;
        const long long steps = std::llround((levelTime - time_) / stepSeconds(warp_));
        return index_ + int(std::max<long long>(1, steps));
    }
    // At the START of every whole step (never for a half tick).
    void observe(double levelTime, float timeWarp) {
        index_ = indexOf(levelTime);
        time_ = levelTime;
        warp_ = timeWarp;
        has_ = true;
    }
    // The game is now in a state whose tick is known (a checkpoint was loaded).
    void rebase(int index, double levelTime, float timeWarp) {
        index_ = index;
        time_ = levelTime;
        warp_ = timeWarp;
        has_ = true;
    }
    void clear() { has_ = false; index_ = 0; time_ = 0; warp_ = 1.f; }

    // Checkpoints of the person: the tick is noted when the checkpoint is stored, keyed by the object and checked against its level time (an address can be reused).
    void mark(uint64_t key, double levelTime) { marks_[key] = {indexOf(levelTime), levelTime}; }
    bool markedTick(uint64_t key, double levelTime, int& tick) const {
        auto it = marks_.find(key);
        if (it == marks_.end() || std::fabs(it->second.time - levelTime) > kSame) return false;
        tick = it->second.tick;
        return true;
    }
    void clearMarks() { marks_.clear(); }

private:
    struct Mark { int tick; double time; };
    bool has_ = false;
    int index_ = 0;
    double time_ = 0;
    float warp_ = 1.f;
    std::unordered_map<uint64_t, Mark> marks_;
};

}  // namespace gdfwr
