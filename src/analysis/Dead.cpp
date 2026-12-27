#include "Dead.hpp"

#include <algorithm>

namespace gdfwr::fw {

std::vector<Click> listClicks(const std::vector<InputEvent>& in) {
    std::vector<Click> v;
    for (size_t i = 0; i < in.size(); i++) {
        if (in[i].edge != Edge::Press) continue;
        v.push_back(Click{i, pairedRelease(in, i)});
    }
    return v;
}

std::vector<InputEvent> withoutSeqs(const std::vector<InputEvent>& list, uint32_t a, uint32_t b) {
    std::vector<InputEvent> v;
    v.reserve(list.size());
    for (const auto& e : list) if (e.seq != a && e.seq != b) v.push_back(e);
    return v;
}

DeadProbe::DeadProbe(const BaselineRecord& base, const std::vector<InputEvent>& current, int currentFrom, std::vector<InputEvent> without, int lastChanged, SearchOptions opt)
    : base_(base), current_(current), currentFrom_(currentFrom), without_(std::move(without)), last_(lastChanged), opt_(opt) {}

void DeadProbe::fillRequest(TrialRequest& rq) const {
    rq.inputs = &without_;
    rq.equivalentInputs = &current_;
    rq.equivalentFrom = currentFrom_;
    rq.startTick = 0;
    rq.hardLimitTick = opt_.hardLimitTick;
    rq.physFrom = rq.physTo = -1;
    rq.toCompletion = false;
    rq.wantTrace = false;
    // exactly `rejoinTicks` ticks after the click: a candidate is equal on all of them, anything else is told at its first different tick
    rq.horizonTick = int(std::min<long long>((long long)last_ + opt_.rejoinTicks, opt_.hardLimitTick));
    rq.rejoinAfterTick = last_ + 1;
    rq.rejoinTicks = opt_.rejoinTicks;
    rq.baselineHashes = &base_.hashes;
    rq.stopAtMismatch = true;
    rq.tag = "dead click, screening";
}

void DeadProbe::feed(const TrialReport& rep) {
    JudgeContext cx;
    cx.base = &base_;
    cx.lastChangedTick = last_;
    const Outcome o = judge(cx, rep);
    done_ = true;
    candidate_ = o.verdict == Verdict::Pass && o.proof == PassProof::Rejoined && rep.rejoinStart == last_ + 1;
}

RemovalCheck checkRemoval(const BaselineRecord& base, const std::vector<Removed>& removed, const TrialReport& rep) {
    RemovalCheck c;
    // the hashes first: they say where a run that went wrong did so, however it ended
    size_t k = 0;
    int insideUntil = -1;   // the last tick of the removed clicks that have begun before t
    for (size_t t = 0; t < std::min(rep.hashes.size(), base.hashes.size()); t++) {
        while (k < removed.size() && removed[k].first < int(t)) insideUntil = std::max(insideUntil, removed[k++].last);
        if (int(t) <= insideUntil) continue;
        if (rep.hashes[t] != base.hashes[t]) { c.mismatchTick = int(t); return c; }
    }
    c.ok = rep.end == Termination::LevelEnd && rep.endTick == base.endTick && rep.hashes.size() == base.hashes.size() &&
           compareRoutes(base.route, rep.route, RouteCheck::Complete).equal;
    return c;
}

}  // namespace gdfwr::fw
