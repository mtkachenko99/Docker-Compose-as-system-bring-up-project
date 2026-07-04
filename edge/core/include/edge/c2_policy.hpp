#pragma once
// c2_policy.hpp - the safety gate, expressed as pure logic.
//
// This is the single most safety-critical decision in the platform: given the
// current flight-controller state and an incoming command, may the command
// reach the FC? Extracting it from the MAVSDK-bound controller means the exact
// policy can be unit-tested and deterministically replayed.

#include <string>

#include "edge/schema.hpp"

namespace edge {

/// Result of a single gate evaluation: the decision, the derived C2 state and a
/// human-readable reason for the audit log.
struct C2DecisionResult {
    Decision decision = Decision::Blocked;
    C2State state = C2State::Disarmed;
    std::string reason;
};

/// Stateless safety gate. It owns policy (what is allowed), not mechanism
/// (how to talk to the FC). Mission Manager decides *what* to do; C2Policy
/// decides *whether it is currently safe and allowed*.
class C2Policy {
public:
    /// \param command_ttl_ms Commands older than this (by monotonic age) are
    ///        rejected as stale to avoid acting on outdated intent.
    explicit C2Policy(std::int64_t command_ttl_ms = 2000) noexcept;

    /// Derive the coarse safety state from raw FC telemetry.
    /// Disarmed dominates the flight mode (armed==false => DISARMED).
    static C2State classify(const FcState& fc) noexcept;

    /// Evaluate whether `cmd` may be forwarded given `fc` at time `now_mono_ms`.
    C2DecisionResult decide(const FcState& fc, const Command& cmd,
                            std::int64_t now_mono_ms) const;

    std::int64_t command_ttl_ms() const noexcept { return command_ttl_ms_; }

private:
    std::int64_t command_ttl_ms_;
};

}  // namespace edge
