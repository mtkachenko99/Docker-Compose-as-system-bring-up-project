#include "edge/event_bus.hpp"

namespace edge {

bool topic_matches(const std::string& topic, const std::string& prefix) noexcept {
    return topic.compare(0, prefix.size(), prefix) == 0;
}

void InProcessBus::subscribe(const std::string& topic_prefix, Handler handler) {
    subs_.push_back({topic_prefix, std::move(handler)});
}

void InProcessBus::publish(const Event& e) {
    ++published_;
    // Copy the handler list guard is unnecessary here (single-threaded), but we
    // iterate by index so a handler that subscribes mid-dispatch cannot
    // invalidate an iterator.
    for (std::size_t i = 0; i < subs_.size(); ++i) {
        if (topic_matches(e.topic, subs_[i].prefix))
            subs_[i].handler(e);
    }
}

}  // namespace edge
