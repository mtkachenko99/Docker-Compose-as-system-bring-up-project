#pragma once
// recorder.hpp - telemetry recording, replay and offline analysis.
//
// A system you cannot record and replay is hard to debug: many robotics bugs
// are timing races (a mode changed just before a command arrived). The Recorder
// serializes every bus Event as one JSON object per line (JSONL: human-readable,
// diff-friendly, trivially streamable). ReplaySource re-hydrates a recording and
// can re-publish it into a bus so the exact scenario reproduces deterministically.

#include <iosfwd>
#include <string>
#include <vector>

#include "edge/event_bus.hpp"
#include "edge/schema.hpp"

namespace edge {

/// Appends events to a JSONL stream, one compact JSON object per line.
class Recorder {
public:
    /// Records into `out` (borrowed; must outlive the Recorder).
    explicit Recorder(std::ostream& out) noexcept;

    /// Serialize a single event as one line.
    void record(const Event& e);

    /// Subscribe this recorder to every topic on `bus` (records everything).
    void attach(IEventBus& bus);

    std::size_t count() const noexcept { return count_; }

private:
    std::ostream& out_;
    std::size_t count_ = 0;
};

/// Loads and replays JSONL recordings.
class ReplaySource {
public:
    /// Parse a JSONL stream into events (blank/whitespace lines are skipped;
    /// throws nlohmann::json::exception on a malformed line).
    static std::vector<Event> from_jsonl(std::istream& in);

    /// Re-publish `events` into `bus` in order (timing is left to the caller;
    /// deterministic tests replay as fast as possible).
    static void replay(IEventBus& bus, const std::vector<Event>& events);
};

/// Aggregated audit summary produced by the offline analyzer.
struct ReplaySummary {
    std::size_t total_events = 0;
    std::size_t forwarded = 0;      ///< c2 decisions with action "forward"
    std::size_t blocked = 0;        ///< c2 decisions with action "blocked"
    std::size_t stale = 0;          ///< c2 decisions with action "stale"
    std::size_t mode_changes = 0;   ///< fc/state events reporting a new mode
    std::size_t health_transitions = 0;  ///< health/system events
};

/// Scan recorded events (audit/c2_decision, fc/state, health/system) and count
/// safety-relevant outcomes. Deterministic: same recording => same summary.
ReplaySummary analyze(const std::vector<Event>& events);

}  // namespace edge
