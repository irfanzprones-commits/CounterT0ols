// v0.5.15-alpha.1. Regression tests for "RIVERS OF NAZARETH L", input #44: a tap press at tick 2429 whose next click is at 2492. The level is flat and harmless; what the
// real game answered for each offset is scripted onto the toy's reports. They test what the SEARCH makes of those answers, not that the game gives them.
#include <set>
#include <string>
#include <vector>

#include "analysis/ResultIO.hpp"
#include "analysis_helpers.hpp"
#include "check.hpp"

using namespace gdfwr::fw;
using namespace th;

namespace {

constexpr int kPress = 2429, kNext = 2492;

struct Script {
    std::set<int> rescued;        // offsets that die with the next click as recorded and survive once it is moved ...
    int rescueAt = -1;            // ... to this tick (-1 = to any other tick)
    std::set<int> otherState;     // offsets that survive but never flip gravity
};

std::vector<InputEvent> input44() { return {press(kPress, 0), release(2440, 1), press(kNext, 2), release(2500, 3), press(2600, 4), release(2610, 5)}; }

RouteEvent stateEvent(uint16_t kind, int value, int tick) {
    RouteEvent e;
    e.kind = kind;
    e.value = value;
    e.tick = tick;
    return e;
}

toy::Game scriptedGame(Script sc) {
    toy::Game g;
    g.lvl.endX = 3000;
    g.tamper = [sc](TrialReport& r, const TrialRequest& rq, long long) {
        int tau = 0, next = kNext;
        bool clicked = false;
        for (const auto& e : *rq.inputs) {
            if (e.seq == 0) { tau = e.tick - kPress; clicked = true; }
            if (e.seq == 2) next = e.tick;
        }
        // the recording: a speed change at 2431, then the gravity orb at 2434. A click a few ticks early takes the orb BEFORE the speed change.
        const RouteEvent speed = stateEvent(RouteKind::Speed, 1800, 2431);
        if (clicked && tau >= -5 && tau <= -1) {
            if (!sc.otherState.count(tau)) r.route.push_back(stateEvent(RouteKind::Gravity, 1, kPress + tau + 1));
            r.route.push_back(speed);
        } else {
            r.route.push_back(speed);
            r.route.push_back(stateEvent(RouteKind::Gravity, 1, 2434));
        }
        if (!clicked) return;
        int death = -1;
        if (tau <= -6) death = 2438;
        else if ((tau >= 2 && tau <= 4) || tau >= 7) death = 2546;
        if (sc.rescued.count(tau)) death = (sc.rescueAt < 0 ? next != kNext : next == sc.rescueAt) ? -1 : 2546;
        if (death < 0) return;
        r.end = Termination::Died;
        r.deathTick = r.endTick = death;
    };
    return g;
}

SearchOptions options44() {
    SearchOptions so;
    so.scanRange = 6;                 // the report's range_lo = -6, range_hi = 7
    so.tapPresses = {0};
    so.idlePresses = {2, 4};
    so.desync = true;
    return so;
}

WindowRecord measure44(const Script& sc, std::vector<InputEvent>& in) {
    toy::Game g = scriptedGame(sc);
    in = input44();
    auto b = buildBaseline(g, in);
    CHECK(b.ok);
    uint64_t ids = 1;
    return runSearch(g, b.rec, in, 0, options44(), ids);
}

const SampleRec* at(const WindowRecord& w, int tau) {
    for (const auto& s : w.samples) if (s.tau == tau) return &s;
    return nullptr;
}

std::set<int> desyncPartnerTicks(const WindowRecord& w, int tau) {
    std::set<int> out;
    for (const auto& m : w.runs)
        if (m.tau == tau && m.kind == RunKind::Search && m.partnerShift == kPartnerStayed) out.insert(kNext);   // the search run IS the run with the next click as recorded
    for (const auto& m : w.runs)
        if (m.tau == tau && m.kind == RunKind::Desync && m.partnerShift != kPartnerStayed) out.insert(kNext + m.partnerShift);
    return out;
}

std::vector<std::string> csvCells(const std::string& line) {
    std::vector<std::string> out(1);
    bool quoted = false;
    for (size_t i = 0; i < line.size(); i++) {
        const char c = line[i];
        if (quoted) {
            if (c != '"') out.back() += c;
            else if (i + 1 < line.size() && line[i + 1] == '"') { out.back() += '"'; i++; }
            else quoted = false;
        } else if (c == '"') quoted = true;
        else if (c == ',') out.emplace_back();
        else out.back() += c;
    }
    return out;
}

std::string csvColumn(const std::string& csv, const std::string& name) {   // of the first data row
    const size_t a = csv.find('\n'), b = csv.find('\n', a + 1);
    const auto head = csvCells(csv.substr(0, a)), row = csvCells(csv.substr(a + 1, b - a - 1));
    for (size_t i = 0; i < head.size() && i < row.size(); i++) if (head[i] == name) return row[i];
    return "no column " + name;
}

}  // namespace

