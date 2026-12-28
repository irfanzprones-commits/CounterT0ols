// Stub of the few FMOD calls of src/game/AudioMute.cpp.
#pragma once
enum FMOD_RESULT { FMOD_OK = 0 };
namespace FMOD {
struct ChannelGroup {
    bool muted = false;
    FMOD_RESULT getMute(bool* m) { *m = muted; return FMOD_OK; }
    FMOD_RESULT setMute(bool m) { muted = m; return FMOD_OK; }
};
struct System {
    ChannelGroup master;
    FMOD_RESULT getMasterChannelGroup(ChannelGroup** g) { *g = &master; return FMOD_OK; }
};
}  // namespace FMOD
