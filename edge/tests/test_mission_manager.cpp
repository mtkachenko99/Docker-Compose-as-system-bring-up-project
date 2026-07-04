// Mission state machine + arbitration priority tests.
#include <gtest/gtest.h>

#include "edge/clock.hpp"
#include "edge/mission_manager.hpp"

using namespace edge;

TEST(MissionManager, IdleEmitsNoMovement) {
    ManualClock clk;
    MissionManager mm(clk);
    EXPECT_EQ(mm.state(), MissionState::Idle);
    EXPECT_FALSE(mm.step().has_value());
}

TEST(MissionManager, StartProgressesToExecutingAndEmitsMove) {
    ManualClock clk;
    MissionManager mm(clk);
    mm.on_health(HealthState::Ok);
    mm.set_route_waypoint(50.0, 0.0);

    mm.on_operator(OperatorRequest::StartMission);  // Idle -> PreArmCheck
    mm.step();                                       // health OK -> Ready
    EXPECT_EQ(mm.state(), MissionState::Ready);

    mm.on_operator(OperatorRequest::StartMission);  // Ready -> ExecutingRoute
    const auto cmd = mm.step();
    ASSERT_TRUE(cmd.has_value());
    EXPECT_EQ(cmd->type, CommandType::Move);
    EXPECT_EQ(cmd->source, CommandSource::Planner);
    EXPECT_DOUBLE_EQ(cmd->north_m, 50.0);
}

TEST(MissionManager, PauseResumeCycle) {
    ManualClock clk;
    MissionManager mm(clk);
    mm.on_health(HealthState::Ok);
    mm.set_route_waypoint(1.0, 1.0);
    mm.on_operator(OperatorRequest::StartMission);
    mm.step();
    mm.on_operator(OperatorRequest::StartMission);
    mm.step();
    ASSERT_EQ(mm.state(), MissionState::ExecutingRoute);

    mm.on_operator(OperatorRequest::Pause);
    auto held = mm.step();
    EXPECT_EQ(mm.state(), MissionState::Paused);
    ASSERT_TRUE(held.has_value());
    EXPECT_EQ(held->type, CommandType::Hold);

    mm.on_operator(OperatorRequest::Resume);
    mm.step();
    EXPECT_EQ(mm.state(), MissionState::ExecutingRoute);
}

TEST(MissionManager, GeofenceBreachPreemptsRouteWithReturnHome) {
    ManualClock clk;
    MissionManager mm(clk);
    mm.on_health(HealthState::Ok);
    mm.on_operator(OperatorRequest::StartMission);
    mm.step();
    mm.on_operator(OperatorRequest::StartMission);
    mm.step();

    mm.set_geofence_breach(true);
    const auto cmd = mm.step();
    EXPECT_EQ(mm.state(), MissionState::ReturnHome);
    ASSERT_TRUE(cmd.has_value());
    EXPECT_EQ(cmd->type, CommandType::ReturnHome);
    EXPECT_EQ(cmd->source, CommandSource::Failsafe);
}

TEST(MissionManager, CriticalHealthTriggersReturnHome) {
    ManualClock clk;
    MissionManager mm(clk);
    mm.on_health(HealthState::Ok);
    mm.on_operator(OperatorRequest::StartMission);
    mm.step();
    mm.on_operator(OperatorRequest::StartMission);
    mm.step();

    mm.on_health(HealthState::Critical);
    mm.step();
    EXPECT_EQ(mm.state(), MissionState::ReturnHome);
}

TEST(MissionManager, ObstacleBlockingPausesRoute) {
    ManualClock clk;
    MissionManager mm(clk);
    mm.on_health(HealthState::Ok);
    mm.set_route_waypoint(1.0, 0.0);
    mm.on_operator(OperatorRequest::StartMission);
    mm.step();
    mm.on_operator(OperatorRequest::StartMission);
    mm.step();

    mm.set_obstacle_blocking(true);
    const auto cmd = mm.step();
    EXPECT_EQ(mm.state(), MissionState::Paused);
    ASSERT_TRUE(cmd.has_value());
    EXPECT_EQ(cmd->type, CommandType::Hold);
}

TEST(MissionManager, AbortIsStickyAndDominatesEverything) {
    ManualClock clk;
    MissionManager mm(clk);
    mm.on_health(HealthState::Ok);
    mm.on_operator(OperatorRequest::StartMission);
    mm.step();

    mm.on_operator(OperatorRequest::Abort);
    auto c1 = mm.step();
    EXPECT_EQ(mm.state(), MissionState::Aborted);
    ASSERT_TRUE(c1.has_value());
    EXPECT_EQ(c1->type, CommandType::Hold);

    // Even a geofence breach cannot move us out of ABORTED.
    mm.set_geofence_breach(true);
    mm.step();
    EXPECT_EQ(mm.state(), MissionState::Aborted);
}

TEST(MissionManager, SequenceIncrementsAndClockIsStamped) {
    ManualClock clk;
    clk.set(/*mono*/1000, /*wall*/1720000000000);
    MissionManager mm(clk);
    mm.on_health(HealthState::Ok);
    mm.on_operator(OperatorRequest::StartMission);

    const auto a = mm.step();  // Ready -> Hold, seq 1
    clk.advance(100);
    const auto b = mm.step();  // Ready -> Hold, seq 2
    ASSERT_TRUE(a && b);
    EXPECT_EQ(a->seq, 1u);
    EXPECT_EQ(b->seq, 2u);
    EXPECT_EQ(a->monotonic_ms, 1000);
    EXPECT_EQ(b->monotonic_ms, 1100);
    EXPECT_EQ(a->timestamp_ms, 1720000000000);
}