TEST(transient_route_order_differences_pass_as_one_window_of_seven_ticks) {
    std::vector<InputEvent> in;
    const auto w = measure44({}, in);
    CHECK((w.primaryEffective().value() == Interval{-5, 1}));   // ticks 2424 .. 2430
    CHECK_EQ(w.headlineTicks(), 7);
    CHECK(w.status == Status::Exact);
    CHECK(at(w, -6) && at(w, -6)->verdict == Verdict::Death && at(w, -6)->deathTick == 2438);
    for (int tau = -5; tau <= -1; tau++) {
        CHECK(at(w, tau) && at(w, tau)->verdict == Verdict::Pass);
        CHECK(at(w, tau) && (at(w, tau)->flags & SampleFlag::RouteDiff) && !(at(w, tau)->flags & SampleFlag::Desync));
    }
    CHECK(at(w, 0) && !(at(w, 0)->flags & SampleFlag::RouteDiff));
    CHECK(at(w, 1) && !(at(w, 1)->flags & SampleFlag::RouteDiff));
    CHECK(at(w, 2) && at(w, 2)->verdict == Verdict::Death && at(w, 2)->deathTick == 2546);
    CHECK_MSG(w.note.find("offsets -5..-1 survive with the player-state changes in another order") != std::string::npos, w.note);
    CHECK(w.note.find("END IN ANOTHER PLAYER STATE") == std::string::npos);
    CHECK(!w.hasRouteRejection());
}

TEST(a_survivor_that_ends_in_another_player_state_passes_and_the_note_says_so) {
    Script sc;
    sc.otherState = {-3};
    std::vector<InputEvent> in;
    const auto w = measure44(sc, in);
    CHECK((w.primaryEffective().value() == Interval{-5, 1}));
    CHECK(at(w, -3) && at(w, -3)->verdict == Verdict::Pass && (at(w, -3)->flags & SampleFlag::RouteDiff));
    CHECK_MSG(w.note.find("offsets -3 survive but END IN ANOTHER PLAYER STATE than recorded (offset -3, P1 gravity: the baseline has 1") != std::string::npos, w.note);
    CHECK_MSG(w.note.find("offsets -5..-4, -2..-1 survive with") != std::string::npos, w.note);
}

TEST(desync_partner_ticks_are_the_same_reach_for_adjacent_offsets) {
    std::vector<InputEvent> in;
    const auto w = measure44({}, in);
    for (int tau = 2; tau <= 4; tau++) {                  // 2431 .. 2433: every one fails, after the ticks of both rules have been tried
        const auto ticks = desyncPartnerTicks(w, tau);
        for (int t = kNext - 3; t <= kNext + 3; t++) CHECK_MSG(ticks.count(t) == 1, "offset " + std::to_string(tau) + " partner " + std::to_string(t));
        for (int t = kNext + tau - 2; t <= kNext + tau + 2; t++) CHECK_MSG(ticks.count(t) == 1, "offset " + std::to_string(tau) + " partner " + std::to_string(t));
        CHECK_MSG(ticks.count(2497) == 1 && ticks.count(2498) == 1, "offset " + std::to_string(tau));
    }
    // and a move that saves 2434 / 2435 is found for 2431 .. 2433 as well
    Script sc;
    sc.rescued = {2, 3, 4, 5, 6};
    sc.rescueAt = 2498;
    const auto r = measure44(sc, in);
    for (int tau = 2; tau <= 6; tau++) CHECK_MSG(at(r, tau) && at(r, tau)->verdict == Verdict::Pass && (at(r, tau)->flags & SampleFlag::Desync), "offset " + std::to_string(tau));
    CHECK((r.primaryEffective().value() == Interval{-5, 6}));
}

