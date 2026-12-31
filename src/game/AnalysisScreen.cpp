#include "AnalysisScreen.hpp"

#include <algorithm>

#include "State.hpp"

using namespace geode::prelude;

namespace gdfwr::game {
namespace {
constexpr int kWallZ = 10000, kViewZ = 10001;   // above every layer of the level; the progress window belongs to the scene and stays above both
constexpr float kViewScale = 0.55f;             // screen points per level unit in the hitbox view
const ccColor4F kSolid{0.18f, 0.90f, 0.83f, 1.f};   // the teal of the mod's textures
const ccColor4F kHazard{1.f, 0.37f, 0.39f, 1.f};
const ccColor4F kOther{1.f, 0.78f, 0.23f, 1.f};     // pads, rings, portals
const ccColor4F kPlayer{1.f, 1.f, 1.f, 1.f};
}  // namespace

void AnalysisScreen::begin(PlayLayer* pl, ScreenOptions const& options) {
    end();
    if (!pl) return;
    m_pl = pl;
    m_opt = options;
    m_host = m_opt.noRender ? m_pl->getParent() : nullptr;
    if (m_opt.wall) buildWall();
    if (m_opt.hitboxes && !isSilentReplay()) {   // v0.5.12-alpha.1: no hitbox drawing while the silent replay runs
        buildIndex();
        m_boxes = CCDrawNode::create();
        m_view = m_boxes;
        m_pl->addChild(m_boxes, kViewZ);
    }
    refresh();
}

void AnalysisScreen::buildWall() {
    const CCSize win = CCDirector::get()->getWinSize();
    const ccColor3B c = m_opt.wallColour;
    auto* wall = CCLayerColor::create(ccColor4B{c.r, c.g, c.b, 255}, win.width, win.height);
    if (!wall) return;
    for (float y : {0.f, win.height - 2.f}) {   // a thin teal line at the top and at the bottom
        auto* line = CCLayerColor::create(ccColor4B{47, 230, 212, 255}, win.width, 2.f);
        line->setPosition(CCPoint(0.f, y));
        wall->addChild(line);
    }
    m_wall = wall;
    if (m_host) m_host->addChild(wall, m_pl->getZOrder() + 1);   // the progress window is added to the scene later and higher
    else m_pl->addChild(wall, kWallZ);
}

void AnalysisScreen::hide(CCNode* n) {
    if (!n || n == m_wall.data() || n == m_view.data() || !n->isVisible()) return;   // already hidden by someone else: not ours to undo
    n->setVisible(false);
    m_hidden.emplace_back(n);
}

void AnalysisScreen::hideLevel() {
    hide(m_pl->m_objectLayer);
    if (auto* children = m_pl->getChildren())
        for (auto* c : CCArrayExt<CCNode*>(children)) hide(c);
}

// A hidden particle system still updates every frame. The children of a sprite batch are sprites only (that is nearly every object of a level): not walked.
void AnalysisScreen::pauseParticles() {
    auto* scheduler = CCDirector::get()->getScheduler();
    std::vector<CCNode*> stack{m_pl};
    while (!stack.empty()) {
        CCNode* node = stack.back();
        stack.pop_back();
        if (!node || typeinfo_cast<CCSpriteBatchNode*>(node)) continue;
        if (typeinfo_cast<CCParticleSystem*>(node) && !scheduler->isTargetPaused(node)) {
            scheduler->pauseTarget(node);
            m_particles.emplace_back(node);
        }
        if (auto* children = node->getChildren())
            for (auto* c : CCArrayExt<CCNode*>(children)) stack.push_back(c);
    }
}

void AnalysisScreen::refresh() {
    if (!m_pl) return;
    if (m_opt.noRender) {
        if (m_host) hide(m_pl);
        else hideLevel();
        pauseParticles();
    }
    if (m_boxes) drawBoxes();
}

void AnalysisScreen::buildIndex() {
    m_index.clear();
    if (!m_pl->m_objects) return;
    for (auto* obj : CCArrayExt<GameObject*>(m_pl->m_objects)) {
        if (!obj || obj->m_isNoTouch) continue;
        const GameObjectType t = obj->m_objectType;
        if (t == GameObjectType::Decoration || t == GameObjectType::Special || t == GameObjectType::EnterEffectObject) continue;
        if (t == GameObjectType::Modifier && obj->m_isTrigger) continue;
        m_index.emplace_back(obj->getPositionX(), obj);
    }
    std::sort(m_index.begin(), m_index.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
}

void AnalysisScreen::drawBoxes() {
    m_boxes->clear();
    if (isSilentReplay()) return;
    const CCSize win = CCDirector::get()->getWinSize();
    const float x0 = win.width * 0.02f, x1 = win.width * 0.98f, y0 = win.height * 0.02f, y1 = win.height * 0.34f;
    CCPoint back[4] = {CCPoint(x0, y0), CCPoint(x1, y0), CCPoint(x1, y1), CCPoint(x0, y1)};
    m_boxes->drawPolygon(back, 4, ccColor4F{0.01f, 0.04f, 0.05f, 1.f}, 1.f, kSolid);
    auto* player = m_pl->m_player1;
    if (!player) return;
    const CCPoint at = player->getPosition();
    const float originX = x0 + (x1 - x0) * 0.3f, originY = (y0 + y1) * 0.5f;   // the player stands at 30 % from the left
    auto box = [&](CCRect const& r, ccColor4F const& colour) {
        float ax = originX + (r.origin.x - at.x) * kViewScale, ay = originY + (r.origin.y - at.y) * kViewScale;
        float bx = ax + r.size.width * kViewScale, by = ay + r.size.height * kViewScale;
        if (bx < x0 || ax > x1 || by < y0 || ay > y1) return;
        ax = std::max(ax, x0); bx = std::min(bx, x1); ay = std::max(ay, y0); by = std::min(by, y1);
        const CCPoint a(ax, ay), b(bx, ay), c(bx, by), d(ax, by);
        m_boxes->drawSegment(a, b, 0.5f, colour);
        m_boxes->drawSegment(b, c, 0.5f, colour);
        m_boxes->drawSegment(c, d, 0.5f, colour);
        m_boxes->drawSegment(d, a, 0.5f, colour);
    };
    const float from = at.x - (originX - x0) / kViewScale - 150.f, to = at.x + (x1 - originX) / kViewScale + 150.f;
    auto it = std::lower_bound(m_index.begin(), m_index.end(), from, [](auto const& e, float x) { return e.first < x; });
    for (; it != m_index.end() && it->first <= to; ++it) {
        GameObject* obj = it->second;
        if (obj->m_isGroupDisabled) continue;   // toggled off: it has no collision now
        const GameObjectType t = obj->m_objectType;
        const bool solid = t == GameObjectType::Solid || t == GameObjectType::Slope || t == GameObjectType::Breakable;
        const bool hazard = t == GameObjectType::Hazard || t == GameObjectType::AnimatedHazard;
        box(obj->getObjectRect(), solid ? kSolid : hazard ? kHazard : kOther);
    }
    box(player->getObjectRect(), kPlayer);
    if (m_pl->m_gameState.m_isDualMode && m_pl->m_player2) box(m_pl->m_player2->getObjectRect(), kPlayer);
}

void AnalysisScreen::end() {
    auto* scheduler = CCDirector::get()->getScheduler();
    for (auto& n : m_particles) scheduler->resumeTarget(n.data());
    m_particles.clear();
    for (auto& n : m_hidden) n->setVisible(true);
    m_hidden.clear();
    if (m_wall) m_wall->removeFromParent();
    m_wall = nullptr;
    if (m_view) m_view->removeFromParent();
    m_view = nullptr;
    m_boxes = nullptr;
    m_index.clear();
    m_host = nullptr;
    m_pl = nullptr;
}

}  // namespace gdfwr::game
