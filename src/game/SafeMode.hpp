// v0.5.9: Replay Safe Mode. Always on (there is no setting): an attempt that a Replay or an Analyze / Verify has touched can give no new best, orbs, diamonds,
// stars, coins, stats or achievements. The mark stays until the next attempt begins (the level is reset with no Replay running), NOT only while the Replay runs:
// a Replay that reaches the end is stopped BEFORE the game's levelComplete is called, and the end animation calls it later still.
// Two layers: the game's own test mode around the calls that record progress (SafeTestMode, used by Hooks.cpp), and hooks that drop the writes themselves
// (SafeHooks.cpp), so that a path that does not look at test mode records nothing either.
#pragma once
#include <Geode/Geode.hpp>

namespace gdfwr::game {

void safeArm(PlayLayer* pl);   // a Replay / an analysis took hold of this level
void safeDisarm();             // a fresh attempt of the player began (or the level is new / gone)
void safeQuitting();           // the armed level is being left: keep blocking until safeDisarm, whatever PlayLayer::get() says
bool safeBlocking();           // true: nothing of the current attempt may be recorded

// Puts PlayLayer::m_isTestMode on for the duration of one call of the game, and puts back what was there.
class SafeTestMode {
public:
    explicit SafeTestMode(PlayLayer* pl, bool wanted = true);
    ~SafeTestMode();
    SafeTestMode(SafeTestMode const&) = delete;
    SafeTestMode& operator=(SafeTestMode const&) = delete;
private:
    PlayLayer* m_pl = nullptr;   // null = nothing was changed
    bool m_was = false;
};

}  // namespace gdfwr::game
