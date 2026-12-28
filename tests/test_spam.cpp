// v0.5.8: the spam rule (core/Metrics.hpp applySpamRule). The first test is the owner's result "spam c0rrid0r" of 2026-12-28.
#include <string>

#include "check.hpp"
#include "core/Metrics.hpp"

using namespace gdfwr;

struct In { int tick; int window; bool plus = false; bool known = true; };

static std::vector<ReplayRing> make(const std::vector<In>& in, int player = 0) {
    std::vector<ReplayRing> v;
    bool press = true;
    for (const In& i : in) {
        ReplayRing r;
        r.tick = i.tick; r.player = uint8_t(player); r.press = press; r.known = i.known; r.plus = i.plus;
        r.window = i.window; r.width = i.window; r.bucket = replayBucket(i.window);
        v.push_back(r);
        press = !press;
    }
    return v;
}
static std::string shown(const std::vector<ReplayRing>& v) {
    std::string s;
    for (const auto& r : v) s += (s.empty() ? "" : " ") + ringLabel(r);
    return s;
}

static const std::vector<In> kReport{{46, 25, true}, {140, 8}, {170, 5}, {186, 8}, {199, 7}, {214, 5}, {230, 6}, {246, 4},
                                     {263, 5}, {280, 5}, {296, 10}, {330, 25, true}};

TEST(the_report_reads_one_number_in_the_spam) {
    auto v = make(kReport);
    const auto s = applySpamRule(v, {});
    CHECK_EQ(shown(v), std::string("25+ 8 5 5 5 5 5 5 5 5 10 25+"));
    CHECK_EQ(s.size(), size_t(1));
    if (s.size() != 1) return;
    CHECK_EQ(s[0].firstTick, 170);
    CHECK_EQ(s[0].lastTick, 280);
    CHECK_EQ(s[0].inputs, 8);
    CHECK_EQ(int(s[0].lo), 4);
    CHECK_EQ(int(s[0].hi), 8);
    CHECK_EQ(int(s[0].value), 5);
    for (const auto& r : v) if (r.spam) CHECK(r.bucket == replayBucket(5));
}

TEST(off_changes_nothing) {
    auto v = make(kReport);
    const std::string before = shown(v);
    SpamRules off; off.on = false;
    CHECK(applySpamRule(v, off).empty());
    CHECK_EQ(shown(v), before);
}

TEST(long_and_short_swings_of_a_slanted_corridor_are_one_section) {
    auto v = make({{100, 3}, {121, 7}, {134, 3}, {155, 6}, {168, 3}, {189, 7}, {202, 4}, {223, 7}, {236, 3}});
    const auto s = applySpamRule(v, {});
    CHECK_EQ(s.size(), size_t(1));
    CHECK(shown(v).rfind("4 4 4 4 4 4 4 4", 0) == 0);
}

TEST(slow_clicking_and_short_bursts_are_left_alone) {
    auto slow = make({{100, 3}, {150, 7}, {200, 3}, {250, 6}, {300, 3}, {350, 7}, {400, 4}});
    CHECK(applySpamRule(slow, {}).empty());
    auto burst = make({{100, 3}, {115, 7}, {130, 3}, {145, 6}, {300, 9}});
    CHECK(applySpamRule(burst, {}).empty());
    CHECK_EQ(shown(burst), std::string("3 7 3 6 9"));
}

TEST(two_different_rhythms_stay_two_sections) {
    std::vector<In> in;
    int t = 100;
    for (int i = 0; i < 9; i++, t += 6) in.push_back({t, 12});
    for (int i = 0; i < 9; i++, t += 20) in.push_back({t, 3});
    auto v = make(in);
    const auto s = applySpamRule(v, {});
    CHECK_EQ(s.size(), size_t(2));
    CHECK_EQ(v.front().window, 12);
    CHECK_EQ(v[v.size() - 3].window, 3);
}

TEST(the_largest_number_and_no_limit) {
    const std::vector<In> in{{100, 18}, {106, 19}, {112, 20}, {118, 18}, {124, 19}, {130, 20}, {136, 19}, {200, 19}};
    auto a = make(in);
    applySpamRule(a, {});
    CHECK_EQ(a[0].window, 15);
    auto b = make(in);
    SpamRules free; free.maxWindow = 0;
    applySpamRule(b, free);
    CHECK_EQ(b[0].window, 19);
}

