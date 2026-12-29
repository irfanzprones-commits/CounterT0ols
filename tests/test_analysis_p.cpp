// v0.5.11: the "max window to measure" preset (SearchOptions::freeAbove = 24, 12, 8, 3). Toy game only: these prove the LOGIC, not Geometry Dash.
#include <algorithm>

#include "ToyGame.hpp"
#include "analysis_helpers.hpp"
#include "analysis/Engine.hpp"
#include "analysis/ResultIO.hpp"
#include "check.hpp"

using namespace gdfwr::fw;
using toy::press;
using toy::release;

namespace {
struct Cost { WindowRecord w; long long runs = 0, ticks = 0; };
Cost measureWith(const toy::Level& l, const std::vector<InputEvent>& in, size_t idx, SearchOptions so, int cap, int step) {
    toy::Game g;
    g.lvl = l;
    const auto base = th::buildBaseline(g, in);
    CHECK(base.ok);
    uint64_t ids = 100;
    const long long ticks = g.ticks, runs = g.trials;
    so.freeAbove = cap;
    so.coarseStep = step;
    Cost c;
    c.w = th::runSearch(g, base.rec, in, idx, so, ids);
    c.ticks = g.ticks - ticks;
    c.runs = g.trials - runs;
    return c;
}
int rawTicks(const WindowRecord& w) { return w.primaryRaw() ? w.primaryRaw()->ticks() : 0; }
toy::Level flat() { toy::Level l; l.endX = 600; return l; }
}  // namespace

TEST(max_window_stops_inside_the_scan_and_a_lower_preset_costs_less) {
    const std::vector<InputEvent> in = {press(250, 0), release(340, 1)};   // far enough that no neighbour bounds the press
    SearchOptions so;
    so.scanRange = 30;      // the scan alone is wider than every preset
    so.repeats = 0;
    for (int step : {0, 5}) {
        const Cost all = measureWith(flat(), in, 0, so, 0, step);
        long long before = all.runs;
        for (int cap : {24, 12, 8, 3}) {
            const Cost c = measureWith(flat(), in, 0, so, cap, step);
            CHECK(c.w.freeSkipped() && c.w.status == Status::AtLeast);
            CHECK(c.w.limitEarly == Limit::RangeCap && c.w.limitLate == Limit::RangeCap);
            CHECK(rawTicks(c.w) > cap);
            if (step == 0) CHECK_EQ(rawTicks(c.w), cap + 1);        // every tick run: it stops at the first tick over the preset
            else CHECK(rawTicks(c.w) <= cap + 2 * step + 1);        // coarse: at most one jump past it
            CHECK(c.runs <= before && c.runs < all.runs);
            before = c.runs;
        }
    }
    // 3: the run without the click, -1, +1, -2, and the two ends run to the end of the level
    CHECK_EQ(measureWith(flat(), in, 0, so, 3, 0).runs, 6);
}

TEST(max_window_leaves_every_window_up_to_the_preset_as_it_was) {
    int same = 0, over = 0;
    for (int jumpV : {8, 10, 14, 20})
        for (int w : {2, 6, 14})
            for (int h : {5, 20, 30})
                for (int step : {0, 5})
                    for (bool desync : {false, true}) {
                        toy::Level l;
                        l.endX = 400;
                        l.spikes = {{200, w, h}};
                        l.jumpV = jumpV;
                        const std::vector<InputEvent> in = {press(188, 0), release(196, 1)};
                        toy::Game g;
                        g.lvl = l;
                        if (!th::buildBaseline(g, in).ok) continue;
                        SearchOptions so;
                        so.scanRange = 12;
                        so.desync = desync;
                        const Cost all = measureWith(l, in, 0, so, 0, step);
                        for (int cap : {12, 8, 3}) {
                            const Cost c = measureWith(l, in, 0, so, cap, step);
                            CHECK(c.runs <= all.runs);
                            if (rawTicks(all.w) <= cap) {
                                same++;
                                CHECK(c.w.effective == all.w.effective && c.w.raw == all.w.raw);
                                CHECK(c.w.status == all.w.status && !c.w.freeSkipped());
                            } else {
                                over++;
                                CHECK(rawTicks(c.w) > cap && c.w.freeSkipped());
                            }
                        }
                    }
    CHECK(same > 20 && over > 20);
}

TEST(max_window_is_stored_and_a_window_stopped_under_a_lower_preset_is_measured_again) {
    toy::Game g;
    g.lvl = flat();
    const std::vector<InputEvent> in = {press(250, 0), release(258, 1)};
    auto options = [](int cap) {
        EngineOptions o;
        o.canaryEvery = 0;
        o.maxFrameWindow = cap;
        o.search.freeAbove = cap;
        return o;
    };
    Engine low(g, in, options(3), {});
    low.run();
    ResultStore r = low.result();
    CHECK_EQ(r.header.options.maxWindow, 3);
    CHECK(!r.records.empty() && r.records[0].freeSkipped());

    ResultStore back;
    std::string why;
    auto bytes = serializeResult(r);
    CHECK(parseResult(bytes.data(), bytes.size(), back, why));
    CHECK_EQ(back.header.options.maxWindow, 3);
    bytes = serializeResult(r, 10);   // a layout without the field was made with 24
    CHECK(parseResult(bytes.data(), bytes.size(), back, why));
    CHECK_EQ(back.header.options.maxWindow, 24);
    CHECK(toJson(r).find("\"maxWindow\": 3}") != std::string::npos);
    ResultStore odd = r;
    odd.header.options.maxWindow = 7;
    bytes = serializeResult(odd);
    CHECK(!parseResult(bytes.data(), bytes.size(), back, why));

    r.complete = false;
    Engine high(g, in, options(24), {});
    high.resumeFrom(r);
    high.run();
    CHECK_EQ(high.result().header.options.maxWindow, 24);
    for (const auto& w : high.result().records)
        if (w.edge == Edge::Press) CHECK(rawTicks(w) > 24);   // measured again, not taken over as "4+"
}
