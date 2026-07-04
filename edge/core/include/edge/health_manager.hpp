#pragma once
// health_manager.hpp - system-wide liveness and degraded-mode classification.
//
// Replaces the single /tmp/c2_healthy marker with a live view of every service:
// it tracks last-seen heartbeats, detects timeouts and classifies the global
// system into STARTING / OK / DEGRADED / LIMITED / CRITICAL / RECOVERING so the
// Mission Manager can pause, hold or refuse autonomous start.

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "edge/schema.hpp"

namespace edge {

/// Criticality tier of a service, which decides how its loss degrades the system.
///   Critical  -> loss => CRITICAL (safety dependency, e.g. C2, FC link)
///   Important -> loss => LIMITED  (mission continuity, e.g. Navigation)
///   Optional  -> loss => DEGRADED (nice-to-have, e.g. Recorder)
enum class ServiceClass { Critical, Important, Optional };

/// Per-service liveness record maintained by the Health Manager.
struct ServiceStatus {
    std::string name;
    ServiceClass klass = ServiceClass::Optional;
    std::int64_t timeout_ms = 3000;
    std::int64_t last_seen_mono_ms = -1;   ///< -1 => never seen
    Severity reported = Severity::Ok;      ///< severity from the last heartbeat
    bool timed_out = false;                ///< recomputed on each evaluate()
};

/// Aggregates heartbeats into a single global HealthState.
class HealthManager {
public:
    /// Register a service to be monitored. `timeout_ms` is the max silence
    /// before it is considered timed out.
    void register_service(const std::string& name, ServiceClass klass,
                          std::int64_t timeout_ms);

    /// Ingest a heartbeat (updates last-seen and reported severity).
    void on_heartbeat(const Heartbeat& hb);

    /// Recompute per-service timeouts and the global state at `now_mono_ms`.
    /// Returns the (possibly unchanged) global state.
    HealthState evaluate(std::int64_t now_mono_ms);

    HealthState state() const noexcept { return state_; }
    const std::vector<ServiceStatus>& services() const noexcept { return order_; }
    const ServiceStatus* find(const std::string& name) const;

private:
    // Insertion-ordered storage for a stable, demo-friendly status table.
    std::vector<ServiceStatus> order_;
    std::unordered_map<std::string, std::size_t> index_;
    HealthState state_ = HealthState::Starting;
    bool was_critical_ = false;  ///< drives the transient RECOVERING state
};

}  // namespace edge
