#include "Difficulty.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gdfwr {

double difficultyWeight(int window, const DifficultyRules& rules) {
    if (window < 1 || window > rules.maxWindow) return 0.0;
    const double p = std::isfinite(rules.exponent) ? std::max(0.0, rules.exponent) : kDifficultyExponentDefault;
    return 1.0 / std::pow(double(window), p);
}

double difficultyWeight(const ReplayRing& ring, const DifficultyRules& rules) {
    return ringLook(ring).counted && ring.window <= ring.maxWindow ? difficultyWeight(ring.window, rules) : 0.0;
}

DifficultyCurve::DifficultyCurve(std::vector<Point> points) {
    std::stable_sort(points.begin(), points.end(), [](const Point& a, const Point& b) { return a.tick < b.tick; });
    m_ticks.reserve(points.size());
    m_sum.reserve(points.size());
    double sum = 0;
    for (const Point& p : points) {
        if (p.weight > 0) { sum += p.weight; m_rated++; }
        m_ticks.push_back(p.tick);
        m_sum.push_back(sum);
    }
}

DifficultyCurve::DifficultyCurve(const std::vector<ReplayRing>& rings, const DifficultyRules& rules) {
    std::vector<Point> points;
    points.reserve(rings.size());
    for (const ReplayRing& r : rings) points.push_back({r.tick, difficultyWeight(r, rules)});
    *this = DifficultyCurve(std::move(points));
}

double DifficultyCurve::cleared(int tick) const {
    const auto it = std::upper_bound(m_ticks.begin(), m_ticks.end(), tick);
    if (it == m_ticks.begin()) return 0.0;
    return m_sum[size_t(it - m_ticks.begin()) - 1];
}

double DifficultyCurve::percent(int tick, bool completed) const {
    const double all = total();
    if (!(all > 0.0)) return 0.0;
    if (completed) return 100.0;
    return std::clamp(cleared(tick) / all * 100.0, 0.0, 100.0);
}

std::string difficultyText(double percent) {
    if (!(percent > 0.0)) percent = 0.0;   // also NaN
    double shown = 100.0;
    // the 1e-7 takes back the error of the division (49.999999999 is 50); below 100 the text stops at 99.99
    if (percent < 100.0) shown = std::min(99.99, std::floor(percent * 100.0 + 1e-7) / 100.0);
    char b[32];
    std::snprintf(b, sizeof b, "%.2f%%", shown);
    return b;
}

fw::ExportDifficulty exportDifficulty(const GdfwrFile& f, const DifficultyRules& rules) {
    fw::ExportDifficulty out;
    out.exponent = rules.exponent;
    const ReplayPlan plan = buildReplayPlan(f, rules.spam, rules.frameCap);   // one ring per action of the final run, in order: the same indices as the inputs of the result
    out.maxWindow = std::min(rules.maxWindow, plan.maxWindow);
    if (!plan.ok) return out;
    const DifficultyCurve curve(plan.rings, rules);
    out.totalWeight = curve.total();
    out.ratedInputs = curve.ratedInputs();
    out.weight.reserve(plan.rings.size());
    out.cumulativePct.reserve(plan.rings.size());
    for (const ReplayRing& r : plan.rings) {
        out.weight.push_back(difficultyWeight(r, rules));
        out.cumulativePct.push_back(curve.percent(r.tick));
    }
    return out;
}

}  // namespace gdfwr
