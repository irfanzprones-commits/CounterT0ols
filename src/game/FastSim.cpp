// v0.5.13: work of the game that the fast mode of the silent replay leaves out (setting "fw-fast-sim", off by default).
// Unlike Effects.cpp these are NOT known to be purely visual: that updateVisibility has no part in the physics is not established. That is why they act only in runs that
// ask for it (State::fastSim), which analysis/FastPath.hpp compares with full runs, and why the restart that hands the level back is not affected.
// [BINDING] geode-sdk/bindings: PlayLayer::updateVisibility, startMusic, playPracticeMusic (the last has no macOS address: not hooked there).
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "game/State.hpp"

using namespace geode::prelude;
namespace G = gdfwr::game;

class $modify(GdfwrFastSim, PlayLayer) {
    // once per update() call, and the silent replay makes one update() call per TICK: four times as often as a game at 60 FPS
    void updateVisibility(float dt) {
        if (G::isFastSim()) return;
        PlayLayer::updateVisibility(dt);
    }
    // every restart of a level starts its song again
    void startMusic() {
        if (G::isFastSim()) return;
        PlayLayer::startMusic();
    }
#ifndef GEODE_IS_MACOS
    void playPracticeMusic() {
        if (G::isFastSim()) return;
        PlayLayer::playPracticeMusic();
    }
#endif
};
