// What the analysis produces, and everything needed to understand it later without re-running the game: one WindowRecord per input, plus a header
// with the environment, the settings, and what the baseline was proven against.
#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Baseline.hpp"
#include "Interval.hpp"
#include "Judge.hpp"
#include "TimeWarp.hpp"

namespace gdfwr::fw {

// How the raw window (presses that act immediately) was obtained.
enum class RawBasis : uint8_t {
    NotApplicable = 0,   // releases have no buffer: raw == effective
    Counterfactual,      // a press is "immediate" when the physical state one tick after it differs from the same run WITHOUT that click
    Unresolved,          // could not be told (the simulator reports no physics hash, or the comparison run did not reach far enough): `raw` is empty and NOT a measurement
};
const char* rawBasisName(RawBasis b);

namespace SampleFlag { inline constexpr uint8_t Confirmed = 1, ScreenFalsePass = 2, Repeated = 4, Desync = 8, Assumed = 16, RouteDiff = 32; }   // Desync: passes the downstream survival check only (Search.hpp)
// v0.5.15-alpha.1, RouteDiff: passes, although its player-state transitions differ from the recording's (Judge.hpp, RouteNote). Information only.
// v0.5.10, Assumed: NOT run, counted by the coarse-to-fine rule (Search.hpp)
// v0.4.6: `SampleRec::partnerTau` when the partner moved by the same offset as the click itself (every sample of every older result, and every sample of a click
// that the wave rule does not touch).
inline constexpr int16_t kPartnerAsTau = INT16_MIN;
struct SampleRec {                // one tested offset
    int16_t tau = 0;
    Verdict verdict = Verdict::Invalid;
    PassProof proof = PassProof::None;
    int32_t deathTick = -1;       // Death
    int32_t routeIndex = -1;      // Diverged, or a pass with SampleFlag::RouteDiff: the first differing route event
    uint8_t flags = 0;
    // v0.4.6 (the wave rule, Search.hpp): how far the PARTNER click moved in the run that decided this sample. kPartnerAsTau = by `tau`, as in every older result.
    int16_t partnerTau = kPartnerAsTau;
    int partnerShift() const { return partnerTau == kPartnerAsTau ? int(tau) : int(partnerTau); }
};

// v0.4.15: EVERY run that was made for a window, in the order it was made. A sample keeps only the run that decided its offset; with the wave rule one offset can be tried with
// several partner moves, and what the others did is here.
enum class RunKind : uint8_t { Search = 0, Confirm = 1, Repeat = 2, Desync = 3 };
const char* runKindName(RunKind k);
inline constexpr int32_t kPartnerStayed = INT32_MIN;   // RunRec::partnerShift when no partner moved in that run
struct RunRec {
    int32_t tau = 0;                       // how far the click moved
    int32_t partnerShift = kPartnerStayed; // how far the partner click moved
    RunKind kind = RunKind::Search;
    Verdict verdict = Verdict::Invalid;
    PassProof proof = PassProof::None;
    int32_t deathTick = -1;                // Death
    bool operator==(const RunRec&) const = default;
};

// v0.4.15, THE GRID TEST: a few chosen clicks, each moved by -range .. +range ticks independently of one another, every other click where it was recorded; every combination
// is one run of the game to the end of the level. Row k is the k-th combination (gridOffsets(); the LAST chosen click changes fastest).
inline constexpr int kGridMaxInputs = 4, kGridMaxRange = 6;
struct GridRun {
    bool skipped = false;                  // not run: the moved clicks would cross a neighbouring click (or leave the level)
    Verdict verdict = Verdict::Invalid;
    int32_t deathTick = -1;
    bool operator==(const GridRun&) const = default;
};
struct GridResult {
    std::vector<uint32_t> inputs;          // the chosen clicks (indices into ResultStore::inputs), ascending
    int32_t range = 0;
    bool complete = false;                 // every combination was run or skipped
    std::string note;                      // why it was not run, or why it stopped
    std::vector<GridRun> rows;
    uint64_t planned() const;              // (2 range + 1) ^ clicks; 0 without clicks
    bool asked() const { return !inputs.empty() || !note.empty(); }
    bool operator==(const GridResult&) const = default;
};
std::vector<int> gridOffsets(uint64_t row, size_t clicks, int range);

// A death MORE than this many ticks after the last moved input acts (half a second; one cube jump lasts about 90 ticks) is taken to have come from a LATER part of
// the level, not from the click: the run had left the click far behind. This is a hint for the reader (the result screen does not call such a window "frame
// perfect"); it does not change which offsets pass, only how an end is labelled (Death or "N+"), and the exports give the death tick itself.
inline constexpr int kLaterLimitTicks = 120;
// v0.5.14: for a click of the tap rule (cube, ball, UFO, spider, swing; orb clicks included) the limit is one second. An orb can launch the player onto a spike
// 130-200 ticks later, and that death is still this click's own. Only inputs listed in ResultStore::tapSeqs use it.
inline constexpr int kLaterLimitTapTicks = 240;

// In the note of every dash press window that was judged by the dash press rule (Search.hpp), followed by " at tick <release tick>". A window without it was made
// before the rule and is measured again.
inline constexpr const char* kDashPressNote = "dash press: judged up to its release";

// The note of a zero-tick press+release that was proven to change nothing (ZeroTick.hpp). Its two records are Dead; the result screen and the rings leave it out.
inline constexpr const char* kZeroTickNote = "zero-tick press+release: removing it changes nothing at any tick";

// In the note of a window whose search was stopped early because the click is free (SearchOptions::freeAbove). Its width is a lower bound.
inline constexpr const char* kFreeClickNote = "free click: not measured further";

struct EdgeBlocker {              // how one side of a window ends: the first offset outside it, and what happened there
    bool tested = false;          // that offset was tested
    int tau = 0;                  // the offset, counted from the recorded tick
    Verdict verdict = Verdict::Invalid;
    int deathTick = -1;           // Death: the tick at which the run died
    int ticksAfter = 0;           // Death: deathTick minus the tick at which the last moved input acts in that run
    bool later = false;           // Death more than the limit (kLaterLimitTicks, or kLaterLimitTapTicks for a tap) after the last moved input: a LATER part of the level ends the window, not the click itself.
                                  // Never for a dash press that died up to its release: all of that time is the press's own (dashPressReleaseTick()).
};

struct WindowRecord {
    uint32_t input = 0;           // index of the input in the macro order (all inputs of all players)
    uint8_t player = 0;
    Edge edge = Edge::Press;
    int32_t tick = 0;
    uint32_t seq = 0;
    float progress = 0;           // tick / level end tick
    Status status = Status::Unknown;
    Limit limitEarly = Limit::None, limitLate = Limit::None;   // why the primary window stops on each side
    bool totalExact = true;       // no piece of the window touches a limit (the total passing time is exact)
    IntervalSet effective;        // all passing offsets from the recorded tick, including early presses that wait in the buffer
    IntervalSet raw;              // passing offsets counted from the action time (`rawOrigin`): only presses that act immediately
    // 0.5.14-alpha.1: this window's headline is the EFFECTIVE window (a press of the tap rule, never a dash press: ResultStore::tapSeqs leaves those out).
    // Not stored per record: it follows from OptionsSnapshot::tapEffective and tapSeqs.
    bool headlineFromEff = false;
    RawBasis rawBasis = RawBasis::NotApplicable;
    int rawOrigin = 0;            // the offset at which the recorded press ACTS (0 unless the recorded press is itself buffered)
    int rangeLo = 0, rangeHi = 0; // the offsets that were tested: nothing is claimed outside this range
    int resolution = 1;           // ticks between samples
    bool toCompletion = false;    // the edges of the window were confirmed by runs to the end of the level
    int screenHorizon = 0;        // ticks past the last changed input that screening runs were followed (0 = to the end)
    uint32_t trials = 0;
    uint32_t screenFalsePasses = 0;   // offsets that screening called a pass and the run to the end of the level did not
    bool linked = false;          // the next input of the same player moved along with this one (WindowModel::Linked and the input had a partner); false: it moved alone
    int32_t partnerTick = -1;     // the recorded tick of that partner (-1 = none)
    int32_t desyncNextTick = -1;  // v0.4.16: the recorded tick of the input that the downstream survival check moves; -1 = the window has no desync tick
    std::string note;             // short reason for Unknown / Unstable / Dead
    std::vector<SampleRec> samples;
    std::vector<RunRec> runs;     // v0.4.15: every run made for this window (empty in results of earlier versions)

