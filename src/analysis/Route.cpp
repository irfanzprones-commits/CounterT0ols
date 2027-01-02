#include "Route.hpp"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <map>
#include <optional>
#include <set>

#include "core/Util.hpp"

namespace gdfwr::fw {

uint64_t routeHash(const Route& r) {
    uint64_t h = 1469598103934665603ull;
    for (const auto& e : r) {
        h = gdfwr::hashPod(h, e.player);
        h = gdfwr::hashPod(h, e.kind);
        h = gdfwr::hashPod(h, e.value);
        h = gdfwr::hashPod(h, e.object);
    }
    return gdfwr::hashPod(h, uint64_t(r.size()));
}

RouteDiff compareRoutes(const Route& base, const Route& trial, RouteCheck mode, int mustHaveTick) {
    RouteDiff d;
    const size_t common = std::min(base.size(), trial.size());
    for (size_t i = 0; i < common; i++) {
        if (!base[i].sameAs(trial[i])) { d.equal = false; d.index = i; d.expected = base[i]; d.got = trial[i]; return d; }
    }
    if (trial.size() > base.size()) { d.equal = false; d.index = base.size(); d.extra = true; d.got = trial[base.size()]; return d; }
    size_t need = 0;   // how many baseline events the trial has to have
    if (mode == RouteCheck::Complete) need = base.size();
    else if (mustHaveTick >= 0) {
        for (size_t i = 0; i < base.size(); i++) if (base[i].tick >= 0 && base[i].tick <= mustHaveTick) need = i + 1;
    }
    if (trial.size() < need) { d.equal = false; d.index = trial.size(); d.missing = true; d.expected = base[trial.size()]; return d; }
    return d;
}

Route objectEvents(const Route& r) {
    Route out;
    for (const auto& e : r) if (!isStateKind(e.kind)) out.push_back(e);
    return out;
}

StateDiff compareSettledState(const Route& base, const Route& trial, int checkpointTick) {
    using Key = std::pair<uint8_t, uint16_t>;
    const long long cp = checkpointTick < 0 ? (long long)INT_MAX : (long long)checkpointTick;
    const long long from = checkpointTick < 0 ? cp : cp - kRouteSettleSlack;
    const long long to = checkpointTick < 0 ? cp : cp + kRouteSettleSlack;
    // the value of a kind before its first transition, where it is known
    auto initial = [](uint16_t kind) -> std::optional<int32_t> {
        if (kind == RouteKind::Gravity || kind == RouteKind::Direction || kind == RouteKind::Mirror || kind == RouteKind::Dual) return 0;
        if (kind == RouteKind::TimeWarp) return 1000;
        return std::nullopt;
    };
    std::map<Key, int32_t> now, at, before;                     // trial at its end; baseline at the checkpoint; baseline at the start of the slack
    std::map<Key, std::vector<int32_t>> inSlack;                   // baseline values set inside the slack
    std::set<Key> keys;
    for (const auto& e : trial) if (isStateKind(e.kind)) { now[{e.player, e.kind}] = e.value; keys.insert({e.player, e.kind}); }
    for (const auto& e : base) {
        if (!isStateKind(e.kind) || (long long)e.tick > to) continue;
        const Key k{e.player, e.kind};
        keys.insert(k);
        if ((long long)e.tick <= cp) at[k] = e.value;
        if ((long long)e.tick <= from) before[k] = e.value;
        else inSlack[k].push_back(e.value);
    }
    auto valueIn = [&](const std::map<Key, int32_t>& m, const Key& k) -> std::optional<int32_t> {
        const auto it = m.find(k);
        return it != m.end() ? std::optional<int32_t>(it->second) : initial(k.second);
    };
    // dual mode that the trial has left again: the second player's values are stale
    const auto dual = now.find({uint8_t(0), RouteKind::Dual});
    const bool p2Gone = dual != now.end() && dual->second == 0;
    StateDiff d;
    for (const Key& k : keys) {
        if (k.first == 1 && p2Gone) continue;
        const auto got = valueIn(now, k);
        if (got == valueIn(before, k)) continue;
        const auto n = inSlack.find(k);
        if (got && n != inSlack.end() && std::find(n->second.begin(), n->second.end(), *got) != n->second.end()) continue;
        const auto expected = valueIn(at, k);
        d.equal = false;
        d.player = k.first;
        d.kind = k.second;
        d.haveExpected = expected.has_value();
        d.haveGot = got.has_value();
        d.expected = expected.value_or(0);
        d.got = got.value_or(0);
        return d;
    }
    return d;
}

std::vector<int> modesOfInputs(const std::vector<InputEvent>& inputs, const Route& route) {
    std::vector<int> out(inputs.size(), kModeUnknown);
    for (size_t i = 0; i < inputs.size(); i++) {
        for (const auto& e : route) {
            if (e.kind != RouteKind::Mode || e.player != inputs[i].player) continue;
            if (e.tick >= inputs[i].tick) continue;          // at or after the input: the input was applied before it
            out[i] = e.value;                                // the route is in the order things happened: the last one that counts wins
        }
    }
    return out;
}

static const char* kindName(uint16_t k) {
    switch (k) {
        case RouteKind::Mode: return "mode";
        case RouteKind::Gravity: return "gravity";
        case RouteKind::Direction: return "direction";
        case RouteKind::Mirror: return "mirror";
        case RouteKind::Speed: return "speed";
        case RouteKind::Dual: return "dual";
        case RouteKind::TimeWarp: return "timewarp";
        case RouteKind::Orb: return "orb";
        case RouteKind::Pad: return "pad";
        case RouteKind::Portal: return "portal";
        case RouteKind::Teleport: return "teleport";
        case RouteKind::Trigger: return "trigger";
    }
    return "event";
}

std::string describeRouteEvent(const RouteEvent& e) {
    char b[120];
    if (e.object) std::snprintf(b, sizeof b, "P%d %s %d (object %u)", e.player + 1, kindName(e.kind), e.value, e.object);
    else std::snprintf(b, sizeof b, "P%d %s %d", e.player + 1, kindName(e.kind), e.value);
    return b;
}

std::string describeStateDiff(const StateDiff& d) {
    if (d.equal) return "same state";
    const std::string expected = d.haveExpected ? std::to_string(d.expected) : std::string("unchanged");
    const std::string got = d.haveGot ? std::to_string(d.got) : std::string("unchanged");
    char b[160];
    std::snprintf(b, sizeof b, "P%d %s: the baseline has %s, the trial has %s", d.player + 1, kindName(d.kind), expected.c_str(), got.c_str());
    return b;
}

std::string describeRouteDiff(const RouteDiff& d) {
    if (d.equal) return "same route";
    char b[320];
    if (d.missing) std::snprintf(b, sizeof b, "route event #%zu is missing: the baseline has %s%s", d.index + 1, describeRouteEvent(d.expected).c_str(),
                                 d.expected.tick >= 0 ? (" at tick " + std::to_string(d.expected.tick)).c_str() : "");
    else if (d.extra) std::snprintf(b, sizeof b, "route event #%zu is extra: the trial has %s, the baseline has no more events", d.index + 1, describeRouteEvent(d.got).c_str());
    else std::snprintf(b, sizeof b, "route event #%zu differs: the baseline has %s, the trial has %s", d.index + 1, describeRouteEvent(d.expected).c_str(), describeRouteEvent(d.got).c_str());
    return b;
}

}  // namespace gdfwr::fw
