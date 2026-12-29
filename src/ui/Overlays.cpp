#include "Overlays.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>

#include "core/FwView.hpp"   // explainLines
#include "core/Trace.hpp"
#include "Font.hpp"
#include "Skin.hpp"
#include "core/FileIO.hpp"  // compareLevel
#include "game/Bridge.hpp"  // tickOf, levelHash
#include "game/RingSound.hpp"
#include "game/State.hpp"

using namespace geode::prelude;

namespace gdfwr::ui {
namespace {
// v0.5.7: the text of the HUD at the left, measured from the owner's 1344x756 screenshot. ALL of these are fractions of the window HEIGHT (x too), so
// the block keeps its shape on any screen. Rows from the top: the counters, then ms and Hz of the last ring's window; at the bottom the difficulty
// label over the precision number. The scale is that of the heading font.
constexpr float kHudScale = 0.775f, kHudLeft = 0.0156f, kRowTop = 0.9716f, kRowPitch = 0.06845f, kDifficultyY = 0.119f, kPrecisionY = 0.0496f;
constexpr float kWarpFade = 1.0f;   // seconds in which the ms / Hz text fades out
// v0.5.9-alpha.2: the glow of a counter that went up. Sizes are in line heights of the counter text, measured from the owner's screenshot: the halo is
// two lines across, and its centre is a little under the middle of the line, where the middle of the digits is.
constexpr float kGlowDiameter = 2.0f, kGlowDrop = 0.073f;
CCPoint hudRow(int row) {
    const float h = CCDirector::get()->getWinSize().height;
    return CCPoint(h * kHudLeft, h * (kRowTop - kRowPitch * float(row)));
}
ccColor3B rgb(uint32_t c) { return ccColor3B{uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)}; }
CCLabelBMFont* label(char const* txt, float scale, CCPoint anchor) {
    auto l = CCLabelBMFont::create(txt, font::file());
    l->setScale(scale);
    l->setAnchorPoint(anchor);
    return l;
}

// v0.3.6: how many characters of chatFont fit into `width` units at `scale`. Measured once from a sample text (the font is proportional), so the wrap
// width follows the font instead of a fixed number of characters (v0.3.5 wrapped at 150 / 135 characters, which is wider than a list on a small window).
size_t charsThatFit(float width, float scale) {
    static float perChar = 0.f;   // units per character at scale 1
    if (perChar <= 0.f) {
        constexpr char sample[] = "The silent replay died at tick 4318 (player x 1234.56, y 98.76) | click 12 press 14 (5/8) RELEASE 3";
        if (auto probe = CCLabelBMFont::create(sample, font::file())) perChar = probe->getContentSize().width / float(sizeof sample - 1);
        if (!(perChar > 1.f)) perChar = 5.5f;   // also the fallback when the font cannot be measured
    }
    return size_t(std::clamp(width / (perChar * scale * font::chat() * 1.08f), 20.f, 400.f));   // 8 % spare: a row of wide letters must not touch the edge
}

// v0.3.6: a list of text rows that scrolls, with its bottom-left corner at `corner` of `parent`.
// Geode 6 reworked ScrollLayer: the position of the list is now its CENTRE (anchor 0.5, 0.5), not its corner. v0.3.5 put the list at a corner offset
// and showed only the upper right quarter of it (the result and the failure log were cut at the left edge of the screen and ended halfway down).
// Setting the anchor point explicitly says which point of the list the position is, whatever an SDK version does by default.
ScrollLayer* addRowList(CCNode* parent, std::vector<std::string> const& rows, CCPoint corner, CCSize size, float rowH, float scale) {
    auto scroll = ScrollLayer::create(size);
    scroll->ignoreAnchorPointForPosition(false);
    scroll->setAnchorPoint({0.f, 0.f});
    scroll->setPosition(corner);
    constexpr float pad = 4.f;
    float total = std::max(size.height, rowH * float(rows.size()) + 6.f);
    scroll->m_contentLayer->setContentSize({size.width, total});
    for (size_t i = 0; i < rows.size(); i++) {
        const float s = scale * font::chat();
        auto l = label(rows[i].c_str(), s, {0.f, 0.5f});
        float maxW = size.width - 2.f * pad;
        if (l->getContentSize().width * s > maxW) l->limitLabelWidth(maxW, s, 0.25f * font::chat());   // a row is never wider than the list, whatever the wrap did
        l->setPosition({pad, total - rowH * (float(i) + 0.5f)});
        scroll->m_contentLayer->addChild(l);
    }
    scroll->moveToTop();
    parent->addChild(scroll);
    return scroll;
}

std::string joinRows(std::string const& title, std::vector<std::string> const& rows) {
    std::string t = title + "\n";
    for (auto const& r : rows) t += r + "\n";
    return t;
}

// v0.5.7-alpha.2: size and proportions measured from the reference ring (NaN) on a 1920x1080 frame: 94 px across the outer outline = 27.85 units.
// The parts are fractions of the outer radius: each dark outline 0.145, the band 0.274, a see-through hole of 0.436 (the same as ring-tint.png).
constexpr float kRingDiameter = 27.85f;   // outer edge of the dark outline, in units of the 320 high screen
constexpr float kRingBandOuter = 0.855f, kRingBandInner = 0.581f, kRingHole = 0.436f;
constexpr float kRingPictureFill = 0.985f;   // the part of ring-tint.png that the ring fills
// The window number stands LEFT of the ring. Size and place from the same reference: digits 0.79 of the counters' and 13 px (at 1080) from the ring.
// The second term of Y puts the middle of the digits just under the middle of the ring.
constexpr float kRingNumberScale = kHudScale * 0.79f, kRingNumberX = -(kRingDiameter * 0.5f + 1.9f), kRingNumberY = 2.f * kRingNumberScale - 0.9f;
}  // namespace

