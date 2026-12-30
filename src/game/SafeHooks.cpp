// v0.5.9: Replay Safe Mode, the second layer (game/SafeMode.hpp). While an attempt is marked, every write of progress, currency, stats and achievements is dropped.
// [BINDING] the signatures are those of geode-sdk/bindings 2.2091.
#include <Geode/Geode.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/GameManager.hpp>
#include <Geode/modify/GameStatsManager.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "game/SafeMode.hpp"

using namespace geode::prelude;
namespace G = gdfwr::game;

class $modify(GdfwrSafeLevel, GJGameLevel) {
    void savePercentage(int percent, bool isPracticeMode, int clicks, int attempts, bool isChkValid) {
        if (G::safeBlocking()) return;
        GJGameLevel::savePercentage(percent, isPracticeMode, clicks, attempts, isChkValid);
    }
};

class $modify(GdfwrSafeStats, GameStatsManager) {
    void completedLevel(GJGameLevel* level) {
        if (G::safeBlocking()) return;
        GameStatsManager::completedLevel(level);
    }
    void completedStarLevel(GJGameLevel* level) {
        if (G::safeBlocking()) return;
        GameStatsManager::completedStarLevel(level);
    }
    void completedDemonLevel(GJGameLevel* level) {
        if (G::safeBlocking()) return;
        GameStatsManager::completedDemonLevel(level);
    }
    int awardCurrencyForLevel(GJGameLevel* level) {
        if (G::safeBlocking()) return 0;
        return GameStatsManager::awardCurrencyForLevel(level);
    }
#ifndef GEODE_IS_IOS   // no iOS address in the 2.2091 bindings: cannot be hooked there
    int awardDiamondsForLevel(GJGameLevel* level) {
        if (G::safeBlocking()) return 0;
        return GameStatsManager::awardDiamondsForLevel(level);
    }
#endif
#ifndef GEODE_IS_IOS   // no iOS address in the 2.2091 bindings: cannot be hooked there
    void storeSecretCoin(char const* key) {
        if (G::safeBlocking()) return;
        GameStatsManager::storeSecretCoin(key);
    }
#endif
    void storeUserCoin(char const* key) {
        if (G::safeBlocking()) return;
        GameStatsManager::storeUserCoin(key);
    }
    void incrementStat(char const* key, int amount) {
        if (G::safeBlocking()) return;
        GameStatsManager::incrementStat(key, amount);
    }
};

class $modify(GdfwrSafeGame, GameManager) {
    void reportAchievementWithID(char const* key, int percent, bool dontNotify) {
        if (G::safeBlocking()) return;
        GameManager::reportAchievementWithID(key, percent, dontNotify);
    }
    void reportPercentageForLevel(int levelID, int percentage, bool isPlatformer) {
        if (G::safeBlocking()) return;
        GameManager::reportPercentageForLevel(levelID, percentage, isPlatformer);
    }
};

class $modify(GdfwrSafeBest, PlayLayer) {
    void showNewBest(bool newReward, int orbs, int diamonds, bool demonKey, bool noRetry, bool noTitle) {
        if (G::safeBlocking()) return;
        PlayLayer::showNewBest(newReward, orbs, diamonds, demonKey, noRetry, noTitle);
    }
};
