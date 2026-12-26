#include "hep/midi_io/midi_inputs.hpp"

#include <map>

namespace hep::midi_io {

void InputQueue::push(const std::string& port, const std::uint8_t* bytes, std::size_t count) {
    {
        std::lock_guard lock(mutex_);
        if (events_.size() >= kMaxEvents) {
            ++dropped_;
            return;
        }
        events_.push_back({port, std::vector<std::uint8_t>(bytes, bytes + count)});
    }
    ready_.notify_one();
}

std::vector<InputEvent> InputQueue::drain() {
    std::lock_guard lock(mutex_);
    std::vector<InputEvent> out;
    out.swap(events_);
    return out;
}

void InputQueue::waitFor(std::chrono::milliseconds timeout) {
    std::unique_lock lock(mutex_);
    ready_.wait_for(lock, timeout, [this] { return !events_.empty(); });
}

std::uint64_t InputQueue::dropped() const {
    std::lock_guard lock(mutex_);
    return dropped_;
}

std::vector<std::string> uniqueNames(const std::vector<std::string>& names) {
    std::map<std::string, int> seen;
    std::vector<std::string> out;
    for (const auto& n : names) {
        const int count = ++seen[n];
        out.push_back(count == 1 ? n : n + " " + std::to_string(count));
    }
    return out;
}

} // namespace hep::midi_io