// ---- recording HUD ---------------------------------------------------------------------------------------------
RecHud* RecHud::create() {
    auto r = new RecHud();
    if (r->init()) { r->autorelease(); return r; }
    delete r;
    return nullptr;
}
bool RecHud::init() {
    if (!CCNode::init()) return false;
    auto win = CCDirector::get()->getWinSize();
    // v0.4.4: the text sits on a pill (hud_rec_pill) with a dot, top left. Both are decoration: without the textures the text is drawn as before.
    m_pill = skin::nineSlice("hud_rec_pill", skin::kRecPill, {win.height * 0.2f, win.height * 0.065f});
    if (m_pill) {
        m_pill->setAnchorPoint({0.f, 1.f});
        m_pill->setPosition({win.width * 0.008f, win.height * 0.992f});
        m_pill->setOpacity(190);
        m_pill->setVisible(false);
        this->addChild(m_pill, 0);
    }
    m_dot = skin::dot(ccColor3B{255, 110, 110}, win.height * 0.03f);
    if (m_dot) {
        m_dot->setPosition({win.width * 0.008f + win.height * 0.0325f, win.height * 0.992f - win.height * 0.0325f});
        m_dot->setVisible(false);
        this->addChild(m_dot, 1);
    }
    m_label = label("", 0.32f * font::big(), m_pill ? CCPoint(0.f, 0.5f) : CCPoint(0.f, 1.f));
    if (m_pill) m_label->setPosition({win.width * 0.008f + win.height * 0.062f, win.height * 0.992f - win.height * 0.0325f});
    else m_label->setPosition({win.width * 0.012f, win.height * 0.985f});
    m_label->setOpacity(190);
    this->addChild(m_label, 2);
    this->scheduleUpdate();
    return true;
}
void RecHud::update(float dt) {
    auto& S = game::State::get();
    if (dt > 0.f && !S.sim.active) {  // frame-rate statistics for the timing section (Part 2, 2.5)
        float fps = 1.f / dt;
        S.fpsAvg = S.fpsAvg * 0.98f + fps * 0.02f;
        S.fpsMin = std::min(S.fpsMin, fps);
    }
    if (S.trace.recording && !S.sim.active) S.trace.noteFrame(dt);   // v0.3.2: counts the display frames, so the trace can say how many steps ran in each
    using St = gdfwr::SessionModel::State;
    std::string t;
    ccColor3B col{255, 255, 255};
    switch (S.session.state()) {
        case St::Active: {
            char b[64];
            std::snprintf(b, sizeof b, "REC  %d actions", S.session.liveActionCount());
            t = b;
            col = {255, 110, 110};
            int id = S.session.currentSegment();
            if (id >= 0 && S.session.macro().segments[size_t(id)].flags) t += "  [check]";
            break;
        }
        case St::Suspended: t = "REC PAUSED - nothing is captured"; col = {255, 220, 120}; break;
        case St::Armed: t = "REC ARMED - restart the level to continue"; col = {255, 220, 120}; break;
        default: break;
    }
    if (!Mod::get()->getSettingValue<bool>("show-hud")) t.clear();
    m_label->setString(t.c_str());
    m_label->setColor(col);
    if (m_pill) {   // the pill is as wide as the text; it is not there when there is no text
        auto win = CCDirector::get()->getWinSize();
        float H = win.height * 0.065f;
        float textW = m_label->getContentSize().width * m_label->getScale();
        float W = H * 0.95f + textW + H * 0.5f;
        if (W != m_pillW) { m_pillW = W; skin::fit(m_pill, skin::kRecPill, {W, H}); }
        m_pill->setVisible(!t.empty());
    }
    if (m_dot) { m_dot->setVisible(!t.empty()); m_dot->setColor(col); }
}

// ---- cumulative difficulty (v0.5.5) ------------------------------------------------------------------------------
namespace {
// Everything of the file that can change the curve: a new analysis, an edit (stale), another file, another level.
uint64_t difficultySourceKey(gdfwr::GdfwrFile const& f) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    mix(f.macro.macroHash);
    mix(uint64_t(f.level.levelId));
    mix(f.level.dataHash);
    mix(uint64_t(f.header.verify));
    if (!f.analysis) return h;
    mix(f.analysis->stale ? 2 : 1);
    for (auto const& c : f.analysis->clicks) {
        mix(c.flags);
        for (auto const* w : {&c.in, &c.out}) {
            mix(uint64_t(w->framesClass()) << 3 | uint64_t(w->analysed) << 2 | uint64_t(w->na) << 1 | uint64_t(w->notMeasured));
            mix(uint64_t(w->releaseInsensitive));
        }
    }
    return h;
}
// Started from a start position: tick 0 is then somewhere in the middle of the level. [BINDING, optional] GJBaseGameLayer::m_startPosObject
bool fromStartPos(PlayLayer* pl) {
    return [](auto* l) {
        if constexpr (requires { l->m_startPosObject; }) return l->m_startPosObject != nullptr;
        else return false;
    }(pl);
}
}  // namespace

DifficultyHud* DifficultyHud::create(PlayLayer* pl) {
    auto r = new DifficultyHud();
    if (r->init(pl)) { r->autorelease(); return r; }
    delete r;
    return nullptr;
}
bool DifficultyHud::init(PlayLayer* pl) {
    if (!CCNode::init() || !pl) return false;
    m_pl = pl;
    if (pl->m_level) {
        m_levelId = pl->m_level->m_levelID.value();
        m_levelHash = game::levelHash(pl->m_level);
    }
    m_label = label("", kHudScale, {0.f, 0.5f});
    m_label->setVisible(false);
    this->addChild(m_label);
    this->scheduleUpdate();
    return true;
}
// A Replay uses the rings it plays (the same numbers as the counters). Normal play uses the open recording, when it is of THIS level and has usable numbers.
void DifficultyHud::refreshCurve(gdfwr::DifficultyRules const& rules, float dt) {
    auto& st = game::State::get();
    const bool replay = st.replay.active;
    uint64_t rulesKey = 0;
    static_assert(sizeof rulesKey == sizeof rules.exponent);
    std::memcpy(&rulesKey, &rules.exponent, sizeof rulesKey);
    rulesKey ^= uint64_t(rules.maxWindow) * 1099511628211ull;
    rulesKey = (rulesKey ^ uint64_t(rules.frameCap)) * 1099511628211ull;
    for (int v : {int(rules.spam.on), rules.spam.maxGap, rules.spam.minInputs, rules.spam.maxWindow}) rulesKey = (rulesKey ^ uint64_t(v)) * 1099511628211ull;
    if (replay) {
        const uint64_t key = rulesKey ^ uint64_t(reinterpret_cast<uintptr_t>(st.replay.hud.data()));   // one display per playback
        if (!m_wasReplay || key != m_sourceKey) {
            m_curve = gdfwr::DifficultyCurve(st.replay.plan.rings, rules);
            m_sourceKey = key;
        }
        m_wasReplay = m_haveData = true;
        return;
    }
    // the file is looked at four times a second, not in every frame
    m_sinceCheck += dt;
    if (!m_wasReplay && m_sourceKey != 0 && m_sinceCheck < 0.25f) return;
    m_sinceCheck = 0.f;
    m_wasReplay = false;
    const bool sameLevel = st.file && gdfwr::compareLevel(st.file->level, true, m_levelId, m_levelHash) == gdfwr::LevelMatch::Same;
    const uint64_t key = sameLevel ? (difficultySourceKey(*st.file) ^ rulesKey) | 1u : 2u;
    if (key == m_sourceKey) return;
    m_sourceKey = key;
    m_haveData = false;
    m_curve = {};
    if (!sameLevel) return;
    const gdfwr::ReplayPlan plan = gdfwr::buildReplayPlan(*st.file, rules.spam, rules.frameCap);
    if (!plan.ok || !plan.numbers) return;
    m_curve = gdfwr::DifficultyCurve(plan.rings, rules);
    m_haveData = true;
}
void DifficultyHud::update(float dt) {
    auto& st = game::State::get();
    auto* mod = Mod::get();
    // Replay only. m_wasReplay is cleared so that the next playback builds its curve again.
    if (!st.replay.active) { m_wasReplay = false; m_label->setVisible(false); return; }
    if (st.sim.active || m_pl != PlayLayer::get() || !mod->getSettingValue<bool>("difficulty-show")) { m_label->setVisible(false); return; }
    this->refreshCurve(game::difficultyRules(), dt);
    const bool replay = st.replay.active;
    if (!m_haveData || (!replay && (m_pl->m_isPlatformer || fromStartPos(m_pl)))) { m_label->setVisible(false); return; }
    // the tick: in a Replay the last tick whose inputs were applied, so the label moves together with the counters
    const int tick = replay ? st.replay.lastFedTick : game::tickOf(m_pl);
    const bool dead = !replay && ((m_pl->m_player1 && m_pl->m_player1->m_isDead) || (m_pl->m_player2 && m_pl->m_player2->m_isDead));
    const std::string text = gdfwr::difficultyText(dead ? 0.0 : m_curve.percent(tick, st.levelDone));
    if (text != m_text) { m_text = text; m_label->setString(m_text.c_str()); }
    auto win = CCDirector::get()->getWinSize();
    const float x = win.height * kHudLeft + float(mod->getSettingValue<double>("difficulty-offset-x"));
    const float y = win.height * kDifficultyY + float(mod->getSettingValue<double>("difficulty-offset-y"));
    m_label->setPosition({x, y});
    m_label->setScale(kHudScale * std::max(0.1f, float(mod->getSettingValue<double>("difficulty-scale"))));
    m_label->setVisible(true);
}

