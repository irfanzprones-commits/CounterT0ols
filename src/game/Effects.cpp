// v0.5.12-alpha.1: purely visual effects are left out while the silent replay runs (State.hpp isSilentReplay). The silent replay steps thousands of ticks between two
// display frames and the game's actions are held meanwhile (Bridge.hpp holdGameActions), so every effect spawned in a run stays in the scene until a frame goes by.
// Only functions that draw are hooked. Mode, speed, gravity, size and dual mode are changed by other functions, which are not touched.
// Outside the silent replay every hook passes the call on unchanged.
// Not hooked because they are inlined on Windows (no address in the 2.2091 bindings): PlayLayer::addCircle, PlayerObject::spawnCircle2.
#include <Geode/Geode.hpp>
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
