// Zero-tick clicks: a PRESS and the RELEASE of the same player on the same tick. A recording at a low frame rate (inputs snapped to frames) or a checkpoint
// that is saved or loaded while the button is held can put one into a macro. Under the linked model such a pair acts as a neighbour of the clicks around it:
// it ends their windows at once ("1+", CLAMP).
//
// Nothing is removed from the macro. The pair is net-neutral for the held state, but the game may still react to it (a tap on an orb), so the Engine first
// PROVES with the dead-click phase that a run without the pair equals the baseline at every tick. Only a proven pair is a PHANTOM: it is not measured, it is
// never a neighbour or a partner, and it is left out of a trial only when a moved input of the same player crosses it.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "Types.hpp"

namespace gdfwr::fw {

struct ZeroTickPair { size_t press = 0, release = 0; };   // indices into the input list

// `inputs` in application order. A press pairs with the NEXT input of the same player, so P,R,P on one tick gives one pair and a real press after it.
std::vector<ZeroTickPair> findZeroTickPairs(std::span<const InputEvent> inputs);

inline bool isPhantom(const std::vector<uint32_t>& phantoms, uint32_t seq) {   // `phantoms` is sorted
    return std::binary_search(phantoms.begin(), phantoms.end(), seq);
}

// `trial` is `base` with some inputs moved. A moved input must not end up on the far side of a phantom pair of its player: the pair's release would let go of a
// button that the moved click holds. Such a pair is taken out of the trial. Pairs that nothing crossed stay, so the trial still begins like the baseline.
void dropCrossedPhantoms(std::vector<InputEvent>& trial, std::span<const InputEvent> base, const std::vector<uint32_t>& phantoms);

}  // namespace gdfwr::fw
