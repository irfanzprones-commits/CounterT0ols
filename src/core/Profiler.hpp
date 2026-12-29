// v0.5.10: where the wall-clock time of an analysis goes. Plain C++ (no Geode). Single-threaded (the game's main thread only), no allocation, nothing is read back by any
// decision: it only adds up times. Switched by the setting "fw-profile"; when off, a Scope costs one flag test.
#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace gdfwr::prof {

enum class Slot : uint8_t {
    Update,             // the game's update() / processCommands() calls of the silent run (the mod's hooks inside them INCLUDED, see Hook)
    Hook,               // the mod's own code inside the processCommands hook (a part of Update; subtracted from it in the report)
    Restart,            // restartForSim: the game's restart of the level
    CheckpointLoad,     // loadSnapshotForSim, WITHOUT its restart (that is in Restart)
    CheckpointCreate,   // PlayLayer::createCheckpoint
    Sampling,           // the mod's per-tick reading of the player: state hash, sample, physics hash
    Run,                // RealEngineSimulator::runTrial as a whole (everything above is inside it)
    Slice,              // FwAnalysisJob::pump as a whole (Run is inside it)
    HandBack,           // inside Slice: holding / releasing the game's actions and refreshing the screen cover around a rendered frame
    Frame,              // between two slices: the game renders, the progress window updates, the wait for the display
    Count
};

struct Profiler {
    struct Entry { uint64_t ns = 0, n = 0; };
    bool on = false;
    std::array<Entry, size_t(Slot::Count)> slots{};
    uint64_t ticks = 0;       // physics ticks simulated
    void reset(bool enabled) { slots = {}; ticks = 0; on = enabled; }
    void add(Slot s, uint64_t ns) { auto& e = slots[size_t(s)]; e.ns += ns; e.n++; }
    double ms(Slot s) const { return double(slots[size_t(s)].ns) / 1e6; }
    uint64_t calls(Slot s) const { return slots[size_t(s)].n; }

    // Ticks per second of everything the analysis spent (slices and the frames between them).
    double ticksPerSecond() const {
        const double total = ms(Slot::Slice) + ms(Slot::Frame);
        return total > 0 ? double(ticks) * 1000.0 / total : 0.0;
    }
    // The report, one line each. Empty when off or when nothing ran.
    std::vector<std::string> lines() const {
        std::vector<std::string> out;
        const double total = ms(Slot::Slice) + ms(Slot::Frame);
        if (!on || total <= 0 || ticks == 0) return out;
        const double update = ms(Slot::Update), inUpdate = ms(Slot::Hook);
        char b[260];
        std::snprintf(b, sizeof b, "Speed: %.0f ticks per second of wall-clock time (%llu ticks in %.1f s); %.0f ticks per second inside update() alone.", ticksPerSecond(),
                      (unsigned long long)ticks, total / 1000.0, update > inUpdate ? double(ticks) * 1000.0 / (update - inUpdate) : 0.0);
        out.push_back(b);
        auto row = [&](const char* what, double v, uint64_t n) {
            if (v < 0) v = 0;
            if (n) std::snprintf(b, sizeof b, "  %5.1f%%  %9.1f ms  %s (%llu calls, %.1f us each)", 100.0 * v / total, v, what, (unsigned long long)n, v * 1000.0 / double(n));
            else std::snprintf(b, sizeof b, "  %5.1f%%  %9.1f ms  %s", 100.0 * v / total, v, what);
            out.push_back(b);
        };
        row("the game's update() / processCommands()", update - inUpdate, calls(Slot::Update));
        row("the mod's hook inside update()", inUpdate, calls(Slot::Hook));
        row("restarting the level", ms(Slot::Restart), calls(Slot::Restart));
        row("loading checkpoints", ms(Slot::CheckpointLoad), calls(Slot::CheckpointLoad));
        row("creating checkpoints", ms(Slot::CheckpointCreate), calls(Slot::CheckpointCreate));
        row("reading the player (hash, sample)", ms(Slot::Sampling), calls(Slot::Sampling));
        row("the mod's other per-tick work", ms(Slot::Run) - update - ms(Slot::Restart) - ms(Slot::CheckpointLoad) - ms(Slot::CheckpointCreate) - ms(Slot::Sampling), 0);
        row("hand-back around each frame", ms(Slot::HandBack), 0);
        row("search and bookkeeping between runs", ms(Slot::Slice) - ms(Slot::Run) - ms(Slot::HandBack), 0);
        row("frames: rendering, popup, waiting for the display", ms(Slot::Frame), calls(Slot::Frame));
        return out;
    }
};

inline Profiler& get() {
    static Profiler p;
    return p;
}

inline uint64_t nowNs() {
    using namespace std::chrono;
    return uint64_t(duration_cast<nanoseconds>(high_resolution_clock::now().time_since_epoch()).count());
}

class Scope {
public:
    explicit Scope(Slot s) : slot_(s), from_(get().on ? nowNs() : 0) {}
    ~Scope() { if (from_) get().add(slot_, nowNs() - from_); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
private:
    Slot slot_;
    uint64_t from_;
};

}  // namespace gdfwr::prof
