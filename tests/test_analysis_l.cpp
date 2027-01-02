// v0.5.2, TIME WARP (analysis/TimeWarp.hpp): windows are measured in ticks and shown in real time. The toy game reports a warp per tick (it does not change its physics).
#include <cmath>
#include <limits>

#include "ToyGame.hpp"
#include "analysis/Engine.hpp"
#include "analysis/ResultIO.hpp"
#include "analysis_helpers.hpp"
#include "check.hpp"

using namespace gdfwr::fw;

namespace {
bool close(double a, double b) { return std::fabs(a - b) < 1e-9; }
toy::Level twoSpikes(std::vector<std::pair<int, float>> warps) {
    toy::Level l; l.endX = 350; l.spikes = {{150, 2, 30}, {250, 2, 30}}; l.warps = std::move(warps);
    return l;
}
ResultStore analyzeWarped(std::vector<std::pair<int, float>> warps) {
    toy::Game g; g.lvl = twoSpikes(std::move(warps));
    const std::vector<InputEvent> in = {th::press(142, 0), th::release(150, 1), th::press(242, 2), th::release(250, 3)};
    EngineOptions o; o.canaryEvery = 0; o.search.screenHorizon = 120;
    Engine e(g, in, o, {});
    e.run();
    return e.result();
}
// The formula of the request, added up tick by tick, without any of the code under test.
double byHand(const toy::Level& l, int first, int last) {
    double s = 0;
    for (int t = first; t <= last; t++) s += 1.0 / double(l.warpAt(t));
    return s;
}
}  // namespace

TEST(time_warp_one_gives_exactly_the_tick_count) {
    std::vector<gdfwr::Sample> s(500);
    CHECK(warpTimeline(s).empty());
    s[10].timeWarp = 1.00001f;                                  // float noise around 1 is 1
    s[11].timeWarp = 0.f;                                       // the game cannot mean these: 1
    s[12].timeWarp = -2.f;
    s[13].timeWarp = std::numeric_limits<float>::quiet_NaN();
    CHECK(warpTimeline(s).empty());
    for (int n = 1; n <= 400; n++) {
        const WindowTime t = windowTime({}, 17, 16 + n);
        CHECK(t.ticks == n && t.frames == double(n) && !t.warped);       // == on purpose: exact
    }
    CHECK_EQ(windowTime({}, 5, 4).ticks, 0);
}

TEST(time_warp_constant_divides_the_ticks) {
    for (float w : {0.5f, 0.7f, 1.36f, 2.f, 4.f}) {
        const WarpTimeline tl = {{0, w}};
        const WindowTime t = windowTime(tl, 100, 105);
        CHECK(t.warped && t.ticks == 6 && close(t.frames, 6.0 / double(w)));
        CHECK(close(t.ms(), 6.0 * (1000.0 / 240.0) / double(w)));
        CHECK(t.warpMin == w && t.warpMax == w);
    }
}

TEST(time_warp_that_changes_inside_a_window_is_added_tick_by_tick) {
    // instant: ticks 100..102 at 1, 103..106 at 2
    const WarpTimeline step = {{0, 1.f}, {103, 2.f}};
    const WindowTime a = windowTime(step, 100, 106);
    CHECK(close(a.frames, 3.0 + 4 * 0.5) && a.warped && a.warpMin == 1.f && a.warpMax == 2.f);
    CHECK(close(windowTime(step, 100, 102).frames, 3.0) && !windowTime(step, 100, 102).warped);
    CHECK(close(windowTime(step, 103, 103).frames, 0.5));
    // eased: another warp on every tick from 20 to 40, seen as the game would report it
    std::vector<gdfwr::Sample> s(60);
    for (int t = 0; t < 60; t++) s[size_t(t)].timeWarp = t < 20 ? 1.f : t <= 40 ? 1.f + 0.05f * float(t - 20) : 2.f;
    const WarpTimeline tl = warpTimeline(s);
    for (int first : {0, 15, 20, 33, 45}) {
        for (int last : {first, first + 1, first + 9, 59}) {
            if (last < first || last > 59) continue;
            double want = 0;
            for (int t = first; t <= last; t++) want += 1.0 / double(s[size_t(t)].timeWarp);
            CHECK(close(windowTime(tl, first, last).frames, want));
        }
    }
}

