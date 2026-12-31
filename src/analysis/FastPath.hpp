// FAST SILENT SIMULATION (v0.5.13): the adapter may leave out work of the game that only draws or plays (TrialRequest::fast). Whether that work really has no part in
// the physics is not known from the game's code, so it is not assumed: FastPathSimulator sits between the engine (or CheckpointSimulator) and the adapter and checks it
// against runs with a FULL restart and FULL updates.
//
//   full always   the baseline replays, the dead-click proof (TrialRequest::fromLevelStart) and the run that makes checkpoints.
//   proof         before the first fast result is used, the unchanged macro is run fast and must equal the full baseline tick for tick.
//   audit         run BOTH ways and compared, the full run being the answer: every unchanged-macro run that is traced (engine canaries, checkpoint checks), the first
//                 kFastAuditFirst runs with moved inputs, and then every `auditEvery`-th run.
//
// A difference switches the fast path off. If fast results had been accepted before it, diverged() says so and the caller has to throw the whole measurement away.
// LIMIT: with auditEvery > 1 a difference that only shows in runs that were not audited is not seen. auditEvery = 1 runs everything both ways (a check, no speed-up).
#pragma once
#include <string>
#include <vector>

#include "Simulator.hpp"

namespace gdfwr::fw {

inline constexpr int kFastAuditFirst = 4;   // runs with moved inputs that are always run both ways
inline constexpr int kFastProofTries = 2;   // how often a proof run that could not be USED (not: differed) is tried

class FastPathSimulator final : public ISimulator {
public:
    FastPathSimulator(ISimulator& inner, int auditEvery) : inner_(inner), every_(auditEvery < 1 ? 1 : auditEvery) {}

    EnvironmentInfo environment() override { return inner_.environment(); }
    std::string snapshotBlocker() const override { return inner_.snapshotBlocker(); }
    TrialReport runTrial(const TrialRequest& rq) override;

    bool active() const { return phase_ == Phase::Active; }
    bool diverged() const { return diverged_; }                   // fast results were accepted and then found to be untrustworthy
    const std::string& whyOff() const { return why_; }            // empty while the fast path has not been switched off
    uint64_t fastRuns() const { return fastRuns_; }               // results that rest on a fast run alone
    uint64_t audits() const { return audits_; }                   // runs made both ways (the proof not counted)
    const char* activity() const {                                // for the progress window ("" = a run of the caller's)
        if (proofId_) return "checking the fast mode against the baseline";
        return job_.live && job_.audit ? "checking the fast mode against a full restart" : "";
    }

private:
    enum class Phase : uint8_t { Unproven, Active, Off };
    void off(std::string why);

    ISimulator& inner_;
    int every_;
    Phase phase_ = Phase::Unproven;
    bool haveRef_ = false, diverged_ = false;
    TrialReport ref_;
    std::vector<InputEvent> refInputs_;
    int hardLimit_ = INT_MAX;
    std::string why_;
    uint64_t ids_ = 0, proofId_ = 0, moved_ = 0, fastRuns_ = 0, audits_ = 0;
    int proofTries_ = 0, sinceAudit_ = 0;
    struct Job { bool live = false, audit = false, haveFast = false; uint64_t outer = 0, fastId = 0, fullId = 0; TrialReport fast; } job_;
};

}  // namespace gdfwr::fw
