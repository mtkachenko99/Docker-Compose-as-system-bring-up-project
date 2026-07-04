#include "edge/recorder.hpp"

#include <istream>
#include <ostream>
#include <string>

namespace edge {

Recorder::Recorder(std::ostream& out) noexcept : out_(out) {}

void Recorder::record(const Event& e) {
    nlohmann::json j = e;   // uses edge::to_json(Event)
    out_ << j.dump() << '\n';
    ++count_;
}

void Recorder::attach(IEventBus& bus) {
    bus.subscribe("", [this](const Event& e) { record(e); });
}

std::vector<Event> ReplaySource::from_jsonl(std::istream& in) {
    std::vector<Event> events;
    std::string line;
    while (std::getline(in, line)) {
        // Skip blank lines (trailing newline, hand-edited files).
        if (line.find_first_not_of(" \t\r\n") == std::string::npos) continue;
        events.push_back(nlohmann::json::parse(line).get<Event>());
    }
    return events;
}

void ReplaySource::replay(IEventBus& bus, const std::vector<Event>& events) {
    for (const Event& e : events) bus.publish(e);
}

ReplaySummary analyze(const std::vector<Event>& events) {
    ReplaySummary s;
    s.total_events = events.size();
    for (const Event& e : events) {
        if (e.topic == "audit/c2_decision") {
            const std::string action = e.payload.value("action", std::string{});
            if (action == "forward") ++s.forwarded;
            else if (action == "blocked") ++s.blocked;
            else if (action == "stale") ++s.stale;
        } else if (e.topic == "fc/state") {
            ++s.mode_changes;
        } else if (e.topic == "health/system") {
            ++s.health_transitions;
        }
    }
    return s;
}

}  // namespace edge
