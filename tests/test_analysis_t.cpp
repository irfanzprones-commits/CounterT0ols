// v0.5.14: SegmentSimulator (analysis/Segment.hpp). A run judged only up to a tick: a death behind it does not exist, and the windows are those of a level that ends there.
#include "analysis/Engine.hpp"
#include "analysis/Segment.hpp"
#include "analysis_helpers.hpp"
#include "check.hpp"

using namespace gdfwr::fw;
using namespace th;

namespace {
// one jump clears the spike at 150; the spike at 250 has no jump, so the whole level is never completed by oneJump()
toy::Level twoSpikes() { toy::Level l; l.endX = 400; l.spikes = {{150, 2, 30}, {250, 2, 30}}; return l; }
toy::Level onlyTheFirst() { toy::Level l = spikeLevel(); l.endX = 201; return l; }   // its last step is tick 200
EngineOptions options() { EngineOptions o; o.canaryEvery = 0; return o; }
ResultHeader header() { ResultHeader h; h.modVersion = "test"; h.macroHash = 7; return h; }
}  // namespace

TEST(a_segment_has_a_baseline_where_the_whole_level_has_none) {
    toy::Game g; g.lvl = twoSpikes();
    const auto in = oneJump();
    CHECK(!buildBaseline(g, in).ok);
    SegmentSimulator s(g, 200);
    const Built b = buildBaseline(s, in);
    CHECK(b.ok);
    CHECK_EQ(b.rec.endTick, 200);
    CHECK(b.rec.stoppedAtTick);
}

TEST(the_windows_of_a_segment_are_those_of_a_level_that_ends_there) {
    const auto in = oneJump();
    toy::Game whole; whole.lvl = twoSpikes();
    toy::Game cut; cut.lvl = onlyTheFirst();
    SegmentSimulator s(whole, 200);
    Engine a(s, in, options(), header()), b(cut, in, options(), header());
    a.run();
    b.run();
    const auto &x = a.result(), &y = b.result();
    CHECK(a.finished() && x.complete && x.abortCode.empty());
    CHECK(b.finished() && y.complete);
    CHECK_EQ(x.records.size(), y.records.size());
    for (size_t i = 0; i < x.records.size() && i < y.records.size(); i++) {
        CHECK(x.records[i].status == y.records[i].status);
        CHECK(x.records[i].effective == y.records[i].effective);
    }
    CHECK(!x.records.empty() && x.records[0].status == Status::Exact);
}

TEST(a_run_that_ends_before_the_segment_does_is_passed_on_unchanged) {
    toy::Game g; g.lvl = twoSpikes();
    const auto in = oneJump();
    SegmentSimulator s(g, 200);
    TrialRequest rq;
    rq.id = 1;
    rq.inputs = &in;
    rq.horizonTick = 120;
    TrialReport r = s.runTrial(rq);
    CHECK(r.end == Termination::Horizon && r.endTick == 120 && r.endVia != kSegmentEndVia);
    rq.id = 2;
    rq.horizonTick = INT_MAX;
    rq.toCompletion = true;
    r = s.runTrial(rq);
    CHECK(r.end == Termination::LevelEnd && r.endTick == 200 && r.endVia == kSegmentEndVia);
}
