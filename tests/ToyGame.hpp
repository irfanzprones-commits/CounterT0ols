// A TOY game for testing the LOGIC of the analysis library. It is NOT Geometry Dash and it is never part of the mod: it lives under tests/ only.
// It has just enough physics to produce the situations the analyzer has to handle: death windows with gaps, buffered presses (hold-to-rejump and
// orb zones), pads that change the route, and runs that converge back onto the baseline. Integer arithmetic only, so every result is exact and a
// test can compare the library against an exhaustive enumeration (the "oracle") instead of against numbers typed in by hand.
#pragma once
#include <algorithm>
#include <climits>
#include <functional>
#include <map>
#include <vector>

#include "analysis/Simulator.hpp"
#include "core/Util.hpp"

namespace toy {
using namespace gdfwr::fw;

struct Spike { int x, w, h, lo = 0; };    // deadly when the player's x is in [x, x+w] and lo <= y < h
// A dash orb: a held button inside [x, x+w) snaps the player to height y and then moves it dy per tick (the angle) until the button is let go.
struct DashOrb { int x, w, dy, y; };
struct Zone { int x, w; };                // orb / pad zones (x in [x, x+w))
struct Wall { int lo, hi; };              // the corridor of a wave level at one x: the player must be inside [lo, hi]
struct Level {
    int endX = 400;
    std::vector<Spike> spikes;
    std::vector<Zone> orbs, pads;
    std::vector<DashOrb> dashOrbs;
    std::vector<int> portals;             // x where a route event (mode change) happens
    int jumpV = 10, orbV = 9, padV = 12, gravity = 1;
    // WAVE mode (tests of the linked window model): no ground, no jump. The player starts at y = 0 and moves one unit up per tick while the button is
    // held and one unit down per tick otherwise, so its position is the INTEGRAL of the inputs: a click that is a tick late leaves an offset of two units
    // for the rest of the level. After the step of tick t the player must be inside corridor[t + 1] (x = t + 1); spikes, orbs and pads do not exist.
    bool wave = false;
    // v0.4.6: a FLOOR for the wave. The wave cannot go below y = 0 and SLIDES along it (vertical speed 0) while the button is up, so it starts a level flat: the first press turns
    // it from flat to a slope (a turn of ONE slope), where every turn between two slopes is TWO. This is the situation of the wave rule (analysis/Search.hpp).
    bool waveFloor = false;
    // v0.4.15: a MINI section of the wave. From this tick on the wave moves TWO units per tick while its recorded vertical speed stays +-1, as measured in the real game.
    int miniFrom = INT_MAX;
    int waveSpeed = 1;          // units per tick of the wave, up or down (a fine unit and a speed per portal: tests/big_wave_gap_scenario.hpp)
    std::vector<Wall> corridor;
    // SHIP mode (tests of the ship rule): momentum. The button ACCELERATES the player (+shipUp per tick while held, -shipDown otherwise), the speed is capped at shipMax and
    // the height is the integral of the speed, so moving a press together with its release gives the speed back but NOT the height. No ground; `corridor` bounds it as in
    // the wave. A mini section (from shipMiniFrom) accelerates twice as hard; upside down (from shipFlipFrom) the acceleration points the other way. NOT the real ship.
    bool ship = false;
    int shipUp = 1, shipDown = 1, shipMax = 12;
    int shipMiniFrom = INT_MAX, shipFlipFrom = INT_MAX;
    std::vector<std::pair<int, float>> warps;   // v0.5.2: {tick, time warp from that tick on}, in tick order
    float warpAt(int t) const { float w = 1.f; for (const auto& s : warps) if (t >= s.first) w = s.second; return w; }
    // The mode the player is in at the start (0 cube, 1 ship, 2 ufo, 3 ball, 4 wave, 5 robot, 6 spider, 7 swing). The toy's physics is the same in every mode (the
    // mode is only what the game REPORTS, so that the tap rule can be tested on any physics); a portal k changes it to k % 8, as before.
    int startMode = 0;
};

struct State {
    int y = 0, vy = 0;
    bool held = false;
    uint32_t usedOrbs = 0;
    int dash = 0;          // 1 + index of the dash orb that is carrying the player; 0 = not dashing
};

// The PHYSICS hash: everything except the held-button flag (and the tick). The held flag is an input, not an effect.
inline uint64_t hashPhys(const State& s) {
    uint64_t h = 1469598103934665603ull;
    h = gdfwr::hashPod(h, int32_t(s.y));
    h = gdfwr::hashPod(h, int32_t(s.vy));
    if (s.dash) h = gdfwr::hashPod(h, int32_t(s.dash));
    return gdfwr::hashPod(h, s.usedOrbs);
}
inline uint64_t hashState(int t, const State& s) {
    uint64_t h = 1469598103934665603ull;
    h = gdfwr::hashPod(h, int32_t(t));
    h = gdfwr::hashPod(h, int32_t(s.y));
    h = gdfwr::hashPod(h, int32_t(s.vy));
    h = gdfwr::hashPod(h, uint8_t(s.held));
    h = gdfwr::hashPod(h, s.usedOrbs);
    if (s.dash) h = gdfwr::hashPod(h, int32_t(s.dash));
    return h;
}

class Game : public ISimulator {
public:
    Level lvl;
    bool reportsPhysics = true;
    // The game says which mode the player is in (EnvironmentInfo::reportsMode): every run's route then starts with a Mode event (tick -1) with `lvl.startMode`.
    // Off (the default, so that every older test is unchanged) the route only holds what happened during the run. `startModeEvent` off: modes are reported when they
    // CHANGE only, so the mode before the first change is unknown.
    bool reportsMode = false;
    bool startModeEvent = true;
    // The game says what killed the player (TrialReport::killer). Off by default, so that every older test is unchanged.
    bool reportsKiller = false;
    int sliceTicks = 0;                   // > 0: a run answers `pending` after this many ticks in one call
    // statistics
    long long trials = 0, ticks = 0, calls = 0;
    // tests may tamper with a finished report (nondeterminism, state leaks, ...). `trialIndex` counts trials started so far (1-based).
    std::function<void(TrialReport&, const TrialRequest&, long long trialIndex)> tamper;
    std::string refusal;
    // v0.4.17, snapshots (TrialRequest::captureTicks / startTick). `canSnapshot` off = the game makes none. `restoreError` is what a loaded snapshot gets
    // wrong in the height of the player (0 = the restore is exact).
    bool canSnapshot = true;
    bool reportsDash = true;              // off: the samples never say "dashing" (the behaviour before 0.5.3)
    int restoreError = 0;
    long long restores = 0;
    // v0.5.12: what the samples say about the pose (rotation, hit box, vehicle), which the toy's state hash does not hold. Unset = always the same.
    std::function<void(gdfwr::Sample&, int t, const State&)> pose;
    gdfwr::Sample sampleAt(int t, const State& s) const {
        gdfwr::Sample m{float(t), float(s.y), float(s.vy), 0, 0, 0};
        m.timeWarp = lvl.warpAt(t);
        m.dashing = reportsDash && s.dash ? 1 : 0;
        if (pose) pose(m, t, s);
        return m;
    }

