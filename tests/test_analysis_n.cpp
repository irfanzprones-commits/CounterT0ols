// v0.5.6, THE SHIP RULE, against a toy ship with momentum (NOT Geometry Dash): see tests/ToyGame.hpp and analysis/Search.hpp.
#include <algorithm>

#include "analysis/Engine.hpp"
#include "analysis/ResultIO.hpp"
#include "check.hpp"
#include "ship_scenario.hpp"

using namespace ship;

namespace {
struct Case { const char* name; toy::Level lvl; };

std::vector<Case> cases() {
    std::vector<Case> c;
    c.push_back({"roomy", level(200)});
    c.push_back({"tight far away", level(200, 250, 262, 4)});
    c.push_back({"tight just after", level(200, 78, 100, 14)});
    c.push_back({"tight gap", level(12)});
    toy::Level mini; mini.shipMiniFrom = 0; mini.shipMax = 30;
    c.push_back({"mini", level(200, 78, 100, 28, 340, mini)});
    toy::Level toMini; toMini.shipMiniFrom = 70; toMini.shipMax = 30;
    c.push_back({"size portal between click and correction", level(200, 90, 110, 28, 340, toMini)});
    toy::Level flipped; flipped.shipFlipFrom = 0;
    c.push_back({"upside down", level(200, 78, 100, 14, 340, flipped)});
    toy::Level flip; flip.shipFlipFrom = 70; flip.shipMax = 40;
    c.push_back({"gravity portal between click and correction", level(400, 90, 110, 30, 340, flip)});
    toy::Level uneven; uneven.shipUp = 2; uneven.shipDown = 1; uneven.shipMax = 9;
    c.push_back({"uneven acceleration with a speed cap", level(150, 78, 100, 20, 340, uneven)});
    return c;
}

SearchOptions shipOptions(const std::vector<InputEvent>& in, int horizon = 60, int range = 3, bool desync = true) {
    SearchOptions so;
    so.model = WindowModel::Linked;
    so.desync = desync;
    for (const auto& e : in) so.shipInputs.push_back(e.seq);
    so.shipHorizon = horizon;
    so.shipRange = range;
    return so;
}

WindowRecord window(const toy::Level& l, size_t idx, const SearchOptions& so) {
    toy::Game g; g.lvl = l; g.reportsMode = true;
    const auto in = straightFly();
    const Built b = buildBaseline(g, in);
    CHECK(b.ok);
    uint64_t ids = 100;
    return runSearch(g, b.rec, in, idx, so, ids);
}

// The definition, by brute force: the recording unchanged after the pair survives, or ONE of the documented re-timings survives to the horizon.
bool truth(const toy::Level& l, size_t i, int tau, int horizon, int range) {
    toy::Game g; g.lvl = l; g.reportsMode = true;
    const auto in = straightFly();
    const size_t p = i + 1, f1 = i + 2, f2 = i + 3;
    auto survives = [&](int dp, int d1, int d2, int limit) {
        auto v = in;
        v[i].tick += tau; v[p].tick += dp; v[f1].tick += d1; v[f2].tick += d2;
        for (size_t k = 1; k < v.size(); k++) if (v[k].tick <= v[k - 1].tick) return false;
        return !g.runFull(v, limit).died;
    };
    if (survives(tau, 0, 0, 100000)) return true;
    if (tau == 0) return false;
    const int h = in[f2].tick + horizon;
    if (survives(0, 0, 0, h)) return true;
    for (int a = -range; a <= range; a++)
        for (int b = -range; b <= range; b++) if (survives(tau, a, b, h)) return true;
    for (int k = 1; k <= range; k++) if (survives(tau - k, 0, 0, h) || survives(tau + k, 0, 0, h)) return true;
    return false;
}

bool subset(const IntervalSet& a, const IntervalSet& b) {
    for (const auto& p : a.pieces()) for (int t = p.lo; t <= p.hi; t++) if (!b.contains(t)) return false;
    return true;
}
}  // namespace

TEST(ship_rule_counts_exactly_the_documented_re_timings) {
    for (const Case& c : cases())
        for (size_t idx : {size_t(2), size_t(3), size_t(4), size_t(5)}) {      // presses and releases
            const WindowRecord w = window(c.lvl, idx, shipOptions(straightFly()));
            CHECK_MSG(w.status != Status::Unknown && w.status != Status::Unstable, c.name);
            for (const auto& s : w.samples)
                CHECK_MSG(w.effective.contains(s.tau) == truth(c.lvl, idx, s.tau, 60, 3),
                          std::string(c.name) + " input " + std::to_string(idx) + " tau " + std::to_string(s.tau));
        }
}