// ---- replay HUD --------------------------------------------------------------------------------------------------
ReplayHud* ReplayHud::create(int levelTicks, int maxWindow) {
    auto r = new ReplayHud();
    if (r->init(levelTicks, maxWindow)) { r->autorelease(); return r; }
    delete r;
    return nullptr;
}
bool ReplayHud::init(int levelTicks, int maxWindow) {
    if (!CCNode::init()) return false;
    m_levelTicks = levelTicks;
    m_maxWindow = maxWindow;
    auto win = CCDirector::get()->getWinSize();
    for (int i = 0; i < gdfwr::kReplayBucketCount; i++)   // 25+ on top ... 1 at the bottom (9.4, v2: nine buckets)
        m_lines[size_t(i)] = this->makeCounter(gdfwr::replayBucketColor(gdfwr::ReplayBucket(i)));
    m_belowOneLine = this->makeCounter(gdfwr::kBelowOneColor);
    for (auto* line : {&m_msLine, &m_hzLine}) {   // v0.5.7: real time of the last ring's window, under the counters
        *line = label("", kHudScale, {0.f, 0.5f});
        (*line)->setVisible(false);
        this->addChild(*line, 2);
    }
    m_precision = label("", kHudScale, {0.f, 0.5f});
    m_precision->setPosition({win.height * kHudLeft, win.height * kPrecisionY});
    m_precision->setColor({255, 255, 255});
    this->addChild(m_precision);
    // v0.5.7: no speaker button here any more (the top row is the "25+" counter); "Ring pitch" is in the mod's panel.
    this->refreshText();
    this->scheduleUpdate();
    return true;
}
void ReplayHud::refreshText() {
    for (int i = 0; i < gdfwr::kReplayBucketCount; i++) this->refreshLine(i);
    this->refreshBelowOne();
    this->refreshPrecision();
}
// v0.5.5: the text alone, "25+: 0" in the colour of the bucket.
ReplayHud::Counter ReplayHud::makeCounter(uint32_t colour) {
    Counter c;
    c.colour = colour;
    for (auto* text : {&c.name, &c.number}) {
        *text = label("", kHudScale, {0.f, 0.5f});
        (*text)->setColor(rgb(colour));
        this->addChild(*text, 2);
    }
    std::string const path("counter-glow.png"_spr);
    c.glow = CCSprite::create(path.c_str());
    if (c.glow) {
        c.glow->setVisible(false);
        this->addChild(c.glow, 1);   // over the rings, behind every HUD text: the halo never washes out another line
    }
    return c;
}
// The number stands where it would stand in the single text "label: count" (same spacing in any font).
void ReplayHud::setCounter(Counter& c, int row, char const* label, int count) {
    char whole[48], name[40], number[16];
    std::snprintf(name, sizeof name, "%s:", label);
    std::snprintf(number, sizeof number, "%d", count);
    std::snprintf(whole, sizeof whole, "%s %s", name, number);
    c.name->setString(whole);
    const float wholeW = c.name->getContentSize().width;
    c.name->setString(name);
    c.number->setString(number);
    const float numberW = c.number->getContentSize().width, lineH = c.number->getContentSize().height * kHudScale;
    const CCPoint at = hudRow(row);
    const float x = at.x + (wholeW - numberW) * kHudScale;
    c.name->setPosition(at);
    c.number->setPosition({x, at.y});
    if (!c.glow) return;
    const float textureW = c.glow->getContentSize().width;
    if (textureW <= 0.f) return;
    // round around one digit; a number with more digits makes it wider by the extra digits
    const float diameter = lineH * kGlowDiameter;
    const float extra = std::max(0.f, numberW * kHudScale * (1.f - 1.f / float(std::strlen(number))));
    c.glow->setScaleX((diameter + extra) / textureW);
    c.glow->setScaleY(diameter / textureW);
    c.glow->setPosition({x + numberW * kHudScale * 0.5f, at.y - lineH * kGlowDrop});
}
// Full strength at once; an action that is counted on the same line again starts the second again.
void ReplayHud::flash(Counter& c) {
    c.age = 0.f;
    this->paintCounter(c, 1.f);
}
// strength 1 = a white number with the halo behind it, 0 = the plain number in the colour of its line.
void ReplayHud::paintCounter(Counter& c, float strength) {
    c.number->setColor(rgb(gdfwr::counterGlowColor(c.colour, strength)));
    if (!c.glow) return;
    c.glow->setOpacity(uint8_t(std::clamp(strength, 0.f, 1.f) * 255.f));
    c.glow->setVisible(strength > 0.f && c.number->isVisible());
}
void ReplayHud::showCounter(Counter& c, bool shown) {
    c.name->setVisible(shown);
    c.number->setVisible(shown);
    if (!shown && c.glow) c.glow->setVisible(false);
}
void ReplayHud::refreshLine(int i) {   // from the top down, one row each
    this->setCounter(m_lines[size_t(i)], i, gdfwr::replayBucketLabel(gdfwr::ReplayBucket(i)), m_count[size_t(i)]);
    // v0.5.11: the lines above the cap are hidden; the others stay where they are
    this->showCounter(m_lines[size_t(i)], gdfwr::replayBucketShown(gdfwr::ReplayBucket(i), m_maxWindow));
}
void ReplayHud::refreshBelowOne() {
    // the row after "1"; the ms / Hz text moves down one row while it is there
    this->setCounter(m_belowOneLine, gdfwr::kReplayBucketCount, "<1", m_belowOne);
    this->showCounter(m_belowOneLine, m_belowOne > 0);
    this->layoutWarp();
}
void ReplayHud::layoutWarp() {
    const int row = gdfwr::kReplayBucketCount + (m_belowOne > 0 ? 1 : 0);
    m_msLine->setPosition(hudRow(row));
    m_hzLine->setPosition(hudRow(row + 1));
}
// Full strength at once, then a fade over kWarpFade seconds; a new ring starts it again.
void ReplayHud::showWarp(double frames) {
    const auto [ms, hz] = gdfwr::timeWarpText(frames);
    m_msLine->setString(ms.c_str());
    m_hzLine->setString(hz.c_str());
    m_warpAge = 0.f;
    this->paintWarp(1.f);
}
void ReplayHud::paintWarp(float opacity) {
    for (auto* line : {m_msLine, m_hzLine}) {
        line->setOpacity(uint8_t(std::clamp(opacity, 0.f, 1.f) * 255.f));
        line->setVisible(opacity > 0.f);
    }
}
void ReplayHud::refreshPrecision() {
    m_precisionDirty = false;
    if (!Mod::get()->getSettingValue<bool>("precision-readout")) { m_precision->setString(""); return; }
    // v0.5.5: the number alone. It is "Raw Precision (24h) in sigma/s"; PROVISIONAL model (Appendix A item 5), not confirmed yet.
    m_precision->setString(gdfwr::formatPrecision(m_meter.value(m_levelTicks)).c_str());
}
void ReplayHud::onAction(PlayLayer* pl, gdfwr::ReplayRing const& ring, CCPoint where) {
    auto look = gdfwr::ringLook(ring);
    if (look.counted) {
        m_meter.add(ring.width);
        if (gdfwr::belowOneTick(ring.width)) {   // counted here instead of on the "1" line
            m_belowOne++;
            this->refreshBelowOne();
            this->flash(m_belowOneLine);
        } else {
            m_count[size_t(ring.bucket)]++;
            this->refreshLine(int(ring.bucket));   // only this line changed
            this->flash(m_lines[size_t(ring.bucket)]);
        }
        m_precisionDirty = true;
    }
    // v0.3.1: a release-insensitive action (the old grey "any") is not shown and makes no sound.
    if (!look.visible) return;

    auto* mod = Mod::get();
    m_hold = std::max(0.f, float(mod->getSettingValue<double>("ring-hold")));
    m_fade = std::max(0.05f, float(mod->getSettingValue<double>("ring-fade")));
    m_pl = pl;

    Ring r;
    // the same colour as the counter line that counts this action (the "<1" line under one tick); the sprite and the numbers use it
    r.colour = !ring.known ? 0x888888 : gdfwr::belowOneTick(ring.width) ? gdfwr::kBelowOneColor : gdfwr::replayBucketColor(ring.bucket);
    std::string txt = gdfwr::ringLabel(ring);
    r.level = where;
    r.follow = mod->getSettingValue<bool>("ring-follow-level");
    r.node = CCNode::create();
    this->placeRing(r);
    this->makeRingGraphic(r);
    r.text = label(txt.c_str(), kRingNumberScale, {1.f, 0.5f});
    r.text->setPosition({kRingNumberX, kRingNumberY});
    r.text->setColor(rgb(r.colour));   // the same colour as the ring
    r.node->addChild(r.text, 1);
    const double frames = gdfwr::ringFrames(ring);   // 0 for the grey "?": no text
    if (frames > 0 && mod->getSettingValue<bool>("ring-timewarp-detail")) this->showWarp(frames);
    this->addChild(r.node.data(), -1);   // behind every HUD text: a ring never covers a counter or ms / Hz
    this->paintRing(r, 1.f);
    m_rings.push_back(std::move(r));

    // Only measured rings make a sound; the grey "?" is silent.
    if (look.sound && mod->getSettingValue<bool>("ring-sound")) game::playRingSound(ring.bucket);
}

