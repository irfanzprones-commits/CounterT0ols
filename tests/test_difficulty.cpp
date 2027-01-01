// v0.5.5: Cumulative Difficulty (A%): the weights, the prefix sums, the text of the label and the export. The levels with hand-set windows go the same way the
// label goes (file -> replay plan -> curve); the last tests take their windows from the engine running against the toy game.
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "analysis/Engine.hpp"
#include "analysis/ResultIO.hpp"
#include "analysis_helpers.hpp"
#include "check.hpp"
#include "core/Analysis.hpp"
#include "core/Difficulty.hpp"
#include "core/FileIO.hpp"
#include "core/FwView.hpp"
#include "core/Session.hpp"

using namespace gdfwr;

static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

static GdfwrFile fileFromInputs(const std::vector<fw::InputEvent>& in, int endTick) {
    GdfwrFile f;
    f.header.rec = RecStatus::Completed;
    f.header.verify = VerifyStatus::Verified;
    f.header.modVersion = "test";
    f.level.levelId = 4242; f.level.name = "Test Level"; f.level.dataHash = 777; f.level.endTick = endTick;
    Segment s; s.id = 0; s.endTick = endTick; s.endReason = EndReason::Completion;
    f.macro.segments.push_back(s);
    for (const auto& i : in) {
        Event e; e.seq = i.seq; e.tick = e.editedTick = i.tick; e.player = i.player;
        e.type = i.edge == fw::Edge::Press ? EventType::Press : EventType::Release; e.source = "keyboard";
        f.macro.events.push_back(e);
    }
    f.macro.finalRun.exists = true;
    f.macro.finalRun.spans.push_back({0, 0, endTick});
    f.macro.macroHash = computeMacroHash(f.macro);
    return f;
}

// A level of 1000 ticks with one click per entry: the PRESS has a window of `window` ticks, the release is not measured (as a tap in a cube level).
struct Click { int tick; int window; };
static GdfwrFile level(const std::vector<Click>& clicks) {
    std::vector<fw::InputEvent> in;
    uint32_t seq = 0;
    for (const auto& c : clicks) { in.push_back(th::press(c.tick, seq++)); in.push_back(th::release(c.tick + 5, seq++)); }
    GdfwrFile f = fileFromInputs(in, 1000);
    AnalysisData d;
    for (size_t i = 0; i < clicks.size(); i++) {
        ClickResult c;
        c.index = uint32_t(i);
        c.press = clicks[i].tick;
        c.release = clicks[i].tick + 5;
        c.in.analysed = true;
        c.in.early = clicks[i].window - 1;
        c.out.analysed = true; c.out.releaseInsensitive = true; c.out.notMeasured = true;
        d.clicks.push_back(c);
    }
    f.analysis = d;
    return f;
}
static DifficultyCurve curveOf(const GdfwrFile& f, DifficultyRules rules = {}) {
    const ReplayPlan plan = buildReplayPlan(f);
    CHECK(plan.ok);
    return DifficultyCurve(plan.rings, rules);
}

TEST(weight_is_one_over_window_to_the_p_and_nothing_above_the_cap) {
    DifficultyRules r;
    CHECK(near(r.exponent, 1.5) && r.maxWindow == 24);
    CHECK(near(difficultyWeight(1, r), 1.0));
    CHECK(near(difficultyWeight(4, r), 1.0 / 8.0));
    CHECK(near(difficultyWeight(24, r), 1.0 / std::pow(24.0, 1.5)));
    CHECK(difficultyWeight(25, r) == 0.0 && difficultyWeight(99, r) == 0.0);
    CHECK(difficultyWeight(0, r) == 0.0 && difficultyWeight(-3, r) == 0.0);
    CHECK(near(difficultyWeight(4, {1.0, 24}), 0.25));
    CHECK(near(difficultyWeight(4, {2.0, 24}), 0.0625));
    CHECK(near(difficultyWeight(30, {1.0, 40}), 1.0 / 30.0));       // the cap is a setting
    CHECK(difficultyWeight(9, {1.5, 8}) == 0.0);
}

TEST(starts_at_zero_and_reaches_one_hundred_after_the_last_input) {
    const DifficultyCurve c = curveOf(level({{100, 3}, {400, 7}, {900, 1}}));
    CHECK_EQ(c.ratedInputs(), 3);
    CHECK(c.percent(0) == 0.0);
    CHECK(c.percent(99) == 0.0);
    CHECK(c.percent(100) > 0.0);                 // an input counts AT its tick
    CHECK(c.percent(899) < 100.0);
    CHECK(c.percent(900) == 100.0);              // exactly, not 99.999...
    CHECK(c.percent(1000000) == 100.0);
    CHECK_EQ(difficultyText(c.percent(0)), std::string("0.00%"));
    CHECK_EQ(difficultyText(c.percent(900)), std::string("100.00%"));
    double before = 0;
    for (int t = 0; t <= 1000; t++) { CHECK(c.percent(t) >= before); before = c.percent(t); }
}

