// 0.5.10-alpha.3 (Use Practice Mode): the state of the players that a restart or a game checkpoint may not bring back, read at the start of a tick and written
// back after a later restart. The baseline's tick 0 is written after every restart of a practice analysis; the state at a checkpoint's tick is written after that
// checkpoint is loaded. It only makes a run START like the run it is compared with: the tick-for-tick check of a checkpoint and the spot checks against runs from
// 0% still decide whether a checkpoint is used (analysis/PracticeStart.hpp).
#pragma once
#include <string>
#include <vector>

#include <Geode/Geode.hpp>

namespace gdfwr::game {

struct PlayerTickState {
    bool present = false;
    std::vector<double> copied;          // the members that are written back (TickState.cpp), with `copiedHas` saying which this SDK has
    std::vector<bool> copiedHas;
    std::vector<GameObject*> slopes;     // the slope objects the player points at
    std::vector<bool> slopesHas;
    float rotation = 0.f;                // of the player's node
    bool hasRect = false;                // m_objectRect (the hit box as the game holds it)
    float rect[4] = {0.f, 0.f, 0.f, 0.f};
    std::vector<double> watched;         // compared and logged, never written (position, velocity, vehicle ...)
};

struct TickState {
    bool valid = false;
    bool dual = false;
    float timeWarp = 1.f;
    PlayerTickState p[2];
};

TickState readTickState(PlayLayer* pl);
void writeTickState(PlayLayer* pl, TickState const& s);
// One line for every value of `now` that is not the baseline's: "player 1 m_slopeAngle: baseline 0, this run 45".
std::vector<std::string> tickStateDifferences(TickState const& baseline, TickState const& now);
// The members that are not in this SDK build and are therefore NOT copied ("" = all are there).
std::string tickStateMissing(TickState const& s);

}  // namespace gdfwr::game