TEST(time_warp_never_changes_the_measurement_only_its_real_time) {
    const ResultStore plain = analyzeWarped({});
    CHECK(plain.complete && plain.warpRecorded && plain.warp.empty() && !plain.records.empty());
    for (const auto& w : plain.records) {
        CHECK(plain.headlineTime(w).frames == double(w.headlineTicks()));
        CHECK(plain.effectiveTime(w).frames == double(w.effectiveTicks()));
    }
    // 2x from the start; a change inside the first click's window; an eased stretch; below 1x
    const std::vector<std::vector<std::pair<int, float>>> cases = {
        {{0, 2.f}}, {{142, 1.36f}}, {{0, 1.f}, {139, 1.2f}, {140, 1.4f}, {141, 1.6f}, {142, 1.8f}, {143, 2.f}, {200, 1.f}}, {{100, 0.5f}, {243, 4.f}}};
    for (const auto& warps : cases) {
        const ResultStore r = analyzeWarped(warps);
        CHECK(r.complete && r.records.size() == plain.records.size() && !r.warp.empty());
        if (r.records.size() != plain.records.size()) continue;
        const toy::Level l = twoSpikes(warps);
        for (size_t i = 0; i < r.records.size(); i++) {
            const WindowRecord &w = r.records[i], &p = plain.records[i];
            CHECK(w.effective == p.effective && w.raw == p.raw && w.status == p.status);
            if (!w.headlineTicks()) continue;
            const int action = w.tick + w.rawOrigin;
            const WindowTime t = r.headlineTime(w);
            CHECK(t.ticks == w.headlineTicks());
            CHECK(close(t.frames, byHand(l, action + w.primaryRaw()->lo, action + w.primaryRaw()->hi)));
        }
    }
}

TEST(time_warp_is_stored_with_the_result_and_old_files_say_unknown) {
    const ResultStore r = analyzeWarped({{142, 1.36f}, {200, 1.f}, {240, 2.f}});
    const auto bytes = serializeResult(r);
    ResultStore back; std::string err;
    CHECK_MSG(parseResult(bytes.data(), bytes.size(), back, err), err);
    CHECK(back.warpRecorded && back.warp == r.warp && serializeResult(back) == bytes);
    for (size_t n = 0; n < bytes.size(); n += (n < 300 ? 1 : 11)) CHECK(!parseResult(bytes.data(), n, back, err));
    const auto old = serializeResult(r, 7);
    CHECK_MSG(parseResult(old.data(), old.size(), back, err), err);
    CHECK(!back.warpRecorded && back.warp.empty() && th::sameStore(r, back));
    ResultStore bad = r;
    bad.warp = {{5, 2.f}};                                     // does not start at tick 0
    auto b = serializeResult(bad);
    CHECK(!parseResult(b.data(), b.size(), back, err));
    bad.warp = {{0, 2.f}, {0, 1.f}};                           // not in tick order
    b = serializeResult(bad);
    CHECK(!parseResult(b.data(), b.size(), back, err));
    bad.warp = {{0, -1.f}};
    b = serializeResult(bad);
    CHECK(!parseResult(b.data(), b.size(), back, err));
}

TEST(time_warp_in_the_exports) {
    auto row = [](const std::string& csv, int n) {             // no quoted commas in the columns that are looked at: six, then raw_ticks and headline_basis at the end
        size_t a = 0;
        for (int i = 0; i < n; i++) a = csv.find('\n', a) + 1;
        std::string line = csv.substr(a, csv.find('\n', a) - a);
        std::vector<std::string> last(8);
        for (int i = 7; i >= 0; i--) { const size_t c = line.rfind(','); last[size_t(i)] = line.substr(c + 1); line.resize(c); }
        return last;
    };
    const ResultStore plain = analyzeWarped({});
    const auto p = row(toCsv(plain), 1);
    const std::string ticks = std::to_string(plain.records[0].headlineTicks());
    CHECK(p[0] == ticks && p[2] == std::to_string(plain.records[0].effectiveTicks()) && p[4] == "1.0000" && p[5] == "1.0000");
    CHECK(toJson(plain).find("\"msAssume\": \"time warp 1\"") != std::string::npos && toJson(plain).find("\"timeWarp\": []") != std::string::npos);
    const ResultStore fast = analyzeWarped({{0, 2.f}});
    const auto f = row(toCsv(fast), 1);
    CHECK(std::fabs(std::stod(f[0]) - plain.records[0].headlineTicks() / 2.0) < 1e-4 && f[4] == "2.0000" && f[5] == "2.0000");
    CHECK(std::fabs(std::stod(f[1]) - plain.records[0].headlineTicks() * 1000.0 / 480.0) < 1e-3);
    CHECK(toJson(fast).find("per-tick time warp of the baseline") != std::string::npos && toJson(fast).find("{\"fromTick\":0,\"warp\":2.0000}") != std::string::npos);
    // a result of an earlier version: the warp is unknown, the new columns stay empty
    ResultStore old = plain;
    old.warpRecorded = false;
    const auto o = row(toCsv(old), 1);
    for (int i = 0; i < 6; i++) CHECK(o[size_t(i)].empty());
    CHECK(toJson(old).find("rtFrames") == std::string::npos && toJson(old).find("\"timeWarp\"") == std::string::npos);
}
