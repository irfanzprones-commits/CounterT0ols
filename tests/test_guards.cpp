// v0.5.9. The real hook code is included, so that what the game would see is what is checked here.
#include <cstdio>

// every header of the two hook files first, then their $modify classes with public members (the stub's $modify is a plain class)
#include <Geode/Geode.hpp>
#include "core/Profiler.hpp"
#include "game/AnalysisScreen.hpp"
#include "game/AudioMute.hpp"
#include "game/Bridge.hpp"
#include "game/Jobs.hpp"
#include "game/Overlay.hpp"
#include "game/Probe.hpp"
#include "game/SafeMode.hpp"
#include "ui/Font.hpp"
#include "ui/Overlays.hpp"
#include "ui/Panel.hpp"
#include "ui/Skin.hpp"
#define class struct
#include "game/Hooks.cpp"
#include "game/SafeHooks.cpp"
#include "game/FastSim.cpp"
#undef class

static int checks = 0, failed = 0;
#define CHECK(x) do { checks++; if (!(x)) { failed++; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

// Does the game get to record anything? Every guarded write once; returns how many arrived.
static int writes() {
    GdfwrSafeLevel level;
    GdfwrSafeStats stats;
    GdfwrSafeGame manager;
    level.savePercentage(100, false, 1, 1, true);
    stats.completedLevel(&level);
    stats.completedStarLevel(&level);
    stats.completedDemonLevel(&level);
    stats.awardCurrencyForLevel(&level);
    stats.awardDiamondsForLevel(&level);
    stats.storeSecretCoin("a");
    stats.storeUserCoin("b");
    stats.incrementStat("jumps", 1);
    manager.reportAchievementWithID("c", 100, false);
    manager.reportPercentageForLevel(1, 100, false);
    return level.stubSaves + stats.stubCalls + manager.stubCalls;
}

static void testSafeMode() {
    auto& S = G::State::get();
    GdfwrPlayLayer pl;
    PlayLayer::current() = &pl;
    G::safeDisarm();
    CHECK(writes() == 11);                                  // a normal attempt records everything
    pl.levelComplete();
    CHECK(!pl.stubTestModeSeen);

    S.replay.active = true;
    G::safeArm(&pl);                                        // as startReplay does
    CHECK(writes() == 0);
    pl.destroyPlayer(nullptr, nullptr);
    CHECK(pl.stubTestModeSeen && !pl.m_isTestMode);         // test mode for the call only
    pl.levelComplete();                                     // the replay reaches the end: it is stopped first ...
    CHECK(!S.replay.active && pl.stubTestModeSeen);         // ... and the completion is still not recorded
    CHECK(!pl.m_isTestMode && writes() == 0);
    GdfwrSafeBest best;
    PlayLayer::current() = &best;
    G::safeArm(&best);
    best.showNewBest(true, 1, 1, false, false, false);
    CHECK(best.stubNewBests == 0);
    G::safeDisarm();
    best.showNewBest(true, 1, 1, false, false, false);
    CHECK(best.stubNewBests == 1);

    PlayLayer::current() = &pl;
    S.replay.active = true;
    G::safeArm(&pl);
    pl.resetLevel();                                        // died or restarted during the replay: a fresh attempt
    CHECK(!S.replay.active && !G::safeBlocking() && writes() == 11);

    G::safeArm(&pl);
    S.sim.begin();                                          // the restarts of an analysis keep the mark
    pl.resetLevel();
    CHECK(G::safeBlocking());
    S.sim.end();
    G::safeDisarm();

    G::safeArm(&pl);                                        // left while marked: nothing is written on the way out, nothing stays marked after
    PlayLayer::current() = nullptr;
    CHECK(!G::safeBlocking());
    PlayLayer::current() = &pl;
    pl.onQuit();
    CHECK(!G::safeBlocking());
    PlayLayer::current() = nullptr;
}

