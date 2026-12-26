#pragma once

// Byte stream → messages (spec §7.2 "robust parser"): running status,
// real-time bytes in the middle of a message, incomplete messages dropped when
// a new status arrives, SysEx skipped whatever its length (never buffered),
// stray data bytes ignored. No allocation: safe on any thread.

#include "hep/midi/message.hpp"

#include <cstddef>
#include <cstdint>

namespace hep::midi {

class Parser {
public:
    // Calls emit(const Message&) for every complete message in `bytes`.
    template <typename Emit> void feed(const std::uint8_t* bytes, std::size_t count, Emit&& emit) {
        for (std::size_t i = 0; i < count; ++i) {
            Message m;
            if (push(bytes[i], m)) emit(m);
        }
    }

    // One byte; true when it completes `out`.
    bool push(std::uint8_t byte, Message& out) noexcept;
    void reset() noexcept;

private:
    std::uint8_t status_ = 0; // running status (0 = none)
    std::uint8_t data_[2] = {0, 0};
    std::uint8_t have_ = 0;
    bool sysex_ = false;
};

} // namespace hep::midi
