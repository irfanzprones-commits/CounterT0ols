// Phase Q tests (v0.5.11-alpha.2): WAVE RE-TIMING (analysis/Search.hpp). A wave that turns at the floor and at the ceiling of a one-block gap read 1 on every click: with the
// later clicks fixed, a turn made earlier reaches the opposite wall earlier and dies there. The scenario and the brute force are in tests/big_wave_gap_scenario.hpp.
#include <functional>
#include <string>

#include "analysis/Engine.hpp"
#include "analysis/ResultIO.hpp"
#include "big_wave_gap_scenario.hpp"
#include "check.hpp"

using namespace gdfwr::fw;
using namespace th;
using namespace bigwave;

namespace {

struct Options { bool retime = true, desync = true, waveRule = true; WindowModel model = WindowModel::Linked; };

// the mod's default settings (src/game/FwJob.cpp): linked, tap rule, wave rule with the local half tick, desync rule, ship rule, coarse search
ResultStore measure(int speed, const std::vector<InputEvent>& in, Options opt = {}) {
    toy::Game g;
    g.lvl = level(speed, in);
    g.reportsMode = true;
    EngineOptions o;
    o.canaryEvery = 0;
    o.search.model = opt.model;
    o.search.coarseStep = 5;
    o.tapRule = true;
    o.waveRule = opt.waveRule;
    o.waveRetime = opt.retime;
    o.waveLocal = true;
    o.desyncRule = opt.desync;
    o.shipRule = true;
    ResultHeader h;
    h.modVersion = "test";
    Engine e(g, in, o, h);
    e.run();
    return e.result();
}

int ticksOf(const WindowRecord& w) { const auto p = w.primaryEffective(); return p ? p->ticks() : 0; }

// 20 full-height legs; the clicks near both ends of the level are not judged here (the first cannot move before tick 0, the last have nothing left to re-time)
std::vector<InputEvent> fullHeight(int speedIndex) { return macro(std::vector<int>(20, kFullLeg[speedIndex])); }
constexpr size_t kFirst = 1, kLast = 16;

}  // namespace

TEST(without_re_timing_every_click_of_a_full_height_wave_reads_one_tick_at_every_speed) {
    for (int s = 0; s < 4; s++) {
        const auto r = measure(kSpeeds[s], fullHeight(s), {false, true, true, WindowModel::Linked});
        CHECK(r.complete);
        for (size_t i = kFirst; i <= kLast; i++) CHECK_EQ(ticksOf(r.records[i]), 1);
    }
}

TEST(a_full_height_big_wave_in_a_one_block_gap_reads_15_12_10_8_ticks_at_1x_2x_3x_4x) {
    for (int s = 0; s < 4; s++) {
        const auto r = measure(kSpeeds[s], fullHeight(s));
        CHECK(r.complete);
        for (size_t i = kFirst; i <= kLast; i++) {
            const WindowRecord& w = r.records[i];
            CHECK_MSG(ticksOf(w) == kFullLeg[s], "speed " + std::to_string(s + 1) + " click " + std::to_string(i) + ": " + std::to_string(ticksOf(w)));
            const auto p = w.primaryEffective();
            CHECK(p && p->lo == 1 - kFullLeg[s] && p->hi == 0);      // as early as right after the click before it, never past the wall
            CHECK(w.desyncTicks() == kFullLeg[s] - 1);               // every tick but the recorded one needs the later clicks re-timed
            CHECK(!w.toCompletion && w.note.find("wave re-timing") != std::string::npos);
        }
    }
}

TEST(the_brute_force_over_every_tick_of_the_next_clicks_agrees) {
    for (int s = 0; s < 4; s++) {
        const auto in = fullHeight(s);
        toy::Game g;
        g.lvl = level(kSpeeds[s], in);
        for (int tau = -20; tau <= 6; tau++) CHECK(turnable(g, in, 9, tau) == (tau > -kFullLeg[s] && tau <= 0));
    }
}