static void testAudio() {
    auto* engine = FMODAudioEngine::sharedEngine();
    auto& master = engine->m_system->master;
    {
        G::AudioMute mute;
        mute.begin();
        CHECK(master.muted);
        master.muted = false;
        mute.keep();
        CHECK(master.muted);
    }                                                       // destroyed without end(): the sound still comes back
    CHECK(!master.muted && engine->stubStops == 1);
    master.muted = true;                                    // muted by someone else before: stays muted
    G::AudioMute again;
    again.begin();
    again.end();
    again.end();
    CHECK(master.muted && engine->stubStops == 2);
    master.muted = false;
}

static void testScreen() {
    PlayLayer pl;
    CCNode objects, background, ui, alreadyHidden, batch;
    CCParticleSystem particles, inBatch;
    CCSpriteBatchNode batchNode;
    alreadyHidden.setVisible(false);
    pl.m_objectLayer = &objects;
    pl.m_children.m_items = {&background, &objects, &ui, &alreadyHidden};
    batchNode.m_children.m_items = {&inBatch};
    objects.m_children.m_items = {&particles, &batchNode};
    PlayerObject player;
    pl.m_player1 = &player;
    GameObject spike;
    spike.m_objectType = GameObjectType::Hazard;
    spike.m_objectRect = CCRect(10, 0, 30, 30);
    CCArray list;
    list.m_items = {&spike};
    pl.m_objects = &list;
    auto* scheduler = CCDirector::get()->getScheduler();

    G::AnalysisScreen screen;
    G::ScreenOptions all;
    all.hitboxes = true;
    screen.begin(&pl, all);
    CHECK(!objects.isVisible() && !background.isVisible() && !ui.isVisible());
    CHECK(scheduler->isTargetPaused(&particles) && !scheduler->isTargetPaused(&inBatch));
    background.setVisible(true);                            // a restart of the level shows it again
    screen.refresh();
    CHECK(!background.isVisible());
    screen.end();
    screen.end();
    CHECK(objects.isVisible() && background.isVisible() && ui.isVisible() && !alreadyHidden.isVisible());
    CHECK(!scheduler->isTargetPaused(&particles));

    G::ScreenOptions off;
    off.noRender = false;
    screen.begin(&pl, off);
    CHECK(objects.isVisible() && background.isVisible() && !scheduler->isTargetPaused(&particles));
    screen.end();

    // v0.5.13: with a parent, the PlayLayer itself is hidden (its visit() returns at once) and shown again afterwards
    CCNode scene;
    pl.m_stubParent = &scene;
    screen.begin(&pl, all);
    CHECK(!pl.isVisible() && scheduler->isTargetPaused(&particles));
    pl.setVisible(true);
    screen.refresh();
    CHECK(!pl.isVisible());
    screen.end();
    CHECK(pl.isVisible() && objects.isVisible() && !scheduler->isTargetPaused(&particles));
    screen.begin(&pl, off);                                  // No-Render off: the level is drawn
    CHECK(pl.isVisible());
    screen.end();
}

// v0.5.13: the fast mode's hooks act only in our own silent run that asks for it.
static void testFastSim() {
    auto& S = G::State::get();
    GdfwrFastSim pl;
    int calls = pl.updateVisibilityCalls;
    pl.updateVisibility(0.f);
    CHECK(pl.updateVisibilityCalls == calls + 1);            // normal play
    S.sim.begin();
    pl.updateVisibility(0.f);
    CHECK(pl.updateVisibilityCalls == calls + 2);            // a silent run in full mode
    S.fastSim = true;
    pl.updateVisibility(0.f);
    CHECK(pl.updateVisibilityCalls == calls + 2);
    S.sim.restoring = true;                                  // the restart that hands the level back
    pl.updateVisibility(0.f);
    CHECK(pl.updateVisibilityCalls == calls + 3);
    S.sim.end();
    pl.updateVisibility(0.f);
    CHECK(pl.updateVisibilityCalls == calls + 4);
    S.fastSim = false;
}

int main() {
    testSafeMode();
    testAudio();
    testScreen();
    testFastSim();
    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