TEST(ship_tight_spot_far_away_does_not_shrink_the_click) {
    const toy::Level l = level(200, 250, 262, 4);
    SearchOptions old = shipOptions(straightFly(), 0, 3, false);             // no ship rule, no desync rule: to the end, unchanged
    CHECK_EQ(window(l, 4, old).effective.pieceContaining(0)->ticks(), 1);
    CHECK(window(l, 4, shipOptions(straightFly())).effective.pieceContaining(0)->ticks() > 10);
}

TEST(ship_momentum_error_that_shows_late_is_not_counted) {
    const toy::Level l = level(200, 78, 100, 14);
    const WindowRecord desyncOnly = window(l, 4, shipOptions(straightFly(), 0));
    const WindowRecord shipRule = window(l, 4, shipOptions(straightFly()));
    // the desync check stops at the next press (tick 76), before the tight spot: it counts offsets that cannot get through it
    CHECK(desyncOnly.effective.contains(-8));
    CHECK(!shipRule.effective.contains(-8));
    CHECK(!truth(l, 4, -8, 60, 3));
}

TEST(ship_clean_ticks_are_not_flagged_and_re_flown_ticks_are) {
    const toy::Level l = level(200, 78, 100, 14);
    const WindowRecord w = window(l, 4, shipOptions(straightFly()));
    toy::Game g; g.lvl = l; g.reportsMode = true;
    const auto in = straightFly();
    for (const auto& s : w.samples) {
        if (s.verdict != Verdict::Pass) continue;
        const bool clean = !g.runFull(movedLinkedInputs(in, 4, 5, s.tau)).died;
        CHECK_EQ(bool(s.flags & SampleFlag::Desync), !clean);
    }
    CHECK(w.note.find("ship rule:") != std::string::npos);
    CHECK(w.desyncNextTick == in[5].tick);
}

TEST(ship_longer_horizon_is_stricter_and_larger_range_is_looser) {
    for (const Case& c : cases()) {
        const auto in = straightFly();
        const IntervalSet shortH = window(c.lvl, 4, shipOptions(in, 24, 3)).effective;
        const IntervalSet longH = window(c.lvl, 4, shipOptions(in, 200, 3)).effective;
        CHECK_MSG(subset(longH, shortH), c.name);
        const IntervalSet narrow = window(c.lvl, 4, shipOptions(in, 60, 1)).effective;
        const IntervalSet wide = window(c.lvl, 4, shipOptions(in, 60, 6)).effective;
        CHECK_MSG(subset(narrow, wide), c.name);
    }
}

TEST(ship_rule_needs_ship_inputs_to_correct_with) {
    const toy::Level l = level(200, 250, 262, 4);
    const auto in = straightFly();
    SearchOptions none = shipOptions(in);
    none.shipInputs = {4, 5};                                               // the clicks after the pair are not in the ship
    SearchOptions off = shipOptions(in, 0);
    CHECK(window(l, 4, none).effective == window(l, 4, off).effective);
    SearchOptions strict = shipOptions(in);
    strict.model = WindowModel::Strict;
    SearchOptions strictOff = shipOptions(in, 0);
    strictOff.model = WindowModel::Strict;
    CHECK(window(l, 4, strict).effective == window(l, 4, strictOff).effective);
}

TEST(ship_rule_through_the_engine_is_saved_and_loaded) {
    toy::Game g; g.lvl = level(200, 78, 100, 14); g.reportsMode = true;
    EngineOptions o;
    o.canaryEvery = 0;
    o.search.model = WindowModel::Linked;
    o.desyncRule = false;                       // the ship rule does not depend on it
    o.shipRule = true;
    o.firstInput = 4; o.lastInput = 5;
    Engine e(g, straightFly(), o, {});
    e.run();
    const ResultStore r = e.result();
    CHECK(r.complete);
    CHECK_EQ(r.records.size(), size_t(2));
    CHECK(r.header.options.shipRule);
    CHECK_EQ(r.header.options.shipHorizon, 60);
    CHECK_EQ(r.header.options.shipRange, 3);
    CHECK(!r.records.empty() && r.records[0].desyncTicks() > 0);
    const auto bytes = serializeResult(r);
    ResultStore back;
    std::string why;
    CHECK_MSG(parseResult(bytes.data(), bytes.size(), back, why), why);
    CHECK(back.header.options == r.header.options);
    CHECK(serializeResult(back) == bytes);
    CHECK(toJson(r).find("\"shipRule\": true") != std::string::npos);
    const auto old = serializeResult(r, 8);
    ResultStore oldBack;
    CHECK_MSG(parseResult(old.data(), old.size(), oldBack, why), why);
    CHECK(!oldBack.header.options.shipRule);                                // so it is never taken over as the same measurement
}
