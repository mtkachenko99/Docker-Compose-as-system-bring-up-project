#pragma once
// clock.hpp - injectable time source.
//
// Age/TTL/timeout logic is at the heart of the safety behaviour (stale-command
// rejection, heartbeat timeouts). To keep that logic deterministically testable
// we never call std::chrono directly inside domain classes; instead they take
// an IClock. Production wires SteadyClock, tests wire ManualClock.

#include <chrono>
#include <cstdint>

namespace edge {

/// Abstract dual clock: a never-decreasing monotonic source for age checks and
/// a wall-clock source for human-readable logs.
class IClock {
public:
    virtual ~IClock() = default;
    /// Monotonic milliseconds; guaranteed non-decreasing across calls.
    virtual std::int64_t mono_ms() const = 0;
    /// Wall-clock milliseconds since the Unix epoch.
    virtual std::int64_t wall_ms() const = 0;
};

/// Real clock backed by std::chrono steady/system clocks.
class SteadyClock final : public IClock {
public:
    std::int64_t mono_ms() const override {
        using namespace std::chrono;
        return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    }
    std::int64_t wall_ms() const override {
        using namespace std::chrono;
        return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }
};

/// Deterministic clock for tests; time only moves when explicitly advanced.
class ManualClock final : public IClock {
public:
    std::int64_t mono_ms() const override { return mono_; }
    std::int64_t wall_ms() const override { return wall_; }

    /// Advance both clocks by `ms` (monotonic and wall move together).
    void advance(std::int64_t ms) noexcept {
        mono_ += ms;
        wall_ += ms;
    }
    void set(std::int64_t mono, std::int64_t wall) noexcept {
        mono_ = mono;
        wall_ = wall;
    }

private:
    std::int64_t mono_ = 0;
    std::int64_t wall_ = 1'720'000'000'000;  // arbitrary fixed epoch for readable logs
};

}  // namespace edge
