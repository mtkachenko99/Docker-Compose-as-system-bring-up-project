// Contract tests: enum<->string tables and struct JSON round-trips.
#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include "edge/schema.hpp"

using namespace edge;

TEST(Schema, EnumStringRoundTrip) {
    EXPECT_EQ(to_string(C2State::ArmedGuided), "ARMED_GUIDED");
    EXPECT_EQ(to_string(MissionState::ExecutingRoute), "EXECUTING_ROUTE");
    EXPECT_EQ(to_string(HealthState::Critical), "CRITICAL");
    EXPECT_EQ(to_string(Decision::Forward), "forward");
    // Parse back through the JSON enum table.
    EXPECT_EQ(nlohmann::json("Guided").get<FlightMode>(), FlightMode::Guided);
}

TEST(Schema, CommandJsonRoundTrip) {
    Command c;
    c.type = CommandType::Move;
    c.source = CommandSource::Planner;
    c.seq = 7;
    c.timestamp_ms = 1720000000000;
    c.monotonic_ms = 12345;
    c.north_m = 50.5;
    c.east_m = -3.25;

    const nlohmann::json j = c;
    const auto back = j.get<Command>();

    EXPECT_EQ(back.type, CommandType::Move);
    EXPECT_EQ(back.source, CommandSource::Planner);
    EXPECT_EQ(back.seq, 7u);
    EXPECT_EQ(back.timestamp_ms, 1720000000000);
    EXPECT_EQ(back.monotonic_ms, 12345);
    EXPECT_DOUBLE_EQ(back.north_m, 50.5);
    EXPECT_DOUBLE_EQ(back.east_m, -3.25);
    EXPECT_EQ(back.schema_version, kSchemaVersion);
}

TEST(Schema, HeartbeatCarriesDetailsAndVersion) {
    Heartbeat hb;
    hb.service = "c2_service";
    hb.status = Severity::Degraded;
    hb.details = {{"fc_connected", true}, {"last_waypoint_age_ms", 120}};

    const nlohmann::json j = hb;
    const auto back = j.get<Heartbeat>();

    EXPECT_EQ(back.service, "c2_service");
    EXPECT_EQ(back.status, Severity::Degraded);
    EXPECT_TRUE(back.details.at("fc_connected").get<bool>());
    EXPECT_EQ(back.schema_version, kSchemaVersion);
}

TEST(Schema, EventDefaultsAreParseTolerant) {
    // Missing optional fields fall back to defaults (forward-compat).
    const auto e = nlohmann::json{{"topic", "fc/state"}}.get<Event>();
    EXPECT_EQ(e.topic, "fc/state");
    EXPECT_EQ(e.t_mono_ms, 0);
    EXPECT_TRUE(e.payload.is_object());
}