// Map the saved level-space point to the current screen position. Keep the ring under this HUD, never in the level tree.
void ReplayHud::placeRing(Ring& r) {
    if (!m_pl || m_pl != PlayLayer::get() || !m_pl->m_objectLayer) return;
    r.node->setPosition(this->convertToNodeSpace(m_pl->m_objectLayer->convertToWorldSpace(r.level)));
}
// v0.3.6: the ring is the PICTURE of the ring (the one of resources/ring-button.png: dark outline, bright band, dark inner outline, light middle), not a thin
// circle. "ring-style" = tinted (default): resources/ring-tint.png, the same ring with a neutral band, tinted with the colour of its counter line on the left;
// blue: ring-button.png as it is. If the picture cannot be loaded a circle of the same shape is drawn instead, so a ring is never invisible.
void ReplayHud::makeRingGraphic(Ring& r) {
    bool blue = Mod::get()->getSettingValue<std::string>("ring-style") == "blue";
    // Through std::string, one literal per branch, so it compiles whatever type "_spr" returns (two literals of different lengths may not share one type).
    std::string path = blue ? std::string("ring-button.png"_spr) : std::string("ring-tint.png"_spr);
    auto spr = CCSprite::create(path.c_str());
    if (!spr) return;
    float cw = spr->getContentSize().width;
    float fill = blue ? 0.84f : kRingPictureFill;   // the part of the picture that the dark outer outline fills (ring-button.png has a glow around the ring)
    if (cw > 0.f) spr->setScale(kRingDiameter / (cw * fill));
    if (!blue) spr->setColor(rgb(r.colour));
    r.sprite = spr;
    r.node->addChild(spr, 0);
}
// The picture only needs its opacity. The drawn circle (fallback) is drawn again with the opacity it has now (a CCDrawNode has no opacity of its own).
void ReplayHud::paintRing(Ring& r, float opacity) {
    float a = std::clamp(opacity, 0.f, 1.f);
    if (r.sprite) {
        r.sprite->setOpacity(uint8_t(a * 255.f));
    } else {
        if (r.draw) r.draw->removeFromParent();
        r.draw = CCDrawNode::create();
        constexpr int N = 40;
        const float radius = kRingDiameter * 0.5f;
        float cr = float(r.colour >> 16 & 255) / 255.f, cg = float(r.colour >> 8 & 255) / 255.f, cb = float(r.colour & 255) / 255.f;
        // One stroke from `inner` to `outer` (fractions of the radius). A border width of the draw node reaches to both sides of the polygon.
        auto stroke = [&](float inner, float outer, ccColor4F colour) {
            CCPoint v[N];
            for (int i = 0; i < N; i++) {
                float t = float(i) * 6.2831853f / float(N), d = radius * (inner + outer) * 0.5f;
                v[i] = CCPoint(std::cos(t) * d, std::sin(t) * d);   // not {..}: CCPoint::operator= is ambiguous with CCSize
            }
            r.draw->drawPolygon(v, N, ccColor4F{0.f, 0.f, 0.f, 0.f}, radius * (outer - inner) * 0.5f, colour);
        };
        // the colour is premultiplied by the opacity: that is how the draw node blends
        stroke(kRingHole, 1.f, ccColor4F{0.f, 0.f, 0.f, a});
        stroke(kRingBandInner, kRingBandOuter, ccColor4F{cr * a, cg * a, cb * a, a});
        r.node->addChild(r.draw, 0);
    }
    r.text->setOpacity(uint8_t(a * 255.f));
    r.shown = a;
}
void ReplayHud::clear() {
    for (auto& r : m_rings) if (r.node) r.node->removeFromParent();
    m_rings.clear();
    m_warpAge = -1.f;
    this->paintWarp(0.f);
}
// v0.4.8: the display goes back to the start of a playback: no ring, every counter at 0, no precision.
void ReplayHud::resetAll() {
    this->clear();
    m_count.fill(0);
    m_belowOne = 0;
    m_meter.clear();
    for (auto& c : m_lines) { c.age = -1.f; this->paintCounter(c, 0.f); }
    m_belowOneLine.age = -1.f;
    this->paintCounter(m_belowOneLine, 0.f);
    this->refreshText();
}
// No growing, no sudden end: full strength at once, a steady hold, then a slow fade (ringOpacity in core/Metrics).
void ReplayHud::update(float dt) {
    // v0.4.7: a HUD that the playback state no longer holds belongs to a playback that is over (it was replaced or stopped without this node being removed): it must not
    // go on drawing its rings in the next attempt.
    // v0.4.8: also when no playback is active any more, when the play layer is another one, and (below) when the level clock went back: a restart of the level (death,
    // the game's Restart, a checkpoint, Replay pressed again) ends what this display was showing, whichever way the playback state was left.
    auto& st = game::State::get();
    auto* pl = PlayLayer::get();
    if (st.replay.hud.data() != static_cast<CCNode*>(this) || !st.replay.active || !pl || (m_pl && m_pl != pl)) { this->clear(); this->removeFromParent(); return; }
    const double clock = pl->m_gameState.m_levelTime;
    if (m_clock >= 0.0 && clock + 0.001 < m_clock) this->resetAll();
    m_clock = clock;
    if (m_precisionDirty) this->refreshPrecision();
    if (m_warpAge >= 0.f) {
        m_warpAge += dt;
        const float a = gdfwr::ringOpacity(m_warpAge, 0.f, kWarpFade);
        this->paintWarp(a);
        if (a <= 0.f) m_warpAge = -1.f;
    }
    auto fadeGlow = [&](Counter& c) {
        if (c.age < 0.f) return;
        c.age += dt;
        const float strength = gdfwr::ringOpacity(c.age, 0.f, gdfwr::kCounterGlowFade);
        this->paintCounter(c, strength);
        if (strength <= 0.f) c.age = -1.f;
    };
    for (auto& c : m_lines) fadeGlow(c);
    fadeGlow(m_belowOneLine);
    for (auto& r : m_rings) {
        r.age += dt;
        if (r.follow) this->placeRing(r);
        float a = gdfwr::ringOpacity(r.age, m_hold, m_fade);
        if (a != r.shown) this->paintRing(r, a);
    }
    std::erase_if(m_rings, [&](Ring& r) {
        if (gdfwr::ringOpacity(r.age, m_hold, m_fade) > 0.f) return false;
        r.node->removeFromParent();
        return true;
    });
}

