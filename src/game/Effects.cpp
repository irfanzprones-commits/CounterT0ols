// v0.5.12-alpha.1: purely visual effects are left out while the silent replay runs (State.hpp isSilentReplay). The silent replay steps thousands of ticks between two
// display frames and the game's actions are held meanwhile (Bridge.hpp holdGameActions), so every effect spawned in a run stays in the scene until a frame goes by.
// Only functions that draw are hooked. Mode, speed, gravity, size and dual mode are changed by other functions, which are not touched.
// Outside the silent replay every hook passes the call on unchanged.
// PlayLayer::addCircle and PlayerObject::spawnCircle2 are inlined on Windows (no address in the 2.2091 bindings), so they cannot be hooked. Their waves are caught
// at the class level instead: CCCircleWave::draw (below). Particles that mode changes start inside their own code are caught by CCParticleSystem::update.
#include <Geode/Geode.hpp>
#include <Geode/modify/CCCircleWave.hpp>
#include <Geode/modify/CCParticleSystem.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>

#include "game/State.hpp"

using namespace geode::prelude;
namespace G = gdfwr::game;

// The player's spawn effect and the circle waves that portals start on the player.
class $modify(GdfwrPlayerEffects, PlayerObject) {
    void playSpawnEffect() {
        if (G::isSilentReplay()) return;
        PlayerObject::playSpawnEffect();
    }
    void spawnCircle() {
        if (G::isSilentReplay()) return;
        PlayerObject::spawnCircle();
    }
    void spawnPortalCircle(ccColor3B color, float startRadius) {
        if (G::isSilentReplay()) return;
        PlayerObject::spawnPortalCircle(color, startRadius);
    }
    void spawnScaleCircle() {
        if (G::isSilentReplay()) return;
        PlayerObject::spawnScaleCircle();
    }
    void spawnDualCircle() {
        if (G::isSilentReplay()) return;
        PlayerObject::spawnDualCircle();
    }
};

class $modify(GdfwrLevelEffects, PlayLayer) {
    void spawnCircle() {
        if (G::isSilentReplay()) return;
        PlayLayer::spawnCircle();
    }
    void playGravityEffect(bool flip) {
        if (G::isSilentReplay()) return;
        PlayLayer::playGravityEffect(flip);
    }
};

class $modify(GdfwrBaseEffects, GJBaseGameLayer) {
    // The bolt, its flash layer and the screen tint all start here. The short overload is inlined on Windows and ends in this one.
    void lightningFlash(CCPoint from, CCPoint to, ccColor3B color, float lineWidth, float duration, int displacement, bool flash, float opacity) {
        if (G::isSilentReplay()) return;
        GJBaseGameLayer::lightningFlash(from, to, color, lineWidth, duration, displacement, flash, opacity);
    }
    void playExitDualEffect(PlayerObject* player) {
        if (G::isSilentReplay()) return;
        GJBaseGameLayer::playExitDualEffect(player);
    }
};

// The flash on a portal (or other object) that is activated.
class $modify(GdfwrObjectEffects, GameObject) {
    void playShineEffect() {
        if (G::isSilentReplay()) return;
        GameObject::playShineEffect();
    }
};

// Every circle wave, including the ones the inlined PlayLayer::addCircle and PlayerObject::spawnCircle2 create. CCCircleWave has no update(float): the radius is driven by an
// action (updateTweenAction) and removal by the same action, so those keep running and the waves still remove themselves. Only the drawing is skipped.
// init(...) is not hooked: making it fail would make create() return null, and the inlined callers do not check for that.
class $modify(GdfwrCircleWaveEffects, CCCircleWave) {
    void draw() {
        if (G::isSilentReplay()) return;
        CCCircleWave::draw();
    }
};

// Every particle system, including the ones a mode change starts inside its own code (switchedToMode and the like). Nothing is created or destroyed here, so no caller
// can see a null: the systems just do not advance (and do not draw) until the silent replay is over, and carry on from there. Menus are not running then.
class $modify(GdfwrParticleEffects, CCParticleSystem) {
    void update(float dt) {
        if (G::isSilentReplay()) return;
        CCParticleSystem::update(dt);
    }
};
