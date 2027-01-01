// v0.5.13: work of the game that the fast mode of the silent replay leaves out (setting "fw-fast-sim", off by default).
// Unlike Effects.cpp these are NOT known to be purely visual: that updateVisibility has no part in the physics is not established. That is why they act only in runs that
// ask for it (State::fastSim), which analysis/FastPath.hpp compares with full runs, and why the restart that hands the level back is not affected.
// [BINDING] geode-sdk/bindings: PlayLayer::updateVisibility, startMusic, playPracticeMusic (the last has no macOS address: not hooked there).
// The rest (interface, sound, shader, gradient, area-tint and hitbox-drawing work) have addresses on Windows, macOS and iOS in the 2.2091 bindings.
// NOT hooked on purpose: the camera and the move / transform / rotate / follow / area-move / area-rotate processing. Objects and the player depend on them.
#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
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
    void updateProgressbar() {
        if (G::isFastSim()) return;
        PlayLayer::updateProgressbar();
    }
    void updateTimeLabel(int seconds, int centiseconds, bool decimals) {
        if (G::isFastSim()) return;
        PlayLayer::updateTimeLabel(seconds, centiseconds, decimals);
    }
};

class $modify(GdfwrFastSimLayer, GJBaseGameLayer) {
    void updateShaderLayer(float dt) {
        if (G::isFastSim()) return;
        GJBaseGameLayer::updateShaderLayer(dt);
    }
    void updateAudioVisualizer() {
        if (G::isFastSim()) return;
        GJBaseGameLayer::updateAudioVisualizer();
    }
    void updateGradientLayers() {
        if (G::isFastSim()) return;
        GJBaseGameLayer::updateGradientLayers();
    }
    void processSFXObjects() {
        if (G::isFastSim()) return;
        GJBaseGameLayer::processSFXObjects();
    }
    void activateSFXTrigger(SFXTriggerGameObject* object) {
        if (G::isFastSim()) return;
        GJBaseGameLayer::activateSFXTrigger(object);
    }
    void processAreaTintGroupAction(CCArray* objects, EnterEffectInstance* instance, CCPoint position, bool targetGroups) {
        if (G::isFastSim()) return;
        GJBaseGameLayer::processAreaTintGroupAction(objects, instance, position, targetGroups);
    }
    void updateDebugDraw() {
        if (G::isFastSim()) return;
        GJBaseGameLayer::updateDebugDraw();
    }
};