    EnvironmentInfo environment() override {
        EnvironmentInfo e;
        e.gameVersion = "toy";
        e.stepMode = "toy";
        e.hashCoverage = "toy-full";
        e.routeCoverage = "toy-pads-orbs-portals";
        e.reportsPhysics = reportsPhysics;
        e.reportsMode = reportsMode;
        e.refusal = refusal;
        return e;
    }

    // ---- one run to the end, no limits: the ORACLE uses this directly ----
    struct Full { bool died = false; int deathTick = -1, endTick = -1; Route route; std::vector<uint64_t> hashes; };
    Full runFull(const std::vector<InputEvent>& in, int limit = 100000) const {
        Full f;
        State s;
        size_t next = 0;
        startRoute(f.route);
        for (int t = 0; t <= limit; t++) {
            f.hashes.push_back(hashState(t, s));
            apply(in, next, t, s);
            bool dead = false, end = false;
            step(t, s, f.route, dead, end);
            if (dead) { f.died = true; f.deathTick = t; return f; }
            if (end) { f.endTick = t; return f; }
        }
        return f;
    }

    TrialReport runTrial(const TrialRequest& rq) override {
        calls++;
        if (!act_.on || act_.id != rq.id) {
            act_ = Active{};
            act_.on = true;
            act_.id = rq.id;
            trials++;
            act_.trialIndex = trials;
            if (!rq.captureTicks.empty()) snaps_.clear();
            if (rq.startTick > 0) {
                auto it = snaps_.find(rq.startTick);
                if (it == snaps_.end()) { act_ = Active{}; TrialReport bad; bad.end = Termination::Invalid; bad.invalidWhy = "no snapshot"; return bad; }
                restores++;
                act_.t = rq.startTick;
                act_.s = it->second;
                act_.s.held = false;                       // like the game's checkpoint: a held button is not part of it
                act_.s.y += restoreError;
                while (act_.next < rq.inputs->size() && (*rq.inputs)[act_.next].tick < rq.startTick) act_.next++;
            } else startRoute(act_.rep.route);
        }
        Active& A = act_;
        const auto& in = *rq.inputs;
        int budget = sliceTicks > 0 ? sliceTicks : INT_MAX;
        TrialReport& rep = A.rep;
        for (;; A.t++) {
            const int t = A.t;
            if (budget-- <= 0) { TrialReport p; p.pending = true; return p; }
            if (t > rq.hardLimitTick) { rep.end = rq.toCompletion || rq.horizonTick == INT_MAX ? Termination::Invalid : Termination::Horizon; rep.invalidWhy = "limit reached"; rep.invalidTick = t; return done(rq); }
            if (!rq.toCompletion && t > rq.horizonTick) { rep.end = Termination::Horizon; return done(rq); }
            uint64_t h = hashState(t, A.s);
            rep.finalHash = h;
            if (rq.wantTrace) { rep.hashes.push_back(h); rep.samples.push_back(sampleAt(t, A.s)); }
            if (reportsPhysics && rq.physFrom >= 0 && t >= rq.physFrom && t <= rq.physTo) {
                if (rep.physFrom < 0) rep.physFrom = t;
                rep.physHashes.push_back(hashPhys(A.s));
            }
            if (!rq.toCompletion && rq.baselineHashes && rq.rejoinAfterTick >= 0 && t >= rq.rejoinAfterTick && size_t(t) < rq.baselineHashes->size()) {
                bool equal = h == (*rq.baselineHashes)[size_t(t)];
                if (equal && rq.baselineSamples && size_t(t) < rq.baselineSamples->size()) equal = samePose((*rq.baselineSamples)[size_t(t)], sampleAt(t, A.s));
                if (equal) { if (++A.equal == 1) A.eqStart = t; }
                else if (rq.stopAtMismatch) { rep.end = Termination::Horizon; return done(rq); }
                else A.equal = 0;
                if (A.equal >= rq.rejoinTicks) { rep.end = Termination::Rejoined; rep.rejoinStart = A.eqStart; return done(rq); }
            }
            if (canSnapshot && std::find(rq.captureTicks.begin(), rq.captureTicks.end(), t) != rq.captureTicks.end()) { snaps_[t] = A.s; rep.capturedTicks.push_back(t); }
            apply(in, A.next, t, A.s);
            bool dead = false, end = false;
            step(t, A.s, rep.route, dead, end);
            rep.endTick = t;
            ticks++;
            rep.ticksSimulated++;
            if (dead) {
                rep.end = Termination::Died; rep.deathTick = t; rep.diedMask = 1;
                if (reportsKiller) rep.killer = "Killed by: toy hazard at tick " + std::to_string(t) + ".";
                return done(rq);
            }
            if (end) { rep.end = Termination::LevelEnd; rep.endVia = "toy"; return done(rq); }
        }
    }

private:
    struct Active { bool on = false; uint64_t id = 0; int t = 0; State s; size_t next = 0; int equal = 0, eqStart = -1; long long trialIndex = 0; TrialReport rep; };
    Active act_;
    std::map<int, State> snaps_;