// ---- progress popup ----------------------------------------------------------------------------------------------
ProgressPopup* ProgressPopup::create(std::string const& title, Hooks h) {
    auto r = new ProgressPopup();
    if (r->init(title, std::move(h))) { r->autorelease(); return r; }
    delete r;
    return nullptr;
}
bool ProgressPopup::init(std::string const& title, Hooks h) {
    auto win = CCDirector::get()->getWinSize();
    float w = win.width * 0.82f, hgt = win.height * (h.compact ? 0.60f : 0.72f);
    auto bg = skin::smallPanelBg();
    if (!Popup::init(w, hgt, bg.file)) return false;
    skin::finishBg(m_bgSprite, bg);
    this->setCloseButtonSpr(skin::iconButton("close", skin::Look::Normal, 22.f), 1.f);
    m_closeBtn->setPosition({skin::kPadL + 14.f, hgt - skin::kPadT - 14.f});   // inside the border (the popup puts it on the corner, half outside)
    m_h = std::move(h);
    if (m_h.compact) m_mainLayer->setPositionY(m_mainLayer->getPositionY() + win.height * 0.17f);   // v0.5.9
    this->setTitle(title, font::file(), 0.7f * font::gold());
    m_barW = w * 0.8f;
    m_barH = hgt * 0.075f;
    auto track = skin::nineSlice("hud_progress_track", skin::kProgress, {m_barW, m_barH});
    m_fill = track ? skin::nineSlice("hud_progress_fill", skin::kProgress, {1.f, m_barH}) : nullptr;
    if (track && m_fill) {   // both pieces anchored at their bottom-left corner, like the flat bar they replace
        track->setAnchorPoint({0.f, 0.f});
        m_fill->setAnchorPoint({0.f, 0.f});
        m_mainLayer->addChildAtPosition(track, Anchor::BottomLeft, {w * 0.1f, hgt * 0.62f}, false);
        m_mainLayer->addChildAtPosition(m_fill, Anchor::BottomLeft, {w * 0.1f, hgt * 0.62f}, false);
    } else {                 // a texture is missing: the flat bar of the earlier versions
        m_fill = nullptr;
        auto back = CCLayerColor::create({0, 0, 0, 120}, m_barW, m_barH);
        m_mainLayer->addChildAtPosition(back, Anchor::BottomLeft, {w * 0.1f, hgt * 0.62f}, false);
        m_bar = CCLayerColor::create({120, 220, 140, 255}, 1.f, m_barH);
        m_mainLayer->addChildAtPosition(m_bar, Anchor::BottomLeft, {w * 0.1f, hgt * 0.62f}, false);
    }
    m_info = label("", 0.6f * font::chat(), {0.f, 1.f});
    m_mainLayer->addChildAtPosition(m_info, Anchor::BottomLeft, {w * 0.1f, hgt * 0.55f}, false);
    auto btn = CCMenuItemSpriteExtra::create(skin::textButton("Cancel"), this, menu_selector(ProgressPopup::onClose));
    if (m_h.savePoint) {   // v0.4.8: Save point stops like Cancel but KEEPS what is measured and shows it; Analyze then continues from there
        m_buttonMenu->addChildAtPosition(btn, Anchor::Bottom, {w * 0.15f, hgt * 0.1f});
        m_saveBtn = CCMenuItemSpriteExtra::create(skin::textButton("Save point", skin::Look::Off), this, menu_selector(ProgressPopup::onSavePoint));
        m_saveBtn->setEnabled(false);
        m_buttonMenu->addChildAtPosition(m_saveBtn, Anchor::Bottom, {-w * 0.15f, hgt * 0.1f});
    } else {
        m_buttonMenu->addChildAtPosition(btn, Anchor::Bottom, {0.f, hgt * 0.1f});
    }
    this->schedule(schedule_selector(ProgressPopup::tick), 0.f);
    return true;
}
void ProgressPopup::onSavePoint(CCObject*) {
    if (m_finished || !m_h.savePoint) return;
    if (m_h.canSavePoint && !m_h.canSavePoint()) return;   // nothing is measured yet: there is nothing to keep (the button is grey)
    m_h.savePoint();
    // v0.4.14: NOT finish() here. savePoint() only asks the job to stop; the job writes the finished windows into the file in its next pump(). finish() handed the file over
    // before that pump, so nothing was saved and every ring stayed "?". tick() pumps once more and finishes when the job says it is done.
}
void ProgressPopup::tick(float dt) {
    if (m_finished) return;
    m_elapsed += dt;
    m_cursorTimer += dt;
    if (m_cursorTimer >= 0.25f) {   // v0.3.6: the analysis restarts the level a lot and the game may hide the cursor on a restart
        m_cursorTimer = 0.f;
        CursorLease::keepVisible();
    }
    // v0.3.0: about half of the last frame, between 8 and 40 ms. A fixed 8 ms left the analysis a tenth of the time at 14 FPS (70 ms per
    // frame); the bar and the text still update every frame, and the game stays as responsive as it is at that frame rate.
    double budget = std::clamp(double(dt) * 500.0, 8.0, 40.0);
    bool fin = m_h.pump(budget);
    if (m_saveBtn) {   // v0.4.8: the button lights up as soon as one window is measured
        const bool can = m_h.canSavePoint && m_h.canSavePoint();
        if (can != m_saveOn) {
            m_saveOn = can;
            m_saveBtn->setEnabled(can);
            m_saveBtn->setNormalImage(skin::textButton("Save point", can ? skin::Look::Normal : skin::Look::Off));
        }
    }
    // v0.5.10: the bar and the text are rebuilt at most 10 times a second (formatting the text and the label's sprites costs time that the analysis can use)
    m_textTimer += dt;
    if (!fin && m_textTimer < 0.1f) return;
    m_textTimer = 0.f;
    float p = std::clamp(m_h.progress ? m_h.progress() : 0.f, 0.f, 1.f);
    float fw = std::max(1.f, m_barW * p);
    if (m_fill) skin::fit(m_fill, skin::kProgress, {fw, m_barH});
    else m_bar->setContentSize({fw, m_barH});
    std::string s = m_h.status ? m_h.status() : "";
    if (p > 0.02f && !fin) {  // time left (Part 5, step 4)
        char b[64];
        std::snprintf(b, sizeof b, "\n%d%%  -  about %d s left", int(p * 100), int(m_elapsed * (1.f - p) / p));
        s += b;
    }
    m_info->setString(s.c_str());
    if (fin) this->finish();
}
void ProgressPopup::finish() {
    if (m_finished) return;
    m_finished = true;
    this->unschedule(schedule_selector(ProgressPopup::tick));
    auto done = m_h.done;
    Popup::onClose(nullptr);
    if (done) done();
}
void ProgressPopup::onClose(CCObject*) {
    if (m_finished) return;
    if (m_h.cancel) m_h.cancel();  // Cancel keeps partial results where the job has some (Part 5, step 4)
    this->finish();
}

