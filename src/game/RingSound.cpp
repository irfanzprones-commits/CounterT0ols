#include "RingSound.hpp"

#include <Geode/Geode.hpp>
#include <fmod.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <system_error>

#include "core/SoundFile.hpp"

using namespace geode::prelude;

namespace gdfwr::game {

namespace {
int s_soundRevision = 0;   // goes up whenever ringSoundPath() finds another file, date or size

// v0.5.15: the ring sound has its OWN FMOD sound and channels, and no longer goes through FMODAudioEngine::playEffect, where rings in quick succession were
// lost. Each ring starts a new voice; only when all are in use is the oldest one cut.
constexpr size_t kRingVoices = 16;
struct RingVoices {
    FMOD::System* system = nullptr;
    FMOD::Sound* sound = nullptr;
    std::string path;
    int revision = -1;
    std::array<FMOD::Channel*, kRingVoices> channels{};
    size_t next = 0;
};

// false: the sound could not be played this way
bool playOwnVoice(FMODAudioEngine* engine, std::string const& path, float speed, float volume) {
    static RingVoices v;
    auto* system = engine->m_system;
    if (!system) return false;
    if (v.system != system) {   // the game made a new audio system: the old handles went with the old one
        v = RingVoices{};
        v.system = system;
    }
    if (v.path != path || v.revision != s_soundRevision) {
        for (auto& c : v.channels) {
            if (c) c->stop();   // an expired handle only returns an error
            c = nullptr;
        }
        if (v.sound) v.sound->release();
        v.sound = nullptr;
        v.path = path;
        v.revision = s_soundRevision;
        // FMOD needs the real place of the file; the whole sound is read into memory once
        const std::string full = std::string(CCFileUtils::sharedFileUtils()->fullPathForFilename(path.c_str(), false));
        if (system->createSound(full.c_str(), FMOD_DEFAULT, nullptr, &v.sound) != FMOD_OK) {
            v.sound = nullptr;
            log::warn("GDFWR: the ring sound could not be loaded by FMOD: the game's playEffect is used instead");
        }
    }
    if (!v.sound) return false;
    auto*& slot = v.channels[v.next];
    v.next = (v.next + 1) % kRingVoices;
    if (slot) slot->stop();
    slot = nullptr;
    // no channel group = the master group, so the mute of an analysis still applies. Started paused, so that nothing is heard before it is set up.
    if (system->playSound(v.sound, nullptr, true, &slot) != FMOD_OK || !slot) return false;
    slot->setPriority(64);   // 0 is the most important, 128 the default: a burst of game effects does not push a ring out
    slot->setPitch(speed);
    slot->setVolume(volume * std::clamp(engine->m_sfxVolume, 0.f, 1.f));   // the game's SFX slider
    slot->setPaused(false);
    return true;
}
}  // namespace

// [BINDING] Mod::getSavedValue<int>(key, default) / setSavedValue<int>(key, value): whole numbers only, the safest part of the saved-value API.
int ringPitchPercent(gdfwr::ReplayBucket b) {
    int saved = Mod::get()->getSavedValue<int>(gdfwr::ringPitchKey(b), gdfwr::defaultRingPitchPercent(b));
    return gdfwr::clampPitchPercent(saved);
}

void setRingPitch(gdfwr::ReplayBucket b, int percent) {
    Mod::get()->setSavedValue<int>(gdfwr::ringPitchKey(b), gdfwr::clampPitchPercent(percent));
}

int changeRingPitch(gdfwr::ReplayBucket b, int deltaPercent) {
    // the delta is limited first, so the sum cannot overflow whatever is passed in; the buttons only use -10, -1, +1 and +10
    int next = gdfwr::clampPitchPercent(ringPitchPercent(b) + std::clamp(deltaPercent, -1000, 1000));
    setRingPitch(b, next);
    return next;
}

void resetRingPitches() {
    for (int i = 0; i < gdfwr::kReplayBucketCount; i++) {
        auto b = gdfwr::ReplayBucket(i);
        setRingPitch(b, gdfwr::defaultRingPitchPercent(b));
    }
}

std::string ringSoundPath() {
    // "_spr" puts the mod id in front, which is how a file of the resources folder is found. The path goes through a std::string, so this
    // compiles whatever type "_spr" returns.
    const std::string classic("classic.wav"_spr);
    // Geode gives a "file" setting as asp::fs::Path (there is no getSettingValue<std::filesystem::path>). Its string() is UTF-8.
    const std::string setting = Mod::get()->getSettingValue<asp::fs::Path>("ring-sound-file").string();
    if (setting.empty()) return classic;
    const std::filesystem::path chosen(std::u8string(setting.begin(), setting.end()));
    // the file is opened again only when the choice or the file itself changed: a ring must not cost more than a look at its date and size
    static std::filesystem::path seen;
    static std::filesystem::file_time_type date{};
    static uintmax_t size = 0;
    static bool good = false, looked = false;
    std::error_code e1, e2;
    auto nowDate = std::filesystem::last_write_time(chosen, e1);
    auto nowSize = std::filesystem::file_size(chosen, e2);
    if (e1) nowDate = {};
    if (e2) nowSize = 0;
    if (!looked || chosen != seen || nowDate != date || nowSize != size) {
        looked = true;
        s_soundRevision++;
        seen = chosen;
        date = nowDate;
        size = nowSize;
        good = gdfwr::isPlayableSoundFile(chosen);
        if (!good) log::warn("GDFWR: the ring sound file is missing or is not a wav / ogg / mp3 / flac sound: classic.wav is played instead");
    }
    if (!good) return classic;
    const auto u = chosen.u8string();   // UTF-8, which the sound engine expects
    return std::string(u.begin(), u.end());
}

void playRingSoundAt(int pitchPercent, float volume) {
    const std::string path = ringSoundPath();
    // [BINDING] FMODAudioEngine::m_system / m_sfxVolume and the FMOD calls of playOwnVoice. playEffect is only the fallback. The speed (1 = normal)
    // changes the pitch and the length together.
    auto* engine = FMODAudioEngine::sharedEngine();
    const float speed = gdfwr::pitchSpeed(pitchPercent), level = std::clamp(volume, 0.f, 1.f);
    if (!playOwnVoice(engine, path, speed, level)) engine->playEffect(path, speed, 0.f, level);
}

void playRingSound(gdfwr::ReplayBucket b) {
    float volume = float(Mod::get()->getSettingValue<double>("ring-sound-volume"));
    playRingSoundAt(ringPitchPercent(b), volume);
}

}  // namespace gdfwr::game
