#include "Metrics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <map>

#include "Session.hpp"
#include "analysis/TimeWarp.hpp"

namespace gdfwr {

ReplayBucket replayBucket(int w) {
    if (w <= 1) return ReplayBucket::W1;
    if (w == 2) return ReplayBucket::W2;
    if (w == 3) return ReplayBucket::W3;
    if (w == 4) return ReplayBucket::W4;
    if (w <= 6) return ReplayBucket::W5_6;
    if (w <= 8) return ReplayBucket::W7_8;
    if (w <= 12) return ReplayBucket::W9_12;
    if (w <= 24) return ReplayBucket::W13_24;
    return ReplayBucket::W25P;
}
int parseMaxFrameWindow(std::string_view text) { return text == "3" ? 3 : text == "8" ? 8 : text == "12" ? 12 : kRingMaxWindow; }
bool replayBucketShown(ReplayBucket b, int maxWindow) {
    static constexpr int lowest[] = {25, 13, 9, 7, 5, 4, 3, 2, 1};   // HUD order, like the labels
    return maxWindow >= kRingMaxWindow || lowest[int(b)] <= maxWindow;
}
int replayMaxWindow(const GdfwrFile& f, int preset) {
    if (!f.fw || f.fw->header.options.maxWindow >= preset) return preset;
    const bool stoppedEarly = std::any_of(f.fw->records.begin(), f.fw->records.end(), [](const fw::WindowRecord& r) { return r.freeSkipped(); });
    return stoppedEarly ? f.fw->header.options.maxWindow : preset;
}
const char* replayBucketLabel(ReplayBucket b) {
    static const char* n[] = {"25+", "13-24", "9-12", "7-8", "5-6", "4", "3", "2", "1"};
    return n[int(b)];
}
uint32_t replayBucketColor(ReplayBucket b) {
    // v0.5.7: sampled from the owner's screenshot, 25+ first.
    static const uint32_t c[] = {0xC696FD, 0x8784FA, 0x70BEFB, 0x89F6F4, 0x87F08C, 0xFBFD79, 0xFABB5A, 0xFD5E5B, 0xFD4E58};
    return c[int(b)];
}

uint32_t counterGlowColor(uint32_t colour, float strength) {
    const float t = std::clamp(strength, 0.f, 1.f) * kCounterGlowWhite;
    uint32_t out = 0;
    for (int shift : {16, 8, 0}) {
        const float v = float(colour >> shift & 255);
        out |= uint32_t(v + (255.f - v) * t + 0.5f) << shift;
    }
    return out;
}

std::pair<std::string, std::string> timeWarpText(double frames) {
    if (!(frames > 0.0)) return {};
    char ms[32], hz[32];
    std::snprintf(ms, sizeof ms, "%.2fms", frames * 1000.0 / kTps);
    std::snprintf(hz, sizeof hz, "%.0fHz", kTps / frames);
    return {ms, hz};
}

uint32_t windowColor(double ticks) {
    struct Stop { double ticks; int r, g, b; };
    // Two stops with the same colour make a solid bracket.
    static constexpr Stop stops[] = {
        {0, 130, 0, 0},      {1, 255, 0, 0},       {2, 255, 128, 0},     {3, 255, 255, 0},    {4, 0, 200, 255},
        {5, 0, 255, 0},      {6, 0, 255, 0},       {7, 0, 100, 255},     {8, 0, 100, 255},    {9, 110, 120, 255},
        {12, 110, 120, 255}, {13, 170, 80, 255},   {24, 170, 80, 255},   {25, 255, 80, 200},
    };
    auto pack = [](int r, int g, int b) { return uint32_t(r) << 16 | uint32_t(g) << 8 | uint32_t(b); };
    const Stop& first = stops[0];
    const Stop& last = stops[std::size(stops) - 1];
    if (!(ticks > first.ticks)) return pack(first.r, first.g, first.b);   // also NaN
    if (ticks >= last.ticks) return pack(last.r, last.g, last.b);
    size_t i = 1;
    while (stops[i].ticks < ticks) i++;
    const Stop& a = stops[i - 1];
    const Stop& b = stops[i];
    const double t = (ticks - a.ticks) / (b.ticks - a.ticks);
    auto mix = [t](int from, int to) { return int(std::lround(from + (to - from) * t)); };
    return pack(mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b));
}