// ---- result view -------------------------------------------------------------------------------------------------
std::string windowText(gdfwr::WindowResult const& w) {
    if (w.na) return "N/A";
    if (w.notMeasured) return "not measured (tap)";   // the release of a tap click: it does nothing, so it has no window
    char b[96];
    // v0.5.2: a time-warped width is written as its real time, with the ticks beside it
    auto eff = [&w]() { return w.rtEff > 0 ? gdfwr::fw::framesText(w.rtEff) + " [" + std::to_string(w.effTicks) + " t]" : std::to_string(w.effTicks); };
    if (!w.analysed) {   // no headline number; the effective window may still be known (raw unresolved)
        if (w.effTicks > 0) return "- (eff " + eff() + ")";
        return "-";
    }
    std::snprintf(b, sizeof b, "(%d%s/%d%s)", w.early, w.stopEarly == gdfwr::StopReason::Death ? "" : "+", w.late, w.stopLate == gdfwr::StopReason::Death ? "" : "+");
    const std::string sides = b, plus = w.lowerBound() ? "+" : "";
    std::string t;
    if (w.warped()) {
        std::snprintf(b, sizeof b, " = %.1f ms [%d t ", w.rtFrames * 1000.0 / 240.0, w.window());
        t = gdfwr::fw::framesText(w.rtFrames) + plus + b + sides + "]";
    } else t = std::to_string(w.window()) + plus + " " + sides;
    // the secondary measurement: the effective window (early presses that wait in the buffer included), only where it differs from the headline
    if (w.effTicks > 0 && w.effTicks != w.window()) t += " eff " + eff();
    if (w.pieces > 1) t += " gaps";
    if (w.extended) t += " long";
    return t;
}
std::string flagsText(uint32_t f) {
    std::string s;
    using namespace gdfwr::ClickFlag;
    if (f & Unreliable) s += " UNRELIABLE";
    if (f & Random) s += " RANDOM";
    if (f & NotAnalysed) s += " NOT_ANALYSED";
    if (f & Clamp) s += " CLAMP";
    if (f & Cluster) s += " CLUSTER";
    if (f & Drift) s += " DRIFT";
    if (f & FramePerfect) s += " FRAME-PERFECT";
    if (f & ReleaseInsensitive) s += " RELEASE-INSENSITIVE";
    if (f & Edited) s += " EDITED";
    if (f & Dead) s += " DEAD";
    if (f & Unstable) s += " UNSTABLE";
    if (f & RawUnresolved) s += " RAW-UNRESOLVED";
    if (f & LaterLimit) s += " LATER-LIMIT";
    if (f & Desync) s += " DESYNC";   // some counted ticks survive the click itself, but not with the rest of the recording
    if (f & TapMode) s += " TAP";     // a tap mode (cube, ufo, ball, spider, swing): the press was measured alone, the release was not measured
    return s;
}

