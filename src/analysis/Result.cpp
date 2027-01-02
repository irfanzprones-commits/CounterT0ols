#include "Result.hpp"

#include <charconv>

namespace gdfwr::fw {

const char* rawBasisName(RawBasis b) {
    switch (b) {
        case RawBasis::NotApplicable: return "n/a";
        case RawBasis::Counterfactual: return "counterfactual";
        case RawBasis::Unresolved: return "unresolved";
    }
    return "?";
}

int WindowRecord::headlineTicks() const {
    if (status == Status::Unknown || status == Status::Unstable || status == Status::Dead) return 0;
    if (!headlineResolved()) return 0;
    auto p = headlinePiece();
    return p ? p->ticks() : 0;
}
int WindowRecord::rawTicks() const {
    if (status == Status::Unknown || status == Status::Unstable || status == Status::Dead) return 0;
    if (!rawResolved()) return 0;
    auto p = primaryRaw();
    return p ? p->ticks() : 0;
}
int WindowRecord::effectiveTicks() const {
    if (status == Status::Unknown || status == Status::Unstable || status == Status::Dead) return 0;
    auto p = primaryEffective();
    return p ? p->ticks() : 0;
}

WindowTime ResultStore::headlineTime(const WindowRecord& w) const {
    if (w.headlineTicks() == 0) return {};
    const Interval p = *w.headlinePiece();
    const int action = w.tick + w.headlineOrigin();          // raw offsets count from the tick at which the recorded press acts
    return windowTime(warp, action + p.lo, action + p.hi);
}
WindowTime ResultStore::effectiveTime(const WindowRecord& w) const {
    if (w.effectiveTicks() == 0) return {};
    const Interval p = *w.primaryEffective();
    return windowTime(warp, w.tick + p.lo, w.tick + p.hi);
}

int WindowRecord::desyncTicks() const {
    if (headlineTicks() == 0) return 0;
    const Interval p = *headlinePiece();
    int n = 0;
    for (const auto& m : samples)
        if ((m.flags & SampleFlag::Desync) && p.contains(int(m.tau) - headlineOrigin())) n++;
    return n;
}

int WindowRecord::desyncTicksTotal() const {
    if (status == Status::Unknown || status == Status::Unstable || status == Status::Dead) return 0;
    int n = 0;
    for (const auto& m : samples)
        if ((m.flags & SampleFlag::Desync) && effective.contains(m.tau)) n++;
    return n;
}

bool WindowRecord::hasRouteRejection() const {
    return std::any_of(samples.begin(), samples.end(), [](const SampleRec& m) { return m.verdict == Verdict::Diverged && m.routeIndex >= 0; });
}

int WindowRecord::dashPressReleaseTick() const {
    if (edge != Edge::Press) return -1;
    const std::string marker = std::string(kDashPressNote) + " at tick ";
    const size_t at = note.find(marker);
    if (at == std::string::npos) return -1;
    int tick = -1;
    const auto read = std::from_chars(note.data() + at + marker.size(), note.data() + note.size(), tick);
    return read.ec == std::errc() ? tick : -1;
}

EdgeBlocker WindowRecord::blockerAt(int tau, int laterLimit) const {
    EdgeBlocker b;
    b.tau = tau;
    for (const auto& m : samples) {
        if (m.tau != tau) continue;
        b.tested = true;
        b.verdict = m.verdict;
        if (m.verdict == Verdict::Death && m.deathTick >= 0) {
            b.deathTick = m.deathTick;
            // the last moved input acts at its recorded tick plus the offset: the partner's when one moved along, else this input's own
            // (v0.4.6: the wave rule moves the partner by its own offset, which the sample remembers)
            const int lastActs = linked && partnerTick >= 0 ? partnerTick + m.partnerShift() : tick + tau;
            b.ticksAfter = m.deathTick - lastActs;
            b.later = b.ticksAfter > laterLimit;
            // v0.5.4: a dash press is judged up to its release, however long the dash is. A death up to there (the same bound as InputSearch::beginDashCheck) is
            // this press's own failure, so it is a found edge. A death after the release keeps the rule above.
            const int release = dashPressReleaseTick();
            if (release >= 0 && m.deathTick <= release) b.later = false;
        }
        break;
    }
    return b;
}
EdgeBlocker WindowRecord::headlineBlockerEarly(int laterLimit) const {
    const bool useHead = headlineResolved() && headlinePiece().has_value();
    const auto p = useHead ? headlinePiece() : primaryEffective();
    if (!p) return EdgeBlocker{};
    return blockerAt(p->lo - 1 + (useHead ? headlineOrigin() : 0), laterLimit);
}
EdgeBlocker WindowRecord::headlineBlockerLate(int laterLimit) const {
    const bool useHead = headlineResolved() && headlinePiece().has_value();
    const auto p = useHead ? headlinePiece() : primaryEffective();
    if (!p) return EdgeBlocker{};
    return blockerAt(p->hi + 1 + (useHead ? headlineOrigin() : 0), laterLimit);
}

const WindowRecord* ResultStore::find(uint32_t input) const {
    for (const auto& r : records) if (r.input == input) return &r;
    return nullptr;
}
int ResultStore::count(Status s) const {
    int n = 0;
    for (const auto& r : records) if (r.status == s) n++;
    return n;
}

const char* runKindName(RunKind k) {
    switch (k) {
        case RunKind::Search: return "search";
        case RunKind::Confirm: return "confirm";
        case RunKind::Repeat: return "repeat";
        case RunKind::Desync: return "desync";
    }
    return "?";
}

uint64_t GridResult::planned() const {
    if (inputs.empty()) return 0;
    uint64_t n = 1;
    for (size_t i = 0; i < inputs.size(); i++) n *= uint64_t(2 * range + 1);
    return n;
}

std::vector<int> gridOffsets(uint64_t row, size_t clicks, int range) {
    std::vector<int> off(clicks, 0);
    const uint64_t side = uint64_t(2 * range + 1);
    for (size_t i = clicks; i-- > 0;) { off[i] = int(row % side) - range; row /= side; }
    return off;
}

}  // namespace gdfwr::fw
