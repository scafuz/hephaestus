#pragma once

// MIDI input ports of the platform (CoreMIDI on macOS, WinMM on Windows;
// none elsewhere yet). Every port present is listened to: which ones count is
// decided later by the settings (MidiService), so a port turned off in the
// editor needs no reconnection. Bytes arrive on the system's MIDI thread and
// wait in a bounded queue for the control thread; nothing here runs on the
// audio thread.

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace hep::midi_io {

struct InputEvent {
    std::string port;
    std::vector<std::uint8_t> bytes;
};

// Filled by MIDI threads, drained by the control thread.
class InputQueue {
public:
    static constexpr std::size_t kMaxEvents = 4096; // beyond this, events are dropped and counted

    void push(const std::string& port, const std::uint8_t* bytes, std::size_t count);
    std::vector<InputEvent> drain();
    // Returns when an event arrives or after `timeout`.
    void waitFor(std::chrono::milliseconds timeout);
    std::uint64_t dropped() const;

private:
    mutable std::mutex mutex_;
    std::condition_variable ready_;
    std::vector<InputEvent> events_;
    std::uint64_t dropped_ = 0;
};

class MidiInputs {
public:
    virtual ~MidiInputs() = default;
    // Listens to ports that appeared, forgets those that left; the names of the ports present.
    // Names are unique (a second identical device gets " 2"). Control thread.
    virtual std::vector<std::string> refresh() = 0;
    InputQueue& queue() noexcept { return queue_; }
    // Name of the MIDI system, for messages ("CoreMIDI", "WinMM", "none").
    virtual const char* systemName() const noexcept = 0;

protected:
    InputQueue queue_;
};

// The platform's inputs; never null (a system without MIDI support lists no port).
std::unique_ptr<MidiInputs> createMidiInputs();

// "name", "name 2", … for repeated names, in order.
std::vector<std::string> uniqueNames(const std::vector<std::string>& names);

} // namespace hep::midi_io
