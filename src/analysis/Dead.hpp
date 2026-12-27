// Dead inputs (design plan, "Dead inputs"). A click is DEAD when removing it (the press and its release) changes nothing downstream: with the
// click removed, the run reaches the end of the level on the same route, at the same tick, and its full state hash equals the baseline's at EVERY
// tick after the last removed input.
// Two steps. SCREEN, one short run per click: the state must equal the baseline's from the first tick after the click for `rejoinTicks` ticks; the run
// stops at the first tick that differs. PROOF, one run for ALL candidates together: from 0% to the end of the level with a full trace, compared tick
// for tick everywhere outside the removed clicks. Nothing is called dead without it (checkRemoval).
// Dead clicks are removed ONE AT A TIME and every later test is made on the macro without the clicks already found dead, because two redundant
// clicks may each be removable alone but not together.
#pragma once
#include <vector>

#include "Search.hpp"

namespace gdfwr::fw {

struct Click { size_t press = 0; size_t release = kNoInput; };   // indices into the baseline input list; a macro may end while holding (no release)
std::vector<Click> listClicks(const std::vector<InputEvent>& inputs);    // per player, in input order
// `list` without the inputs with these seqs (the identity of an input).
std::vector<InputEvent> withoutSeqs(const std::vector<InputEvent>& list, uint32_t a, uint32_t b);

class DeadProbe {
public:
    // `current`: the macro without the earlier candidates, equal to the baseline's state from tick `currentFrom` on. `without`: `current` minus this click.
    // lastChanged: the tick of the removed release (of the press when it has none). `current` must outlive the probe.
    DeadProbe(const BaselineRecord& base, const std::vector<InputEvent>& current, int currentFrom, std::vector<InputEvent> without, int lastChanged, SearchOptions opt);
    bool done() const { return done_; }
    bool candidate() const { return candidate_; }   // passed the screening; NOT yet proven dead
    const std::vector<InputEvent>& inputs() const { return without_; }
    void fillRequest(TrialRequest& rq) const;       // rq.inputs points at inputs()
    void feed(const TrialReport& rep);
private:
    const BaselineRecord& base_;
    const std::vector<InputEvent>& current_;
    int currentFrom_;
    std::vector<InputEvent> without_;
    int last_;
    SearchOptions opt_;
    bool done_ = false, candidate_ = false;
};

// A removed click: the state may differ from the baseline's at the ticks in (first, last] and nowhere else.
struct Removed { int first = 0, last = 0; };
struct RemovalCheck { bool ok = false; int mismatchTick = -1; };   // mismatchTick: the first tick outside the removed clicks that differs (-1: something else failed)
// `removed` is in the order of the first ticks.
RemovalCheck checkRemoval(const BaselineRecord& base, const std::vector<Removed>& removed, const TrialReport& rep);

}  // namespace gdfwr::fw