TEST(front_loaded_and_back_loaded_levels_at_half_way) {
    const double hard = 1.0, easy = 0.125;       // windows 1 and 4 at p = 1.5
    const DifficultyCurve front = curveOf(level({{100, 1}, {200, 1}, {600, 4}, {700, 4}, {800, 4}}));
    const DifficultyCurve back = curveOf(level({{100, 4}, {200, 4}, {300, 4}, {700, 1}, {800, 1}}));
    const double total = 2 * hard + 3 * easy;
    CHECK(near(front.total(), total) && near(back.total(), total));
    CHECK(near(front.percent(500), 2 * hard / total * 100.0));       // 84.21
    CHECK(near(back.percent(500), 3 * easy / total * 100.0));        // 15.79
    CHECK_EQ(difficultyText(front.percent(500)), std::string("84.21%"));
    CHECK_EQ(difficultyText(back.percent(500)), std::string("15.78%"));   // cut, not rounded (15.789...)
    // p = 1 (linear): the same levels are less lopsided
    CHECK(near(curveOf(level({{100, 1}, {200, 1}, {600, 4}, {700, 4}, {800, 4}}), {1.0, 24}).percent(500), 2.0 / 2.75 * 100.0));
}

TEST(a_level_without_rated_windows_reads_zero) {
    const DifficultyCurve none;
    CHECK(none.total() == 0.0 && none.percent(0) == 0.0 && none.percent(1000) == 0.0 && none.percent(1000, true) == 0.0);
    const DifficultyCurve wide = curveOf(level({{100, 25}, {400, 60}}));       // all on the 25+ line
    CHECK(wide.total() == 0.0 && wide.ratedInputs() == 0);
    CHECK(wide.percent(500) == 0.0 && wide.percent(1000, true) == 0.0);
    CHECK_EQ(difficultyText(wide.percent(1000)), std::string("0.00%"));
    GdfwrFile noNumbers = level({{100, 2}});
    noNumbers.header.verify = VerifyStatus::Failed;                            // a macro that failed verification has no numbers
    CHECK(curveOf(noNumbers).total() == 0.0);
}

TEST(a_wide_window_between_rated_ones_adds_nothing) {
    const DifficultyCurve c = curveOf(level({{100, 2}, {400, 40}, {900, 2}}));
    CHECK_EQ(c.ratedInputs(), 2);
    CHECK(near(c.percent(100), 50.0) && near(c.percent(400), 50.0) && near(c.percent(899), 50.0) && c.percent(900) == 100.0);
}

TEST(points_are_sorted_by_tick_and_equal_ticks_count_together) {
    const DifficultyCurve c(std::vector<DifficultyCurve::Point>{{300, 1.0}, {100, 1.0}, {100, 1.0}, {200, 1.0}});
    CHECK(near(c.percent(99), 0.0) && near(c.percent(100), 50.0) && near(c.percent(200), 75.0) && near(c.percent(300), 100.0));
}

TEST(completion_reads_one_hundred) {
    const DifficultyCurve c = curveOf(level({{100, 3}, {900, 3}}));
    CHECK(c.percent(500, true) == 100.0);
}

TEST(the_text_never_says_one_hundred_early) {
    CHECK_EQ(difficultyText(0.0), std::string("0.00%"));
    CHECK_EQ(difficultyText(99.999999), std::string("99.99%"));
    CHECK_EQ(difficultyText(99.996), std::string("99.99%"));
    CHECK_EQ(difficultyText(100.0), std::string("100.00%"));
    CHECK_EQ(difficultyText(49.999999999999), std::string("50.00%"));   // division noise is taken back
    CHECK_EQ(difficultyText(0.29), std::string("0.29%"));
    CHECK_EQ(difficultyText(std::nan("")), std::string("0.00%"));
}

