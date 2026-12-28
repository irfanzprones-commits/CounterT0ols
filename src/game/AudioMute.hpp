// v0.5.9: no sound while an analysis runs (setting "analysis-mute"). The FMOD MASTER channel group is muted, so music and every effect are silent, and the
// player's volume settings are never touched or saved. end() stops the effects that the simulated ticks started and puts the old mute state back.
#pragma once
#include <Geode/Geode.hpp>

namespace gdfwr::game {

class AudioMute {
public:
    AudioMute() = default;
    AudioMute(AudioMute const&) = delete;
    AudioMute& operator=(AudioMute const&) = delete;
    ~AudioMute() { end(); }
    void begin();
    void keep();   // mutes again, in case something in the game undid it
    void end();    // safe to call any number of times
private:
    bool m_on = false;
    bool m_was = false;
};

}  // namespace gdfwr::game
