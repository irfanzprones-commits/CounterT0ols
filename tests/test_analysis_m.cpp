// v0.5.3, THE DASH ORB RULE. Simulated dash orbs at several angles (toy game, NOT Geometry Dash). Each level has a gate: a wall at x = kGate with a hole that the player
// gets through only when the dash was let go at one of exactly 18 ticks (kFirst .. kFirst + 17), so the right release window is known by construction.
#include <algorithm>

#include "ToyGame.hpp"
#include "analysis/Engine.hpp"
#include "analysis/PracticeStart.hpp"
#include "analysis/ResultIO.hpp"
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

// v0.5.4, THE DASH PRESS. The report ("dua1"): the recorded dash press shows 4, although the dash can be taken on many more ticks. With the release where it was recorded, every
// tick of press moves the height at which the dash is let go, and the obstacles AFTER the release leave room for only 4 presses. The level below is that situation: a wall in the
// middle of the dash leaves exactly 22 press ticks (kRec - 5 .. kRec + 16), and the gate after the release lets only 4 of them (kRec - 3 .. kRec) finish the level.
namespace {
constexpr int kRec = 105, kRel = 150, kMid = 140, kGate2 = 180;

toy::Level anchoredLevel(int dy, int mode, bool wallInDash = true, int orbEnd = 130) {
    toy::Level l;
    l.endX = kGate2 + 10; l.startMode = mode;
    l.dashOrbs = {{90, orbEnd - 90, dy, kHigh}};
    auto at = [&](int t, int p) { return kHigh + dy * (t - p); };          // height of the dash that was started by a press at tick p
    auto wall = [&](int x, int a, int b) {                                 // the player must be inside [min(a,b), max(a,b)] at x
        l.spikes.push_back({x, 0, std::min(a, b)});
        l.spikes.push_back({x, 0, 100000, std::max(a, b) + 1});
    };
    if (wallInDash) wall(kMid, at(kMid, kRec - 5), at(kMid, kRec + 16));
    const int fall = (kGate2 - kRel) * (kGate2 - kRel + 1) / 2;
    wall(kGate2, at(kRel, kRec - 3) - fall, at(kRel, kRec) - fall);
    return l;
}
std::vector<InputEvent> anchoredMacro() { return {th::press(kRec, 0), th::release(kRel, 1)}; }
int dashOnly(const WindowRecord& w) {
    int n = 0;
    for (const auto& s : w.samples) n += (s.flags & SampleFlag::Desync) != 0;
    return n;
}
}  // namespace

TEST(dash_press_window_is_judged_up_to_its_release) {
    for (int dy : {-2, -1, 1, 2})
        for (int mode : {0, 2, 3, 6, 7})
            for (bool desync : {false, true}) {
                const auto r = analyze(anchoredLevel(dy, mode), anchoredMacro(), desync);
                const std::string at = "dy " + std::to_string(dy) + " mode " + std::to_string(mode) + (desync ? " desync" : "");
                const WindowRecord* w = find(r, 0);
                CHECK_MSG(w != nullptr, at);
                if (!w) continue;
                CHECK_MSG(w->status == Status::Exact, at);
                CHECK_MSG(w->effective.pieces().size() == 1 && w->effective.pieces()[0].lo == -5 && w->effective.pieces()[0].hi == 16, at);
                CHECK_MSG(w->headlineTicks() == 22, at + " headline " + std::to_string(w->headlineTicks()));
                CHECK_MSG(w->desyncTicks() == 18 && dashOnly(*w) == 18, at);              // 4 finish the level as recorded
                CHECK_MSG(w->desyncNextTick == kRel, at);
                CHECK_MSG(w->note.find("dash press") != std::string::npos, at);
                for (const auto& s : w->samples)
                    if (s.tau >= -3 && s.tau <= 0) CHECK_MSG(s.proof == PassProof::Completed && !(s.flags & SampleFlag::Desync), at);
                const WindowRecord* rel = find(r, 1);                                     // the release keeps its own window, judged to the end of the level
                CHECK_MSG(rel && rel->desyncTicks() == 0 && rel->headlineTicks() == 1, at);
            }
}

// A press that comes too late for the orb jumps instead of dashing. It may well be alive at the release, but it is not this dash and is not counted.
TEST(a_press_that_misses_the_dash_orb_is_not_counted) {
    const auto r = analyze(anchoredLevel(1, 0, false, kRec + 7), anchoredMacro(), false);
    const WindowRecord* w = find(r, 0);
    CHECK(w && !w->effective.pieces().empty() && w->effective.pieces().back().hi == 6);    // the last tick inside the orb
}

