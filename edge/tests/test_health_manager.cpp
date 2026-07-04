// Health aggregation: timeouts, degraded tiers and the recovering transition.
#include <gtest/gtest.h>

#include "edge/health_manager.hpp"

using namespace edge;

namespace {

Heartbeat beat(const std::string& svc, std::int64_t mono, Severity sev = Severity::Ok) {
    Heartbeat hb;
    hb.service = svc;
    hb.monotonic_ms = mono;
    hb.status = sev;
    return hb;
}

HealthManager make_hm() {
    HealthManager hm;
    hm.register_service("c2_service", ServiceClass::Critical, 1000);
    hm.register_service("navigation", ServiceClass::Important, 1000);
    hm.register_service("recorder", ServiceClass::Optional, 1000);
    return hm;
}

}  // namespace

TEST(HealthManager, StartingUntilAllSeen) {
    HealthManager hm = make_hm();
    EXPECT_EQ(hm.evaluate(0), HealthState::Starting);      // none seen yet
    hm.on_heartbeat(beat("c2_service", 0));
    EXPECT_EQ(hm.evaluate(0), HealthState::Starting);      // still missing two
}

TEST(HealthManager, OkWhenAllFresh) {
    HealthManager hm = make_hm();
    for (const char* s : {"c2_service", "navigation", "recorder"})
        hm.on_heartbeat(beat(s, 0));
    EXPECT_EQ(hm.evaluate(0), HealthState::Ok);
}

TEST(HealthManager, OptionalTimeoutIsDegraded) {
    HealthManager hm = make_hm();
    hm.on_heartbeat(beat("c2_service", 0));
    hm.on_heartbeat(beat("navigation", 0));
    hm.on_heartbeat(beat("recorder", 0));
    // recorder goes silent; the other two keep beating.
    hm.on_heartbeat(beat("c2_service", 2000));
    hm.on_heartbeat(beat("navigation", 2000));
    EXPECT_EQ(hm.evaluate(2000), HealthState::Degraded);
}

TEST(HealthManager, ImportantTimeoutIsLimited) {
    HealthManager hm = make_hm();
    for (const char* s : {"c2_service", "navigation", "recorder"})
        hm.on_heartbeat(beat(s, 0));
    hm.on_heartbeat(beat("c2_service", 2000));
    hm.on_heartbeat(beat("recorder", 2000));
    EXPECT_EQ(hm.evaluate(2000), HealthState::Limited);  // navigation timed out
}

TEST(HealthManager, CriticalTimeoutIsCritical) {
    HealthManager hm = make_hm();
    for (const char* s : {"c2_service", "navigation", "recorder"})
        hm.on_heartbeat(beat(s, 0));
    hm.on_heartbeat(beat("navigation", 2000));
    hm.on_heartbeat(beat("recorder", 2000));
    EXPECT_EQ(hm.evaluate(2000), HealthState::Critical);  // c2_service timed out
}

TEST(HealthManager, ReportedCriticalSeverityIsCritical) {
    HealthManager hm = make_hm();
    hm.on_heartbeat(beat("c2_service", 0, Severity::Critical));
    hm.on_heartbeat(beat("navigation", 0));
    hm.on_heartbeat(beat("recorder", 0));
    EXPECT_EQ(hm.evaluate(0), HealthState::Critical);
}

TEST(HealthManager, RecoveringTransitionAfterCriticalClears) {
    HealthManager hm = make_hm();
    for (const char* s : {"c2_service", "navigation", "recorder"})
        hm.on_heartbeat(beat(s, 0));
    hm.on_heartbeat(beat("navigation", 2000));
    hm.on_heartbeat(beat("recorder", 2000));
    ASSERT_EQ(hm.evaluate(2000), HealthState::Critical);

    // c2_service comes back at t=2000; system briefly reports RECOVERING.
    hm.on_heartbeat(beat("c2_service", 2000));
    EXPECT_EQ(hm.evaluate(2000), HealthState::Recovering);
    // Then settles to OK on the next evaluation.
    EXPECT_EQ(hm.evaluate(2000), HealthState::Ok);
}

TEST(HealthManager, PerServiceTimeoutFlagIsQueryable) {
    HealthManager hm = make_hm();
    hm.on_heartbeat(beat("c2_service", 0));
    hm.evaluate(2000);
    const ServiceStatus* c2 = hm.find("c2_service");
    ASSERT_NE(c2, nullptr);
    EXPECT_TRUE(c2->timed_out);
    EXPECT_EQ(hm.find("navigation")->last_seen_mono_ms, -1);  // never seen
}
