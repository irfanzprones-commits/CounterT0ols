#include "TickState.hpp"

#include <cstdio>
#include <type_traits>

using namespace geode::prelude;

namespace gdfwr::game {
namespace {

// Written back. Slope and rotation state, ground and falling state, collision ids, the size of the vehicle.
#define GDFWR_COPIED(X) \
    X(m_slopeAngle) X(m_slopeAngleRadians) X(m_slopeRotation) X(m_slopeSlidingMaybeRotated) X(m_lastRotation) X(m_unkAngle1) \
    X(m_isOnSlope) X(m_wasOnSlope) X(m_isCollidingWithSlope) X(m_slopeIsDownhill) \
    X(m_isRotating) X(m_isBallRotating) X(m_rotationSpeed) X(m_rotateSpeed) \
    X(m_isOnGround) X(m_stateOnGround) X(m_touchingGround) X(m_wasTouchingGround) X(m_hasStartedFalling) X(m_wasCollidingTopOrBottom) \
    X(m_collidingWithSlopeId) X(m_lastCollisionBottom) X(m_vehicleSize)
#define GDFWR_SLOPES(X) X(m_currentSlope) X(m_currentSlope2) X(m_currentPotentialSlope)
// Only compared. The mode flags are not written: changing the vehicle takes the game's own toggle functions, and the state hash covers them.
#define GDFWR_WATCHED(X) \
    X(m_yVelocity) X(m_playerSpeed) X(m_gravityMod) X(m_isShip) X(m_isBird) X(m_isBall) X(m_isDart) X(m_isRobot) X(m_isSpider) X(m_isSwing) \
    X(m_isUpsideDown) X(m_isSideways) X(m_isGoingLeft) X(m_isDashing)

#define GDFWR_NAME(F) #F,
char const* const kCopied[] = {GDFWR_COPIED(GDFWR_NAME)};
char const* const kSlopes[] = {GDFWR_SLOPES(GDFWR_NAME)};
char const* const kWatched[] = {"x", "y", GDFWR_WATCHED(GDFWR_NAME)};
char const* const kRect[] = {"m_objectRect x", "m_objectRect y", "m_objectRect width", "m_objectRect height"};
#undef GDFWR_NAME

// Every member is optional: an SDK that does not have it compiles to "not there", never to an error.
PlayerTickState readPlayer(PlayerObject* player) {
    PlayerTickState s;
    if (!player) return s;
    s.present = true;
    s.rotation = player->getRotation();
    [&](auto* p) {
#define GDFWR_READ(F)                                                                                                          \
    if constexpr (requires { static_cast<double>(p->F); }) { s.copied.push_back(static_cast<double>(p->F)); s.copiedHas.push_back(true); } \
    else { s.copied.push_back(0.0); s.copiedHas.push_back(false); }
        GDFWR_COPIED(GDFWR_READ)
#undef GDFWR_READ
#define GDFWR_READ(F)                                                                                                          \
    if constexpr (requires(GameObject* o) { o = p->F; }) { s.slopes.push_back(p->F); s.slopesHas.push_back(true); }                \
    else { s.slopes.push_back(nullptr); s.slopesHas.push_back(false); }
        GDFWR_SLOPES(GDFWR_READ)
#undef GDFWR_READ
        s.watched.push_back(p->getPositionX());
        s.watched.push_back(p->getPositionY());
#define GDFWR_READ(F)                                                                                   \
    if constexpr (requires { static_cast<double>(p->F); }) s.watched.push_back(static_cast<double>(p->F)); \
    else s.watched.push_back(0.0);
        GDFWR_WATCHED(GDFWR_READ)
#undef GDFWR_READ
        if constexpr (requires { p->m_objectRect.size.width; p->m_objectRect.origin.x; }) {
            s.hasRect = true;
            s.rect[0] = p->m_objectRect.origin.x;
            s.rect[1] = p->m_objectRect.origin.y;
            s.rect[2] = p->m_objectRect.size.width;
            s.rect[3] = p->m_objectRect.size.height;
        }
    }(player);
    return s;
}

void writePlayer(PlayerObject* player, PlayerTickState const& s) {
    if (!player || !s.present) return;
    if (player->getRotation() != s.rotation) player->setRotation(s.rotation);   // first: the game may mark the hit box as out of date
    [&](auto* p) {
        size_t i = 0;
#define GDFWR_WRITE(F)                                                                                                  \
    if constexpr (requires { p->F = static_cast<std::remove_cvref_t<decltype(p->F)>>(s.copied[i]); }) {                  \
        if (s.copiedHas[i]) p->F = static_cast<std::remove_cvref_t<decltype(p->F)>>(s.copied[i]);                        \
    }                                                                                                                    \
    i++;
        GDFWR_COPIED(GDFWR_WRITE)
#undef GDFWR_WRITE
        size_t k = 0;
#define GDFWR_WRITE(F)                                                  \
    if constexpr (requires(GameObject* o) { p->F = o; }) {               \
        if (s.slopesHas[k]) p->F = s.slopes[k];                          \
    }                                                                    \
    k++;
        GDFWR_SLOPES(GDFWR_WRITE)
#undef GDFWR_WRITE
        if constexpr (requires { p->m_objectRect.size.width; p->m_objectRect.origin.x; }) {
            if (s.hasRect) {
                p->m_objectRect.origin.x = s.rect[0];
                p->m_objectRect.origin.y = s.rect[1];
                p->m_objectRect.size.width = s.rect[2];
                p->m_objectRect.size.height = s.rect[3];
            }
        }
    }(player);
}

std::string line(char const* who, char const* name, double was, double is) {
    char b[220];
    std::snprintf(b, sizeof b, "%s %s: baseline %.9g, this run %.9g", who, name, was, is);
    return b;
}

}  // namespace

TickState readTickState(PlayLayer* pl) {
    TickState s;
    if (!pl) return s;
    s.valid = true;
    s.dual = pl->m_gameState.m_isDualMode;
    s.timeWarp = pl->m_gameState.m_timeWarp;
    s.p[0] = readPlayer(pl->m_player1);
    s.p[1] = readPlayer(pl->m_player2);   // also while dual mode is off: a dual portal later in the level starts from this object
    return s;
}

void writeTickState(PlayLayer* pl, TickState const& s) {
    if (!pl || !s.valid) return;
    writePlayer(pl->m_player1, s.p[0]);
    writePlayer(pl->m_player2, s.p[1]);
}

std::vector<std::string> tickStateDifferences(TickState const& a, TickState const& b) {
    std::vector<std::string> out;
    if (!a.valid || !b.valid) return out;
    if (a.dual != b.dual) out.push_back(line("level", "dual mode", a.dual, b.dual));
    if (a.timeWarp != b.timeWarp) out.push_back(line("level", "m_timeWarp", a.timeWarp, b.timeWarp));
    for (int n = 0; n < 2; n++) {
        auto const& p = a.p[n];
        auto const& q = b.p[n];
        char const* who = n ? "player 2" : "player 1";
        if (n == 1 && !a.dual && !b.dual) continue;   // not in play
        if (p.present != q.present) { out.push_back(line(who, "present", p.present, q.present)); continue; }
        if (!p.present) continue;
        for (size_t i = 0; i < p.copied.size() && i < q.copied.size(); i++)
            if (p.copiedHas[i] && p.copied[i] != q.copied[i]) out.push_back(line(who, kCopied[i], p.copied[i], q.copied[i]));
        for (size_t i = 0; i < p.slopes.size() && i < q.slopes.size(); i++)
            if (p.slopes[i] != q.slopes[i]) {
                char s[220];
                std::snprintf(s, sizeof s, "%s %s: baseline %p, this run %p", who, kSlopes[i], static_cast<void*>(p.slopes[i]), static_cast<void*>(q.slopes[i]));
                out.push_back(s);
            }
        if (p.rotation != q.rotation) out.push_back(line(who, "rotation", p.rotation, q.rotation));
        for (int i = 0; i < 4; i++)
            if (p.hasRect && p.rect[i] != q.rect[i]) out.push_back(line(who, kRect[i], p.rect[i], q.rect[i]));
        for (size_t i = 0; i < p.watched.size() && i < q.watched.size(); i++)
            if (p.watched[i] != q.watched[i]) out.push_back(line(who, kWatched[i], p.watched[i], q.watched[i]));
    }
    return out;
}

std::string tickStateMissing(TickState const& s) {
    std::string out;
    auto add = [&](char const* n) { out += (out.empty() ? "" : ", ") + std::string(n); };
    auto const& p = s.p[0];
    if (!p.present) return out;
    for (size_t i = 0; i < p.copiedHas.size(); i++) if (!p.copiedHas[i]) add(kCopied[i]);
    for (size_t i = 0; i < p.slopesHas.size(); i++) if (!p.slopesHas[i]) add(kSlopes[i]);
    if (!p.hasRect) add("m_objectRect");
    return out;
}

#undef GDFWR_COPIED
#undef GDFWR_SLOPES
#undef GDFWR_WATCHED

}  // namespace gdfwr::game
