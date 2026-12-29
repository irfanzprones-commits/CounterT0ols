// Small overlays and result views. All positions are fractions of the window size, so every element scales with the
// screen (Part 10: "if the GD screen becomes smaller, every box, button and element becomes smaller too").
#pragma once
#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/ScrollLayer.hpp>

#include <functional>

#include "Cursor.hpp"
#include "core/Analysis.hpp"
#include "core/Difficulty.hpp"
#include "core/Metrics.hpp"

namespace gdfwr::ui {

// Recording HUD (Part 1, section 6). Never takes touches, so it can never swallow a game click (section 7).
class RecHud : public cocos2d::CCNode {
public:
    static RecHud* create();
    bool init() override;
    void update(float dt) override;
private:
    cocos2d::CCLabelBMFont* m_label = nullptr;
    geode::NineSlice* m_pill = nullptr;     // v0.4.4: hud_rec_pill behind the text, as wide as the text (null when the texture is missing)
    cocos2d::CCSprite* m_dot = nullptr;     // the dot at the left end of the pill, in the colour of the text
    float m_pillW = 0.f;
};

// v0.5.5: the Cumulative Difficulty label ("0.00%") at the bottom left, above the precision number. One per play layer (ReplayHud lives for one playback only), so
// it works in normal play as well as in a Replay, and the 100.00% of a finished level stays on screen. Never takes touches.
class DifficultyHud : public cocos2d::CCNode {
public:
    static DifficultyHud* create(PlayLayer* pl);
    bool init(PlayLayer* pl);
    void update(float dt) override;
private:
    void refreshCurve(gdfwr::DifficultyRules const& rules, float dt);
    PlayLayer* m_pl = nullptr;                 // the layer this node is a child of
    cocos2d::CCLabelBMFont* m_label = nullptr;
    int64_t m_levelId = 0;
    uint64_t m_levelHash = 0;                  // computed once: the level does not change while its layer lives
    gdfwr::DifficultyCurve m_curve;
    bool m_haveData = false;                   // the curve is made of numbers that belong to what is being played
    bool m_wasReplay = false;
    uint64_t m_sourceKey = 0;                  // what the curve was made from
    float m_sinceCheck = 0.f;
    std::string m_text;
};

// Replay HUD (Part 9): bucket counters on the LEFT, precision readout BOTTOM LEFT, a ring at every action.
class ReplayHud : public cocos2d::CCNode {
public:
    static ReplayHud* create(int levelTicks, int maxWindow = gdfwr::kRingMaxWindow);
    bool init(int levelTicks, int maxWindow);
    void onAction(PlayLayer* pl, gdfwr::ReplayRing const& ring, cocos2d::CCPoint where);
    void clear();                // every ring that is on screen goes
    void resetAll();             // v0.4.8: the rings, the counters and the precision readout go back to the start of a playback
    void update(float dt) override;
private:
    // Rings are children of this HUD, but remember their position in the level so they can follow scrolling.
    struct Ring {
        geode::Ref<cocos2d::CCNode> node;
        cocos2d::CCSprite* sprite = nullptr;      // v0.3.6: the picture of the ring (resources/ring-tint.png in the colour of the window, or ring-button.png)
        cocos2d::CCDrawNode* draw = nullptr;      // only when the picture could not be loaded: a drawn circle of the same shape, drawn again for every opacity
        cocos2d::CCLabelBMFont* text = nullptr;
        cocos2d::CCPoint level;
        bool follow = true;
        uint32_t colour = 0;
        float age = 0.f;
        float shown = -1.f;   // the opacity it was last drawn with
    };
    void refreshText();
    // v0.5.9-alpha.2: one counter line is its label ("9-12:") and its number as two texts, so that the number alone can light up when it goes up.
    struct Counter {
        cocos2d::CCLabelBMFont* name = nullptr;
        cocos2d::CCLabelBMFont* number = nullptr;
        cocos2d::CCSprite* glow = nullptr;   // the halo behind the number; null when the picture could not be loaded (the number still lights up)
        uint32_t colour = 0;
        float age = -1.f;                    // seconds since the number went up; below 0: not glowing
    };
    Counter makeCounter(uint32_t colour);
    void setCounter(Counter& c, int row, char const* label, int count);
    void flash(Counter& c);
    void paintCounter(Counter& c, float strength);
    void showCounter(Counter& c, bool shown);
    void placeRing(Ring& r);
    void makeRingGraphic(Ring& r);
    void paintRing(Ring& r, float opacity);
    void showWarp(double frames);   // v0.5.7: "33.33ms" / "30Hz" under the counters (setting "ring-timewarp-detail")
    void layoutWarp();
    void paintWarp(float opacity);
    cocos2d::CCLabelBMFont* m_msLine = nullptr;
    cocos2d::CCLabelBMFont* m_hzLine = nullptr;
    float m_warpAge = -1.f;   // seconds since the text appeared; below 0: not shown
    std::array<Counter, gdfwr::kReplayBucketCount> m_lines{};
    std::array<int, gdfwr::kReplayBucketCount> m_count{};
    std::vector<Ring> m_rings;
    float m_hold = gdfwr::kRingHoldDefault, m_fade = gdfwr::kRingFadeDefault;
    void refreshLine(int i);         // one counter line
    void refreshPrecision();
    void refreshBelowOne();          // the "<1" line under the counters, shown only while its count is above 0
    Counter m_belowOneLine;
    int m_belowOne = 0;
    gdfwr::PrecisionMeter m_meter;   // the continuous widths (ticks) of the counted actions
    bool m_precisionDirty = false;   // computed once per frame in update(), not once per action
    cocos2d::CCLabelBMFont* m_precision = nullptr;
    int m_levelTicks = 0;
    int m_maxWindow = gdfwr::kRingMaxWindow;   // v0.5.11: the counter lines above it are hidden
    PlayLayer* m_pl = nullptr;
    double m_clock = -1.0;   // v0.4.8: the level clock at the last frame; when it goes BACK the level was restarted and this display belongs to the run before
};

// Progress and analysis overlay (Part 5, steps 1 and 4-5). Drives a job by calling pump() every frame.
class ProgressPopup : public geode::Popup {
public:
    struct Hooks {
        std::function<bool(double)> pump;      // runs for ~ms; true when the job is finished
        std::function<std::string()> status;   // text under the bar
        std::function<float()> progress;       // 0..1
        std::function<void()> cancel;          // the user pressed Cancel
        std::function<void()> done;            // finished OR cancelled (called once)
        std::function<void()> savePoint;       // v0.4.8: the user pressed Save point: stop now, keep what is measured and show it (the job decides how). No function = no button.
        std::function<bool()> canSavePoint;    // v0.4.8: true once there is something to keep; the button is grey until then
        bool compact = false;                  // v0.5.9: a shorter window, moved up, so that the hitbox view below it stays visible
    };
    static ProgressPopup* create(std::string const& title, Hooks h);
protected:
    bool init(std::string const& title, Hooks h);
    void tick(float dt);
    void onClose(cocos2d::CCObject*) override;
    void onSavePoint(cocos2d::CCObject*);
private:
    void finish();
    CCMenuItemSpriteExtra* m_saveBtn = nullptr;   // v0.4.8
    bool m_saveOn = false;
    CursorLease m_cursor;   // v0.3.6: the pause menu is closed while this runs, so the game has hidden the cursor
    Hooks m_h;
    cocos2d::CCLabelBMFont* m_info = nullptr;
    cocos2d::CCLayerColor* m_bar = nullptr;   // only when the progress textures are missing: the old flat bar
    geode::NineSlice* m_fill = nullptr;       // v0.4.4: hud_progress_fill, resized to the progress (width)
    float m_barW = 0, m_barH = 0, m_elapsed = 0, m_cursorTimer = 0, m_textTimer = 1.f;
    bool m_finished = false;
};

// Result view (Part 5, step 6): summary on top, one row per click below. v0.3.2: `extraRows` (the comparison of the silent replay with the real
// playback, see core/Trace) are put in front of the summary.
class ResultPopup : public geode::Popup {
public:
    static ResultPopup* create(gdfwr::GdfwrFile const& f, std::vector<std::string> const& extraRows = {});
protected:
    bool init(gdfwr::GdfwrFile const& f, std::vector<std::string> const& extraRows);
    void onCopy(cocos2d::CCObject*);   // v0.3.6: the whole text to the clipboard, to paste it into a message
private:
    CursorLease m_cursor;
    std::string m_copyText;
};

// v0.3.2: a text popup that SCROLLS, with two buttons, for a long message (createQuickPopup cannot scroll: a long text pushes its buttons off the
// screen). The callback is called exactly once: true = the right button, false = the left button or any other way of closing the popup.
class ChoicePopup : public geode::Popup {
public:
    static ChoicePopup* create(std::string const& title, std::vector<std::string> const& rows, std::string const& noText, std::string const& yesText,
                               std::function<void(bool)> answer);
protected:
    bool init(std::string const& title, std::vector<std::string> const& rows, std::string const& noText, std::string const& yesText,
              std::function<void(bool)> answer);
    void onNo(cocos2d::CCObject*);
    void onYes(cocos2d::CCObject*);
    void onClose(cocos2d::CCObject*) override;
    void onCopy(cocos2d::CCObject*);
private:
    void answerOnce(bool yes);
    CursorLease m_cursor;   // v0.3.6: this question is asked while the analysis still holds the game, on a level that runs: no cursor without it
    std::function<void(bool)> m_answer;
    std::string m_copyText;
    bool m_answered = false;
};

std::string windowText(gdfwr::WindowResult const& w);  // "14 (5/8)" , "16+ (3/12+)" , "N/A"
std::string flagsText(uint32_t flags);

}  // namespace gdfwr::ui
