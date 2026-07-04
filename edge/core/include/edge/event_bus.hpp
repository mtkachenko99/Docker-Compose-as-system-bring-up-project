#pragma once
// event_bus.hpp - transport-agnostic publish/subscribe layer.
//
// The architecture calls for services that publish events and subscribe only to
// the topics they need (MQTT / ZeroMQ / DDS / UDS in production). Business logic
// must not depend on any broker API, so it talks to this IEventBus interface.
// InProcessBus is the in-memory implementation used by the integration demo and
// by tests; a real deployment would provide an MqttBus with the same interface.

#include <functional>
#include <string>
#include <vector>

#include "edge/schema.hpp"

namespace edge {

/// Minimal broker abstraction. Topics use '/'-separated families
/// (e.g. "fc/state", "mission/command/selected"); subscribers match by prefix.
class IEventBus {
public:
    using Handler = std::function<void(const Event&)>;

    virtual ~IEventBus() = default;

    /// Publish an event to all subscribers whose prefix matches `e.topic`.
    virtual void publish(const Event& e) = 0;

    /// Subscribe to every topic starting with `topic_prefix`
    /// (use "" to receive everything, e.g. for the Telemetry Recorder).
    virtual void subscribe(const std::string& topic_prefix, Handler handler) = 0;
};

/// Synchronous, single-threaded in-process bus: publish() invokes matching
/// handlers immediately, in subscription order. Deterministic and allocation-
/// light, which is exactly what the replay/test harness needs.
class InProcessBus final : public IEventBus {
public:
    void publish(const Event& e) override;
    void subscribe(const std::string& topic_prefix, Handler handler) override;

    /// Number of events published so far (useful for tests/metrics).
    std::size_t published() const noexcept { return published_; }

private:
    struct Subscription {
        std::string prefix;
        Handler handler;
    };
    std::vector<Subscription> subs_;
    std::size_t published_ = 0;
};

/// True iff `topic` starts with `prefix` (empty prefix matches anything).
bool topic_matches(const std::string& topic, const std::string& prefix) noexcept;

}  // namespace edge
