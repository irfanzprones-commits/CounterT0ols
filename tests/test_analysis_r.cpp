// v0.5.12: early-out on equal state and the lookahead cap (SearchOptions::earlyOut / lookaheadTicks), for long levels.
#include <random>

#include "analysis/Engine.hpp"
#include "analysis/PracticeStart.hpp"
#include "analysis/ResultIO.hpp"
#include "analysis_helpers.hpp"
#include "check.hpp"

using namespace gdfwr::fw;
using namespace th;

namespace {
constexpr int kCap = 720;   // 3 s

SearchOptions before() { SearchOptions o; o.screenHorizon = 240; o.rejoinTicks = 24; return o; }
SearchOptions after(int lookahead = kCap) { SearchOptions o = before(); o.earlyOut = true; o.lookaheadTicks = lookahead; return o; }

const SampleRec* at(const WindowRecord& w, int tau) { for (const auto& s : w.samples) if (s.tau == tau) return &s; return nullptr; }
int confirmRuns(const WindowRecord& w) { int n = 0; for (const auto& r : w.runs) n += r.kind == RunKind::Confirm; return n; }

struct Ran { WindowRecord w; long long ticks = 0, trials = 0; };
Ran search(toy::Game& g, const Built& b, const std::vector<InputEvent>& in, const SearchOptions& so) {
    const long long ticks = g.ticks, trials = g.trials;
    uint64_t ids = 1000;
    Ran r;
    r.w = runSearch(g, b.rec, in, 0, so, ids);
    r.ticks = g.ticks - ticks;
    r.trials = g.trials - trials;
    return r;
}

// A wave whose height a moved press changes for good, with one tight spot at x = gate: a death that shows up long after the click.
toy::Level lateGate(int endX, int gate) {
    toy::Level l;
    l.wave = true;
    l.endX = endX;
    l.corridor.assign(size_t(endX) + 2, {-1000000, 1000000});
    int y = 0;
    for (int t = 0; t < gate; t++) y += (t >= 100 && t < 150) ? 1 : -1;
    l.corridor[size_t(gate)] = {y - 4, y + 4};   // the recorded height +-4: the press may be off by 2 ticks either way
    return l;
}
}  // namespace

TEST(early_out_on_a_seven_minute_level_stops_after_landing_and_gives_the_same_window) {
    toy::Game g; g.lvl = spikeLevel(); g.lvl.endX = 100800;
    auto in = oneJump();
    auto b = buildBaseline(g, in); CHECK(b.ok);
    const Ran old = search(g, b, in, before());
    const Ran now = search(g, b, in, after());
    CHECK(now.w.effective == old.w.effective);
    CHECK(now.w.raw == old.w.raw);
    CHECK(now.w.status == old.w.status);
    CHECK_EQ(now.w.headlineTicks(), 10);
    CHECK(now.w.toCompletion);                     // back on the recorded path: nothing was cut
    CHECK(at(now.w, -5)->proof == PassProof::Rejoined);
    CHECK(at(now.w, -5)->flags & SampleFlag::Confirmed);
    CHECK(at(old.w, -5)->proof == PassProof::Completed);
    CHECK(confirmRuns(old.w) > 0);
    CHECK_EQ(confirmRuns(now.w), 0);               // the screening run already stopped on the verified path
    CHECK(now.trials < old.trials);
    CHECK_MSG(now.ticks * 20 < old.ticks, std::to_string(now.ticks) + " against " + std::to_string(old.ticks));
    std::printf("  7-minute toy level, one click: %lld ticks before, %lld with early-out\n", old.ticks, now.ticks);
}

