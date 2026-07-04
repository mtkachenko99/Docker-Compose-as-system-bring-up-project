#pragma once
// mission_manager.hpp - owns mission intent and command arbitration.
//
// Policy vs mechanism: the Mission Manager decides *what* the vehicle should
// attempt next by running a mission state machine and arbitrating between
// operator, planner, geofence, obstacle and failsafe inputs. It never talks to
// the FC directly - it emits a single normalized Command that the C2 gate then
// authorizes.

#include <cstdint>
#include <optional>

#include "edge/clock.hpp"
#include "edge/schema.hpp"

namespace edge {

/// Operator / high-level intents that drive mission-state transitions.
enum class OperatorRequest { StartMission, Pause, Resume, ReturnHome, Abort };

/// Mission Manager: a deterministic state machine plus priority arbitration.
///
/// Arbitration priority (highest first):
///   1. failsafe / operator abort      -> ABORTED (hold)
///   2. failsafe / critical health     -> RETURN_HOME
///   3. geofence breach                -> RETURN_HOME
///   4. obstacle blocking / pause      -> PAUSED (hold)
///   5. normal route following         -> EXECUTING_ROUTE (move)
class MissionManager {
public:
    explicit MissionManager(const IClock& clock) noexcept;

    // --- Inputs (edge-triggered where noted) --------------------------------
    void on_operator(OperatorRequest req);
    void on_health(HealthState health);         ///< latest global health
    void set_geofence_breach(bool active);       ///< level-triggered condition
    void set_obstacle_blocking(bool blocking);    ///< level-triggered condition
    void set_route_waypoint(double north_m, double east_m);  ///< next planner target

    /// Advance the state machine and return the command to emit this step
    /// (std::nullopt when the current state emits no movement, e.g. IDLE).
    /// Also stamps seq/timestamps and records the active source.
    std::optional<Command> step();

    // --- Observability ------------------------------------------------------
    MissionState state() const noexcept { return state_; }
    CommandSource active_source() const noexcept { return active_source_; }
    const std::optional<Command>& last_command() const noexcept { return last_command_; }

private:
    Command make(CommandType type, CommandSource source);

    const IClock& clock_;
    MissionState state_ = MissionState::Idle;
    CommandSource active_source_ = CommandSource::Operator;

    // Latched conditions arbitrated on every step().
    bool geofence_breach_ = false;
    bool obstacle_blocking_ = false;
    HealthState health_ = HealthState::Starting;

    double route_north_m_ = 0.0;
    double route_east_m_ = 0.0;
    bool have_route_ = false;

    std::uint64_t seq_ = 0;
    std::optional<Command> last_command_;
};

}  // namespace edge
