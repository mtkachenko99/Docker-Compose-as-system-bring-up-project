#include "edge/c2_policy.hpp"

namespace edge {

C2Policy::C2Policy(std::int64_t command_ttl_ms) noexcept
    : command_ttl_ms_(command_ttl_ms) {}

C2State C2Policy::classify(const FcState& fc) noexcept {
    if (!fc.armed) return C2State::Disarmed;  // disarmed dominates the mode
    switch (fc.mode) {
        case FlightMode::Guided: return C2State::ArmedGuided;
        case FlightMode::Hold:   return C2State::ArmedHold;
        case FlightMode::Manual: return C2State::ArmedManual;
        case FlightMode::Unknown: break;
    }
    // Armed but mode not yet known: treat as HOLD (safe, non-moving) rather
    // than guessing a movement-permitting state.
    return C2State::ArmedHold;
}

C2DecisionResult C2Policy::decide(const FcState& fc, const Command& cmd,
                                  std::int64_t now_mono_ms) const {
    const C2State state = classify(fc);
    C2DecisionResult r{Decision::Blocked, state, {}};

    if (!fc.connected) {
        r.reason = "fc not connected";
        return r;
    }

    // Stale-command rejection: never act on intent older than the TTL.
    const std::int64_t age = now_mono_ms - cmd.monotonic_ms;
    if (age > command_ttl_ms_) {
        r.decision = Decision::Stale;
        r.reason = "command age " + std::to_string(age) + "ms > ttl "
                 + std::to_string(command_ttl_ms_) + "ms";
        return r;
    }

    switch (cmd.type) {
        case CommandType::Move:
            // Movement is only permitted in ARMED_GUIDED.
            if (state == C2State::ArmedGuided) {
                r.decision = Decision::Forward;
                r.reason = "move allowed in ARMED_GUIDED";
            } else {
                r.reason = "move not allowed in " + to_string(state);
            }
            break;
        case CommandType::Hold:
        case CommandType::ReturnHome:
            // Safety-preserving actions are allowed whenever the vehicle is armed.
            if (fc.armed) {
                r.decision = Decision::Forward;
                r.reason = to_string(cmd.type) + " allowed while armed";
            } else {
                r.reason = to_string(cmd.type) + " ignored while disarmed";
            }
            break;
        case CommandType::MissionPause:
        case CommandType::AbortMission:
            // Mission-level bookkeeping; never a direct FC movement command.
            r.reason = to_string(cmd.type) + " is mission-level, not forwarded to FC";
            break;
    }
    return r;
}

}  // namespace edge
