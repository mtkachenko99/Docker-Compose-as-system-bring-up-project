#include "edge/health_manager.hpp"

namespace edge {

void HealthManager::register_service(const std::string& name, ServiceClass klass,
                                     std::int64_t timeout_ms) {
    if (index_.count(name)) return;  // idempotent registration
    index_[name] = order_.size();
    order_.push_back(ServiceStatus{name, klass, timeout_ms, -1, Severity::Ok, false});
}

void HealthManager::on_heartbeat(const Heartbeat& hb) {
    auto it = index_.find(hb.service);
    if (it == index_.end()) return;  // ignore unknown services
    ServiceStatus& s = order_[it->second];
    s.last_seen_mono_ms = hb.monotonic_ms;
    s.reported = hb.status;
}

const ServiceStatus* HealthManager::find(const std::string& name) const {
    auto it = index_.find(name);
    return it == index_.end() ? nullptr : &order_[it->second];
}

HealthState HealthManager::evaluate(std::int64_t now_mono_ms) {
    bool any_never_seen = false;
    bool critical = false;    // a Critical service is down or reports Critical
    bool limited = false;     // an Important service is down
    bool degraded = false;    // an Optional service is down or any Warning/Degraded

    for (ServiceStatus& s : order_) {
        const bool seen = s.last_seen_mono_ms >= 0;
        // "timed_out" (for display) covers never-seen too, but only a service
        // that was alive and then went silent counts as a real *failure*.
        s.timed_out = !seen || (now_mono_ms - s.last_seen_mono_ms) > s.timeout_ms;
        if (!seen) any_never_seen = true;

        const bool failed = seen && s.timed_out;
        const bool down = failed || s.reported == Severity::Critical;
        if (down) {
            switch (s.klass) {
                case ServiceClass::Critical:  critical = true; break;
                case ServiceClass::Important: limited = true;  break;
                case ServiceClass::Optional:  degraded = true; break;
            }
        } else if (s.reported == Severity::Warning || s.reported == Severity::Degraded) {
            degraded = true;
        }
    }

    // Precedence: CRITICAL > (STARTING while still coming up) > LIMITED > DEGRADED > OK.
    HealthState next;
    if (critical) {
        next = HealthState::Critical;
    } else if (any_never_seen) {
        next = HealthState::Starting;  // not all services have checked in yet
    } else if (limited) {
        next = HealthState::Limited;
    } else if (degraded) {
        next = HealthState::Degraded;
    } else {
        // Fully healthy now; surface a transient RECOVERING right after a
        // critical outage clears, then settle to OK on the following evaluate().
        next = was_critical_ ? HealthState::Recovering : HealthState::Ok;
    }

    was_critical_ = (next == HealthState::Critical);
    state_ = next;
    return state_;
}

}  // namespace edge
