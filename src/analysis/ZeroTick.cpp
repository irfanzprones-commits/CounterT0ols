#include "ZeroTick.hpp"

#include <map>

namespace gdfwr::fw {

std::vector<ZeroTickPair> findZeroTickPairs(std::span<const InputEvent> in) {
    std::vector<ZeroTickPair> out;
    size_t open[2] = {};
    bool isOpen[2] = {};
    for (size_t i = 0; i < in.size(); i++) {
        const int p = in[i].player != 0;
        if (in[i].edge == Edge::Press) {
            open[p] = i;
            isOpen[p] = true;
            continue;
        }
        if (isOpen[p] && in[open[p]].tick == in[i].tick) out.push_back({open[p], i});
        isOpen[p] = false;
    }
    return out;
}

void dropCrossedPhantoms(std::vector<InputEvent>& trial, std::span<const InputEvent> base, const std::vector<uint32_t>& phantoms) {
    if (phantoms.empty()) return;
    std::map<uint32_t, int> now;                  // seq -> tick in the trial
    for (const InputEvent& e : trial) now.emplace(e.seq, e.tick);
    std::vector<uint32_t> gone;
    for (const ZeroTickPair& z : findZeroTickPairs(base)) {
        if (!isPhantom(phantoms, base[z.press].seq)) continue;
        const int tick = base[z.press].tick;
        for (size_t i = 0; i < base.size(); i++) {
            const InputEvent& e = base[i];
            if (e.player != base[z.press].player || isPhantom(phantoms, e.seq)) continue;
            const auto it = now.find(e.seq);
            if (it == now.end() || it->second == e.tick) continue;   // not in the trial, or not moved
            if ((i < z.press && it->second >= tick) || (i > z.release && it->second <= tick)) {
                gone.push_back(base[z.press].seq);
                gone.push_back(base[z.release].seq);
                break;
            }
        }
    }
    if (gone.empty()) return;
    std::erase_if(trial, [&](const InputEvent& e) { return std::find(gone.begin(), gone.end(), e.seq) != gone.end(); });
}

}  // namespace gdfwr::fw
