// Zero-tick PRESS+RELEASE pairs (analysis/ZeroTick.hpp): a macro with such pairs must measure its real clicks exactly like the macro without them.
#include <algorithm>

#include "analysis_helpers.hpp"
#include "analysis/Engine.hpp"
#include "analysis/ZeroTick.hpp"
#include "check.hpp"

namespace {
using namespace th;

EngineOptions linked() {
    EngineOptions o;
    o.search.model = WindowModel::Linked;
    o.search.repeats = 0;
    o.canaryEvery = 0;
    return o;
}
toy::Game twoSpikes() {
    toy::Game g;
    g.lvl.endX = 300;
    g.lvl.spikes = {{100, 2, 30}, {160, 2, 30}};
    return g;
}
const std::vector<InputEvent> kClean = {press(92, 0), release(100, 1), press(152, 2), release(160, 3)};
// The same macro as a low frame rate recording gives it: a pair on the first release's tick, one between the clicks, one on the second press's tick.
const std::vector<InputEvent> kDirty = {press(92, 0), release(100, 1), press(100, 10), release(100, 11), press(130, 12), release(130, 13),
                                        press(152, 14), release(152, 15), press(152, 2), release(160, 3)};

ResultStore analyse(const std::vector<InputEvent>& in, EngineOptions o) {
    toy::Game g = twoSpikes();
    Engine e(g, in, o, ResultHeader{});
    e.run();
    return e.result();
}
const WindowRecord* bySeq(const ResultStore& r, uint32_t seq) {
    for (const auto& w : r.records) if (w.seq == seq) return &w;
    return nullptr;
}
bool sameWindow(const WindowRecord* a, const WindowRecord* b) {
    return a && b && a->status == b->status && a->limitEarly == b->limitEarly && a->limitLate == b->limitLate && a->effective == b->effective && a->raw == b->raw &&
           a->linked == b->linked && a->partnerTick == b->partnerTick;
}
}  // namespace

TEST(zero_tick_pairs_are_found_per_player) {
    std::vector<InputEvent> in = {press(5, 0), {5, 1, Edge::Press, 1}, release(5, 2), press(5, 3), {7, 1, Edge::Release, 4}, release(9, 5)};
    const auto z = findZeroTickPairs(in);
    CHECK_EQ(z.size(), size_t(1));
    CHECK(!z.empty() && z[0].press == 0 && z[0].release == 2);   // the second press on tick 5 is a real one: its release is later
}

TEST(a_phantom_is_dropped_only_when_a_moved_input_crosses_it) {
    const std::vector<uint32_t> ph = {12, 13};
    auto t = movedInputs(kDirty, 0, 2);                           // moved, nowhere near the pair
    dropCrossedPhantoms(t, kDirty, ph);
    CHECK_EQ(t.size(), kDirty.size());
    t = movedInputs(kDirty, 1, 35);                               // the first release goes past tick 130
    dropCrossedPhantoms(t, kDirty, ph);
    CHECK_EQ(t.size(), kDirty.size() - 2);
    t = movedInputs(kDirty, 8, -30);                              // the second press goes back past it
    dropCrossedPhantoms(t, kDirty, ph);
    CHECK_EQ(t.size(), kDirty.size() - 2);
}

TEST(zero_tick_pairs_do_not_change_any_linked_window) {
    const ResultStore clean = analyse(kClean, linked()), dirty = analyse(kDirty, linked());
    CHECK(clean.complete && dirty.complete);
    for (uint32_t seq : {0u, 1u, 2u, 3u}) CHECK_MSG(sameWindow(bySeq(clean, seq), bySeq(dirty, seq)), std::to_string(seq));
    for (uint32_t seq : {10u, 11u, 12u, 13u, 14u, 15u}) {
        const WindowRecord* w = bySeq(dirty, seq);
        CHECK(w && w->status == Status::Dead && w->note == kZeroTickNote);
    }
}

TEST(zero_tick_pairs_are_proven_even_with_the_dead_phase_off) {
    EngineOptions o = linked();
    o.pruneDead = false;
    const ResultStore clean = analyse(kClean, o), dirty = analyse(kDirty, o);
    for (uint32_t seq : {0u, 1u, 2u, 3u}) CHECK_MSG(sameWindow(bySeq(clean, seq), bySeq(dirty, seq)), std::to_string(seq));
    CHECK(bySeq(dirty, 10) && bySeq(dirty, 10)->status == Status::Dead);
}

TEST(zero_tick_pairs_outside_a_measured_section_are_still_ignored) {
    EngineOptions o = linked();
    o.firstInput = 0;
    o.lastInput = 1;                                              // only the first click; the pair right behind it is outside
    EngineOptions c = o;
    const ResultStore clean = analyse(kClean, c), dirty = analyse(kDirty, o);
    for (uint32_t seq : {0u, 1u}) CHECK_MSG(sameWindow(bySeq(clean, seq), bySeq(dirty, seq)), std::to_string(seq));
}
