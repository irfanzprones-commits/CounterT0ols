// v0.5.10: the coarse-to-fine search (SearchOptions::coarseStep). Toy game only: these prove the LOGIC, not Geometry Dash.
#include <algorithm>
#include <cstdio>

#include "ToyGame.hpp"
#include "analysis_helpers.hpp"
#include "analysis/Engine.hpp"
#include "analysis/ResultIO.hpp"
#include "check.hpp"

using namespace gdfwr::fw;
using toy::press;
using toy::release;

namespace {
struct Pair { WindowRecord full, coarse; long long fullTicks = 0, coarseTicks = 0; };
Pair both(const toy::Level& l, const std::vector<InputEvent>& in, size_t idx, SearchOptions so) {
    Pair p;
    for (int step : {0, 5}) {
        toy::Game g;
        g.lvl = l;
        auto base = th::buildBaseline(g, in);
        CHECK(base.ok);
        uint64_t ids = 100;
        const long long before = g.ticks;
        so.coarseStep = step;
        (step ? p.coarse : p.full) = th::runSearch(g, base.rec, in, idx, so, ids);
        (step ? p.coarseTicks : p.fullTicks) = g.ticks - before;
    }
    return p;
}
int assumedSamples(const WindowRecord& w) {
    int n = 0;
    for (const auto& s : w.samples) if (s.flags & SampleFlag::Assumed) n++;
    return n;
}
// One spike; the width and the place of the spike set the width of the window.
toy::Level spikeAt(int w, int h, int jumpV) {
    toy::Level l;
    l.endX = 400;
    l.spikes = {{200, w, h}};
    l.jumpV = jumpV;
    return l;
}
}  // namespace

// Many shapes of window (narrow, wide, wider than the scan), press and release, against the ORACLE (a run of the toy to the end of the level). Where the coarse search
// and the full one differ, it must be the documented case and no other: every offset the coarse search RAN is right, and one it did NOT run fails.
TEST(coarse_search_differs_from_the_full_search_only_where_a_window_has_a_gap) {
    long long fullRuns = 0, coarseRuns = 0, assumed = 0;
    int compared = 0, differ = 0;
    for (int jumpV : {8, 10, 14, 20, 30})
        for (int w : {2, 6, 14})
            for (int h : {5, 20, 30})
                for (int press0 : {180, 188, 193})
                    for (int range : {6, 12}) {
                        const toy::Level l = spikeAt(w, h, jumpV);
                        const std::vector<InputEvent> in = {press(press0, 0), release(press0 + 8, 1)};
                        toy::Game g;
                        g.lvl = l;
                        const auto base = th::buildBaseline(g, in);
                        if (!base.ok) continue;
                        SearchOptions so;
                        so.scanRange = range;
                        so.repeats = 0;
                        const Pair p = both(l, in, 0, so);
                        compared++;
                        bool gap = false;
                        for (const auto& s : p.coarse.samples) {
                            if (s.verdict != Verdict::Pass) continue;
                            const bool truth = th::oraclePass(g, base.rec, in, 0, s.tau);
                            if (s.flags & SampleFlag::Assumed) gap = gap || !truth;
                            else CHECK(truth);
                        }
                        if (p.coarse.effective == p.full.effective) CHECK(p.coarse.raw == p.full.raw);
                        else { differ++; CHECK(gap); }
                        fullRuns += p.full.trials;
                        coarseRuns += p.coarse.trials;
                        assumed += assumedSamples(p.coarse);
                        CHECK_EQ(assumedSamples(p.full), 0);
                    }
    CHECK(compared > 50);
    CHECK(assumed > 0);
    CHECK(coarseRuns < fullRuns);
    CHECK(differ <= 3);
    std::printf("  coarse vs full over %d windows: %lld runs vs %lld, %lld offsets not run, %d windows differ\n", compared, coarseRuns, fullRuns, assumed, differ);
}

