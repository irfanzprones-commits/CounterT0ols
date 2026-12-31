// v0.5.13: FastPathSimulator (analysis/FastPath.hpp). A toy game whose fast runs can be made wrong in a chosen way: the wrapper must notice, use the full run and say so.
#include "analysis/FastPath.hpp"
#include "analysis_helpers.hpp"
#include "check.hpp"

using namespace gdfwr::fw;
using namespace th;

namespace {
// Passes every request on to the toy game. A FAST run is spoiled from `badFrom` fast runs on (counted by finished runs).
struct Spoiling final : ISimulator {
    toy::Game& g;
    int badFrom = INT_MAX, fastDone = 0, fullDone = 0;
    bool fallback = false;
    explicit Spoiling(toy::Game& game) : g(game) {}
    EnvironmentInfo environment() override { return g.environment(); }
    TrialReport runTrial(const TrialRequest& rq) override {
        TrialReport r = g.runTrial(rq);
        if (r.pending) return r;
        if (!rq.fast) { fullDone++; return r; }
        if (++fastDone >= badFrom) {
            if (fallback) r.fastFallback = true;
            else { r.finalHash ^= 1; r.endState ^= 1; if (!r.hashes.empty()) r.hashes.back() ^= 1; if (!r.physHashes.empty()) r.physHashes.back() ^= 1; }
        }
        return r;
    }
};

struct Setup {
    toy::Game g;
    Spoiling inner{g};
    std::vector<InputEvent> in = oneJump();
    uint64_t ids = 1;
    Setup() { g.lvl = spikeLevel(); }
    TrialReport run(ISimulator& s, TrialRequest rq) {
        rq.id = ids++;
        TrialReport r = s.runTrial(rq);
        for (int i = 0; i < 100000 && r.pending; i++) r = s.runTrial(rq);
        return r;
    }
    TrialRequest baseline() const {
        TrialRequest rq;
        rq.inputs = &in;
        rq.fromLevelStart = true;
        rq.toCompletion = true;
        rq.wantTrace = true;
        rq.physFrom = 0;
        rq.physTo = INT_MAX;
        rq.hardLimitTick = 5000;
        return rq;
    }
    static TrialRequest moved(const std::vector<InputEvent>& shifted) {
        TrialRequest rq;
        rq.inputs = &shifted;
        rq.horizonTick = 200;
        rq.hardLimitTick = 5000;
        return rq;
    }
};
std::vector<InputEvent> shiftedBy(std::vector<InputEvent> in, int d) { for (auto& e : in) e.tick += d; return in; }
}  // namespace

TEST(fast_path_proves_itself_first_then_runs_fast_and_audits_every_nth) {
    Setup s;
    FastPathSimulator f(s.inner, 5);
    CHECK(s.run(f, s.baseline()).end == Termination::LevelEnd);
    CHECK_EQ(s.inner.fastDone, 0);                        // the baseline is never fast
    const auto in = shiftedBy(s.in, 1);
    for (int i = 0; i < 24; i++) s.run(f, Setup::moved(in));
    CHECK(f.active());
    CHECK(!f.diverged());
    CHECK_EQ(f.audits(), uint64_t(kFastAuditFirst + 4));  // the first four, then every 5th of the other 20
    CHECK_EQ(f.fastRuns(), uint64_t(24 - kFastAuditFirst - 4));
    CHECK_EQ(s.inner.fastDone, 1 + 24);                   // the proof and every run
}

TEST(fast_path_that_fails_its_proof_is_never_used) {
    Setup s;
    FastPathSimulator f(s.inner, 5);
    s.run(f, s.baseline());
    s.inner.badFrom = 1;
    const auto in = shiftedBy(s.in, 1);
    for (int i = 0; i < 10; i++) s.run(f, Setup::moved(in));
    CHECK(!f.active());
    CHECK(!f.diverged());                                 // nothing fast was accepted: nothing to throw away
    CHECK(!f.whyOff().empty());
    CHECK_EQ(f.fastRuns(), uint64_t(0));
    CHECK_EQ(s.inner.fastDone, 1);
}

TEST(fast_path_difference_in_an_audit_returns_the_full_run_and_reports_divergence) {
    Setup s;
    Setup plain;
    plain.run(plain.g, plain.baseline());
    const auto in = shiftedBy(s.in, 1);
    const TrialReport truth = plain.run(plain.g, Setup::moved(in));
    FastPathSimulator f(s.inner, 3);
    s.run(f, s.baseline());
    s.inner.badFrom = 7;                                  // proof, 4 audited, 1 fast only ... the next audit sees it
    TrialReport last;
    for (int i = 0; i < 12; i++) {
        last = s.run(f, Setup::moved(in));
        if (!f.whyOff().empty()) break;
    }
    CHECK(f.diverged());
    CHECK(!f.active());
    CHECK_EQ(last.finalHash, truth.finalHash);
    CHECK_EQ(last.endTick, truth.endTick);
    CHECK_EQ(last.physFrom, -1);                          // nothing the caller did not ask for
    CHECK(last.physHashes.empty());
}

TEST(fast_path_audit_keeps_the_physics_range_the_caller_asked_for) {
    Setup s;
    s.g.reportsPhysics = true;
    FastPathSimulator f(s.inner, 1);
    s.run(f, s.baseline());
    const auto in = shiftedBy(s.in, 1);
    TrialRequest rq = Setup::moved(in);
    rq.physFrom = 20;
    rq.physTo = 30;
    const TrialReport r = s.run(f, rq);
    CHECK_EQ(r.physFrom, 20);
    CHECK_EQ(r.physHashes.size(), size_t(11));
    CHECK(f.whyOff().empty());
}

TEST(fast_path_is_switched_off_by_a_restart_that_was_not_clean) {
    Setup s;
    FastPathSimulator f(s.inner, 100);
    s.run(f, s.baseline());
    const auto in = shiftedBy(s.in, 1);
    for (int i = 0; i < 6; i++) s.run(f, Setup::moved(in));
    CHECK(f.fastRuns() > 0);
    s.inner.fallback = true;
    s.inner.badFrom = s.inner.fastDone + 1;
    s.run(f, Setup::moved(in));
    CHECK(f.diverged());
}

TEST(fast_path_every_run_checked_gives_the_same_window_as_no_fast_path) {
    Setup a, b;
    const Built ba = buildBaseline(a.g, a.in);
    CHECK(ba.ok);
    FastPathSimulator f(b.inner, 1);
    b.run(f, b.baseline());
    uint64_t ia = 1000, ib = 1000;
    SearchOptions o;
    const WindowRecord wa = runSearch(a.g, ba.rec, a.in, 0, o, ia);
    const Built bb = buildBaseline(b.g, b.in);
    const WindowRecord wb = runSearch(f, bb.rec, b.in, 0, o, ib);
    CHECK(wa.effective == wb.effective);
    CHECK(wa.status == wb.status);
    CHECK(!f.diverged());
    CHECK(f.audits() > 0);
}