TEST(lookahead_cap_passes_a_run_alive_after_it_and_says_so) {
    toy::Game g; g.lvl = lateGate(6000, 3000);
    auto in = oneJump(100, 150);
    auto b = buildBaseline(g, in); CHECK(b.ok);
    const Ran full = search(g, b, in, after(0));          // "Full Level"
    CHECK(full.w.effective == oracleSet(g, b.rec, in, 0, -60, 40));
    CHECK(full.w.effective == IntervalSet::fromPieces({{-2, 2}}));
    CHECK(full.w.toCompletion);
    const Ran capped = search(g, b, in, after());
    CHECK(capped.w.effective.contains(3) && capped.w.effective.contains(-3));   // the gate at 3000 is past the cap and is not seen
    CHECK(!capped.w.toCompletion);
    CHECK_EQ(capped.w.screenHorizon, kCap);
    CHECK(at(capped.w, capped.w.effective.pieces().front().lo)->proof == PassProof::Local);
    CHECK(capped.w.note.find("lookahead: the offsets ") != std::string::npos);
    CHECK(capped.ticks < full.ticks);
}

TEST(lookahead_cap_still_sees_a_death_inside_it) {
    toy::Game g; g.lvl = lateGate(6000, 700);              // 550 ticks past the release: inside 720, outside the screening 240
    auto in = oneJump(100, 150);
    auto b = buildBaseline(g, in); CHECK(b.ok);
    const Ran r = search(g, b, in, after());
    CHECK(r.w.effective == IntervalSet::fromPieces({{-2, 2}}));
}

TEST(thorough_ignores_early_out_and_lookahead) {
    toy::Game g; g.lvl = lateGate(6000, 3000);
    auto in = oneJump(100, 150);
    auto b = buildBaseline(g, in); CHECK(b.ok);
    SearchOptions so = after();
    so.horizon = HorizonPolicy::Thorough;
    const Ran r = search(g, b, in, so);
    CHECK(r.w.effective == IntervalSet::fromPieces({{-2, 2}}));
    CHECK(r.w.toCompletion);
    EngineOptions eo; eo.search = so;
    CHECK(!snapshotOf(eo).earlyOut);
    CHECK_EQ(snapshotOf(eo).lookaheadTicks, 0);
}

TEST(early_out_waits_for_rotation_and_hit_box_too) {
    for (int what = 0; what < 3; what++) {
        toy::Game g; g.lvl = spikeLevel(); g.lvl.endX = 3000;
        auto in = oneJump();
        auto b = buildBaseline(g, in); CHECK(b.ok);
        const Ran same = search(g, b, in, after(0));
        g.pose = [what](gdfwr::Sample& s, int, const toy::State&) { if (what == 0) s.rot1 = 90; else if (what == 1) s.rw1 = 18; else s.mode1 = 8; };
        const Ran other = search(g, b, in, after(0));
        CHECK(other.w.effective == same.w.effective);
        CHECK(at(other.w, -5)->proof == PassProof::Completed);   // hash equal, pose not: followed to the end
        CHECK(other.ticks > 3 * same.ticks);
    }
    toy::Game g; g.lvl = spikeLevel(); g.lvl.endX = 3000;
    auto in = oneJump();
    auto b = buildBaseline(g, in); CHECK(b.ok);
    g.pose = [](gdfwr::Sample& s, int, const toy::State&) { s.rot1 = 360.2f; };   // a full turn, within half a degree
    CHECK(at(search(g, b, in, after(0)).w, -5)->proof == PassProof::Rejoined);
}

// The wave's angle is the tilt of its sprite, so it is not compared; in every other mode it still is.
TEST(rotation_is_ignored_in_the_wave_only) {
    gdfwr::Sample a, b;
    a.rot1 = -11.1592f; b.rot1 = 11.2474f; a.rw1 = b.rw1 = 10; a.rh1 = b.rh1 = 10;   // the numbers of the report
    for (int flags : {0, 8, 16, 24}) {                        // upright, upside down, sideways, both
        for (int vehicle = 0; vehicle < 8; vehicle++) {
            a.mode1 = b.mode1 = vehicle + flags;
            CHECK_EQ(samePose(a, b), vehicle == 4);
            CHECK_EQ(sameRotation(a, b), vehicle == 4);
        }
    }
    a.mode1 = 4; b.mode1 = 0; CHECK(!sameRotation(a, b));     // only one of the two is a wave
    a.mode1 = 4; b.mode1 = 12; CHECK(!samePose(a, b));        // the same wave, another gravity side
    b.mode1 = 4; b.rw1 = 18; CHECK(!samePose(a, b));          // the hit box is still compared in the wave
    b.rw1 = 10; b.rh1 = 18; CHECK(!samePose(a, b));
}