// ---- with the engine: the export ------------------------------------------------------------------------------------
struct Measured { GdfwrFile file; fw::ResultStore res; };
static Measured measureToy() {
    toy::Game g; g.lvl.endX = 450; g.lvl.spikes = {{150, 2, 30}, {250, 2, 30}, {350, 2, 30}};
    const std::vector<fw::InputEvent> in = {th::press(142, 0), th::release(150, 1), th::press(242, 2), th::release(250, 3), th::press(342, 4), th::release(350, 5)};
    Measured m;
    m.file = fileFromInputs(in, 450);
    const auto actions = makeActions(finalRunEvents(m.file.macro));
    fw::EngineOptions o; o.canaryEvery = 0; o.search.screenHorizon = 120;
    fw::ResultHeader h; h.macroHash = m.file.macro.macroHash; h.modVersion = "test";
    fw::Engine e(g, inputsFromActions(actions), o, h);
    e.run();
    m.res = e.result();
    ViewOptions vo; vo.macroHash = m.file.macro.macroHash; vo.modVersion = "test";
    m.file.fw = m.res;
    m.file.analysis = makeLegacyView(m.res, actions, vo);
    return m;
}
static size_t count(const std::string& s, const std::string& what) {
    size_t n = 0;
    for (size_t p = s.find(what); p != std::string::npos; p = s.find(what, p + what.size())) n++;
    return n;
}
// the fields of a CSV line (a quoted note may hold commas)
static std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> out(1);
    bool quoted = false;
    for (char c : line) {
        if (c == '"') quoted = !quoted;
        else if (c == ',' && !quoted) out.emplace_back();
        else out.back() += c;
    }
    return out;
}

TEST(export_has_the_total_the_weight_and_the_cumulative_percent) {
    const Measured m = measureToy();
    const fw::ExportDifficulty d = exportDifficulty(m.file, {});
    CHECK_EQ(d.weight.size(), m.res.inputs.size());
    CHECK_EQ(d.cumulativePct.size(), m.res.inputs.size());
    CHECK(d.totalWeight > 0.0 && d.ratedInputs > 0);
    double sum = 0;
    for (double w : d.weight) sum += w;
    CHECK(near(sum, d.totalWeight));
    CHECK(d.cumulativePct.back() == 100.0);
    // the same numbers as the label's curve
    const DifficultyCurve c = curveOf(m.file);
    for (size_t i = 0; i < m.res.inputs.size(); i++) CHECK(d.cumulativePct[i] == c.percent(m.res.inputs[i].tick));

    const std::string json = fw::toJson(m.res, &d);
    CHECK(json.find("\"summary\": {\"totalDifficultyWeight\": ") != std::string::npos);
    CHECK(json.find("\"difficultyExponent\": 1.5000, \"difficultyMaxWindow\": 24}") != std::string::npos);
    CHECK_EQ(count(json, "\"weight\": "), m.res.inputs.size() + m.res.records.size());
    CHECK_EQ(count(json, "\"cumulativeDifficultyPct\": "), m.res.inputs.size() + m.res.records.size());
    CHECK(json.find("\"cumulativeDifficultyPct\": 100.0000") != std::string::npos);

    std::istringstream csv(fw::toCsv(m.res, &d));
    std::string line;
    std::getline(csv, line);
    const auto head = fields(line);
    CHECK(head.size() > 2 && head[head.size() - 2] == "weight" && head.back() == "cumulativeDifficultyPct");
    size_t rows = 0;
    std::string last;
    while (std::getline(csv, line)) { CHECK_EQ(fields(line).size(), head.size()); last = fields(line).back(); rows++; }
    CHECK_EQ(rows, m.res.inputs.size());
    CHECK_EQ(last, std::string("100.0000"));
}

TEST(export_without_a_difficulty_is_unchanged_and_failed_numbers_weigh_nothing) {
    Measured m = measureToy();
    CHECK(fw::toJson(m.res).find("cumulativeDifficultyPct") == std::string::npos && fw::toJson(m.res).find("totalDifficultyWeight") == std::string::npos);
    CHECK(fw::toCsv(m.res).find("cumulativeDifficultyPct") == std::string::npos);
    m.file.header.verify = VerifyStatus::Failed;
    const fw::ExportDifficulty d = exportDifficulty(m.file, {});
    CHECK(d.totalWeight == 0.0);
    for (double p : d.cumulativePct) CHECK(p == 0.0);
}

