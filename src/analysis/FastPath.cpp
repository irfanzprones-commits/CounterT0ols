#include "FastPath.hpp"

#include <algorithm>

#include "PracticeStart.hpp"   // firstDifferentTick, runDifference, sameOutcome

namespace gdfwr::fw {
namespace {
constexpr uint64_t kFastId = uint64_t(1) << 62;   // ids of the runs made here meet neither the engine's nor CheckpointSimulator's (bit 63)

// What the two runs of an audit report so that they can be compared closely: the physics state of every tick and the state after the last step.
TrialRequest widened(const TrialRequest& rq) {
    TrialRequest own = rq;
    own.wantEndState = true;
    own.physFrom = 0;
    own.physTo = INT_MAX;
    return own;
}

// ... and the report as the caller asked for it: only the range of physics hashes it wanted.
void narrow(TrialReport& r, const TrialRequest& rq) {
    const long long from = r.physFrom, size = static_cast<long long>(r.physHashes.size());
    const long long lo = std::max<long long>(rq.physFrom, from), hi = std::min<long long>(rq.physTo, from + size - 1);
    if (rq.physFrom < 0 || from < 0 || lo > hi) {
        r.physFrom = -1;
        r.physHashes.clear();
        return;
    }
    r.physHashes.erase(r.physHashes.begin() + ptrdiff_t(hi - from + 1), r.physHashes.end());
    r.physHashes.erase(r.physHashes.begin(), r.physHashes.begin() + ptrdiff_t(lo - from));
    r.physFrom = int(lo);
}

std::string difference(const TrialReport& full, const TrialReport& fast) {
    if (fast.fastFallback) return "a fast restart did not give the level back clean";
    if (fast.end == Termination::Invalid) return "the fast run could not be used (" + fast.invalidWhy + ")";
    if (std::string d = runDifference(full, fast); !d.empty()) return d;
    if (!sameOutcome(full, fast)) return "the two runs ended differently";
    return {};
}
}  // namespace

void FastPathSimulator::off(std::string why) {
    phase_ = Phase::Off;
    if (why_.empty()) why_ = std::move(why);
    if (fastRuns_ > 0) diverged_ = true;
}

TrialReport FastPathSimulator::runTrial(const TrialRequest& rq) {
    TrialReport pending;
    pending.pending = true;

    // the runs that everything else rests on are never fast
    if (rq.fromLevelStart || !rq.captureTicks.empty()) {
        TrialReport r = inner_.runTrial(rq);
        if (!r.pending && !haveRef_ && rq.fromLevelStart && rq.inputs && rq.toCompletion && rq.wantTrace && r.end == Termination::LevelEnd) {
            ref_ = r;
            refInputs_ = *rq.inputs;
            hardLimit_ = rq.hardLimitTick;
            haveRef_ = true;
        }
        return r;
    }
    if (phase_ == Phase::Off || !haveRef_ || !rq.inputs) return inner_.runTrial(rq);

    if (phase_ == Phase::Unproven) {
        TrialRequest own;
        own.inputs = &refInputs_;
        own.toCompletion = true;
        own.wantTrace = true;
        own.physFrom = 0;
        own.physTo = INT_MAX;
        own.hardLimitTick = hardLimit_;
        own.fast = true;
        own.tag = "proof of the fast mode";
        if (!proofId_) proofId_ = kFastId | ++ids_;
        own.id = proofId_;
        TrialReport r = inner_.runTrial(own);
        if (r.pending) return pending;
        proofId_ = 0;
        if (r.end == Termination::Invalid && !r.fastFallback && ++proofTries_ < kFastProofTries) return pending;
        std::string d;
        if (r.fastFallback || r.end == Termination::Invalid) d = difference(ref_, r);
        else if (d = runDifference(ref_, r); d.empty() && (r.end != ref_.end || r.endTick != ref_.endTick)) d = "the level did not end at the same tick";
        if (d.empty()) phase_ = Phase::Active;
        else off("the unchanged macro in fast mode is not equal to the baseline (" + d + ")");
        return pending;   // the caller's run comes with its next call
    }

    if (!job_.live || job_.outer != rq.id) {
        job_ = {};
        job_.live = true;
        job_.outer = rq.id;
        job_.fastId = kFastId | ++ids_;
        job_.fullId = kFastId | ++ids_;
        const bool unchanged = firstDifferentTick(refInputs_, *rq.inputs) == INT_MAX;
        if (unchanged && rq.toCompletion && rq.wantTrace) job_.audit = true;
        else {
            if (!unchanged) moved_++;
            job_.audit = (!unchanged && moved_ <= kFastAuditFirst) || ++sinceAudit_ >= every_;
        }
    }

    if (!job_.audit) {
        TrialRequest own = rq;
        own.fast = true;
        TrialReport r = inner_.runTrial(own);
        if (r.pending) return r;
        job_.live = false;
        if (r.fastFallback) off("a fast restart did not give the level back clean");   // this run was redone the full way; earlier ones are in doubt
        else if (r.end == Termination::Invalid) { off("a fast run could not be used (" + r.invalidWhy + ")"); return pending; }   // made again, in full
        else fastRuns_++;
        return r;
    }

    if (!job_.haveFast) {
        TrialRequest own = widened(rq);
        own.id = job_.fastId;
        own.fast = true;
        TrialReport r = inner_.runTrial(own);
        if (r.pending) return pending;
        job_.fast = std::move(r);
        job_.haveFast = true;
        return pending;
    }
    TrialRequest own = widened(rq);
    own.id = job_.fullId;
    own.fast = false;
    TrialReport full = inner_.runTrial(own);
    if (full.pending) return pending;
    job_.live = false;
    audits_++;
    sinceAudit_ = 0;
    if (full.end != Termination::Invalid)   // a full run that cannot be used says nothing about the fast one
        if (const std::string d = difference(full, job_.fast); !d.empty()) off("a fast run is not equal to the same run with a full restart (" + d + ")");
    narrow(full, rq);
    return full;
}

}  // namespace gdfwr::fw