namespace {
// v0.5.11: below 24 a window over the cap is stored as cap + 1. It is wider than every counted window, so a median may use it (the median of the capped numbers
// is the capped median). Leaving it out would pull a section's number down towards its tight inputs.
bool overLowCap(const ReplayRing& r) { return r.maxWindow < kRingMaxWindow && r.window > r.maxWindow; }
double lowerMedian(std::vector<double> v) {   // of an even count: the smaller of the two middle values
    std::sort(v.begin(), v.end());
    return v[(v.size() - 1) / 2];
}

// v0.5.9-alpha.4. A rhythm can stay the same while the corridor changes (a portal, other spikes), so a rhythm section is also cut where the LEVEL of its windows
// changes and stays changed. [a, b) are positions in the player's rhythm `at`. Returns the position of the best cut, or a when there is none. A cut needs at least
// `least` inputs on each side, medians at least 2.5 frames and a quarter apart, and 9 in 10 windows of each side on their own side of the middle: windows that only
// alternate or scatter are never cut.
size_t levelCut(const std::vector<ReplayRing>& rings, const std::vector<size_t>& at, size_t a, size_t b, size_t least) {
    size_t best = a;
    double bestWrong = 1.0, bestStep = 0.0;
    for (size_t cut = a + least; cut + least <= b; cut++) {
        std::vector<double> side[2];
        for (size_t k = a; k < b; k++) {
            const ReplayRing& r = rings[at[k]];
            if (r.known && (!r.plus || overLowCap(r))) side[k >= cut].push_back(ringFrames(r));
        }
        if (side[0].size() < 3 || side[1].size() < 3) continue;
        const double m0 = lowerMedian(side[0]), m1 = lowerMedian(side[1]), step = std::abs(m1 - m0);
        if (step < std::max(2.5, std::max(m0, m1) / 4.0)) continue;
        const double middle = (m0 + m1) / 2.0;
        size_t wrong[2] = {0, 0};
        for (int i = 0; i < 2; i++)
            for (double v : side[i]) wrong[i] += (v > middle) != ((i ? m1 : m0) > middle);
        if (wrong[0] * 10 > side[0].size() || wrong[1] * 10 > side[1].size()) continue;
        const double share = double(wrong[0] + wrong[1]) / double(side[0].size() + side[1].size());
        if (share < bestWrong || (share == bestWrong && step > bestStep)) { best = cut; bestWrong = share; bestStep = step; }
    }
    return best;
}
}  // namespace

