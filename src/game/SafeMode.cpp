#include "SafeMode.hpp"

using namespace geode::prelude;

namespace gdfwr::game {
namespace {
PlayLayer* s_layer = nullptr;   // the level whose current attempt is marked (only compared, never followed)
bool s_quitting = false;
}  // namespace

void safeArm(PlayLayer* pl) {
    if (!pl) return;
    if (s_layer != pl) log::info("GDFWR: Safe Mode is on until the next attempt (a Replay or an analysis is running)");
    s_layer = pl;
    s_quitting = false;
}
void safeDisarm() {
    s_layer = nullptr;
    s_quitting = false;
}
void safeQuitting() { s_quitting = true; }
bool safeBlocking() { return s_layer && (s_quitting || PlayLayer::get() == s_layer); }

// [BINDING] GJBaseGameLayer::m_isTestMode
SafeTestMode::SafeTestMode(PlayLayer* pl, bool wanted) {
    if (!wanted || !pl || !safeBlocking()) return;
    m_pl = pl;
    m_was = pl->m_isTestMode;
    pl->m_isTestMode = true;
}
SafeTestMode::~SafeTestMode() {
    if (m_pl) m_pl->m_isTestMode = m_was;
}

}  // namespace gdfwr::game