TEST(dash_press_result_survives_save_and_load_and_old_windows_are_measured_again) {
    const auto r = analyze(anchoredLevel(1, 0), anchoredMacro(), false);
    const auto bytes = serializeResult(r);
    ResultStore back;
    std::string error;
    CHECK_MSG(parseResult(bytes.data(), bytes.size(), back, error), error);
    CHECK(toJson(back) == toJson(r));
    // a result of 0.5.3 holds the 4-tick window under the same settings: it must not be taken over
    ResultStore old = r;
    for (auto& w : old.records)
        if (w.input == 0) { w.note = "dash orb click: moved alone"; w.effective = IntervalSet{}; w.effective.add(0); w.raw = w.effective; }
    for (bool outside : {false, true}) {
        toy::Game g; g.lvl = anchoredLevel(1, 0); g.reportsMode = true;
        EngineOptions o; o.canaryEvery = 0; o.tapRule = true; o.search.screenHorizon = 150;
        if (outside) o.firstInput = 1;
        Engine e(g, anchoredMacro(), o, {});
        if (outside) e.keepOutsideRange(old); else e.resumeFrom(old);
        e.run();
        const WindowRecord* w = find(e.result(), 0);
        if (outside) CHECK(w == nullptr);                       // dropped: it has to be measured again
        else CHECK(w && w->headlineTicks() == 22);
    }
}

// The same window when the runs start from a checkpoint ("Use Practice Mode"): the trace of such a run is put together from the baseline and the run itself.
TEST(dash_press_window_is_the_same_from_a_practice_checkpoint) {
    toy::Game g; g.lvl = anchoredLevel(1, 0); g.reportsMode = true;
    EngineOptions o; o.canaryEvery = 0; o.tapRule = true; o.search.screenHorizon = 150;
    CheckpointSimulator sim(g, {kRec - 10});
    Engine e(sim, anchoredMacro(), o, {});
    e.run();
    const WindowRecord* w = find(e.result(), 0);
    CHECK(w && w->headlineTicks() == 22 && w->desyncTicks() == 18);
    CHECK(g.restores > 0);
}

// v0.5.4, THE END OF A LONG DASH (the report: "dua1" showed "22+"). A dash longer than kLaterLimitTicks: the press ticks outside the window die during the dash, more than
// kLaterLimitTicks after the press and before the release. That time is the press's own, so both ends are found edges and not "far later in the level".
TEST(a_dash_press_that_dies_before_its_release_is_a_found_edge_however_long_the_dash_is) {
    constexpr int kLongRel = 300, kLongMid = 255;            // the wall is 145 .. 156 ticks after the presses that hit it
    for (int dy : {-2, -1, 1, 2}) {
        toy::Level l;
        l.endX = kLongRel + 10; l.startMode = 0;
        l.dashOrbs = {{90, 40, dy, kHigh}};
        const int a = kHigh + dy * (kLongMid - (kRec - 5)), b = kHigh + dy * (kLongMid - (kRec + 16));
        l.spikes = {{kLongMid, 0, std::min(a, b)}, {kLongMid, 0, 100000, std::max(a, b) + 1}};
        const auto r = analyze(l, {th::press(kRec, 0), th::release(kLongRel, 1)}, false);
        const std::string at = "dy " + std::to_string(dy);
        const WindowRecord* w = find(r, 0);
        CHECK_MSG(w != nullptr, at);
        if (!w) continue;
        CHECK_MSG(w->status == Status::Exact && w->headlineTicks() == 22, at);
        CHECK_MSG(w->dashPressReleaseTick() == kLongRel, at);
        for (const EdgeBlocker& e : {w->headlineBlockerEarly(), w->headlineBlockerLate()}) {
            CHECK_MSG(e.tested && e.verdict == Verdict::Death && e.deathTick <= kLongRel, at);
            CHECK_MSG(e.ticksAfter > kLaterLimitTicks, at);      // the old rule alone would call this end "later"
            CHECK_MSG(!e.later, at);
        }
    }
}

TEST(only_a_dash_press_dying_up_to_its_release_is_exempt_from_the_later_limit) {
    WindowRecord w;
    w.tick = 100; w.edge = Edge::Press;
    w.note = std::string("dash orb click: moved alone; ") + kDashPressNote + " at tick 300";
    SampleRec s;
    s.verdict = Verdict::Death;
    s.tau = 1; s.deathTick = 300; w.samples.push_back(s);    // at the release tick: still the press's own
    s.tau = 2; s.deathTick = 301; w.samples.push_back(s);    // after it: the usual rule
    CHECK_EQ(w.dashPressReleaseTick(), 300);
    CHECK(!w.blockerAt(1).later);
    CHECK(w.blockerAt(2).later);
    w.edge = Edge::Release;                                  // a release is never a dash press
    CHECK_EQ(w.dashPressReleaseTick(), -1);
    CHECK(w.blockerAt(1).later);
    w.edge = Edge::Press;
    w.note = "dash orb click: moved alone";                  // no dash press rule, no exemption
    CHECK(w.blockerAt(1).later);
}
