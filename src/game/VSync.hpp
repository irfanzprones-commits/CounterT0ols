// v0.5.13: V-Sync is off while an analysis runs, and back as it was afterwards. With V-Sync on, every frame that is handed back to the game waits for the next refresh of
// the display, whatever is drawn in it. [BINDING, optional] CCApplication::getVerticalSyncEnabled / toggleVerticalSync (Windows); elsewhere nothing happens.
// A graphics driver that forces V-Sync on is not affected.
#pragma once
#include <Geode/Geode.hpp>

namespace gdfwr::game {

class VSyncOff {
public:
    VSyncOff() = default;
    VSyncOff(VSyncOff const&) = delete;
    VSyncOff& operator=(VSyncOff const&) = delete;
    ~VSyncOff() { end(); }
    void begin() {
#if !defined(GEODE_IS_MACOS) && !defined(GEODE_IS_IOS) && !defined(GEODE_IS_ANDROID)
        if (m_off) return;
        [this](auto* app) {
            if constexpr (requires { app->getVerticalSyncEnabled(); app->toggleVerticalSync(false); }) {
                if (app && app->getVerticalSyncEnabled()) {
                    app->toggleVerticalSync(false);
                    m_off = true;
                }
            } else geode::log::info("GDFWR: V-Sync cannot be switched in this SDK build; each frame may wait for the display");
        }(cocos2d::CCApplication::sharedApplication());
#endif
    }
    void end() {   // safe to call any number of times
        if (!m_off) return;
        m_off = false;
        [](auto* app) {
            if constexpr (requires { app->toggleVerticalSync(true); }) { if (app) app->toggleVerticalSync(true); }
        }(cocos2d::CCApplication::sharedApplication());
    }

private:
    bool m_off = false;   // it was on and WE switched it off
};

}  // namespace gdfwr::game