TEST(a_very_fast_spam_with_only_lower_bounds_says_at_least) {
    auto v = make({{100, 7, true}, {104, 9, true}, {108, 8, true}, {112, 7, true}, {116, 9, true}, {120, 8, true}, {124, 8, true}, {200, 3}});
    applySpamRule(v, {});
    CHECK(shown(v).rfind("8+ 8+ 8+ 8+ 8+ 8+", 0) == 0);
}

TEST(a_larger_lower_bound_and_an_unmeasured_input_keep_what_they_say) {
    auto v = make({{100, 5}, {115, 6}, {130, 5}, {145, 20, true}, {160, 5}, {175, 9, false, false}, {190, 6}, {205, 5}, {300, 3}});
    applySpamRule(v, {});
    CHECK_EQ(shown(v), std::string("5 5 5 20+ 5 ? 5 5 3"));
}

TEST(a_time_warped_section_keeps_its_decimal) {
    auto v = make({{100, 5}, {115, 5}, {130, 5}, {145, 5}, {160, 5}, {175, 5}, {190, 5}, {300, 3}});
    for (size_t i = 0; i < 7; i++) v[i].frames = v[i].width = 4.5;
    applySpamRule(v, {});
    CHECK_EQ(ringLabel(v[0]), std::string("4.5"));
    CHECK_EQ(v[0].window, 5);
}

TEST(tap_releases_do_not_make_slow_tapping_look_fast) {
    std::vector<ReplayRing> v;
    for (int i = 0; i < 8; i++) {
        ReplayRing p; p.tick = 100 + 80 * i; p.known = true; p.window = i % 2 ? 4 : 8; p.width = p.window;
        ReplayRing r; r.tick = p.tick + 5; r.press = false; r.insensitive = true; r.tapRelease = true;
        v.push_back(p); v.push_back(r);
    }
    CHECK(applySpamRule(v, {}).empty());
}

TEST(each_player_has_its_own_rhythm) {
    auto a = make(kReport), b = make(kReport, 1);
    std::vector<ReplayRing> v;
    for (size_t i = 0; i < a.size(); i++) { v.push_back(a[i]); v.push_back(b[i]); }
    const auto s = applySpamRule(v, {});
    CHECK_EQ(s.size(), size_t(2));
    for (const auto& x : s) CHECK_EQ(int(x.value), 5);
}

// v0.5.9-alpha.4: "Unnamed 85" of 2026-12-29. The rhythm is the same before and after the portal, the corridor is not: every ring read 5.
TEST(a_narrower_corridor_at_the_same_rhythm_is_its_own_section) {
    auto v = make({{13, 25, true}, {57, 5}, {84, 8}, {96, 7}, {108, 8}, {121, 8}, {133, 8}, {148, 8}, {159, 7}, {173, 7}, {184, 7}, {197, 7}, {207, 8}, {220, 9}, {231, 9}, {243, 9}, {254, 10}, {268, 10}, {280, 10}, {292, 9}, {304, 10}, {316, 10}, {331, 8}, {343, 5}, {355, 5}, {369, 4}, {381, 5}, {391, 2}, {403, 5}, {415, 1}, {429, 5}, {443, 3}, {455, 5}, {468, 4}, {480, 3}, {494, 4}, {507, 5}, {518, 4}, {530, 3}, {542, 5}, {556, 5}, {568, 3}, {581, 5}, {594, 4}, {606, 4}, {619, 3}, {633, 5}, {647, 4}, {657, 5}, {668, 4}, {681, 3}, {691, 3}, {702, 1}, {716, 5}, {729, 2}, {742, 5}, {758, 5}, {771, 4}, {781, 5}, {795, 3}, {808, 5}, {817, 3}, {828, 1}, {841, 2}, {853, 2}, {865, 1}, {880, 5}, {895, 5}, {907, 5}, {918, 3}, {951, 25, true}, {963, 4}, {971, 3}, {981, 4}, {989, 5}, {997, 3}, {1006, 4}, {1014, 3}, {1023, 4}, {1032, 4}, {1040, 5}, {1048, 4}, {1056, 4}, {1065, 14, true}});
    const auto s = applySpamRule(v, {});
    CHECK(s.size() >= size_t(2));
    for (const auto& r : v) {
        if (r.tick >= 84 && r.tick <= 331) CHECK_EQ(r.window, 8);
        if (r.tick >= 343 && r.tick <= 907) CHECK_EQ(r.window, 4);
    }
}

int main() { return runAllTests(); }
