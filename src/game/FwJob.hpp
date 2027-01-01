// Drives one analysis (analysis/Engine.hpp) against the real game in time slices, and turns what it finds into the file: the measurement (FWAN), its
// per-click view (ANAL), the baseline. It owns the game lock for the whole analysis. No decision about windows is made here.
#pragma once
#include <climits>
#include <memory>
#include <string>

#include "analysis/Segment.hpp"
#include "core/Range.hpp"
#include "AnalysisScreen.hpp"
#include "AudioMute.hpp"
#include "FwAdapter.hpp"
#include "Jobs.hpp"
#include "Probe.hpp"
#include "VSync.hpp"
#include "analysis/FastPath.hpp"
#include "analysis/Engine.hpp"
#include "analysis/PracticeStart.hpp"
#include "core/FwView.hpp"
#include "core/Original.hpp"
#include "core/Verify.hpp"

namespace gdfwr::game {

// What an analysis was asked to do, read ONCE when it starts from the mod settings (clamped to sane ranges). All of it is recorded in the result.
struct FwSettings {
    gdfwr::fw::EngineOptions engine;
    bool realPlaybackRequired = true;   // setting "fw-proof": real-playback (default) or self-consistent
    bool tracePlayback = true;          // setting "trace-playback": the real playback is recorded at all
    double minSliceMs = 60.0;           // v0.4.7, setting "fw-min-slice-ms": the analysis gets at least this much of every frame (v0.5.10: 14 -> 60)
    bool hideWorld = true;              // v0.4.7, setting "fw-hide-world" (v0.5.9: No-Render Analysis Mode): no layer of the level is drawn while the analysis runs
    bool wall = true;                   // v0.5.9, setting "analysis-wall": a solid cover over the level
    bool hitboxView = false;            // v0.5.9, setting "analysis-hitbox-view": outlines of the hit boxes around the player
    bool muteAudio = true;              // v0.5.9, setting "analysis-mute"
    cocos2d::ccColor3B wallColour{7, 22, 27};   // v0.5.9, setting "analysis-wall-colour"
    std::string frameShape = "auto";    // v0.4.9, setting "silent-frame-shape": auto = when the silent replay does not equal the real playback, try it again in the display frames of the real playback;
                                        // always = start with the display frames; off = never (0.4.8)
    bool turboFrames = true;            // v0.5.13, setting "analysis-turbo-frames": V-Sync off while the analysis runs, at least kTurboSliceMs per frame
    bool fastSim = false;               // v0.5.13, setting "fw-fast-sim": leave out drawing / music work in the silent runs, checked (analysis/FastPath.hpp)
    int fastAuditEvery = 10;            // v0.5.13, setting "fw-fast-audit": every N-th fast run is also made in full and compared
    double startPercent = 0.0;          // v0.5.14, setting "analysis-start-percent": clicks before it are replayed, not measured
    double endPercent = 100.0;          // v0.5.14, setting "analysis-end-percent": runs are judged up to here only
    bool acceptTransient = true;        // v0.4.5, setting "fw-accept-transient": short settling differences between the silent replay and the real playback do not refuse the measurement
};
FwSettings readFwSettings();

// v0.4.17, setting "use-practice-mode": where this analysis starts. Read from the game BEFORE the analysis takes it over.
struct PracticeStart {
    bool wanted = false;      // the setting is on
    bool active = false;      // ... and the person placed a checkpoint: only the clicks from there on are measured
    int tick = -1;            // the tick of the latest checkpoint
    float x = 0.f;            // and where player 1 was then (0 = not readable)
    std::string why;          // wanted && !active: why there is no checkpoint of the person's
};
PracticeStart readPracticeStart(PlayLayer* pl);

// v0.4.17: the person's checkpoints are set aside while the analysis runs. Every trial of the silent replay clears the game's list of checkpoints
// (removeAllCheckpoints, a restart from the start); it works on a list of its own, and theirs is put back untouched afterwards.
class CheckpointShelf {
public:
    CheckpointShelf() = default;
    CheckpointShelf(CheckpointShelf const&) = delete;
    CheckpointShelf& operator=(CheckpointShelf const&) = delete;
    ~CheckpointShelf() { putBack(); }
    void take(PlayLayer* pl);
    void putBack();           // safe to call any number of times
private:
    PlayLayer* m_pl = nullptr;
    cocos2d::CCArray* m_theirs = nullptr;
};

class FwAnalysisJob {
public:
    FwAnalysisJob(PlayLayer* pl, gdfwr::GdfwrFile file, FwSettings settings);
    ~FwAnalysisJob();