TEST(an_uneven_loose_wave_never_reads_wider_than_the_brute_force) {
    // legs that fall short of the walls by different amounts, so that some turns have room on the late side too
    const std::vector<int> legs = {14, 13, 13, 12, 12, 13, 14, 14, 12, 13, 13, 12, 13, 14, 14, 13, 12, 12, 13, 13};
    const auto in = macro(legs);
    const auto r = measure(kSpeeds[0], in);
    CHECK(r.complete && r.records.size() == in.size());
    if (r.records.size() != in.size()) return;
    toy::Game g;
    g.lvl = level(kSpeeds[0], in);
    int wide = 0, late = 0;
    for (size_t i = kFirst; i <= kLast; i++) {
        const auto p = r.records[i].primaryEffective();
        CHECK(p.has_value());
        if (!p) continue;
        for (int tau = p->lo; tau <= p->hi; tau++) CHECK_MSG(turnable(g, in, i, tau), "click " + std::to_string(i) + " tau " + std::to_string(tau));
        wide += p->ticks() >= 10;
        late += p->hi > 0;
    }
    CHECK_EQ(wide, int(kLast - kFirst + 1));
    CHECK(late > 0);
}

TEST(a_wave_with_room_for_one_tick_per_leg_stays_frame_perfect) {
    // the same clicks in a gap that only a one-tick leg fits into: nothing may be invented
    const auto in = macro(std::vector<int>(20, 1));
    toy::Game g;
    g.lvl = level(kSpeeds[0], in);
    g.lvl.endX = 20;
    g.lvl.corridor.assign(22, {0, kSpeeds[0]});
    g.reportsMode = true;
    EngineOptions o;
    o.canaryEvery = 0;
    o.search.model = WindowModel::Linked;
    o.tapRule = o.waveRule = o.waveRetime = o.desyncRule = true;
    Engine e(g, in, o, ResultHeader{});
    e.run();
    CHECK(e.result().complete);
    for (size_t i = 1; i <= 16; i++) CHECK_EQ(ticksOf(e.result().records[i]), 1);
}

TEST(re_timing_works_with_the_desync_rule_off) {
    const auto r = measure(kSpeeds[0], fullHeight(0), {true, false, true, WindowModel::Linked});
    for (size_t i = kFirst; i <= kLast; i++) CHECK_EQ(ticksOf(r.records[i]), 15);
}

TEST(re_timing_needs_the_wave_rule_and_the_linked_model) {
    CHECK(measure(kSpeeds[0], fullHeight(0)).header.options.waveRetime);
    const auto noRule = measure(kSpeeds[0], fullHeight(0), {true, true, false, WindowModel::Linked});
    CHECK(!noRule.header.options.waveRetime);
    CHECK_EQ(ticksOf(noRule.records[5]), 1);
    const auto strict = measure(kSpeeds[0], fullHeight(0), {true, true, true, WindowModel::Strict});
    CHECK(!strict.header.options.waveRetime);
    CHECK_EQ(ticksOf(strict.records[5]), 1);
}

TEST(a_re_timed_result_is_saved_and_an_older_layout_says_it_had_no_re_timing) {
    const auto r = measure(kSpeeds[0], fullHeight(0));
    const auto bytes = serializeResult(r);
    ResultStore back;
    std::string err;
    CHECK_MSG(parseResult(bytes.data(), bytes.size(), back, err), err);
    CHECK(back.header.options.waveRetime && back.records.size() == r.records.size());
    CHECK(back.records[5].effective == r.records[5].effective && back.records[5].note == r.records[5].note);
    const auto old = serializeResult(r, 11);
    ResultStore before;
    CHECK_MSG(parseResult(old.data(), old.size(), before, err), err);
    CHECK(!before.header.options.waveRetime);
    CHECK(!before.header.options.sameMeasurement(r.header.options));      // an unfinished older result is not continued
}
