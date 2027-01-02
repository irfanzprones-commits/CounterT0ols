// Stub of the few FMOD calls of src/game/AudioMute.cpp and RingSound.cpp.
#pragma once
enum FMOD_RESULT { FMOD_OK = 0 };
#define FMOD_DEFAULT 0
struct FMOD_CREATESOUNDEXINFO;
namespace FMOD {
struct Sound { FMOD_RESULT release() { return FMOD_OK; } };
struct Channel {
    FMOD_RESULT stop() { return FMOD_OK; }
    FMOD_RESULT setPriority(int) { return FMOD_OK; }
    FMOD_RESULT setPitch(float) { return FMOD_OK; }
    FMOD_RESULT setVolume(float) { return FMOD_OK; }
    FMOD_RESULT setPaused(bool) { return FMOD_OK; }
};
struct ChannelGroup {
    bool muted = false;
    FMOD_RESULT getMute(bool* m) { *m = muted; return FMOD_OK; }
    FMOD_RESULT setMute(bool m) { muted = m; return FMOD_OK; }
};
struct System {
    ChannelGroup master;
    FMOD_RESULT getMasterChannelGroup(ChannelGroup** g) { *g = &master; return FMOD_OK; }
    Sound sound;
    Channel channel;
    FMOD_RESULT createSound(char const*, unsigned, FMOD_CREATESOUNDEXINFO*, Sound** s) { *s = &sound; return FMOD_OK; }
    FMOD_RESULT playSound(Sound*, ChannelGroup*, bool, Channel** c) { *c = &channel; return FMOD_OK; }
};
}  // namespace FMOD