    bool pump(double budgetMs);   // runs for about budgetMs; true when finished (also when it failed or was cancelled)
    void cancel();
    // v0.4.8 (save point): stops like cancel() and says so. The windows that are finished are kept and shown; the result is incomplete, and the next Analyze of the same macro
    // continues from it (the engine takes over finished windows of an earlier run of the same measurement).
    void savePoint();
    bool savePointRequested() const { return m_savePoint; }
    int windowsMeasured() const;                 // windows that are finished so far (exact or at least), live
    int windowsResumed() const { return m_resumedWindows; }   // windows of an earlier, stopped run of this macro that this run starts from (an upper bound: the engine checks them)
    std::string statusText() const;
    float progress() const;

    bool finished() const { return m_finished; }
    // The baseline gate refused (or the run stopped before the baseline was proven): NOTHING was measured and the file was not touched.
    bool nothingMeasured() const { return m_nothing; }
    bool cancelled() const { return m_cancelled; }
    bool stoppedEarly() const { return m_stoppedEarly; }   // a result exists but it is incomplete (budget, cancel, desync): see message()
    std::string const& message() const { return m_message; }
    std::string const& code() const { return m_code; }
    // v0.5.0 (Verify = engine.baselineOnly): the answer. Nothing of the file is changed by such a job.
    gdfwr::VerifyReport const& verifyResult() const { return m_verify; }
    // The comparison with the real playback (only when the gate refused for a reason that comparison can explain, and the setting is on).
    bool haveReport() const { return m_haveReport; }
    gdfwr::TraceReport const& report() const { return m_report; }
    // Lines for the result screen: what the baseline was proven against, in words.
    std::vector<std::string> const& proofLines() const { return m_proof; }
    // v0.4.4 (probe): what the silent replay did in different set-ups next to what the REAL game did (empty = the probe did not run). Also in the file named below.
    std::vector<std::string> const& probeLines() const { return m_probe.lines; }
    std::string const& probeFileName() const { return m_probe.fileName; }

    gdfwr::GdfwrFile takeFile() {   // valid when !nothingMeasured()
        m_file.level.levelId = m_recordedLevel.levelId;   // v0.5.14: the document keeps the level it was recorded on
        m_file.level.name = m_recordedLevel.name;
        m_file.level.dataHash = m_recordedLevel.dataHash;
        return std::move(m_file);
    }
    gdfwr::GdfwrFile const& fileRef() const { return m_file; }
    void releaseGame(bool resetLevel) { showWorld(); if (m_lock) m_lock->release(resetLevel); m_shelf.putBack(); m_vsync.end(); m_mute.end(); }   // v0.5.9: sound comes back last
    // v0.4.17: one line for the start of the analysis ("" = Use Practice Mode is off)
    std::string practiceNotice() const;

private:
    void finalize();
    void buildFile();
    std::vector<std::string> practiceLines(int endTick) const;   // v0.4.17: what "Use Practice Mode" did, in words
    int measuredInRange() const;                                 // v0.4.17: finished windows of the section this run measures
    void explainRefusal(gdfwr::fw::BaselineFailure const& f);
    void runProbeStep();   // v0.4.4
    void logProfile(bool last);   // v0.5.10
    std::unique_ptr<gdfwr::fw::Engine> makeEngine();   // v0.4.9: the engine of this job (also the second one, when the baseline is tried again in display frames)
    void planFrames();                                 // v0.4.9: the frame shape of the last real playback, for the silent replay
    bool retryUnsettled();                             // v0.5.0 (Verify): follow the run a little further when a settling could not be seen to heal
    void finishVerify();
    void restartWithoutFast();                         // v0.5.13: a fast run was not equal to a full one after fast results were used: all of it is measured again
    bool retryWithoutPractice();                       // Use Practice Mode: true = the baseline failed in Practice Mode and a new engine tries without it
    bool retryWithFrames();                            // v0.4.9: true = the baseline did not equal the real playback and a new engine now tries it in display frames
    void hideWorld();      // v0.4.7 / v0.5.9: what is on screen while the analysis runs (game/AnalysisScreen.hpp)
    void showWorld();      // ... and everything as it was; safe to call any number of times

