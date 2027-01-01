// Replay buckets, rings and the precision readout (Part 9).
#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Model.hpp"

namespace gdfwr {

// v2: ONE bucket scheme for the replay HUD and the analysis counters (Appendix A item 1): 1, 2, 3, 4, 5-6, 7-8, 9-12, 13-24, 25+.
enum class ReplayBucket : uint8_t { W25P = 0, W13_24, W9_12, W7_8, W5_6, W4, W3, W2, W1 };  // HUD order, top to bottom (9.4)
inline constexpr int kReplayBucketCount = 9;
ReplayBucket replayBucket(int window);
const char* replayBucketLabel(ReplayBucket b);         // "9-12" ... "1" (the lowest bucket is just "1", 9.8)
uint32_t replayBucketColor(ReplayBucket b);            // 0xRRGGBB from 9.6

// v0.5.11, MAX FRAME WINDOW (setting "max-frame-window": 24, 12, 8 or 3). A window wider than this is not measured further, gets no ring and no difficulty weight.
// kRingMaxWindow is the default and the largest choice; the cap in force travels with each replay plan and ring.
inline constexpr int kRingMaxWindow = 24;
// The setting's text as a number. Anything but "12", "8" and "3" is the default.
int parseMaxFrameWindow(std::string_view text);
// Is the counter line of this bucket on the replay HUD? Under 24 every line is (25+ too); below that only the lines that can hold a window up to the cap.
bool replayBucketShown(ReplayBucket b, int maxWindow);

// The colour of a ring (0xRRGGBB) for a window of `ticks`: linear RGB between the colour stops, solid inside a bracket, clamped at both ends.
uint32_t windowColor(double ticks);
// v0.5.7: a real time in frames of 1/240 s as the two HUD lines under the counters: {"14.58ms", "69Hz"}. Both empty when frames <= 0.
std::pair<std::string, std::string> timeWarpText(double frames);
// Under one tick: counted on the "<1" line instead of the "1" line. The tolerance keeps a warped sum such as 0.9999999999 on the "1" line.
inline bool belowOneTick(double ticks) { return ticks < 1.0 - 1e-6; }
inline constexpr uint32_t kBelowOneColor = 0x820000;   // {130, 0, 0}

// v0.5.9-alpha.2: a counter that goes up glows. The number turns almost white and returns to the colour of its line while the halo behind it fades.
inline constexpr float kCounterGlowFade = 1.0f;    // seconds
inline constexpr float kCounterGlowWhite = 0.9f;   // how far to white at full strength (the reference keeps a trace of the line's colour)
// The colour of the number (0xRRGGBB) at `strength` 1 (just counted) ... 0 (the plain colour of the line).
uint32_t counterGlowColor(uint32_t colour, float strength);

// v0.5.8, THE SPAM RULE. In a spam part the measured window of one input depends on how long that one swing was held (about "room in the corridor minus the
// swing"), so the same spam reads 4 on one input and 8 on the next. The rule gives every input of a spam section ONE number: the median of the section.
// It only re-labels the replay rings (and so the counters, sounds, precision and Difficulty %). The measurement and its exports keep every input's own window.
struct SpamRules {
    bool on = true;
    int maxGap = 30;      // ticks: two inputs of a player at most this far apart belong to rapid input
    int minInputs = 6;    // a shorter burst is not a spam section (6 inputs = 3 clicks)
    int maxWindow = 15;   // the largest number a section is given; 0 = no limit
};
struct SpamSection {
    uint8_t player = 0;
    int firstTick = 0, lastTick = 0;
    int inputs = 0;                   // how many inputs show the section's number
    double lo = 0, hi = 0;            // the smallest and largest window measured in it (frames of 1/240 s)
    double value = 0;                 // the number they all show
    bool lowerBound = false;          // shown as "N+"
};

// One ring per final-run action, in execution order.
struct ReplayRing {
    int tick = 0;
    uint8_t player = 0;
    bool press = true;
    bool known = false;       // false: UNRELIABLE / RANDOM / NOT_ANALYSED / N/A -> grey ring "?", not counted
    bool insensitive = false; // v0.3.0: a release whose timing never changed anything: grey ring "any" (measured, but nothing to count)
    bool plus = false;        // value is a lower bound (N+ or CLAMP): shown as "N+"
    int window = 0;           // whole-tick count at the recorded alignment, 1..99
    double width = 0;         // continuous width in ticks (middle of the known range); equals `window` with whole-tick runs
    ReplayBucket bucket = ReplayBucket::W9_12;
    // v0.5.2, only for a window that a time warp touches: `window` is then its real time rounded to whole frames (it picks bucket, colour and sound).
    double frames = 0;        // real time in frames of 1/240 s; 0 = no time warp
    int ticks = 0;            // its physics ticks
    bool tapRelease = false;  // the release of a tap click (not measured, not part of a spam rhythm)
    bool spam = false;        // v0.5.8: the number is the one of its spam section, not this input's own
    bool zeroTick = false;    // one half of an ignored zero-tick press+release: insensitive, and not part of a spam rhythm
    int maxWindow = kRingMaxWindow;   // v0.5.11: the cap of the plan this ring belongs to
};
struct ReplayPlan {
    bool ok = false;          // the replay can start: a macro (final run) exists. Analysis and verification are NOT needed (v0.1.3)
    std::string reason;       // why it cannot start (only when !ok)
    bool numbers = false;     // the rings carry window numbers (the analysis is CURRENT and the file is VERIFIED)
    std::string note;         // why there are no numbers (only when ok && !numbers); empty otherwise
    std::vector<ReplayRing> rings;
    std::vector<SpamSection> spam;   // v0.5.8: the spam sections that were given one number
    int maxWindow = kRingMaxWindow;  // v0.5.11: the cap in force (replayMaxWindow)
};
// v0.5.11: the cap to show a file with. A result that stopped early under a LOWER cap than the one asked for only says "at least" about its wide clicks, so it
// keeps its own cap until it is analysed again. Every other result follows `preset`.
int replayMaxWindow(const GdfwrFile& f, int preset);
// A replay is just "play the macro and watch": it needs a macro and nothing else, so the user can check by eye whether the
// macro passes before (or without) any analysis. Source of the numbers [DECISION, Appendix A item 3]: the stored ANALYSIS
// section; it must be CURRENT and the file VERIFIED, otherwise every ring is grey and nothing is counted.
// Action 2i-1 of a player stream = press window of click i, action 2i = its release window (Part 5, step 5; v2: each edge on its own).
ReplayPlan buildReplayPlan(const GdfwrFile& f, const SpamRules& spam = {}, int maxFrameWindow = kRingMaxWindow);
// Finds the spam sections among the rings (execution order) and gives each one its number. Changes only rings that already have a number.
std::vector<SpamSection> applySpamRule(std::vector<ReplayRing>& rings, const SpamRules& rules);

// v0.3.0 ring life: a ring appears at full strength at once (no growing, no animation), stays fully visible for `hold` seconds and then
// fades out linearly over `fade` seconds. Returns the opacity 0..1; 0 means "remove the ring".
inline constexpr float kRingHoldDefault = 1.0f, kRingFadeDefault = 2.0f;
float ringOpacity(float age, float hold, float fade);

// v0.3.1: what a ring does when its action happens in the replay.
// Measured windows are counted, drawn and sounded; unknown windows are grey and silent;
// release-insensitive actions are not shown at all.
// v0.4.6: a window of more than the cap (ReplayRing::maxWindow) gets NO ring and no sound: a click with that much room needs no marker (a "70+" ring on a click that has
// plenty of room was clutter). At 24 it is still counted (the 25+ line); below 24 it has no line and is not counted (v0.5.11).
struct RingLook { bool counted = false, visible = false, sound = false; };
RingLook ringLook(const ReplayRing& r);
// The text of a ring: the window ("3", "13+"), "?" when there is no number, "-" for a release that is never shown.
std::string ringLabel(const ReplayRing& r);
// The window of a ring in frames of 1/240 s (the number that ringLabel shows): real time under a time warp. 0 when there is no number.
double ringFrames(const ReplayRing& r);

// v0.3.1: per-label playback speed, stored as a percentage of the original sound speed.
inline constexpr int kPitchMinPercent = 10, kPitchMaxPercent = 400;
int defaultRingPitchPercent(ReplayBucket b);
int clampPitchPercent(int percent);
float pitchSpeed(int percent);
std::string ringPitchKey(ReplayBucket b);

// "Raw Precision (24h) in sigma/s". PROVISIONAL: the model is my reading from Appendix A item 5 and is
// not confirmed by the owner. windows = N_i of every counted action; levelTicks = length of one attempt.
double rawPrecision24h(const std::vector<int>& windows, int levelTicks);
// Same model with the continuous widths (ticks), which is what NaN GD's counts are. With whole-tick runs the width is the integer count.
double rawPrecision24h(const std::vector<double>& widths, int levelTicks);

// The same number for a list that grows one window at a time (the replay HUD). Equal widths are kept as one entry with a count, so the cost of value() depends
// on how many DIFFERENT widths there are (about 100 whole-tick ones at most), not on how many windows have been counted.
class PrecisionMeter {
public:
    void clear() { m_widths.clear(); }
    void add(double width);
    double value(int levelTicks) const;
private:
    std::vector<std::pair<double, int>> m_widths;   // ascending by width: {width, how often}
};
std::string formatPrecision(double v);

}  // namespace gdfwr
