#include "edge/schema.hpp"

namespace edge {

// The enum<->string tables live in the header (NLOHMANN_JSON_SERIALIZE_ENUM);
// round-tripping through a json value reuses them without duplication (DRY).
template <typename E>
static std::string enum_to_string(E value) {
    return nlohmann::json(value).get<std::string>();
}

std::string to_string(CommandType v)   { return enum_to_string(v); }
std::string to_string(CommandSource v) { return enum_to_string(v); }
std::string to_string(FlightMode v)    { return enum_to_string(v); }
std::string to_string(C2State v)       { return enum_to_string(v); }
std::string to_string(MissionState v)  { return enum_to_string(v); }
std::string to_string(HealthState v)   { return enum_to_string(v); }
std::string to_string(Severity v)      { return enum_to_string(v); }
std::string to_string(Decision v)      { return enum_to_string(v); }

void to_json(nlohmann::json& j, const Command& c) {
    j = nlohmann::json{
        {"schema_version", c.schema_version},
        {"type", c.type},
        {"source", c.source},
        {"seq", c.seq},
        {"timestamp_ms", c.timestamp_ms},
        {"monotonic_ms", c.monotonic_ms},
        {"north_m", c.north_m},
        {"east_m", c.east_m},
    };
}

void from_json(const nlohmann::json& j, Command& c) {
    c.schema_version = j.value("schema_version", kSchemaVersion);
    c.type = j.value("type", CommandType::Hold);
    c.source = j.value("source", CommandSource::MissionManager);
    c.seq = j.value("seq", std::uint64_t{0});
    c.timestamp_ms = j.value("timestamp_ms", std::int64_t{0});
    c.monotonic_ms = j.value("monotonic_ms", std::int64_t{0});
    c.north_m = j.value("north_m", 0.0);
    c.east_m = j.value("east_m", 0.0);
}

void to_json(nlohmann::json& j, const FcState& s) {
    j = nlohmann::json{
        {"connected", s.connected},
        {"armed", s.armed},
        {"mode", s.mode},
    };
}

void from_json(const nlohmann::json& j, FcState& s) {
    s.connected = j.value("connected", false);
    s.armed = j.value("armed", false);
    s.mode = j.value("mode", FlightMode::Unknown);
}

void to_json(nlohmann::json& j, const Heartbeat& h) {
    j = nlohmann::json{
        {"schema_version", h.schema_version},
        {"service", h.service},
        {"instance_id", h.instance_id},
        {"timestamp_ms", h.timestamp_ms},
        {"monotonic_ms", h.monotonic_ms},
        {"status", h.status},
        {"details", h.details},
    };
}

void from_json(const nlohmann::json& j, Heartbeat& h) {
    h.schema_version = j.value("schema_version", kSchemaVersion);
    h.service = j.value("service", std::string{});
    h.instance_id = j.value("instance_id", std::string{});
    h.timestamp_ms = j.value("timestamp_ms", std::int64_t{0});
    h.monotonic_ms = j.value("monotonic_ms", std::int64_t{0});
    h.status = j.value("status", Severity::Ok);
    h.details = j.value("details", nlohmann::json::object());
}

void to_json(nlohmann::json& j, const Event& e) {
    j = nlohmann::json{
        {"t_mono_ms", e.t_mono_ms},
        {"topic", e.topic},
        {"payload", e.payload},
    };
}

void from_json(const nlohmann::json& j, Event& e) {
    e.topic = j.value("topic", std::string{});
    e.t_mono_ms = j.value("t_mono_ms", std::int64_t{0});
    e.payload = j.value("payload", nlohmann::json::object());
}

}  // namespace edge
