#include "AudioMute.hpp"

#include <fmod.hpp>

using namespace geode::prelude;

namespace gdfwr::game {
namespace {
// [BINDING] FMODAudioEngine::m_system
FMOD::ChannelGroup* master() {
    auto* engine = FMODAudioEngine::sharedEngine();
    if (!engine || !engine->m_system) return nullptr;
    FMOD::ChannelGroup* group = nullptr;
    if (engine->m_system->getMasterChannelGroup(&group) != FMOD_OK) return nullptr;
    return group;
}
}  // namespace

void AudioMute::begin() {
    if (m_on) return;
    auto* group = master();
    if (!group) {
        log::warn("GDFWR: the sound cannot be muted (no master channel group)");
        return;
    }
    if (group->getMute(&m_was) != FMOD_OK) m_was = false;
    m_on = true;
    group->setMute(true);
}

void AudioMute::keep() {
    if (!m_on) return;
    if (auto* group = master()) group->setMute(true);
}

void AudioMute::end() {
    if (!m_on) return;
    m_on = false;
    if (auto* engine = FMODAudioEngine::sharedEngine()) engine->stopAllEffects();   // long or looping effects of simulated ticks must not play out now
    if (auto* group = master()) group->setMute(m_was);
}

}  // namespace gdfwr::game
