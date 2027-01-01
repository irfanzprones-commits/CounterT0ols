#include "Judge.hpp"
#include "Segment.hpp"

namespace gdfwr::fw {

bool Outcome::sameAs(const Outcome& o) const {
    return verdict == o.verdict && proof == o.proof && end == o.end && deathTick == o.deathTick && routeIndex == o.routeIndex && havePhys == o.havePhys &&
           (!havePhys || phys == o.phys);
}

Outcome judge(const JudgeContext& cx, const TrialReport& rep) {
    Outcome o;
    o.end = rep.end;
    o.endTick = rep.endTick;
    const BaselineRecord& base = *cx.base;
    if (cx.physAt >= 0 && rep.physFrom >= 0 && cx.physAt >= rep.physFrom && size_t(cx.physAt - rep.physFrom) < rep.physHashes.size()) {
        o.havePhys = true;
        o.phys = rep.physHashes[size_t(cx.physAt - rep.physFrom)];
    }
    if (rep.end == Termination::Invalid || rep.end == Termination::Aborted) {
        o.verdict = Verdict::Invalid;
        o.note = rep.end == Termination::Aborted ? "the run was aborted" : (rep.invalidWhy.empty() ? "the simulator reported an invalid run" : rep.invalidWhy);
        return o;
    }
    // 1. death
    if (rep.end == Termination::Died) {
        o.verdict = Verdict::Death;
        o.deathTick = rep.deathTick;
        o.killer = rep.killer;
        return o;
    }
    // 2. route
    RouteDiff d;
    switch (rep.end) {
        case Termination::LevelEnd:
            // v0.5.14: at the end of a SEGMENT a moved click can leave an event of the last moments a few ticks behind the cut, which is not another route
            d = rep.endVia == kSegmentEndVia ? compareRoutes(base.route, rep.route, RouteCheck::Prefix, base.endTick - kSegmentRouteSlack)
                                             : compareRoutes(base.route, rep.route, RouteCheck::Complete);
            break;
        case Termination::Rejoined: d = compareRoutes(base.route, rep.route, RouteCheck::Prefix, rep.rejoinStart); break;
        default: d = compareRoutes(base.route, rep.route, RouteCheck::Prefix); break;
    }
    if (!d.equal) {
        o.verdict = Verdict::Diverged;
        o.routeIndex = int(d.index);
        o.note = describeRouteDiff(d);
        return o;
    }
    // A run that stays alive without dashing (the press missed the orb and the player only jumped) is not this click.
    if (cx.dashTick >= 0 && !(size_t(cx.dashTick) < rep.samples.size() && (rep.samples[size_t(cx.dashTick)].dashing & cx.dashMask))) {
        o.verdict = Verdict::Diverged;
        o.note = "the player is not dashing at tick " + std::to_string(cx.dashTick) + ": this press does not take the dash";
        return o;
    }
    // 3 / 4 / 5. how far the run is proven
    switch (rep.end) {
        case Termination::Rejoined:
            if (rep.rejoinStart <= cx.lastChangedTick) {   // equal state BEFORE the last differing input has been applied proves nothing
                o.verdict = Verdict::Invalid;
                o.note = "the run claims to have rejoined the baseline at tick " + std::to_string(rep.rejoinStart) + ", before its last changed input (tick " + std::to_string(cx.lastChangedTick) + ")";
                return o;
            }
            o.verdict = Verdict::Pass;
            o.proof = PassProof::Rejoined;
            return o;
        case Termination::LevelEnd:
            o.verdict = Verdict::Pass;
            o.proof = PassProof::Completed;
            return o;
        case Termination::Horizon:
            o.verdict = Verdict::Pass;
            o.proof = PassProof::Local;
            return o;
        default: break;
    }
    o.verdict = Verdict::Invalid;
    o.note = "unexpected termination";
    return o;
}

}  // namespace gdfwr::fw
