// Event bus: prefix matching and delivery semantics.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "edge/event_bus.hpp"

using namespace edge;

TEST(EventBus, TopicPrefixMatching) {
    EXPECT_TRUE(topic_matches("fc/state", "fc/"));
    EXPECT_TRUE(topic_matches("fc/state", "fc/state"));
    EXPECT_TRUE(topic_matches("anything", ""));      // empty prefix = wildcard
    EXPECT_FALSE(topic_matches("mission/x", "fc/"));
}

TEST(EventBus, DeliversOnlyMatchingTopics) {
    InProcessBus bus;
    std::vector<std::string> fc_seen, all_seen;
    bus.subscribe("fc/", [&](const Event& e) { fc_seen.push_back(e.topic); });
    bus.subscribe("", [&](const Event& e) { all_seen.push_back(e.topic); });

    bus.publish(Event{"fc/state", 1, {}});
    bus.publish(Event{"mission/command/selected", 2, {}});
    bus.publish(Event{"fc/battery", 3, {}});

    EXPECT_EQ(fc_seen, (std::vector<std::string>{"fc/state", "fc/battery"}));
    EXPECT_EQ(all_seen.size(), 3u);
    EXPECT_EQ(bus.published(), 3u);
}

TEST(EventBus, PayloadIsDeliveredIntact) {
    InProcessBus bus;
    nlohmann::json got;
    bus.subscribe("audit/", [&](const Event& e) { got = e.payload; });
    bus.publish(Event{"audit/c2_decision", 10, {{"action", "forward"}, {"seq", 5}}});
    EXPECT_EQ(got.at("action").get<std::string>(), "forward");
    EXPECT_EQ(got.at("seq").get<int>(), 5);
}