// The checkpoint and fast mode check (runDifference) follows the same rule.
TEST(run_difference_ignores_rotation_in_the_wave_only) {
    for (int vehicle = 0; vehicle < 8; vehicle++) {
        TrialReport a;
        a.end = Termination::LevelEnd; a.endTick = 2;
        a.hashes = {1, 2}; a.samples.resize(2);
        for (auto& s : a.samples) s.mode1 = vehicle;
        TrialReport b = a;
        b.samples[1].rot1 = 22.4f;
        const std::string d = runDifference(a, b);
        if (vehicle == 4) CHECK(d.empty());
        else CHECK(d.find("rotation differs at tick 1") != std::string::npos);
        b.samples[1].rw1 = 18;
        CHECK(!runDifference(a, b).empty());
    }
}

TEST(a_full_level_run_that_hits_the_safety_limit_is_not_a_pass) {
    toy::Game g; g.lvl = spikeLevel(); g.lvl.endX = 3000;
    auto in = oneJump();
    TrialRequest rq;
    rq.id = 1;
    rq.inputs = &in;
    rq.hardLimitTick = 500;          // no horizon of its own, no rejoin
    const TrialReport rep = g.runTrial(rq);
    CHECK(rep.end == Termination::Invalid);
}

// The toy's hash is its whole state, so early-out with a cap beyond the level must change NO window, whatever the level.
TEST(early_out_changes_no_window_on_random_levels) {
    std::mt19937 rng(5012);
    auto pick = [&](int lo, int hi) { return lo + int(rng() % uint32_t(hi - lo + 1)); };
    int levels = 0;
    for (int n = 0; n < 20000 && levels < 300; n++) {
        toy::Game g;
        g.lvl.endX = 900;
        for (int k = pick(1, 4); k > 0; k--) g.lvl.spikes.push_back({pick(130, 700), pick(1, 3), pick(10, 40)});
        for (int k = pick(0, 2); k > 0; k--) g.lvl.pads.push_back({pick(200, 700), pick(2, 8)});
        const int p = pick(105, 180), p2 = p + pick(30, 120);
        std::vector<InputEvent> in = {press(p, 0), release(p + pick(1, 20), 1), press(p2, 2), release(p2 + pick(1, 20), 3)};
        auto b = buildBaseline(g, in);
        if (!b.ok) continue;
        levels++;
        SearchOptions o = before();
        o.model = n % 2 ? WindowModel::Linked : WindowModel::Strict;
        o.desync = n % 3 == 0;
        o.coarseStep = n % 5 == 0 ? 5 : 0;
        SearchOptions e = o;
        e.earlyOut = true;
        e.lookaheadTicks = 5000;
        const Ran x = search(g, b, in, o), y = search(g, b, in, e);
        const std::string where = "level " + std::to_string(n);
        CHECK_MSG(x.w.effective == y.w.effective, where);
        CHECK_MSG(x.w.raw == y.w.raw, where);
        CHECK_MSG(x.w.status == y.w.status, where);
        CHECK_MSG(y.ticks <= x.ticks, where);
    }
    CHECK_EQ(levels, 300);
}

TEST(result_format_13_keeps_the_lookahead_and_older_layouts_read_as_off) {
    ResultStore s;
    s.header.options.earlyOut = true;
    s.header.options.lookaheadTicks = kCap;
    ResultStore back;
    std::string why;
    const auto now = serializeResult(s);
    CHECK(parseResult(now.data(), now.size(), back, why));
    CHECK(back.header.options.earlyOut);
    CHECK_EQ(back.header.options.lookaheadTicks, kCap);
    const auto old = serializeResult(s, 12);
    CHECK(parseResult(old.data(), old.size(), back, why));
    CHECK(!back.header.options.earlyOut);
    CHECK_EQ(back.header.options.lookaheadTicks, 0);
    CHECK(!s.header.options.sameMeasurement(back.header.options));   // an unfinished older result is not continued
}
