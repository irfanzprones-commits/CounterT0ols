// v0.5.15: one end screen per finished attempt.
// The runs of an Analyze / Verify drive the real level to its end many times. Whatever the game scheduled during them (end texts, the end screen) could still
// fire after the level was handed back, in the player's next attempt, and stack several EndLevelLayers. Everything that guards against this is here.
#pragma once

class PlayLayer;

namespace gdfwr::game {

void forgetEndState();                        // a level was set up or left: nothing of another level is remembered
void endStateOnReset(PlayLayer* pl);          // a new attempt: an end screen of the old one leaves the scene
void endStateOnJobRelease(PlayLayer* pl);     // an analysis hands the level back (finished or not): pending end calls are cancelled
void noteEndStarted();                        // the game's end animation started in the player's OWN attempt
bool isStaleEndCall(PlayLayer* pl);           // true: this end call is left over from a run of an analysis and must be ignored
bool hasEndScreen(PlayLayer* pl);             // true: an end screen is already up (and is not on its way out)

}  // namespace gdfwr::game
