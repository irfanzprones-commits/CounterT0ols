// v0.5.3, THE DASH ORB RULE. Simulated dash orbs at several angles (toy game, NOT Geometry Dash). Each level has a gate: a wall at x = kGate with a hole that the player
// gets through only when the dash was let go at one of exactly 18 ticks (kFirst .. kFirst + 17), so the right release window is known by construction.
#include <algorithm>

#include "ToyGame.hpp"
#include "analysis/Engine.hpp"
#include "analysis_helpers.hpp"
#include "check.hpp"

using namespace gdfwr::fw;

namespace {
constexpr int kPress = 100, kFirst = 130, kWidth = 18, kGate = 190, kHigh = 3000;

// height at the gate when the button is let go at tick r: dash from kPress to r - 1, then fall
int heightAtGate(int dy, int r) { const int n = kGate - r; return kHigh + dy * (r - kPress) - n * (n + 1) / 2; }

toy::Level dashLevel(int dy, int mode) {
    toy::Level l;
    l.endX = kGate + 10; l.startMode = mode;
    l.dashOrbs = {{kPress - 2, 8, dy, kHigh}};
    const int lo = heightAtGate(dy, kFirst), hi = heightAtGate(dy, kFirst + kWidth - 1) + 1;
    l.spikes = {{kGate, 0, lo}, {kGate, 0, 100000, hi}};
    return l;
}
ResultStore analyze(toy::Level l, const std::vector<InputEvent>& in, bool desync, bool reportsDash = true) {
    toy::Game g; g.lvl = std::move(l); g.reportsMode = true; g.reportsDash = reportsDash;
    EngineOptions o; o.canaryEvery = 0; o.tapRule = true; o.desyncRule = desync; o.search.screenHorizon = 150;
    Engine e(g, in, o, {});
    e.run();
    return e.result();
}
const WindowRecord* find(const ResultStore& r, uint32_t input) {
    for (const auto& w : r.records) if (w.input == input) return &w;
    return nullptr;
}
}  // namespace

TEST(dash_orb_release_window_is_18_at_every_angle_and_tap_mode) {
    for (int dy : {-2, -1, 0, 1, 2})                 // about -63, -45, 0, +45, +63 degrees
        for (int mode : {0, 2, 3, 6, 7})             // cube, ufo, ball, spider, swing
            for (bool desync : {false, true})
                for (int recorded : {kFirst, kFirst + 9, kFirst + kWidth - 1}) {
                    const auto r = analyze(dashLevel(dy, mode), {th::press(kPress, 0), th::release(recorded, 1)}, desync);
                    const std::string at = "dy " + std::to_string(dy) + " mode " + std::to_string(mode) + " release " + std::to_string(recorded);
                    const WindowRecord* w = find(r, 1);
                    CHECK_MSG(w != nullptr, at);
                    if (!w) continue;
                    CHECK_MSG(!r.isTap(0) && !r.isTap(1), at);
                    CHECK_MSG(w->status == Status::Exact, at);                       // both edges are deaths: no "+"
                    CHECK_MSG(w->effective.pieces().size() == 1, at);
                    CHECK_MSG(w->effective.pieces()[0].lo == kFirst - recorded, at);
                    CHECK_MSG(w->effective.pieces()[0].hi == kFirst + kWidth - 1 - recorded, at);
                }
}

TEST(without_the_dash_flag_the_release_is_ignored_as_before) {
    const auto r = analyze(dashLevel(0, 0), {th::press(kPress, 0), th::release(kFirst + 9, 1)}, false, false);
    CHECK(r.isTap(1));
    CHECK(find(r, 1) == nullptr);
}

TEST(a_later_click_does_not_cut_the_dash_release_window) {
    const auto r = analyze(dashLevel(1, 0), {th::press(kPress, 0), th::release(kFirst + 9, 1), th::press(kGate + 3, 2), th::release(kGate + 5, 3)}, false);
    const WindowRecord* w = find(r, 1);
    CHECK(w && w->status == Status::Exact && w->effective.pieces().size() == 1 && w->effective.pieces()[0].hi - w->effective.pieces()[0].lo + 1 == kWidth);
    CHECK(r.isTap(3));                              // an ordinary tap after the dash still has no release window
    CHECK(find(r, 3) == nullptr);
}
