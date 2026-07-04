#include "edge/mission_manager.hpp"

namespace edge {

MissionManager::MissionManager(const IClock& clock) noexcept : clock_(clock) {}

Command MissionManager::make(CommandType type, CommandSource source) {
    active_source_ = source;
    Command c;
    c.type = type;
    c.source = source;
    c.seq = ++seq_;
    c.monotonic_ms = clock_.mono_ms();
    c.timestamp_ms = clock_.wall_ms();
    if (type == CommandType::Move) {
        c.north_m = route_north_m_;
        c.east_m = route_east_m_;
    }
    return c;
}

void MissionManager::on_operator(OperatorRequest req) {
    switch (req) {
        case OperatorRequest::StartMission:
            // Only start from a non-terminal, idle-ish state.
            if (state_ == MissionState::Idle)
                state_ = MissionState::PreArmCheck;
            else if (state_ == MissionState::Ready)
                state_ = MissionState::ExecutingRoute;
            break;
        case OperatorRequest::Pause:
            if (state_ == MissionState::ExecutingRoute)
                state_ = MissionState::Paused;
            break;
        case OperatorRequest::Resume:
            if (state_ == MissionState::Paused)
                state_ = MissionState::ExecutingRoute;
            break;
        case OperatorRequest::ReturnHome:
            if (state_ != MissionState::Aborted)
                state_ = MissionState::ReturnHome;
            break;
        case OperatorRequest::Abort:
            state_ = MissionState::Aborted;  // operator abort always wins
            break;
    }
}

void MissionManager::on_health(HealthState health) { health_ = health; }
void MissionManager::set_geofence_breach(bool active) { geofence_breach_ = active; }
void MissionManager::set_obstacle_blocking(bool blocking) { obstacle_blocking_ = blocking; }

void MissionManager::set_route_waypoint(double north_m, double east_m) {
    route_north_m_ = north_m;
    route_east_m_ = east_m;
    have_route_ = true;
}

std::optional<Command> MissionManager::step() {
    // --- Arbitration: safety conditions can pre-empt the mission state. -----
    // Terminal ABORTED is sticky and dominates everything.
    if (state_ != MissionState::Aborted) {
        if (health_ == HealthState::Critical || geofence_breach_)
            state_ = MissionState::ReturnHome;  // failsafe / geofence -> RTH
        else if (obstacle_blocking_ && state_ == MissionState::ExecutingRoute)
            state_ = MissionState::Paused;      // obstacle -> pause route
    }

    // Auto-progress the pre-arm gate once health reports the system is usable.
    if (state_ == MissionState::PreArmCheck &&
        (health_ == HealthState::Ok || health_ == HealthState::Degraded))
        state_ = MissionState::Ready;

    // --- Output selection ---------------------------------------------------
    std::optional<Command> out;
    switch (state_) {
        case MissionState::Idle:
        case MissionState::PreArmCheck:
            active_source_ = CommandSource::Operator;
            break;  // no movement command
        case MissionState::Ready:
            out = make(CommandType::Hold, CommandSource::MissionManager);
            break;
        case MissionState::ExecutingRoute:
            if (have_route_)
                out = make(CommandType::Move, CommandSource::Planner);
            else
                out = make(CommandType::Hold, CommandSource::MissionManager);
            break;
        case MissionState::Paused:
            out = make(CommandType::Hold, CommandSource::Operator);
            break;
        case MissionState::ReturnHome:
            out = make(CommandType::ReturnHome, CommandSource::Failsafe);
            break;
        case MissionState::Aborted:
            out = make(CommandType::Hold, CommandSource::Failsafe);
            break;
    }
    last_command_ = out;
    return out;
}

}  // namespace edge