TEST(the_result_files_carry_the_difficulty) {
    const Measured m = measureToy();
    const fw::ExportDifficulty d = exportDifficulty(m.file, {});
    const auto dir = std::filesystem::temp_directory_path() / "gdfwr_difficulty_test";
    std::filesystem::remove_all(dir);
    std::tm when{}; when.tm_year = 126; when.tm_mon = 11; when.tm_mday = 27;
    std::string err;
    const auto files = writeResultFiles(m.res, "Test Level", when, dir, err, &d);
    CHECK(err.empty() && files.size() >= 2);
    for (size_t i = 0; i < 2 && i < files.size(); i++) {
        std::ifstream in(files[i], std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(text.find("cumulativeDifficultyPct") != std::string::npos);
    }
    std::filesystem::remove_all(dir);
}

int main() { return runAllTests(); }

// ---- v0.5.11: the max frame window preset ---------------------------------------------------------------------------
TEST(max_window_preset_picks_the_counter_lines) {
    CHECK_EQ(parseMaxFrameWindow("24"), 24);
    CHECK_EQ(parseMaxFrameWindow("12"), 12);
    CHECK_EQ(parseMaxFrameWindow("8"), 8);
    CHECK_EQ(parseMaxFrameWindow("3"), 3);
    CHECK_EQ(parseMaxFrameWindow(""), 24);
    CHECK_EQ(parseMaxFrameWindow("16"), 24);      // no custom numbers
    auto shown = [](int cap) {
        std::string s;
        for (int i = 0; i < kReplayBucketCount; i++)
            if (replayBucketShown(ReplayBucket(i), cap)) s += std::string(replayBucketLabel(ReplayBucket(i))) + " ";
        return s;
    };
    CHECK_EQ(shown(24), std::string("25+ 13-24 9-12 7-8 5-6 4 3 2 1 "));
    CHECK_EQ(shown(12), std::string("9-12 7-8 5-6 4 3 2 1 "));
    CHECK_EQ(shown(8), std::string("7-8 5-6 4 3 2 1 "));
    CHECK_EQ(shown(3), std::string("3 2 1 "));
}

TEST(max_window_preset_hides_rings_and_takes_the_weight_away) {
    const GdfwrFile f = level({{100, 2}, {200, 3}, {300, 4}, {400, 10}, {500, 20}, {600, 30}});
    for (int cap : {24, 12, 8, 3}) {
        const ReplayPlan plan = buildReplayPlan(f, {}, cap);
        CHECK_EQ(plan.maxWindow, cap);
        DifficultyRules rules;
        rules.maxWindow = 99;          // a larger difficulty setting cannot get past the preset
        rules.frameCap = cap;
        for (const ReplayRing& r : plan.rings) {
            if (!r.known) continue;
            const RingLook look = ringLook(r);
            const bool over = r.window > cap;
            CHECK(look.visible == !over && look.sound == !over);
            CHECK(look.counted == (!over || cap == 24));      // at 24 the 25+ line still counts
            CHECK((difficultyWeight(r, rules) > 0) == !over);
            if (over && cap < 24) CHECK(r.window == cap + 1 && r.plus);
        }
        CHECK_EQ(DifficultyCurve(plan.rings, rules).ratedInputs(), cap == 24 ? 5 : cap == 12 ? 4 : cap == 8 ? 3 : 2);
    }
}

TEST(max_window_of_a_result_that_stopped_early_cannot_be_raised_without_analysing_again) {
    GdfwrFile f = level({{100, 2}, {200, 9}});
    fw::ResultStore r;
    r.header.options.maxWindow = 8;
    r.records.resize(1);
    f.fw = r;
    CHECK_EQ(replayMaxWindow(f, 24), 24);            // nothing was stopped: measured in full, any preset applies
    f.fw->records[0].note = fw::kFreeClickNote;
    CHECK_EQ(replayMaxWindow(f, 24), 8);
    CHECK_EQ(replayMaxWindow(f, 12), 8);
    CHECK_EQ(replayMaxWindow(f, 3), 3);              // lowering applies at once
    CHECK_EQ(buildReplayPlan(f, {}, 24).maxWindow, 8);
}

TEST(max_window_spam_section_reads_the_capped_median_of_the_full_one) {
    // the section is the first six inputs, 2 3 10 10 10 10: its median is 10, over the cap, although two inputs are tight
    std::vector<Click> clicks;
    int t = 100;
    for (int w : {2, 3, 10, 10, 10, 10, 10}) { clicks.push_back({t, w}); t += 16; }
    GdfwrFile f = level(clicks);
    for (auto& c : f.analysis->clicks) c.in.stopEarly = c.in.stopLate = StopReason::Death;   // exact windows, both edges found
    SpamRules spam;
    spam.minInputs = 6;
    const ReplayPlan full = buildReplayPlan(f, spam, 24);
    CHECK(!full.rings[0].known || full.rings[0].window == 10);
    for (int cap : {12, 8, 3}) {
        const ReplayPlan low = buildReplayPlan(f, spam, cap);
        CHECK_EQ(full.rings.size(), low.rings.size());
        for (size_t i = 0; i < full.rings.size(); i++) {
            if (!full.rings[i].known) continue;
            CHECK_EQ(low.rings[i].window, std::min(full.rings[i].window, cap + 1));
        }
    }
}
