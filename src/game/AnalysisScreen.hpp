// v0.5.9: what is on screen while an analysis runs. DRAWING ONLY: no object, hit box or position is changed, and updateVisibility is not touched.
//  * No-Render Analysis Mode (setting "fw-hide-world"): every layer of the level is hidden (objects, decoration, glow, particles, backgrounds, ground, shaders,
//    the level's UI) and the particle systems stop updating. v0.5.13: where the PlayLayer has a parent, the PlayLayer node ITSELF is hidden, so its visit() returns at
//    once, and the screen cover is put next to it in that parent.
//  * Screen cover (setting "analysis-wall"): a solid wall in the mod's colours over the level.
//  * Hitbox view (setting "analysis-hitbox-view"): a strip at the bottom with the boxes around the player as outlines. Boxes are the game's own rectangles
//    (round and rotated hazards show as their bounding box); an object that a trigger moved far from where it was placed can be missing.
#pragma once
#include <utility>
#include <vector>

#include <Geode/Geode.hpp>

namespace gdfwr::game {

struct ScreenOptions {
    bool noRender = true;
    bool wall = true;
    bool hitboxes = false;
    cocos2d::ccColor3B wallColour{7, 22, 27};
};

class AnalysisScreen {
public:
    AnalysisScreen() = default;
    AnalysisScreen(AnalysisScreen const&) = delete;
    AnalysisScreen& operator=(AnalysisScreen const&) = delete;
    ~AnalysisScreen() { end(); }
    void begin(PlayLayer* pl, ScreenOptions const& options);
    void refresh();   // before the frame goes back to the game: hides what a restart showed again, redraws the hitbox view
    void end();       // everything as it was; safe to call any number of times
private:
    void hide(cocos2d::CCNode* n);
    void hideLevel();
    void pauseParticles();
    void buildWall();
    void buildIndex();
    void drawBoxes();

    PlayLayer* m_pl = nullptr;   // null = not active
    cocos2d::CCNode* m_host = nullptr;                      // v0.5.13: the PlayLayer's parent, when the whole PlayLayer is hidden
    ScreenOptions m_opt;
    std::vector<geode::Ref<cocos2d::CCNode>> m_hidden;      // the nodes WE hid (and only those are shown again)
    std::vector<geode::Ref<cocos2d::CCNode>> m_particles;   // the particle systems WE paused
    geode::Ref<cocos2d::CCNode> m_wall;
    geode::Ref<cocos2d::CCNode> m_view;
    cocos2d::CCDrawNode* m_boxes = nullptr;                 // m_view as what it is
    std::vector<std::pair<float, GameObject*>> m_index;     // the objects with a hit box, by the x they had at the start
};

}  // namespace gdfwr::game
