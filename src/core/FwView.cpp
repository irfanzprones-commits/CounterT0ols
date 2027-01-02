#include "FwView.hpp"

#include <algorithm>
#include <map>
#include <tuple>

#include "Metrics.hpp"
#include "analysis/Search.hpp"   // kRingMaxWindow

namespace gdfwr {

std::vector<fw::InputEvent> inputsFromActions(const std::vector<Action>& a) {
    std::vector<fw::InputEvent> v;
    v.reserve(a.size());
    for (const auto& x : a) v.push_back(fw::InputEvent{x.tick, x.player, x.press ? fw::Edge::Press : fw::Edge::Release, x.seq});
    return v;
}

namespace {

StopReason stopOf(fw::Limit l) {
    switch (l) {
        case fw::Limit::None: return StopReason::Death;
        case fw::Limit::RangeCap: return StopReason::Cap;
        default: return StopReason::Clamp;       // a neighbouring input, the start or the end of the level
    }
}

// The headline window of one record (fw::WindowRecord::headlinePiece).
void fillWindow(WindowResult& w, const fw::WindowRecord& rec, bool isRelease, int laterLimit) {
    w = WindowResult{};
    w.fwStatus = uint8_t(rec.status);
    w.pieces = rec.effective.pieceCount();
    w.effTicks = rec.effectiveTicks();
    w.headlineEff = rec.headlineFromEff;
    w.rawTicks = rec.rawTicks();
    if (rec.status == fw::Status::Unknown || rec.status == fw::Status::Unstable || rec.status == fw::Status::Dead) return;   // no number: the click carries the flag
    if (!rec.headlineResolved()) return;
    const auto pr = rec.headlinePiece();
    if (!pr) return;
    w.analysed = true;
    w.early = -pr->lo;
    w.late = pr->hi;
    w.edgeEarlyLo = w.early; w.edgeEarlyHi = w.early + 1;
    w.edgeLateLo = w.late; w.edgeLateHi = w.late + 1;
    // Is the edge of the headline window an edge that was FOUND (a tested offset beyond it fails or acts later), or a limit of the search?
    // A found edge that is a death far later in the level (fw::ResultStore::laterLimit ticks after the last moved click acts) was not caused by this click: the window is
    // then "at least" that wide on that side (Cap, shown as N+), not an edge of the click.
    auto tested = [&](int tau) { return std::any_of(rec.samples.begin(), rec.samples.end(), [&](const fw::SampleRec& s) { return s.tau == tau; }); };
    const int tauEarly = pr->lo - 1 + rec.headlineOrigin(), tauLate = pr->hi + 1 + rec.headlineOrigin();
    const fw::EdgeBlocker blockEarly = rec.blockerAt(tauEarly, laterLimit), blockLate = rec.blockerAt(tauLate, laterLimit);
    w.stopEarly = tested(tauEarly) ? (blockEarly.later ? StopReason::Cap : StopReason::Death)
                                   : stopOf(rec.limitEarly == fw::Limit::None ? fw::Limit::RangeCap : rec.limitEarly);
    w.stopLate = tested(tauLate) ? (blockLate.later ? StopReason::Cap : StopReason::Death)
                                 : stopOf(rec.limitLate == fw::Limit::None ? fw::Limit::RangeCap : rec.limitLate);
    w.extended = rec.rangeLo < -kOffsetCap || rec.rangeHi > kOffsetCap;
    // the pass map of the EFFECTIVE window around the recorded edge (what was tested, tick by tick)
    auto cell = [&](int tau) -> char {
        if (rec.effective.contains(tau)) return 'P';
        for (const auto& s : rec.samples) if (s.tau == tau) return s.verdict == fw::Verdict::Invalid ? '?' : 'X';
        return '-';   // never tested: a neighbour or the search limit was in the way
    };
    w.mapEarly.assign(size_t(kOffsetCap), '-');   // size the maps BEFORE indexing them
    w.mapLate.assign(size_t(kOffsetCap), '-');
    for (int i = 0; i < kOffsetCap; i++) { w.mapEarly[size_t(i)] = cell(-kOffsetCap + i); w.mapLate[size_t(i)] = cell(1 + i); }
    w.fullScan = rec.effective.pieceCount() > 1;       // a window with gaps shows its map
    w.holes = std::max(0, rec.effective.pieceCount() - 1);
    // a release that nothing it can do changes (both sides run into a limit) is not a window to count
    w.releaseInsensitive = isRelease && rec.status == fw::Status::AtLeast && rec.limitEarly != fw::Limit::None && rec.limitLate != fw::Limit::None;
}

}  // namespace

void annotateTimeWarp(AnalysisData& d, const fw::ResultStore& r) {
    if (r.warp.empty()) return;
    std::map<std::tuple<int, int, int>, const fw::WindowRecord*> at;   // player, press (1) / release (0), tick
    for (const auto& rec : r.records) at[{rec.player, rec.edge == fw::Edge::Press ? 1 : 0, rec.tick}] = &rec;
    auto put = [&](WindowResult& w, int player, int press, int tick) {
        w.rtFrames = w.rtEff = 0;
        const auto it = at.find({player, press, tick});
        if (it == at.end() || w.na || w.notMeasured) return;
        const fw::WindowTime head = r.headlineTime(*it->second), eff = r.effectiveTime(*it->second);
        if (w.analysed && head.warped) w.rtFrames = head.frames;
        if (w.effTicks > 0 && eff.warped) w.rtEff = eff.frames;
    };
    for (auto& c : d.clicks) {
        put(c.in, c.player, 1, c.press);
        put(c.out, c.player, 0, c.release);
    }
}

void annotateHeadlineBasis(AnalysisData& d, const fw::ResultStore& r) {
    std::map<std::pair<int, int>, const fw::WindowRecord*> at;   // player, tick: only presses have an effective headline
    for (const auto& rec : r.records)
        if (rec.edge == fw::Edge::Press && rec.headlineFromEff) at[{rec.player, rec.tick}] = &rec;
    for (auto& c : d.clicks) {
        const auto it = at.find({c.player, c.press});
        c.in.headlineEff = it != at.end();
        c.in.rawTicks = it != at.end() ? it->second->rawTicks() : 0;
    }
}

int realTimeLevelTicks(const GdfwrFile& f) {
    const int end = f.level.endTick;
    if (end <= 0 || !f.fw || f.fw->warp.empty()) return end;
    return std::max(1, int(fw::windowTime(f.fw->warp, 0, end - 1).frames + 0.5));
}

AnalysisData makeLegacyView(const fw::ResultStore& r, const std::vector<Action>& actions, const ViewOptions& opt) {
    AnalysisData d;
    d.specVersion = std::string(kAnalysisSpec);
    d.modVersion = opt.modVersion.empty() ? r.header.modVersion : opt.modVersion;
    d.cap = kOffsetCap;
    d.fullScanTop = 0;
    d.epsilon = 0;
    d.tps = r.header.tps;
    d.reach = std::max(kOffsetCap, r.header.options.extendMax);
    d.wholeClick = false;
    d.subTickMode = false;
    d.macroHash = opt.macroHash;
    d.incomplete = !r.complete;

    std::vector<const fw::WindowRecord*> byInput(actions.size(), nullptr);
    for (const auto& rec : r.records) if (rec.input < actions.size()) byInput[rec.input] = &rec;

    std::vector<std::vector<int>> stream(2);
    for (size_t i = 0; i < actions.size(); i++) stream[actions[i].player & 1].push_back(int(i));
    for (int p = 0; p < 2; p++) {
        const auto& s = stream[size_t(p)];
        if (s.empty() || !actions[size_t(s[0])].press) continue;
        uint32_t number = 0;
        for (size_t k = 0; k < s.size(); k += 2) {
            // a proven zero-tick press+release is not a click (analysis/ZeroTick.hpp): it is not listed, counted or numbered
            if (const fw::WindowRecord* z = byInput[size_t(s[k])]; z && z->status == fw::Status::Dead && z->note == fw::kZeroTickNote) continue;
            ClickResult c;
            c.index = number++;
            c.player = uint8_t(p);
            const int pressIdx = s[k];
            int relIdx = k + 1 < s.size() ? s[k + 1] : -1;
            if (relIdx >= 0 && k + 2 == s.size() && actions[size_t(relIdx)].synthetic) relIdx = -1;   // "the run ends while holding"
            c.press = actions[size_t(pressIdx)].tick;
            c.release = relIdx >= 0 ? actions[size_t(relIdx)].tick : -1;
            const fw::WindowRecord* rin = byInput[size_t(pressIdx)];
            const fw::WindowRecord* rout = relIdx >= 0 ? byInput[size_t(relIdx)] : nullptr;
            // the tap rule: in a tap mode the press was measured alone and the release was not measured at all (the result lists it as a tap input)
            auto tapAt = [&](int idx) { return idx >= 0 && size_t(idx) < r.inputs.size() && r.isTap(r.inputs[size_t(idx)].seq); };
            const bool pressTap = tapAt(pressIdx), relTap = tapAt(relIdx) && !rout;
            if (rin) fillWindow(c.in, *rin, false, r.laterLimit(*rin));
            if (rout) fillWindow(c.out, *rout, true, r.laterLimit(*rout));
            // v0.5.11: a release stopped early under a low cap has both sides open because the search stopped, not because nothing limits it: it stays "N+"
            if (rout && r.header.options.maxWindow < kRingMaxWindow && rout->freeSkipped()) c.out.releaseInsensitive = false;
            if (relIdx < 0) { c.out.analysed = true; c.out.na = true; }     // undefined: the run ends while holding
            else if (relTap) { c.out.analysed = true; c.out.releaseInsensitive = true; c.out.notMeasured = true; }   // not measured: no ring, no count, no number

            uint32_t f = opt.globalFlags;
            auto status = [](const fw::WindowRecord* x) { return x ? int(x->status) : -1; };
            if (!rin) f |= ClickFlag::NotAnalysed;
            else if (rin->status == fw::Status::Unknown) f |= ClickFlag::NotAnalysed;
            if (rin && rin->status == fw::Status::Dead) f |= ClickFlag::Dead;
            if (status(rin) == int(fw::Status::Unstable) || status(rout) == int(fw::Status::Unstable)) f |= ClickFlag::Unstable;
            if (rin && (rin->status == fw::Status::Exact || rin->status == fw::Status::AtLeast) && !rin->headlineResolved()) f |= ClickFlag::RawUnresolved;
            if (rout && rout->status == fw::Status::Unknown && !(f & ClickFlag::NotAnalysed)) f |= ClickFlag::NotAnalysed;
            if (c.in.clamped() || c.out.clamped()) f |= ClickFlag::Clamp;
            // "frame perfect": a window of one tick whose two ends were both FOUND by a failure (a window that ends at a death far later in the level is not one:
            // its stop reason is Cap, so it is never frame perfect; the flag says why)
            auto fp = [](const WindowResult& w) { return w.analysed && !w.na && w.early == 0 && w.late == 0 && w.stopEarly == StopReason::Death && w.stopLate == StopReason::Death; };
            if (fp(c.in) || fp(c.out)) f |= ClickFlag::FramePerfect;
            auto laterEnd = [&r](const fw::WindowRecord* x) {
                if (!x || x->status == fw::Status::Unknown || x->status == fw::Status::Unstable || x->status == fw::Status::Dead || !x->headlineResolved()) return false;
                return x->headlineBlockerEarly(r.laterLimit(*x)).later || x->headlineBlockerLate(r.laterLimit(*x)).later;
            };
            if (laterEnd(rin) || laterEnd(rout)) f |= ClickFlag::LaterLimit;
            if (c.out.releaseInsensitive && !relTap) f |= ClickFlag::ReleaseInsensitive;
            if (pressTap) f |= ClickFlag::TapMode;
            if ((rin && rin->desyncTicks()) || (rout && rout->desyncTicks())) f |= ClickFlag::Desync;
            if (opt.randomAfter && opt.randomAfter(c.press, p)) f |= ClickFlag::Random;
            c.flags = f;
            d.clicks.push_back(std::move(c));
        }
    }
    annotateTimeWarp(d, r);   // before the counters and the summary: they count real time
    d.counters = countWindows(d);
    computeSummary(d);
    for (const auto& n : r.notes) d.warnings.push_back({"FW_NOTE", n});
    if (!r.complete && !r.abortCode.empty()) d.warnings.push_back({r.abortCode, r.abortMessage});
    return d;
}

std::vector<std::string> explainLines(const fw::ResultStore* r) {
    std::vector<std::string> out;
    out.push_back("Every window was measured by running the game itself with the click moved (240 TPS physics, 1 tick = 4.17 ms). The RAW window is how many ticks the click can sit at and still pass, "
                  "counting only presses that act at once. 'eff' is the EFFECTIVE window, which also counts early presses that wait in the input buffer. The headline number "
                  "(ring, colour, difficulty) is RAW, except for a press of the tap rule (cube, ball, UFO, spider, swing; orb clicks there included, dash orbs not), whose "
                  "headline is the EFFECTIVE window with 'raw' written beside it. A '+' means the number is a lower bound: the search ran into a limit (a neighbouring click, the start or end of the level, or the search range), or the "
                  "window only ends at a death far later in the level (flag LATER-LIMIT: the click itself did not end it; far = more than 120 ticks after it, 240 for a tap or orb click under the tap rule). 'gaps' means the passing ticks are not one block.");
    if (!r) return out;
    switch (r->header.options.windowModel) {
        case int(fw::WindowModel::Linked):
            out.push_back("RULE: LINKED. To measure a click, that click AND the next click of the same player (the release of a press, or the next press after a release) are moved by the "
                          "same number of ticks, so the time between them stays the same and the later clicks are not disturbed. In a mode where the position adds up over time (wave, "
                          "ship) the window is then what the click itself allows. The last click of a player, and a press that waits in the input buffer, are moved alone. A click "
                          "that is close to the next one cannot move far, so its window is short (and marked '+' where the neighbour stopped it). The setting 'Which clicks move' "
                          "switches to the strict rule of version 0.4.0.");
            break;
        case int(fw::WindowModel::Strict):
            out.push_back("RULE: STRICT (the rule of version 0.4.0). Only the one click moves; every other click stays at the tick it was recorded at. In a wave or a ship, where the "
                          "position adds up over time, a click that is a little late leaves the player off the recorded line until the end of the level, so the window can be set by the "
                          "tightest place far later in the level and read much smaller than the room of the click itself. Such an end is marked LATER-LIMIT and counted as N+. The "
                          "setting 'Which clicks move' switches to the linked rule, which measures what each click allows.");
            break;
        default: break;
    }
    if (r->header.options.waveRule && r->header.options.windowModel == int(fw::WindowModel::Linked))
        out.push_back("WAVE RULE: the wave's height is the sum of its clicks, and a turn off FLAT ground (the first press of a level, a press that leaves a floor or ceiling) changes the "
                      "height only half as much as a turn between two slopes. The partner of such a press is therefore moved by half the offset (both roundings are tried, then the "
                      "equal move), which keeps the wave on its recorded path; the window is what the click itself allows, whichever tick the macro was recorded at. Clicks between "
                      "two slopes move together by the same number of ticks, as above. The setting 'Wave: keep the height when a click moves' turns this off.");
    if (r->header.options.waveRule && r->header.options.waveLocal)
        out.push_back("WAVE, LEFTOVER HALF TICK: an odd offset of such a press cannot keep the height with whole ticks (the partner would have to move half a tick), which leaves the wave one slope "
                      "off for the rest of the level. Such an offset is judged until the NEXT click of the same player has acted (marked 'local' in the exports and listed in the note of the window), "
                      "not to the end of the level, so the window is what the click itself allows and does not shrink to the tightest place far later in the level. Every other offset is a run to "
                      "the end. The setting 'Wave: judge the leftover half tick until the next click' turns this off.");
    if (r->header.options.waveRetime)
        out.push_back("WAVE RE-TIMING: a wave that turns at the floor and at the ceiling cannot make one turn earlier and keep the later ones: it reaches the next wall earlier too. A moved "
                      "wave click that fails is tried again with the later wave clicks moved, and counts when the wave is then still alive for the next " + std::to_string(fw::kWaveRetimeTurns) +
                      " clicks after its partner. The window is the ticks at which the turn can be made with the clicks before it as recorded. Such a tick is flagged DESYNC and the note "
                      "of its window says how far the later clicks moved. It does not mean that the level can be finished from there. The setting 'Wave: keep the height when a click moves' turns this off.");
    if (r->header.options.earlyOut)
        out.push_back("EARLY STOP: a run stops, as a pass, once it is back on the verified run for " + std::to_string(r->header.options.rejoinTicks) +
                      " ticks in a row (marked 'rejoined' in the exports). The state compared is the position, speed, gravity, mode flags and held button, and for player 1 also the "
                      "rotation (not in the wave, where the angle is only the sprite's tilt), hit box and vehicle. It is not the whole state of the game. The setting 'thorough' turns this off.");
    if (r->header.options.lookaheadTicks > 0) {
        char b[24];
        std::snprintf(b, sizeof b, "%.3g", double(r->header.options.lookaheadTicks) / double(kTps));
        out.push_back(std::string("LOOKAHEAD: no moved click was followed more than ") + b + " s past the last changed click, also where a line here says 'to the end'. A run alive "
                      "there counts as a pass, and a death later in the level is NOT seen: a window can read wider than it is, above all in wave and ship. The window's note "
                      "lists the offsets this decided. Set 'Lookahead after a moved click' to Full Level to follow them to the end.");
    }
    if (r->header.options.shipRule)
        out.push_back("SHIP RULE: the ship has momentum, so a click that is moved leaves it higher or lower than recorded. A moved ship click that fails with the rest of the recording "
                      "unchanged is tried again with the next inputs re-timed by a few ticks, and counts when the ship is then still alive " + std::to_string(r->header.options.shipHorizon) +
                      " ticks past the second of those inputs (240 ticks = 1 second). Such a tick is flagged DESYNC and the note of its window says which inputs were moved. It does not mean "
                      "that the level can be finished from there. The setting 'Ship: allow re-flying after a moved click' turns this off.");
    if (r->header.options.desyncRule)
        out.push_back("DESYNC TICKS: a moved click can survive while LATER recorded ticks stop working. Such a tick is counted when the run survives this click and the next one (the "
                      "next click where it was recorded, or moved by a few ticks), in every mode. The click is flagged DESYNC and the note of its window lists the ticks. A desync tick "
                      "does not mean that the rest of the recording still works. The setting 'Count desync ticks' turns this off.");
    if (!r->warp.empty()) {
        out.push_back("TIME WARP: this level has one, so a number with a decimal point is the window in REAL time, in frames of 1/240 s: every passing tick counts 1 / time warp (at the "
                      "warp that tick has in your unmoved run). The ticks and the milliseconds are written beside it. The counters, colours, tightest and average windows use the "
                      "real time, rounded to a whole frame for the counter lines. A window without a time warp is a whole number of ticks, as before.");
        if (std::any_of(r->warp.begin(), r->warp.end(), [](const fw::WarpSpan& s) { return s.warp < 1.f && isWarped(s.warp); }))
            out.push_back("BELOW 1x, NOT CONFIRMED: part of this level runs slower than 1x, and there a tick is counted as 1 / time warp frames by definition. The game may run 240 physics "
                          "steps a second there anyway, which would make those numbers too large. Check one against a screen recording before relying on it.");
    }
    if (r->header.options.tapRule && !r->tapSeqs.empty())   // asked for and applied to at least one input (a game that cannot report the mode applies it to none)
        out.push_back("TAP RULE: in the cube, UFO, ball, spider and swing modes a click answers one press with one action and the release does nothing, so only the PRESS is measured, "
                      "with the press moving alone (every other click stays where it was recorded), and the release gets no window, no ring and no count. A press cannot pass its own "
                      "release: when it would, the release moves along with it. Clicks in the ship, wave and robot modes keep the rule above. The setting 'Taps: count presses only' "
                      "turns this off. EXCEPTION, dash orbs: the release ends the dash, so a click that dashes has both its press and its release measured, each moving alone. A dash PRESS is judged up to its release (the run must be alive there and still dashing), so a death before the release is a found edge however long the dash is; a press tick that only fails later, with the release left where it was, is counted and flagged DESYNC.");
    return out;
}

}  // namespace gdfwr