    std::optional<Interval> primaryEffective() const { return effective.pieceContaining(0); }
    std::optional<Interval> primaryRaw() const { return raw.pieceContaining(0); }
    bool rawResolved() const { return rawBasis == RawBasis::NotApplicable || rawBasis == RawBasis::Counterfactual; }
    // The HEADLINE window (the number, ring colour and difficulty weight): the effective primary piece when headlineFromEff, else the raw one.
    // A raw headline that could not be resolved is NOT replaced by the effective window. Offsets of the piece count from tick + headlineOrigin().
    bool headlineResolved() const { return headlineFromEff || rawResolved(); }
    std::optional<Interval> headlinePiece() const { return headlineFromEff ? primaryEffective() : primaryRaw(); }
    int headlineOrigin() const { return headlineFromEff ? 0 : rawOrigin; }
    int rawTicks() const;         // the raw primary width, 0 when there is none to claim
    int headlineTicks() const;    // 0 when nothing can be claimed (Unknown / Unstable / Dead / raw unresolved)
    int effectiveTicks() const;
    int desyncTicks() const;      // how many of the headlineTicks() are desync ticks
    int desyncTicksTotal() const; // v0.5.15-alpha.1: desync ticks of ALL pieces, the ones the note lists (the desync_ticks column of the exports)
    bool hasRouteRejection() const;   // some offset is Diverged on a route event: a window measured before v0.5.15-alpha.1 may be too narrow and is measured again
    bool headlineAtLeast() const { return status == Status::AtLeast; }
    bool freeSkipped() const { return note.find(kFreeClickNote) != std::string::npos; }
    int dashPressReleaseTick() const;   // a dash press judged by the dash press rule: the release tick it was judged up to (read from the note); -1 = any other window
    // What ended the window on each side. blockerAt(): the sample at one offset. headlineBlockers(): the first offsets outside the HEADLINE window (headlinePiece(),
    // or the effective one when a raw headline could not be resolved); nothing tested = `tested` false.
    EdgeBlocker blockerAt(int tau, int laterLimit = kLaterLimitTicks) const;            // laterLimit: ResultStore::laterLimit(record)
    EdgeBlocker headlineBlockerEarly(int laterLimit = kLaterLimitTicks) const;
    EdgeBlocker headlineBlockerLate(int laterLimit = kLaterLimitTicks) const;
};

struct OptionsSnapshot {          // every setting that can change a result
    int scanRange = 12, extendMax = 60, screenHorizon = 480, rejoinTicks = 60, confirmSmall = 4, repeats = 1;
    int horizonPolicy = 1;        // 0 screen, 1 confirm edges, 2 thorough
    int windowModel = 0;          // 0 strict (one input moves, the rest stays), 1 linked (an input and the next input of the same player move together). Files of format 1 are strict.
    bool tapRule = false;         // the tap rule was asked for (see Search.hpp): in a tap mode only the press is measured, and it moves alone. Files of format 1 and 2 were made without it.
    bool waveRule = false;        // the wave rule was asked for (see Search.hpp): in the wave the partner click moves by what keeps the height. Files of format 1 to 3 were made without it.
    bool waveLocal = false;       // the leftover half tick of the wave rule was judged until the next click (v0.4.8, Search.hpp). Files of format 1 to 4 were made without it.
    bool waveSize = false;        // the wave rule includes the wave's size (mini) in the ratio of two turns (v0.4.15). Files of format 1 to 5 were made without it.
    bool waveRetime = false;      // wave re-timing (v0.5.11-alpha.2, Search.hpp). Files of format 1 to 11 were made without it.
    bool desyncRule = false;      // the desync rule (v0.4.16, Search.hpp). Files of format 1 to 6 were made without it.
    int desyncRange = 0;          // how far the downstream survival check moved the next input; 0 with the rule off
    bool shipRule = false;        // the ship rule (v0.5.6, Search.hpp). Files of format 1 to 8 were made without it.
    int shipHorizon = 0, shipRange = 0;   // its survival time and correction range; 0 with the rule off
    int coarseStep = 0;           // v0.5.10: coarse-to-fine step, 0 = every offset run. Files of format 1 to 9 were made without it.
    bool earlyOut = false;        // v0.5.12: runs stop once back on the verified path (Search.hpp). Files of format 1 to 12 were made without it.
    int lookaheadTicks = 0;       // v0.5.12: the lookahead cap in ticks, 0 = the whole level. Files of format 1 to 12 had no cap.
    int maxWindow = 24;           // v0.5.11: the "max window to measure" preset (24, 12, 8, 3). Files of format 1 to 10 were made with 24.
    int baselineReplays = 2, canaryEvery = 40;
    bool pruneDead = true, requireRealPlayback = false;
    uint64_t maxTrials = 0;
    bool operator==(const OptionsSnapshot&) const = default;
    bool tapEffective = false;    // 0.5.14-alpha.1: the headline of a tap press is its effective window. Files of format 1 to 13 were made without it.
    // v0.5.11: may windows of a run made with `o` be continued with these options? The preset only says where a wide search stops (a window stopped under a lower
    // one is measured again, Engine.cpp), so it does not have to be the same.
    bool sameMeasurement(const OptionsSnapshot& o) const { OptionsSnapshot a = *this; a.maxWindow = o.maxWindow; return a == o; }
};

struct ResultHeader {
    std::string spec = "fw-1";
    std::string gameVersion, loaderVersion, modVersion;
    int64_t levelId = 0;
    std::string levelName;
    uint64_t levelHash = 0, macroHash = 0;
    int tps = kTps;
    std::string inputModel = "ticks240";
    std::string stepMode, setup, hashCoverage, routeCoverage, snapshotTier = "L0";
    int randomTriggers = 0;
    // the baseline this result was measured against
    int baselineReplays = 0, baselineEndTick = -1;
    uint64_t baselineDigest = 0;
    std::string originalCheck = "none";   // none | end-bound | real-playback
    int originalTicksCompared = 0;
    std::string levelEndVia;
    OptionsSnapshot options;
    int64_t startedUtc = 0, finishedUtc = 0;
    uint64_t trials = 0, ticksSimulated = 0;
    int canaries = 0;
};

struct ResultStore {
    ResultHeader header;
    std::vector<InputEvent> inputs;
    std::vector<WindowRecord> records;    // in input order; an input that was not analysed has no record
    // The inputs (by seq, ascending) that were applied in a TAP mode (cube, ufo, ball, spider, swing) when the tap rule was on. A press among them was measured with
    // the press moving alone; a release among them was NOT measured (it has no record): in a tap mode the release is not part of what a click needs.
    std::vector<uint32_t> tapSeqs;
    bool isTap(uint32_t seq) const { return std::binary_search(tapSeqs.begin(), tapSeqs.end(), seq); }
    int laterLimit(const WindowRecord& r) const { return isTap(r.seq) ? kLaterLimitTapTicks : kLaterLimitTicks; }
    GridResult grid;                      // v0.4.15: the grid test (empty when none was asked for)
    bool complete = false;                // every requested input was analysed to the end of its search
    std::string abortCode, abortMessage;  // why the run stopped early (empty = it did not)
    std::vector<std::string> notes;       // warnings, in words
    // v0.5.2: the baseline's time warp tick by tick (empty = 1 everywhere). `warpRecorded` is false for results of earlier versions: their warp is UNKNOWN, not 1.
    WarpTimeline warp;
    bool warpRecorded = false;
    // The headline window and the effective (primary) window of a record in ticks and in real time. ticks 0 = there is no number.
    WindowTime headlineTime(const WindowRecord& w) const;
    WindowTime effectiveTime(const WindowRecord& w) const;
    const WindowRecord* find(uint32_t input) const;
    int count(Status s) const;
};

}  // namespace gdfwr::fw
