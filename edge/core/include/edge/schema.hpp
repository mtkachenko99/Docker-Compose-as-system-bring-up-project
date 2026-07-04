#pragma once
// schema.hpp - stable, versioned data contracts shared by every edge service.
//
// The whole platform is glued together by a small number of value types that
// travel over the event bus, get recorded to disk and get replayed in tests.
// Keeping them here (with explicit JSON (de)serialization) is what lets the
// C2 gate, Mission Manager, Health Manager and Recorder stay decoupled while
// still agreeing on wire format and enum semantics.

#include <cstdint>
#include <string>

#include <nlohmann/json.hpp>

namespace edge {

/// Bumped whenever a serialized contract changes in a backward-incompatible way.
/// Every event/heartbeat carries it so consumers can detect schema drift.
inline constexpr int kSchemaVersion = 1;

// ---------------------------------------------------------------------------
// Enumerations
// ---------------------------------------------------------------------------

/// Normalized mission-level command kinds emitted by the Mission Manager.
enum class CommandType { Move, Hold, ReturnHome, AbortMission, MissionPause };

/// Origin of a command; drives arbitration priority in the Mission Manager.
enum class CommandSource { Operator, Planner, Geofence, Obstacle, Failsafe, MissionManager };

/// Flight-controller movement mode as normalized from MAVLink.
enum class FlightMode { Unknown, Manual, Hold, Guided };

/// Safety state the C2 gate derives from flight-controller telemetry.
enum class C2State { Disarmed, ArmedHold, ArmedGuided, ArmedManual };

/// Mission-level intent state owned by the Mission Manager.
enum class MissionState { Idle, PreArmCheck, Ready, ExecutingRoute, Paused, ReturnHome, Aborted };

/// Aggregated system health published by the Health Manager.
enum class HealthState { Starting, Ok, Degraded, Limited, Critical, Recovering };

/// Per-service severity reported inside a heartbeat.
enum class Severity { Ok, Warning, Degraded, Critical };

/// Outcome of a single C2 gate decision.
enum class Decision { Forward, Blocked, Stale };

// nlohmann string mappings (serialized as human-readable strings for JSONL logs).
NLOHMANN_JSON_SERIALIZE_ENUM(CommandType, {
    {CommandType::Move, "Move"},
    {CommandType::Hold, "Hold"},
    {CommandType::ReturnHome, "ReturnHome"},
    {CommandType::AbortMission, "AbortMission"},
    {CommandType::MissionPause, "MissionPause"},
})

NLOHMANN_JSON_SERIALIZE_ENUM(CommandSource, {
    {CommandSource::Operator, "Operator"},
    {CommandSource::Planner, "Planner"},
    {CommandSource::Geofence, "Geofence"},
    {CommandSource::Obstacle, "Obstacle"},
    {CommandSource::Failsafe, "Failsafe"},
    {CommandSource::MissionManager, "MissionManager"},
})

NLOHMANN_JSON_SERIALIZE_ENUM(FlightMode, {
    {FlightMode::Unknown, "Unknown"},
    {FlightMode::Manual, "Manual"},
    {FlightMode::Hold, "Hold"},
    {FlightMode::Guided, "Guided"},
})

NLOHMANN_JSON_SERIALIZE_ENUM(C2State, {
    {C2State::Disarmed, "DISARMED"},
    {C2State::ArmedHold, "ARMED_HOLD"},
    {C2State::ArmedGuided, "ARMED_GUIDED"},
    {C2State::ArmedManual, "ARMED_MANUAL"},
})

NLOHMANN_JSON_SERIALIZE_ENUM(MissionState, {
    {MissionState::Idle, "IDLE"},
    {MissionState::PreArmCheck, "PRE_ARM_CHECK"},
    {MissionState::Ready, "READY"},
    {MissionState::ExecutingRoute, "EXECUTING_ROUTE"},
    {MissionState::Paused, "PAUSED"},
    {MissionState::ReturnHome, "RETURN_HOME"},
    {MissionState::Aborted, "ABORTED"},
})

NLOHMANN_JSON_SERIALIZE_ENUM(HealthState, {
    {HealthState::Starting, "STARTING"},
    {HealthState::Ok, "OK"},
    {HealthState::Degraded, "DEGRADED"},
    {HealthState::Limited, "LIMITED"},
    {HealthState::Critical, "CRITICAL"},
    {HealthState::Recovering, "RECOVERING"},
})

NLOHMANN_JSON_SERIALIZE_ENUM(Severity, {
    {Severity::Ok, "OK"},
    {Severity::Warning, "WARNING"},
    {Severity::Degraded, "DEGRADED"},
    {Severity::Critical, "CRITICAL"},
})

NLOHMANN_JSON_SERIALIZE_ENUM(Decision, {
    {Decision::Forward, "forward"},
    {Decision::Blocked, "blocked"},
    {Decision::Stale, "stale"},
})

// Convenience string helpers (thin wrappers over the JSON enum table).
std::string to_string(CommandType v);
std::string to_string(CommandSource v);
std::string to_string(FlightMode v);
std::string to_string(C2State v);
std::string to_string(MissionState v);
std::string to_string(HealthState v);
std::string to_string(Severity v);
std::string to_string(Decision v);

// ---------------------------------------------------------------------------
// Value types
// ---------------------------------------------------------------------------

/// A single normalized command flowing Mission Manager -> C2 gate -> FC.
///
/// `monotonic_ms` is used for age/TTL checks (never goes backwards), while
/// `timestamp_ms` is wall-clock for human-readable logs. `seq` lets consumers
/// detect lost/duplicated/out-of-order commands.
struct Command {
    int schema_version = kSchemaVersion;
    CommandType type = CommandType::Hold;
    CommandSource source = CommandSource::MissionManager;
    std::uint64_t seq = 0;
    std::int64_t timestamp_ms = 0;  ///< wall-clock milliseconds
    std::int64_t monotonic_ms = 0;  ///< monotonic milliseconds
    double north_m = 0.0;           ///< NED north offset (Move only)
    double east_m = 0.0;            ///< NED east offset (Move only)
};

/// Snapshot of flight-controller telemetry consumed by the C2 gate.
struct FcState {
    bool connected = false;
    bool armed = false;
    FlightMode mode = FlightMode::Unknown;
};

/// Liveness + status report periodically emitted by every service.
struct Heartbeat {
    int schema_version = kSchemaVersion;
    std::string service;
    std::string instance_id;
    std::int64_t timestamp_ms = 0;
    std::int64_t monotonic_ms = 0;
    Severity status = Severity::Ok;
    nlohmann::json details = nlohmann::json::object();
};

/// Generic bus/record envelope: a topic, a monotonic timestamp and a payload.
struct Event {
    std::string topic;
    std::int64_t t_mono_ms = 0;
    nlohmann::json payload = nlohmann::json::object();
};

// JSON (de)serialization. Defined out-of-line to keep the header light and to
// centralize field-name contracts in one translation unit.
void to_json(nlohmann::json& j, const Command& c);
void from_json(const nlohmann::json& j, Command& c);
void to_json(nlohmann::json& j, const FcState& s);
void from_json(const nlohmann::json& j, FcState& s);
void to_json(nlohmann::json& j, const Heartbeat& h);
void from_json(const nlohmann::json& j, Heartbeat& h);
void to_json(nlohmann::json& j, const Event& e);
void from_json(const nlohmann::json& j, Event& e);

}  // namespace edge