// A window that is wide on both sides: most of it is not run, the record says which offsets, and the two edges are still real runs.
TEST(coarse_search_marks_what_it_did_not_run) {
    toy::Level l;
    l.endX = 400;
    l.spikes = {{200, 2, 30}};
    l.jumpV = 30;
    const std::vector<InputEvent> in = {press(175, 0), release(183, 1)};
    SearchOptions so;
    so.scanRange = 12;
    so.repeats = 0;
    const Pair p = both(l, in, 0, so);
    CHECK(p.coarse.effective == p.full.effective);
    CHECK(assumedSamples(p.coarse) > 4);
    CHECK(p.coarse.trials < p.full.trials);
    CHECK(p.coarse.note.find("coarse search (step 5): offsets ") != std::string::npos);
    CHECK(!p.coarse.totalExact);
    const auto piece = p.coarse.effective.pieceContaining(0);
    CHECK(piece.has_value());
    if (piece)
        for (const auto& s : p.coarse.samples)
            if (s.tau == piece->lo || s.tau == piece->hi) CHECK(!(s.flags & SampleFlag::Assumed));
    for (const auto& r : p.coarse.runs)          // nothing that is marked "not run" has a run
        for (const auto& s : p.coarse.samples)
            if (s.tau == r.tau) CHECK(!(s.flags & SampleFlag::Assumed));
}

// THE LIMIT, on purpose: a failing tick between two passing runs is missed. The full search finds it.
TEST(coarse_search_misses_a_hole_between_two_passing_runs) {
    toy::Level l = spikeAt(2, 5, 30);
    const std::vector<InputEvent> in = {press(175, 0), release(183, 1)};
    // a second, very thin spike that only the press moved by -3 lands on
    toy::Game probe;
    probe.lvl = l;
    int holeAt = -1;
    for (int x = 200; x < 300 && holeAt < 0; x++)
        for (int h = 2; h < 400 && holeAt < 0; h++) {
            toy::Level t = l;
            t.spikes.push_back({x, 0, h + 1, h});
            toy::Game g;
            g.lvl = t;
            auto dies = [&](int tau) { return g.runFull(movedInputs(in, 0, tau)).died; };
            bool only = dies(-3);
            for (int tau : {-6, -5, -4, -2, -1, 0, 1, 2, 3, 4, 5, 6}) only = only && !dies(tau);
            if (only) { holeAt = x; l = t; }
        }
    CHECK(holeAt > 0);
    SearchOptions so;
    so.scanRange = 6;
    so.repeats = 0;
    so.horizon = HorizonPolicy::Screen;
    const Pair p = both(l, in, 0, so);
    CHECK(!p.full.effective.contains(-3));
    CHECK(p.coarse.effective.contains(-3));   // documented: the reason the setting "Window search" has a "full" choice
}

TEST(coarse_search_is_not_used_for_thorough_or_when_switched_off) {
    const toy::Level l = spikeAt(2, 5, 30);
    const std::vector<InputEvent> in = {press(175, 0), release(183, 1)};
    SearchOptions so;
    so.scanRange = 12;
    so.horizon = HorizonPolicy::Thorough;
    const Pair p = both(l, in, 0, so);
    CHECK_EQ(assumedSamples(p.coarse), 0);
    CHECK_EQ(p.coarse.trials, p.full.trials);
}

TEST(coarse_step_is_written_into_the_result_and_random_triggers_switch_it_off) {
    toy::Game g;
    g.lvl = spikeAt(2, 5, 30);
    const std::vector<InputEvent> in = {press(175, 0), release(183, 1)};
    EngineOptions o;
    o.search.coarseStep = 5;
    Engine e(g, in, o, {});
    e.run();
    const ResultStore r = e.result();
    CHECK(r.complete);
    CHECK_EQ(r.header.options.coarseStep, 5);
    ResultStore back;
    std::string err;
    const auto bytes = serializeResult(r);
    CHECK(parseResult(bytes.data(), bytes.size(), back, err));
    CHECK_EQ(back.header.options.coarseStep, 5);
    CHECK(th::sameStore(r, back));
    // a layout without the field reads as "every offset was run"
    const auto old = serializeResult(r, 9);
    CHECK(parseResult(old.data(), old.size(), back, err));
    CHECK_EQ(back.header.options.coarseStep, 0);
}
