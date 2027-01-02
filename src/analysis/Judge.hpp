// The ordered pass/fail rules of a trial (design plan, "When a trial passes"). The simulator only reports FACTS (how the run ended, what route it
// saw, hashes); every decision about what that means is made here, in one place, so it can be tested without a game.
//
//   1. the player dies                                  -> Death
//   2. the OBJECT interactions differ from the baseline's -> Diverged (reported separately from a death, never counted as a pass)
//      player-state transitions that differ (mode, gravity, direction, mirror, speed, dual, time warp) do NOT fail a run that stayed alive (v0.5.15-alpha.1):
//      it passes and carries a RouteNote that says whether only the order / timing differs or the state active at the end of the run differs too
//   3. the state became the baseline's again            -> Pass, proof Rejoined   (strength limited by what the state hash covers)
//   4. the level end was reached alive                  -> Pass, proof Completed
//   5. the horizon was reached alive                    -> Pass, proof Local
// A run that could not be judged (a step was not exactly one 1/240 s step, the level did not end in time, ...) is Invalid and counts for nothing.
#pragma once
#include <optional>
#include <string>

#include "Baseline.hpp"

namespace gdfwr::fw {

// What the route of a PASSING run says beyond "the same". Information only: it never turns a pass into a failure.
enum class RouteNote : uint8_t {
    None = 0,
    Order,    // the player-state transitions differ in order or number, but the state active at the end of the run is the baseline's
    State,    // the state active at the end of the run differs from the baseline's
};

struct Outcome {
    Verdict verdict = Verdict::Invalid;
    PassProof proof = PassProof::None;
    Termination end = Termination::Aborted;
    int deathTick = -1;
    int endTick = -1;
    int routeIndex = -1;                 // Diverged, or a pass with a RouteNote: the first differing route event
    RouteNote routeNote = RouteNote::None;
    bool havePhys = false;               // the physics hash at JudgeContext::physAt was reported
    uint64_t phys = 0;
    std::string note;                    // human text: why Invalid / the route difference (also for a pass with a RouteNote)
    std::string killer;                  // Death: what killed the player, in the simulator's words (empty when it does not say). Not part of sameAs.
    bool pass() const { return verdict == Verdict::Pass; }
    // Do two runs of the SAME trial agree (used to detect an unstable measurement)? Compares what is reproducible: verdict, proof, how it ended,
    // the death tick, the route index and the physics hash.
    bool sameAs(const Outcome& o) const;
};

struct JudgeContext {
    const BaselineRecord* base = nullptr;
    int lastChangedTick = 0;             // the last tick at which this trial's inputs can differ from the baseline's (the old AND the new tick of a moved input)
    int physAt = -1;                     // extract the physics hash at the start of this tick from the report (-1 = none)
    int dashTick = -1;                   // the dash press check: the run must be dashing at the start of this tick (-1 = not asked). Needs TrialRequest::wantTrace.
    uint8_t dashMask = 0;                // ... which players count (Sample::dashing)
};
Outcome judge(const JudgeContext& cx, const TrialReport& rep);

}  // namespace gdfwr::fw