std::vector<SpamSection> applySpamRule(std::vector<ReplayRing>& rings, const SpamRules& rules) {
    std::vector<SpamSection> out;
    if (!rules.on || rules.maxGap < 1) return out;
    for (int player = 0; player < 2; player++) {
        // the rhythm of this player. The release of a tap does nothing, so a tap click counts from press to press (two "gaps" of half that length).
        std::vector<size_t> at;
        for (size_t i = 0; i < rings.size(); i++)
            if ((rings[i].player & 1) == player && !rings[i].tapRelease && !rings[i].zeroTick) at.push_back(i);
        if (at.size() < 2) continue;
        std::vector<double> gap(at.size() - 1);
        for (size_t k = 0; k + 1 < at.size(); k++) {
            const bool tapClick = at[k] + 1 < rings.size() && std::any_of(rings.begin() + long(at[k]) + 1, rings.begin() + long(at[k + 1]),
                                                                          [&](const ReplayRing& r) { return (r.player & 1) == player && r.tapRelease; });
            gap[k] = double(rings[at[k + 1]].tick - rings[at[k]].tick) / (tapClick ? 2.0 : 1.0);
        }
        // input k is rapid when the swing it starts (to the next input) is short: that swing is what its window is made of
        for (size_t first = 0; first < gap.size();) {
            if (gap[first] > rules.maxGap) { first++; continue; }
            size_t end = first;
            while (end < gap.size() && gap[end] <= rules.maxGap) end++;
            // The rhythm inside the run: two swings together (up + down), so that a slanted corridor with long and short swings stays one section.
            // A change of rhythm starts a new section.
            auto pairAt = [&](size_t k) { return k + 1 < end ? gap[k] + gap[k + 1] : k > first ? gap[k - 1] + gap[k] : 2 * gap[k]; };
            for (size_t a = first; a < end;) {
                std::vector<double> period{pairAt(a)};
                size_t b = a + 1;
                for (; b < end; b++) {
                    const double usual = lowerMedian(period), slack = std::max(6.0, usual / 3.0);
                    if (std::abs(pairAt(b) - usual) <= slack) period.push_back(pairAt(b));
                    else if (b > a + 1 && std::abs(gap[b - 1] + gap[b] - usual) <= slack) period.push_back(gap[b - 1] + gap[b]);   // the last swing before a change
                    else break;
                }
                // one rhythm, but the windows may sit on different levels: each level is a section of its own
                std::vector<std::pair<size_t, size_t>> parts, todo{{a, b}};
                while (!todo.empty()) {
                    const auto [from, to] = todo.back();
                    todo.pop_back();
                    const size_t cut = levelCut(rings, at, from, to, size_t(std::max(3, rules.minInputs)));
                    if (cut == from) parts.push_back({from, to});
                    else { todo.push_back({from, cut}); todo.push_back({cut, to}); }
                }
                for (const auto& [a, b] : parts) if (int(b - a) >= std::max(2, rules.minInputs)) {
                    std::vector<double> exact, known;
                    for (size_t k = a; k < b; k++) {
                        const ReplayRing& r = rings[at[k]];
                        if (!r.known) continue;
                        known.push_back(ringFrames(r));
                        if (!r.plus || overLowCap(r)) exact.push_back(ringFrames(r));
                    }
                    // enough exact windows: their median. A very fast spam can have none (each window stops at its neighbour): then it is "at least".
                    const bool bound = exact.size() < 3;
                    const std::vector<double>& from = bound ? known : exact;
                    if (from.size() >= 3) {
                        const double median = lowerMedian(from);
                        const bool capped = rules.maxWindow > 0 && median > rules.maxWindow;
                        const int cap = rings[at[a]].maxWindow;
                        const bool overCap = cap < kRingMaxWindow && median > cap;   // the section itself is over the cap
                        SpamSection s;
                        s.player = uint8_t(player);
                        s.value = capped ? double(rules.maxWindow) : median;
                        s.lowerBound = (bound && !capped) || overCap;
                        s.firstTick = rings[at[a]].tick;
                        s.lastTick = rings[at[b - 1]].tick;
                        s.lo = *std::min_element(known.begin(), known.end());
                        s.hi = *std::max_element(known.begin(), known.end());
                        for (size_t k = a; k < b; k++) {
                            ReplayRing& r = rings[at[k]];
                            if (!r.known) continue;   // dead, unstable, not analysed: stays as it is
                            if (r.plus && !overLowCap(r) && !bound && ringFrames(r) > median) continue;   // "at least 20" must not turn into 5
                            const bool decimal = s.value != std::floor(s.value) || r.frames > 0;
                            r.window = std::clamp(decimal ? fw::framesClass(s.value) : int(s.value), 1, 99);
                            r.width = s.value;
                            r.frames = decimal ? s.value : 0;
                            r.plus = s.lowerBound;
                            r.bucket = replayBucket(r.window);
                            r.spam = true;
                            s.inputs++;
                        }
                        out.push_back(s);
                    }
                }
                a = b;
            }
            first = end;
        }
    }
    std::sort(out.begin(), out.end(), [](const SpamSection& x, const SpamSection& y) { return x.firstTick < y.firstTick; });
    return out;
}

