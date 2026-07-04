// edge_demo - deterministic, offline integration of the full edge pipeline.
//
// Wires Mission Manager -> Event Bus -> C2 gate -> (recorded) FC, plus a Health
// Manager, over an in-process bus and a manual clock. It runs a scripted mission
// (guided route -> manual override -> geofence breach -> operator abort),
// records every event to a JSONL file and prints the offline audit summary.
//
// This is the "replay demo" and the CI smoke test: no MAVSDK, no network, and
// fully reproducible - the same script always yields the same C2 decisions.

#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#include <nlohmann/json.hpp>

#include "edge/clock.hpp"
#include "edge/c2_policy.hpp"
#include "edge/event_bus.hpp"
#include "edge/health_manager.hpp"
#include "edge/mission_manager.hpp"
#include "edge/recorder.hpp"

using namespace edge;

namespace {

// Publish helper: wrap a payload into an Event on the bus with the current time.
void emit(IEventBus& bus, const IClock& clk, const std::string& topic,
          nlohmann::json payload) {
    bus.publish(Event{topic, clk.mono_ms(), std::move(payload)});
}

}  // namespace

int main(int argc, char** argv) {
    const std::string out_path = argc > 1 ? argv[1] : "mission_recording.jsonl";

    ManualClock clk;
    InProcessBus bus;
    C2Policy gate(/*command_ttl_ms=*/2000);
    MissionManager mission(clk);
    HealthManager health;

    health.register_service("c2_service", ServiceClass::Critical, 3000);
    health.register_service("mission_manager", ServiceClass::Important, 3000);
    health.register_service("telemetry_recorder", ServiceClass::Optional, 5000);

    std::ofstream out(out_path);
    Recorder recorder(out);
    recorder.attach(bus);  // record everything published from here on

    // The FC state is driven by the operator/QGC in reality; here the script
    // mutates it and republishes on fc/state so the recording is self-contained.
    FcState fc;

    auto tick_health = [&] {
        // Every service that is "alive" beats before evaluation.
        for (const char* s : {"c2_service", "mission_manager", "telemetry_recorder"}) {
            Heartbeat hb;
            hb.service = s;
            hb.monotonic_ms = clk.mono_ms();
            hb.timestamp_ms = clk.wall_ms();
            health.on_heartbeat(hb);
        }
        const HealthState hs = health.evaluate(clk.mono_ms());
        mission.on_health(hs);
        emit(bus, clk, "health/system", {{"state", hs}});
    };

    // One simulation step: heartbeats -> mission intent -> C2 authorization.
    auto step = [&] {
        tick_health();
        emit(bus, clk, "fc/state", fc);

        if (auto cmd = mission.step()) {
            emit(bus, clk, "mission/command/selected", *cmd);
            const auto d = gate.decide(fc, *cmd, clk.mono_ms());
            emit(bus, clk, "audit/c2_decision",
                 {{"seq", cmd->seq},
                  {"type", cmd->type},
                  {"state", d.state},
                  {"action", d.decision},
                  {"reason", d.reason}});
        }
        clk.advance(100);  // 10 Hz
    };

    // --- Scripted mission ---------------------------------------------------
    fc = {true, false, FlightMode::Unknown};       // FC connected, disarmed
    mission.set_route_waypoint(50.0, 0.0);
    step();

    mission.on_operator(OperatorRequest::StartMission);  // Idle -> PreArmCheck
    step();                                              // health OK -> Ready
    mission.on_operator(OperatorRequest::StartMission);  // Ready -> ExecutingRoute

    fc = {true, true, FlightMode::Guided};          // operator arms + Guided
    for (int i = 0; i < 3; ++i) step();             // moves should FORWARD

    fc.mode = FlightMode::Manual;                   // operator takes manual control
    for (int i = 0; i < 2; ++i) step();             // moves should be BLOCKED

    fc.mode = FlightMode::Guided;
    mission.set_geofence_breach(true);              // safety pre-empts route -> RTH
    for (int i = 0; i < 2; ++i) step();

    mission.on_operator(OperatorRequest::Abort);    // operator abort -> hold
    step();

    out.flush();

    // --- Offline analysis of what we just recorded --------------------------
    std::ifstream in(out_path);
    const auto events = ReplaySource::from_jsonl(in);
    const ReplaySummary sum = analyze(events);

    std::cout << "[edge_demo] recording: " << out_path << "\n"
              << "[edge_demo] events=" << sum.total_events
              << " forwarded=" << sum.forwarded
              << " blocked=" << sum.blocked
              << " stale=" << sum.stale
              << " fc_state=" << sum.mode_changes
              << " health=" << sum.health_transitions << "\n"
              << "[edge_demo] final mission=" << to_string(mission.state())
              << " health=" << to_string(health.state()) << "\n";
    return 0;
}
