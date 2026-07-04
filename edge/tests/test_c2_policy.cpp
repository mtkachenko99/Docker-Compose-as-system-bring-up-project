// The safety-gate is the most critical logic in the platform; test it thoroughly.
#include <gtest/gtest.h>

#include "edge/c2_policy.hpp"

using namespace edge;

namespace {

Command move(std::int64_t mono_ms = 0) {
    Command c;
    c.type = CommandType::Move;
    c.source = CommandSource::Planner;
    c.monotonic_ms = mono_ms;
    c.north_m = 10.0;
    return c;
}

}  // namespace

TEST(C2Policy, ClassifyDisarmedDominatesMode) {
    EXPECT_EQ(C2Policy::classify({true, false, FlightMode::Guided}), C2State::Disarmed);
    EXPECT_EQ(C2Policy::classify({true, true, FlightMode::Guided}), C2State::ArmedGuided);
    EXPECT_EQ(C2Policy::classify({true, true, FlightMode::Hold}), C2State::ArmedHold);
    EXPECT_EQ(C2Policy::classify({true, true, FlightMode::Manual}), C2State::ArmedManual);
    // Armed but mode unknown => conservative HOLD, never a moving state.
    EXPECT_EQ(C2Policy::classify({true, true, FlightMode::Unknown}), C2State::ArmedHold);
}

TEST(C2Policy, ForwardsMoveOnlyInArmedGuided) {
    C2Policy gate;
    const auto r = gate.decide({true, true, FlightMode::Guided}, move(/*mono*/0), /*now*/0);
    EXPECT_EQ(r.decision, Decision::Forward);
    EXPECT_EQ(r.state, C2State::ArmedGuided);
}

TEST(C2Policy, BlocksMoveInManualHoldDisarmed) {
    C2Policy gate;
    for (auto fc : {FcState{true, true, FlightMode::Manual},
                    FcState{true, true, FlightMode::Hold},
                    FcState{true, false, FlightMode::Guided}}) {
        const auto r = gate.decide(fc, move(0), 0);
        EXPECT_EQ(r.decision, Decision::Blocked) << to_string(r.state);
    }
}

TEST(C2Policy, BlocksWhenFcNotConnected) {
    C2Policy gate;
    const auto r = gate.decide({false, true, FlightMode::Guided}, move(0), 0);
    EXPECT_EQ(r.decision, Decision::Blocked);
    EXPECT_EQ(r.reason, "fc not connected");
}

TEST(C2Policy, RejectsStaleCommandBeyondTtl) {
    C2Policy gate(/*ttl_ms=*/500);
    // Command stamped at t=0, evaluated at t=600 => age 600 > 500.
    const auto r = gate.decide({true, true, FlightMode::Guided}, move(0), 600);
    EXPECT_EQ(r.decision, Decision::Stale);
}

TEST(C2Policy, FreshCommandAtTtlBoundaryIsAllowed) {
    C2Policy gate(/*ttl_ms=*/500);
    const auto r = gate.decide({true, true, FlightMode::Guided}, move(0), 500);
    EXPECT_EQ(r.decision, Decision::Forward);  // age == ttl is not yet stale
}

TEST(C2Policy, HoldForwardedWhileArmedRegardlessOfMode) {
    C2Policy gate;
    Command hold;
    hold.type = CommandType::Hold;
    EXPECT_EQ(gate.decide({true, true, FlightMode::Manual}, hold, 0).decision, Decision::Forward);
    EXPECT_EQ(gate.decide({true, false, FlightMode::Manual}, hold, 0).decision, Decision::Blocked);
}

TEST(C2Policy, MissionLevelCommandsAreNotForwarded) {
    C2Policy gate;
    for (auto t : {CommandType::AbortMission, CommandType::MissionPause}) {
        Command c;
        c.type = t;
        EXPECT_EQ(gate.decide({true, true, FlightMode::Guided}, c, 0).decision, Decision::Blocked);
    }
}
