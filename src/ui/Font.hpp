// v0.5.7: the mod's own text font (resources/heading*.fnt), used for every label the mod draws.
#pragma once
#include <Geode/Geode.hpp>

#include <string>

namespace gdfwr::ui::font {

inline char const* file() {
    using namespace geode::prelude;
    static const std::string path("heading.fnt"_spr);
    return path.c_str();
}

// The layouts were made for the game's fonts, which have other sizes. A scale that was meant for `gameFont` is multiplied by this, so the same
// text in the heading font is as WIDE as before and nothing runs out of its box. (Measured, not guessed.)
inline float fit(char const* gameFont) {
    constexpr char sample[] = "ABCDEFGHIJ abcdefghij 0123456789 .:%+-";
    auto a = cocos2d::CCLabelBMFont::create(sample, gameFont);
    auto b = cocos2d::CCLabelBMFont::create(sample, file());
    if (!a || !b) return 1.f;
    const float wa = a->getContentSize().width, wb = b->getContentSize().width;
    return wa > 0.f && wb > 0.f ? wa / wb : 1.f;
}
inline float big() { static const float f = fit("bigFont.fnt"); return f; }
inline float chat() { static const float f = fit("chatFont.fnt"); return f; }
inline float gold() { static const float f = fit("goldFont.fnt"); return f; }

}  // namespace gdfwr::ui::font
