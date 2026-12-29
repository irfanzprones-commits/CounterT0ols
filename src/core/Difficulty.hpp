// v0.5.5: Cumulative Difficulty Percentage (A%) - how much of the level's total difficulty is behind the player at a tick. Pure C++23.
// Every input with a measured window W weighs 1 / W^p (tight windows weigh more); windows above the cap ("25+") weigh nothing. A% at tick t is the
// weight of the inputs at ticks <= t, as a share of the total weight. It adds no measurement: the rated inputs are exactly the ones the counters on the
// left count, with the number their ring shows (for a time warp that is real time in frames; "N+" counts as N).
#pragma once
#include <string>
#include <vector>

#include "Metrics.hpp"
#include "analysis/ResultIO.hpp"

namespace gdfwr {

inline constexpr double kDifficultyExponentDefault = 1.5;
inline constexpr int kDifficultyMaxWindowDefault = kRingMaxWindow;   // 24: the last window that is not "25+"

struct DifficultyRules {
    double exponent = kDifficultyExponentDefault;   // p: 1.0 linear, 1.5 balanced, 2.0 strict
    int maxWindow = kDifficultyMaxWindowDefault;    // the largest window that still has a weight
    SpamRules spam{};   // v0.5.8: the same spam rule as the rings, so A% and the exported weights agree with what is shown
    int frameCap = kRingMaxWindow;   // v0.5.11, "max-frame-window": nothing wider than this weighs anything, whatever maxWindow says
};

// 1 / window^p for 1 <= window <= maxWindow, otherwise 0.
double difficultyWeight(int window, const DifficultyRules& rules);
// The weight of one action of the replay: 0 unless the action is counted (no number, release-insensitive and dead clicks weigh nothing).
double difficultyWeight(const ReplayRing& ring, const DifficultyRules& rules);

// Prefix sums over the inputs, sorted by tick. Building is O(N log N), a lookup O(log N).
class DifficultyCurve {
public:
    struct Point { int tick = 0; double weight = 0; };
    DifficultyCurve() = default;
    explicit DifficultyCurve(std::vector<Point> points);
    DifficultyCurve(const std::vector<ReplayRing>& rings, const DifficultyRules& rules);

    double total() const { return m_sum.empty() ? 0.0 : m_sum.back(); }
    int ratedInputs() const { return m_rated; }
    double cleared(int tick) const;                 // weight of the inputs with tick <= `tick`
    // 0..100. 0 when nothing is rated. `completed` (the level is finished) gives exactly 100 when something is rated.
    double percent(int tick, bool completed = false) const;

private:
    std::vector<int> m_ticks;
    std::vector<double> m_sum;   // m_sum[i] = weight of the inputs 0..i
    int m_rated = 0;
};

// "0.00%" ... "100.00%". Cut to two decimals, never rounded up: "100.00%" appears only when nothing is left.
std::string difficultyText(double percent);

// The weight and A% of every input of the file's measurement, for the JSON / CSV export. Indexed like the inputs of the result (= the actions of the final run).
// All zero when the file has no usable numbers (no analysis, stale, not verified).
fw::ExportDifficulty exportDifficulty(const GdfwrFile& f, const DifficultyRules& rules);

}  // namespace gdfwr
