#include "EndScreen.hpp"

#include <Geode/Geode.hpp>

#include <array>

using namespace geode::prelude;

namespace gdfwr::game {
namespace {
bool s_endStarted = false;      // the end animation of THIS attempt started
bool s_jobUsedLevel = false;    // an analysis ran on this level and no attempt of the player has reached the end since
// Level time, not real time (a paused game does not count): a call left over from an analysis fires in the first seconds of the next attempt.
constexpr double kStaleSeconds = 5.0;
// An end screen that closes itself (Replay / Menu button) is long gone after this; one that is still there then is a leftover.
constexpr float kRetireSeconds = 0.75f;

std::array<CCNode*, 3> endScreenParents(PlayLayer* pl) {
    return {pl, pl ? pl->getParent() : nullptr, pl ? pl->m_uiLayer : nullptr};
}

// Removed a little LATER, never at once: resetLevel() is also called from inside the end screen's own Replay button.
void retireEndScreens(PlayLayer* pl) {
    for (auto* parent : endScreenParents(pl)) {
        if (!parent) continue;
        auto* layer = parent->getChildByType<EndLevelLayer>(0);
        if (!layer) continue;
        layer->runAction(CCSequence::create(CCDelayTime::create(kRetireSeconds), CCCallFunc::create(layer, callfunc_selector(CCNode::removeFromParent)), nullptr));
    }
}
}  // namespace

void forgetEndState() {
    s_endStarted = false;
    s_jobUsedLevel = false;
}

void endStateOnReset(PlayLayer* pl) {
    s_endStarted = false;
    retireEndScreens(pl);
}

void endStateOnJobRelease(PlayLayer* pl) {
    s_endStarted = false;
    s_jobUsedLevel = true;
    if (!pl) return;
    // The level is restarted right after this call, so no action of these three nodes has anything left to do.
    pl->stopAllActions();
    if (pl->m_player1) pl->m_player1->stopAllActions();
    if (pl->m_player2) pl->m_player2->stopAllActions();
}

void noteEndStarted() {
    s_endStarted = true;
    s_jobUsedLevel = false;
}

bool isStaleEndCall(PlayLayer* pl) {
    return pl && s_jobUsedLevel && !s_endStarted && pl->m_gameState.m_levelTime < kStaleSeconds;
}

bool hasEndScreen(PlayLayer* pl) {
    for (auto* parent : endScreenParents(pl)) {
        if (!parent) continue;
        auto* layer = parent->getChildByType<EndLevelLayer>(0);
        if (layer && !layer->m_exiting) return true;
    }
    return false;
}

}  // namespace gdfwr::game