    void startRoute(Route& route) const {
        if (!reportsMode || !startModeEvent) return;
        RouteEvent e; e.kind = RouteKind::Mode; e.value = lvl.startMode; e.object = 0; e.tick = -1;
        route.push_back(e);
    }

    TrialReport done(const TrialRequest& rq) {
        TrialReport r = std::move(act_.rep);
        if (rq.wantEndState) r.endState = hashState(act_.t, act_.s);
        long long idx = act_.trialIndex;
        act_ = Active{};
        if (tamper) tamper(r, rq, idx);
        return r;
    }

    static void apply(const std::vector<InputEvent>& in, size_t& next, int t, State& s) {
        while (next < in.size() && in[next].tick <= t) {
            const auto& e = in[next++];
            s.held = e.edge == Edge::Press;
        }
    }

    void step(int t, State& s, Route& route, bool& dead, bool& end) const {
        if (lvl.ship) {
            int a = s.held ? lvl.shipUp : -lvl.shipDown;
            if (t >= lvl.shipMiniFrom) a *= 2;
            if (t >= lvl.shipFlipFrom) a = -a;
            s.vy = std::clamp(s.vy + a, -lvl.shipMax, lvl.shipMax);
            s.y += s.vy;
            const int x = t + 1;
            if (x >= 0 && size_t(x) < lvl.corridor.size() && (s.y < lvl.corridor[size_t(x)].lo || s.y > lvl.corridor[size_t(x)].hi)) dead = true;
            if (x >= lvl.endX) end = true;
            return;
        }
        if (lvl.wave) {
            if (lvl.waveFloor && s.y <= 0 && !s.held) { s.vy = 0; s.y = 0; }      // sliding along the floor: flat
            else { s.vy = s.held ? lvl.waveSpeed : -lvl.waveSpeed; s.y += s.vy * (t >= lvl.miniFrom ? 2 : 1); }
            const int x = t + 1;
            if (x >= 0 && size_t(x) < lvl.corridor.size() && (s.y < lvl.corridor[size_t(x)].lo || s.y > lvl.corridor[size_t(x)].hi)) dead = true;
            if (x >= lvl.endX) end = true;
            return;
        }
        bool onGround = s.y == 0 && s.vy == 0;
        auto note = [&](uint16_t kind, int value, uint32_t object) { RouteEvent e; e.kind = kind; e.value = value; e.object = object; e.tick = t; route.push_back(e); };
        for (size_t k = 0; k < lvl.pads.size(); k++)
            if (onGround && t >= lvl.pads[k].x && t < lvl.pads[k].x + lvl.pads[k].w) { s.vy = lvl.padV; note(RouteKind::Pad, 0, uint32_t(k + 1)); onGround = false; }
        for (size_t k = 0; k < lvl.orbs.size(); k++)
            if (s.held && !(s.usedOrbs & (1u << k)) && t >= lvl.orbs[k].x && t < lvl.orbs[k].x + lvl.orbs[k].w) {
                s.vy = lvl.orbV; s.usedOrbs |= 1u << k; note(RouteKind::Orb, 0, uint32_t(k + 1)); onGround = false;
            }
        for (size_t k = 0; k < lvl.dashOrbs.size(); k++) {
            const DashOrb& d = lvl.dashOrbs[k];
            const uint32_t bit = 1u << (16 + k);
            if (s.held && !s.dash && !(s.usedOrbs & bit) && t >= d.x && t < d.x + d.w) { s.dash = int(k) + 1; s.usedOrbs |= bit; s.y = d.y; note(RouteKind::Orb, 1, uint32_t(100 + k)); }
        }
        if (s.dash && !s.held) { s.dash = 0; s.vy = 0; }
        if (s.dash) s.y += lvl.dashOrbs[size_t(s.dash - 1)].dy;
        else {
            if (s.held && onGround) s.vy = lvl.jumpV;
            s.vy -= lvl.gravity;
            s.y += s.vy;
        }
        if (s.y <= 0) { s.y = 0; s.vy = 0; }
        const int x = t + 1;
        for (size_t k = 0; k < lvl.portals.size(); k++) if (x == lvl.portals[k]) note(RouteKind::Mode, int(k % 8), 0);
        for (const auto& sp : lvl.spikes) if (x >= sp.x && x <= sp.x + sp.w && s.y < sp.h && s.y >= sp.lo) dead = true;
        if (x >= lvl.endX) end = true;
    }
};

// helpers for building input lists
inline InputEvent press(int tick, uint32_t seq) { return InputEvent{tick, 0, Edge::Press, seq}; }
inline InputEvent release(int tick, uint32_t seq) { return InputEvent{tick, 0, Edge::Release, seq}; }
}  // namespace toy