ReplayPlan buildReplayPlan(const GdfwrFile& f, const SpamRules& spam, int maxFrameWindow) {
    ReplayPlan p;
    p.maxWindow = replayMaxWindow(f, maxFrameWindow);
    if (!f.macro.finalRun.exists || finalRunEvents(f.macro).empty()) { p.reason = "There is no macro to replay."; return p; }
    if (!f.analysis) p.note = "No analysis yet: the replay shows the macro only. Run Analyze for the window numbers.";
    else if (f.header.verify == VerifyStatus::Failed) p.note = "The file failed verification: the replay shows the macro only.";
    p.numbers = p.note.empty();
    // 0.5.14: a window is matched with its input by the TICK it was measured at, not by the click's number: a stored result stays usable after an edit, and a
    // moved or removed click must not hand its numbers (or its neighbours') to another one.
    std::map<std::pair<int, int>, const ClickResult*> byPress, byRelease;
    if (p.numbers)
        for (const auto& c : f.analysis->clicks) {
            byPress[{c.player, c.press}] = &c;
            if (c.release >= 0) byRelease[{c.player, c.release}] = &c;
        }
    for (const auto& e : finalRunEvents(f.macro)) {
        ReplayRing r;
        r.tick = e.editedTick;
        r.player = e.player;
        r.press = e.type == EventType::Press;
        r.maxWindow = p.maxWindow;
        const auto& index = r.press ? byPress : byRelease;
        const auto it = index.find({e.player, e.editedTick});
        if (it != index.end()) {
            const ClickResult& c = *it->second;
            const WindowResult& w = r.press ? c.in : c.out;
            // v0.4.14: NotAnalysed is a flag of the whole CLICK (one of its two windows has no result). It is not tested here: `!w.analysed` says it for this edge alone, so a
            // finished press keeps its number when a save point stopped the analysis before (or during) its release.
            // not a number to show: unreliable / random / unstable / not analysed / raw window unresolved, or no measurement at all
            bool bad = (c.flags & (ClickFlag::Unreliable | ClickFlag::Random | ClickFlag::Unstable | ClickFlag::RawUnresolved)) || !w.analysed || w.na;
            r.tapRelease = !r.press && w.notMeasured;
            if (c.flags & ClickFlag::Dead) { r.insensitive = true; bad = true; }   // measured: removing this click changes nothing (not a window to count)
            else if (w.notMeasured) r.insensitive = true;                          // the release of a tap: not measured, so not shown, not heard, not counted
            else if (!bad && w.releaseInsensitive) r.insensitive = true;   // measured: this release never mattered (not a window to count)
            else if (!bad) {
                r.known = true;
                r.plus = w.lowerBound();
                r.window = std::clamp(w.framesClass(), 1, 99);
                r.width = std::max(0.0, w.widthMid());   // no floor at 1; whole-tick runs: widthMid() == window()
                if (w.warped()) {
                    r.frames = w.rtFrames;
                    r.ticks = w.window();
                    r.width = w.rtFrames;                // the precision readout is about real time, also below one frame
                }
                if (p.maxWindow < kRingMaxWindow && r.window > p.maxWindow) {   // v0.5.11: over the cap = "4+", "9+" or "13+"
                    r.window = p.maxWindow + 1;
                    r.plus = true;
                    r.width = r.window;
                    r.frames = 0;
                    r.ticks = 0;
                }
                r.bucket = replayBucket(r.window);
            }
        }
        p.rings.push_back(r);
    }
    // A zero-tick press+release that the analysis left out (analysis/ZeroTick.hpp) gets no ring of its own. Without this its release would take the numbers of a
    // real release on the same tick. One ring per event stays: the ring's index is the input's index.
    if (p.numbers) {
        size_t open[2] = {};
        bool isOpen[2] = {};
        for (size_t i = 0; i < p.rings.size(); i++) {
            const int pl = p.rings[i].player != 0;
            if (p.rings[i].press) { open[pl] = i; isOpen[pl] = true; continue; }
            if (isOpen[pl] && p.rings[open[pl]].tick == p.rings[i].tick) {
                const auto it = byPress.find({p.rings[i].player, p.rings[i].tick});
                if (it == byPress.end() || it->second->release != p.rings[i].tick) {
                    for (ReplayRing* ring : {&p.rings[open[pl]], &p.rings[i]}) {
                        ReplayRing blank;
                        blank.tick = ring->tick; blank.player = ring->player; blank.press = ring->press; blank.maxWindow = ring->maxWindow;
                        blank.insensitive = true;
                        blank.zeroTick = true;
                        *ring = blank;
                    }
                }
            }
            isOpen[pl] = false;
        }
    }
    p.spam = applySpamRule(p.rings, spam);
    p.ok = true;
    return p;
}

double rawPrecision24h(const std::vector<int>& windows, int levelTicks) {
    return rawPrecision24h(std::vector<double>(windows.begin(), windows.end()), levelTicks);
}
double rawPrecision24h(const std::vector<double>& windows, int levelTicks) {
    PrecisionMeter m;
    for (double n : windows) m.add(n);
    return m.value(levelTicks);
}