    PlayLayer* m_pl;
    gdfwr::GdfwrFile m_file;
    FwSettings m_set;
    PracticeStart m_practice;                         // v0.4.17
    AudioMute m_mute;                                 // v0.5.9: before the lock: the sound comes back after it is released
    CheckpointShelf m_shelf;                          // v0.4.17: before the lock: destroyed after it
    VSyncOff m_vsync;                                 // v0.5.13: destroyed after the lock
    std::unique_ptr<GameLock> m_lock;                 // before everything that uses the game: destroyed after it
    std::unique_ptr<RealEngineSimulator> m_sim;
    std::vector<int> m_captureTicks;                  // v0.4.17
    gdfwr::LevelInfo m_recordedLevel;                 // v0.5.14: m_file.level as it was handed in (the job works with the level that is open)
    gdfwr::AnalysisRange m_range;                     // v0.5.14: A% to B% (core/Range.hpp)
    std::unique_ptr<gdfwr::fw::SegmentSimulator> m_segment;   // v0.5.14: directly on m_sim; null when the analysis runs to the level end
    std::unique_ptr<gdfwr::fw::FastPathSimulator> m_fast;   // v0.5.13: between m_tier and m_sim; null unless fast mode is on
    bool m_resumedFromFast = false;                   // v0.5.13: windows of an earlier fast-mode result were taken over
    std::string m_fastDroppedWhy;                     // v0.5.13: not empty = fast mode was thrown out and this analysis runs without it
    std::unique_ptr<gdfwr::fw::CheckpointSimulator> m_tier;   // v0.4.17: null unless Use Practice Mode is on
    bool m_practiceDropped = false;                   // the baseline failed in Practice Mode: this analysis runs without checkpoints
    std::vector<gdfwr::Action> m_actions;
    uint64_t m_macroHash = 0;
    std::unique_ptr<gdfwr::fw::Engine> m_engine;
    gdfwr::fw::EngineOptions m_opt;          // v0.4.9: what the engine was made from (a second engine is made from the same)
    gdfwr::fw::ResultHeader m_header;
    bool m_framesTried = false;              // v0.4.9: the baseline was tried again in display frames
    std::string m_singleStepFailure;         // ... and this is what the first try (one update() call per tick) said
    std::string m_singleStepCode;            // v0.4.10: ... and the code of that refusal
    SilentRunFacts m_firstRun;               // v0.4.10: the full silent run of the first try (its comparison with the real playback is written next to the second one's)
    bool m_haveFirstRun = false;
    bool m_finished = false, m_nothing = false, m_cancelled = false, m_stoppedEarly = false;
    bool m_savePoint = false;     // v0.4.8
    int m_resumedWindows = 0;     // v0.4.8
    int m_verifyStop = INT_MAX;   // v0.5.0: the tick Verify was asked to stop at
    bool m_extended = false;      // v0.5.0
    gdfwr::VerifyReport m_verify;
    std::string m_message, m_code;
    gdfwr::TraceReport m_report;
    bool m_haveReport = false;
    std::vector<std::string> m_proof;
    std::vector<gdfwr::fw::InputEvent> m_inputs;   // v0.4.4: a copy of the macro's inputs as the baseline replays them (the engine takes its own)
    ProbeResult m_probe;                           // v0.4.4
    AnalysisScreen m_screen;                       // v0.5.9
    uint64_t m_lastSliceEnd = 0;                   // v0.5.10: the timers (core/Profiler.hpp): when the last slice ended
    double m_nextProfileMs = 15000.0;
    std::vector<std::string> m_profileLines;
};

}  // namespace gdfwr::game