TEST(desync_ticks_column_counts_the_same_ticks_as_the_note) {
    Script sc;
    sc.rescued = {-1, 5, 6};                              // 2428, 2434, 2435: one in the headline piece, two in an island
    std::vector<InputEvent> in;
    const auto w = measure44(sc, in);
    CHECK_EQ(w.effective.pieceCount(), size_t(2));
    CHECK_EQ(w.headlineTicks(), 7);
    CHECK_EQ(w.desyncTicks(), 1);                         // of the headline only
    CHECK_EQ(w.desyncTicksTotal(), 3);
    for (const char* tick : {"2428 (next click", "2434 (next click", "2435 (next click"}) CHECK_MSG(w.note.find(tick) != std::string::npos, w.note);
    ResultStore s;
    s.inputs = in;
    s.tapSeqs = {0, 1, 2, 3, 4, 5};
    s.records = {w};
    CHECK_EQ(csvColumn(toCsv(s), "desync_ticks"), std::string("3"));
    CHECK(toJson(s).find("\"desyncTicks\": 3,") != std::string::npos);
}

TEST(route_relaxation_keeps_deaths_and_object_interactions_strict) {
    BaselineRecord base;
    base.endTick = 500;
    base.route = {stateEvent(RouteKind::Speed, 1800, 100), stateEvent(RouteKind::Gravity, 1, 103)};
    JudgeContext cx;
    cx.base = &base;
    TrialReport r;
    r.end = Termination::Horizon;
    r.endTick = 300;
    r.route = {base.route[1], base.route[0]};
    auto o = judge(cx, r);
    CHECK(o.verdict == Verdict::Pass && o.proof == PassProof::Local && o.routeNote == RouteNote::Order && o.routeIndex == 0);
    r.route = {base.route[0]};                                                    // alive, the gravity orb never taken
    r.end = Termination::LevelEnd;
    o = judge(cx, r);
    CHECK(o.verdict == Verdict::Pass && o.routeNote == RouteNote::State);
    r.end = Termination::Died;
    r.deathTick = 200;
    o = judge(cx, r);
    CHECK(o.verdict == Verdict::Death && o.routeNote == RouteNote::None);
    RouteEvent orb;
    orb.kind = RouteKind::Orb;
    orb.object = 7;
    r = TrialReport{};
    r.end = Termination::Horizon;
    r.endTick = 300;
    r.route = {orb, base.route[0], base.route[1]};
    o = judge(cx, r);
    CHECK(o.verdict == Verdict::Diverged);
    // an on-off pair that the recording does not have leaves nothing active behind
    r.route = base.route;
    r.route.push_back(stateEvent(RouteKind::Mirror, 1, 150));
    r.route.push_back(stateEvent(RouteKind::Mirror, 0, 160));
    o = judge(cx, r);
    CHECK(o.verdict == Verdict::Pass && o.routeNote == RouteNote::Order);
}

TEST(a_window_with_a_route_rejection_is_told_apart_for_remeasuring) {
    WindowRecord w;
    SampleRec s;
    s.verdict = Verdict::Diverged;
    s.routeIndex = 2;
    w.samples = {s};
    CHECK(w.hasRouteRejection());
    w.samples[0].routeIndex = -1;                          // a dash that was not taken is not a route event
    CHECK(!w.hasRouteRejection());
}