void PrecisionMeter::add(double width) {
    if (!(width > 0.0)) return;   // erf(0) = 0: one zero width would pin the readout at its upper limit
    auto it = std::lower_bound(m_widths.begin(), m_widths.end(), width, [](const std::pair<double, int>& e, double w) { return e.first < w; });
    if (it != m_widths.end() && it->first == width) it->second++;
    else m_widths.insert(it, {width, 1});
}

double PrecisionMeter::value(int levelTicks) const {
    if (m_widths.empty() || levelTicks <= 0) return 0;
    const double attempt = double(levelTicks) / kTps;       // seconds per attempt (assumption: a full run)
    const double target = std::min(1.0, attempt / 86400.0); // P(L*) so that attempt / P = 24 h
    const double goal = std::log(target);
    auto reaches = [&](double L) {                          // log P(L) >= goal
        double s = 0;
        for (auto const& [n, count] : m_widths) {
            double z = 0.5 * (n / kTps) * L;                // s_i / sigma with sigma = 1 / L
            double p = std::erf(z / std::sqrt(2.0));
            s += count * std::log(std::max(p, 1e-300));
            if (s < goal) return false;                     // every further term is <= 0
        }
        return true;
    };
    double lo = 1e-3, hi = 1e6;
    if (!reaches(hi)) return hi;
    // about 45 halvings; the number is shown with two decimals
    for (int i = 0; i < 100 && hi - lo > hi * 1e-12; i++) {
        double mid = std::sqrt(lo * hi);
        (reaches(mid) ? hi : lo) = mid;
    }
    return hi;
}

std::string formatPrecision(double v) {
    char b[48];
    std::snprintf(b, sizeof b, "%.2f", v);
    return b;
}

// A ring is fully visible for `hold` seconds, then fades out linearly over `fade` seconds (v0.3.0: no scale animation, no sudden removal).
float ringOpacity(float age, float hold, float fade) {
    if (age < 0.f) age = 0.f;
    if (age <= hold) return 1.f;
    if (fade <= 0.f) return 0.f;
    float a = 1.f - (age - hold) / fade;
    return a > 0.f ? a : 0.f;
}

RingLook ringLook(const ReplayRing& r) {
    RingLook look;
    if (r.known) look.counted = look.visible = look.sound = true;
    else if (!r.insensitive) look.visible = true;  // grey "?"; release-insensitive "any" is invisible and silent
    if (r.known && r.window > r.maxWindow) {
        look.visible = look.sound = false;                       // v0.4.6: over the cap: no ring
        if (r.maxWindow < kRingMaxWindow) look.counted = false;  // v0.5.11: no counter line either, and not part of the precision readout
    }
    return look;
}

double ringFrames(const ReplayRing& r) {
    if (!r.known) return 0.0;
    if (r.frames > 0) return r.frames;
    return r.window <= 1 && belowOneTick(r.width) ? r.width : double(r.window);
}

std::string ringLabel(const ReplayRing& r) {
    // A decimal for a time-warped window and for a width under one tick; a whole number otherwise.
    const bool underOne = r.window <= 1 && belowOneTick(r.width);
    if (r.known) return (r.frames > 0 ? fw::framesText(r.frames) : underOne ? fw::framesText(r.width) : std::to_string(r.window)) + (r.plus ? "+" : "");
    return r.insensitive ? "-" : "?";
}

int defaultRingPitchPercent(ReplayBucket b) {
    // HUD order: 25+, 13-24, 9-12, 7-8, 5-6, 4, 3, 2, 1.
    static constexpr int pitches[] = {200, 180, 160, 140, 120, 100, 80, 60, 40};
    return pitches[std::clamp(int(b), 0, kReplayBucketCount - 1)];
}
int clampPitchPercent(int percent) { return std::clamp(percent, kPitchMinPercent, kPitchMaxPercent); }
float pitchSpeed(int percent) { return float(clampPitchPercent(percent)) / 100.f; }
std::string ringPitchKey(ReplayBucket b) { return "pitch-pct-" + std::to_string(std::clamp(int(b), 0, kReplayBucketCount - 1)); }

}  // namespace gdfwr
