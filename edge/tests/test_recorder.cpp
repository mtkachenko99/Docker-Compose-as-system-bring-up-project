// Recorder/replay round-trip + offline analyzer (deterministic-replay contract).
#include <gtest/gtest.h>

#include <sstream>
#include <vector>

#include "edge/event_bus.hpp"
#include "edge/recorder.hpp"

using namespace edge;

TEST(Recorder, JsonlRoundTrip) {
    std::ostringstream out;
    Recorder rec(out);
    rec.record(Event{"fc/state", 100, {{"armed", true}, {"mode", "Guided"}}});
    rec.record(Event{"audit/c2_decision", 101, {{"action", "forward"}, {"seq", 42}}});
    EXPECT_EQ(rec.count(), 2u);

    std::istringstream in(out.str());
    const auto events = ReplaySource::from_jsonl(in);
    ASSERT_EQ(events.size(), 2u);
    EXPECT_EQ(events[0].topic, "fc/state");
    EXPECT_EQ(events[0].t_mono_ms, 100);
    EXPECT_TRUE(events[0].payload.at("armed").get<bool>());
    EXPECT_EQ(events[1].payload.at("seq").get<int>(), 42);
}

TEST(Recorder, BlankLinesAreSkippedOnReplay) {
    std::istringstream in("{\"topic\":\"a\",\"t_mono_ms\":1,\"payload\":{}}\n\n   \n");
    const auto events = ReplaySource::from_jsonl(in);
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].topic, "a");
}

TEST(Recorder, AnalyzeCountsSafetyOutcomes) {
    const std::vector<Event> events{
        {"fc/state", 0, {{"mode", "Guided"}}},
        {"audit/c2_decision", 1, {{"action", "forward"}}},
        {"audit/c2_decision", 2, {{"action", "blocked"}}},
        {"audit/c2_decision", 3, {{"action", "stale"}}},
        {"audit/c2_decision", 4, {{"action", "forward"}}},
        {"health/system", 5, {{"state", "DEGRADED"}}},
    };
    const ReplaySummary s = analyze(events);
    EXPECT_EQ(s.total_events, 6u);
    EXPECT_EQ(s.forwarded, 2u);
    EXPECT_EQ(s.blocked, 1u);
    EXPECT_EQ(s.stale, 1u);
    EXPECT_EQ(s.mode_changes, 1u);
    EXPECT_EQ(s.health_transitions, 1u);
}

TEST(Recorder, ReplayRepublishesInOrder) {
    const std::vector<Event> recorded{
        {"fc/state", 0, {}},
        {"mission/command/selected", 1, {}},
        {"audit/c2_decision", 2, {}},
    };
    InProcessBus bus;
    std::vector<std::string> seen;
    bus.subscribe("", [&](const Event& e) { seen.push_back(e.topic); });
    ReplaySource::replay(bus, recorded);
    EXPECT_EQ(seen, (std::vector<std::string>{
                        "fc/state", "mission/command/selected", "audit/c2_decision"}));
}

TEST(Recorder, DeterministicReplayReproducesRecording) {
    // Record -> parse -> re-record must yield byte-identical JSONL.
    const std::vector<Event> src{
        {"fc/state", 10, {{"armed", true}}},
        {"audit/c2_decision", 11, {{"action", "blocked"}, {"reason", "x"}}},
    };
    std::ostringstream first;
    Recorder r1(first);
    for (const auto& e : src) r1.record(e);

    std::istringstream in(first.str());
    const auto parsed = ReplaySource::from_jsonl(in);
    std::ostringstream second;
    Recorder r2(second);
    for (const auto& e : parsed) r2.record(e);

    EXPECT_EQ(first.str(), second.str());
}