ResultPopup* ResultPopup::create(gdfwr::GdfwrFile const& f, std::vector<std::string> const& extraRows) {
    auto r = new ResultPopup();
    if (r->init(f, extraRows)) { r->autorelease(); return r; }
    delete r;
    return nullptr;
}
bool ResultPopup::init(gdfwr::GdfwrFile const& f, std::vector<std::string> const& extraRows) {
    auto win = CCDirector::get()->getWinSize();
    float w = win.width * 0.90f, h = win.height * 0.88f;  // v0.3.6: a little smaller than the screen (v0.3.5 filled all of it, Part 10)
    auto bg = skin::panelBg();
    if (!Popup::init(w, h, bg.file)) return false;
    skin::finishBg(m_bgSprite, bg);
    this->setCloseButtonSpr(skin::iconButton("close", skin::Look::Normal, 22.f), 1.f);
    m_closeBtn->setPosition({skin::kPadL + 14.f, h - skin::kPadT - 14.f});   // inside the border (the popup puts it on the corner, half outside)
    std::string title = f.analysis && f.analysis->incomplete ? "Analysis result (INCOMPLETE)" : "Analysis result";
    this->setTitle(title, font::file(), 0.7f * font::gold());
    auto const& a = *f.analysis;
    std::vector<std::string> rows;
    // v0.3.6: the rows are wrapped to what fits into the list (measured), not to a fixed number of characters
    const size_t cap = charsThatFit(w * 0.94f - 8.f, 0.5f);
    // v0.3.2: the silent replay against the real playback comes first (what was measured, not what the analysis concluded from it)
    if (!extraRows.empty()) {
        for (auto const& l : extraRows) for (auto const& wl : gdfwr::wrapLines(l, cap)) rows.push_back(wl);
        rows.push_back("");
    }
    auto ids = [&](std::vector<uint32_t> const& v, bool cluster) {
        std::string s;
        for (auto i : v) s += " #" + std::to_string(i + 1) + (cluster ? "" : "");
        return v.empty() ? std::string(" none") : s;
    };
    char b[220];
    // a long explanation goes on several rows instead of running off the screen
    auto addWrapped = [&](std::string s, size_t width = 0) {
        if (width == 0) width = cap;
        while (s.size() > width) {
            size_t cut = s.rfind(' ', width);
            if (cut == std::string::npos || cut < width / 2) cut = width;
            rows.push_back(s.substr(0, cut));
            s = "   " + s.substr(cut + (s[cut] == ' ' ? 1 : 0));
        }
        rows.push_back(s);
    };
    // what the numbers are. The proof that the replay is the real run came first (extraRows).
    for (auto const& para : gdfwr::explainLines(f.fw ? &*f.fw : nullptr)) addWrapped(para);
    if (a.stale) addWrapped("This result is STALE: the macro or the level changed after it was measured. Run Analyze again.");
    // v0.3.0: the recorded ticks next to the ticks the clicks have now (the replay fits a click that does not pass to the game's own timing).
    // key: {player, click index inside the player's stream} -> {recorded press, press, recorded release, release}
    std::map<std::pair<int, int>, std::array<int, 4>> ticks;
    {
        auto evs = gdfwr::finalRunEvents(f.macro);
        std::map<uint32_t, gdfwr::Event const*> bySeq;
        for (auto const& e : evs) bySeq[e.seq] = &e;
        int idx[2] = {0, 0};
        for (auto const& e : evs) {
            if (e.type != gdfwr::EventType::Press) continue;
            int p = e.player ? 1 : 0;
            auto rel = bySeq.find(uint32_t(e.partner));
            int recRel = -1, rel2 = -1;
            if (e.partner >= 0 && rel != bySeq.end()) { recRel = rel->second->tick; rel2 = rel->second->editedTick; }
            ticks[{p, idx[p]++}] = {e.tick, e.editedTick, recRel, rel2};
        }
    }
    // clicks that are not at the tick they were recorded at (edited by you): the windows belong to the ticks they have now. The analysis never moves a click.
    {
        int movedClicks = 0;
        for (auto const& kv : ticks) {
            auto const& t = kv.second;
            if (t[0] != t[1] || t[2] != t[3]) movedClicks++;
        }
        if (movedClicks > 0) {
            addWrapped("NOTE: " + std::to_string(movedClicks) + " click(s) of this macro are not at the tick they were recorded at (you edited them). The windows below belong to the ticks the clicks have now.");
            rows.push_back("");
        }
    }
    auto tightest = [&](std::vector<uint32_t> const& v, bool inWin, bool cl) {
        if (v.empty()) return std::string("none");
        auto const& w0 = cl ? a.clusters[v[0]].win : (inWin ? a.clicks[v[0]].in : a.clicks[v[0]].out);
        const std::string width = w0.warped() ? gdfwr::fw::framesText(w0.rtFrames) + (w0.lowerBound() ? "+" : "") + " frames"
                                              : std::to_string(w0.window()) + (w0.lowerBound() ? "+" : "") + " ticks";
        return width + ":" + ids(v, cl);   // "5+": at least 5 (the search stopped, the window did not end)
    };
    // v2: every action has its own window. v1 files (wholeClick) measured the whole click moved as one piece.
    const char* inName = a.wholeClick ? "click" : "press";
    rows.push_back(std::string("Tightest ") + inName + " window: " + tightest(a.summary.tightestInput, true, false));
    rows.push_back("Tightest release window: " + tightest(a.summary.tightestOutput, false, false));
    rows.push_back("Tightest cluster: " + tightest(a.summary.tightestCluster, true, true));
    std::snprintf(b, sizeof b, "Average %s window: %.1f%s   release window: %.1f%s   (%d reliable clicks)", inName, a.summary.avgInput,
                  a.summary.avgInputLower ? "+" : "", a.summary.avgOutput, a.summary.avgOutputLower ? "+" : "", a.summary.reliableClicks);
    rows.push_back(b);
    auto const& k = a.counters;
    std::snprintf(b, sizeof b, "1:%d  2:%d  3:%d  4:%d  5-6:%d  7-10:%d  11-24:%d  25+:%d  N+:%d  CLAMP:%d  DEAD:%d  UNRELIABLE:%d  RANDOM:%d  NOT_ANALYSED:%d",
                  k.b1, k.b2, k.b3, k.b4, k.b5_6, k.b7_10, k.b11_24, k.b25p, k.nPlus, k.clamp, k.dead, k.unreliable, k.random, k.notAnalysed);
    rows.push_back(b);
    if (f.fw) {   // what the measurement claims, window by window
        auto const& r = *f.fw;
        std::snprintf(b, sizeof b, "Windows: exact %d   at least %d   dead %d   unknown %d   unstable %d   (%llu runs of the game)", r.count(gdfwr::fw::Status::Exact),
                      r.count(gdfwr::fw::Status::AtLeast), r.count(gdfwr::fw::Status::Dead), r.count(gdfwr::fw::Status::Unknown), r.count(gdfwr::fw::Status::Unstable),
                      (unsigned long long)r.header.trials);
        rows.push_back(b);
    }
    if (a.summary.reliableClicks == 0 && !a.clicks.empty())
        addWrapped("NOTHING WAS COUNTED: clicks marked DEAD, UNSTABLE, UNRELIABLE, RANDOM, RAW-UNRESOLVED or NOT_ANALYSED are never counted (flags at the end of each click below).");
    else if (k.unreliable + k.random + k.notAnalysed + k.dead > 0) {
        std::snprintf(b, sizeof b, "%d of %zu clicks were counted; the rest are marked DEAD / UNSTABLE / UNRELIABLE / RANDOM / NOT_ANALYSED (flags at the end of each click below).",
                      a.summary.reliableClicks, a.clicks.size());
        addWrapped(b);
    }
    for (auto const& wr : a.warnings) {
        if (wr.code == "FW_NOTE") { addWrapped("! " + wr.detail); continue; }
        const bool detailed = wr.code == "FW_SELF_CONSISTENT" || wr.code == "FW_SETTLING_DIFF" || wr.code == "TRIAL_BUDGET" || wr.code == "CANCELLED" || wr.code == "DESYNC_DURING_ANALYSIS";
        addWrapped("! " + game::describeCode(wr.code) + (detailed && !wr.detail.empty() ? " (" + wr.detail + ")" : std::string()));
    }
    {   // the clicks the fit moved
        std::vector<std::string> moved;
        for (auto const& c : a.clicks) {
            auto it = ticks.find({int(c.player), int(c.index)});
            if (it == ticks.end() || (it->second[0] == it->second[1] && it->second[2] == it->second[3])) continue;
            auto const& t = it->second;
            std::snprintf(b, sizeof b, "   #%u  P%d  press %d -> %d (%+d)", c.index + 1, c.player + 1, t[0], t[1], t[1] - t[0]);
            std::string s = b;
            if (t[2] >= 0 && t[2] != t[3]) { std::snprintf(b, sizeof b, "   release %d -> %d (%+d)", t[2], t[3], t[3] - t[2]); s += b; }
            moved.push_back(s);
        }
        if (!moved.empty()) {
            addWrapped("The clicks that are not at their recorded tick (edited by you):");
            for (auto& m : moved) rows.push_back(m);
            addWrapped("   Edit clicks > Restore all brings the recorded ticks back. The windows below are around the ticks the clicks have NOW.");
        }
    }
    if (f.timing.clickResolution > 1) {
        std::snprintf(b, sizeof b, "This recording is only exact to %d ticks per click (one frame at about %d FPS, no click-between-frames), so a recorded tick can be up to that far from the tick the game used.",
                      int(f.timing.clickResolution), int(std::lround(240.0 / double(f.timing.clickResolution))));
        addWrapped(b);
    }
    if (!a.warnings.empty() && a.summary.reliableClicks > 0)
        addWrapped("The recording warnings above do not change these numbers: every window was measured by replaying the level.");
    if (auto const plan = gdfwr::buildReplayPlan(f, game::spamRules(), game::maxFrameWindow()); !plan.spam.empty()) {   // v0.5.8
        addWrapped("SPAM RULE: the replay rings and counters give a whole spam section one number. The totals above and the list below keep each input's own measured window.");
        auto num = [](double v) { return v == std::floor(v) ? std::to_string(int(v)) : gdfwr::fw::framesText(v); };
        for (auto const& s : plan.spam) {
            std::snprintf(b, sizeof b, "   P%d  ticks %d-%d: %d inputs, measured %s to %s, shown as %s%s", s.player + 1, s.firstTick, s.lastTick, s.inputs,
                          num(s.lo).c_str(), num(s.hi).c_str(), num(s.value).c_str(), s.lowerBound ? "+" : "");
            rows.push_back(b);
        }
    }
    rows.push_back("");
    for (size_t i = 0; i < a.clicks.size(); i++) {
        auto const& c = a.clicks[i];
        std::string rec;
        if (auto it = ticks.find({int(c.player), int(c.index)}); it != ticks.end() && (it->second[0] != c.press || (it->second[2] >= 0 && it->second[2] != c.release))) {
            std::snprintf(b, sizeof b, " (recorded %d-%d)", it->second[0], it->second[2]);
            rec = b;
        }
        std::snprintf(b, sizeof b, "#%zu  P%d  ticks %d-%d%s   %s %s   RELEASE %s%s", i + 1, c.player + 1, c.press, c.release, rec.c_str(),
                      a.wholeClick ? "CLICK" : "PRESS", windowText(c.in).c_str(), windowText(c.out).c_str(), flagsText(c.flags).c_str());
        rows.push_back(b);
        for (auto const* wr : {&c.in, &c.out})
            if (wr->fullScan) {
                std::snprintf(b, sizeof b, "      %s pass map: %s | %s   gaps %d", wr == &c.in ? (a.wholeClick ? "click  " : "press  ") : "release", wr->mapEarly.c_str(), wr->mapLate.c_str(), wr->holes);
                rows.push_back(b);
            }
    }
    // v0.3.6: the list sits between the title and a row of buttons; the row height is the same number of units as before (it does not depend on the popup)
    // v0.4.4: the buttons are 28 high and must stay inside the border of the panel (6.75 below them), so the row of buttons is a little higher and the list a little shorter
    float btnY = skin::kPadB + skin::kTextBtnH * 0.5f + 2.5f;
    float listW = w * 0.94f, listH = h * 0.70f, rowH = win.height * 0.034f;
    addRowList(m_mainLayer, rows, {w * 0.03f, h * 0.145f}, {listW, listH}, rowH, 0.5f);
    m_copyText = joinRows(title, rows);
    auto copyBtn = CCMenuItemSpriteExtra::create(skin::textButton("Copy log"), this, menu_selector(ResultPopup::onCopy));
    m_buttonMenu->addChildAtPosition(copyBtn, Anchor::Bottom, {-w * 0.12f, btnY});
    auto closeBtn = CCMenuItemSpriteExtra::create(skin::textButton("Close"), this, menu_selector(ResultPopup::onClose));
    m_buttonMenu->addChildAtPosition(closeBtn, Anchor::Bottom, {w * 0.12f, btnY});
    return true;
}
void ResultPopup::onCopy(CCObject*) {
    utils::clipboard::write(m_copyText);
    game::notify("The result was copied to the clipboard.");
}

// ---- a scrolling text popup with two buttons (v0.3.2) -----------------------------------------------------------------------------------
ChoicePopup* ChoicePopup::create(std::string const& title, std::vector<std::string> const& rows, std::string const& noText, std::string const& yesText,
                                 std::function<void(bool)> answer) {
    auto r = new ChoicePopup();
    if (r->init(title, rows, noText, yesText, std::move(answer))) { r->autorelease(); return r; }
    delete r;
    return nullptr;
}
bool ChoicePopup::init(std::string const& title, std::vector<std::string> const& rows, std::string const& noText, std::string const& yesText,
                       std::function<void(bool)> answer) {
    auto win = CCDirector::get()->getWinSize();
    float w = win.width * 0.90f, h = win.height * 0.88f;  // v0.3.6: a little smaller than the screen (v0.3.5 filled all of it, Part 10)
    auto bg = skin::panelBg();
    if (!Popup::init(w, h, bg.file)) return false;
    skin::finishBg(m_bgSprite, bg);
    this->setCloseButtonSpr(skin::iconButton("close", skin::Look::Normal, 22.f), 1.f);
    m_closeBtn->setPosition({skin::kPadL + 14.f, h - skin::kPadT - 14.f});   // inside the border (the popup puts it on the corner, half outside)
    m_answer = std::move(answer);
    this->setTitle(title, font::file(), 0.7f * font::gold());
    // every row is wrapped to what fits into the list (measured), so that nothing runs off the screen; the list scrolls, the buttons stay at the bottom
    const size_t cap = charsThatFit(w * 0.94f - 8.f, 0.5f);
    std::vector<std::string> lines;
    for (auto const& r : rows) for (auto const& l : gdfwr::wrapLines(r, cap)) lines.push_back(l);
    float listW = w * 0.94f, listH = h * 0.64f, rowH = win.height * 0.034f;
    addRowList(m_mainLayer, lines, {w * 0.03f, h * 0.20f}, {listW, listH}, rowH, 0.5f);
    m_copyText = joinRows(title, lines);
    auto no = CCMenuItemSpriteExtra::create(skin::textButton(noText), this, menu_selector(ChoicePopup::onNo));
    auto copyBtn = CCMenuItemSpriteExtra::create(skin::textButton("Copy log"), this, menu_selector(ChoicePopup::onCopy));
    auto yes = CCMenuItemSpriteExtra::create(skin::textButton(yesText), this, menu_selector(ChoicePopup::onYes));
    m_buttonMenu->addChildAtPosition(no, Anchor::Bottom, {-w * 0.27f, h * 0.10f});
    m_buttonMenu->addChildAtPosition(copyBtn, Anchor::Bottom, {0.f, h * 0.10f});
    m_buttonMenu->addChildAtPosition(yes, Anchor::Bottom, {w * 0.27f, h * 0.10f});
    return true;
}
void ChoicePopup::onCopy(CCObject*) {
    utils::clipboard::write(m_copyText);
    game::notify("The log was copied to the clipboard.");
}
// Whatever closes the popup (a button, the back key, the close button of the base class) answers once; the answer of the callback never runs twice.
void ChoicePopup::answerOnce(bool yes) {
    if (m_answered) return;
    m_answered = true;
    auto answer = std::move(m_answer);
    Popup::onClose(nullptr);
    if (answer) answer(yes);
}
void ChoicePopup::onNo(CCObject*) { this->answerOnce(false); }
void ChoicePopup::onYes(CCObject*) { this->answerOnce(true); }
void ChoicePopup::onClose(CCObject*) { this->answerOnce(false); }

}  // namespace gdfwr::ui
