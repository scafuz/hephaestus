#pragma once

// Fragments of audio blocks back into whole blocks (network threads only).
// A fixed number of slots, chosen by sequence: a block whose fragments are not
// all there when its slot is needed again is dropped. No allocation after construction.

#include "hep/netaudio/wire.hpp"

#include <cstdint>
#include <vector>

namespace hep::netaudio {

class Assembler {
public:
    Assembler(std::uint32_t channels, std::uint32_t blockFrames, std::uint32_t slots);

    // A decoded datagram whose samples sit in `block` (planar, channels ×
    // blockFrames, as decode() fills it). Returns the planar block once every
    // fragment of it is there, else nullptr. Duplicates, fragments not cut as
    // the sender must cut them, and blocks older than the one in their slot
    // (a replay) are ignored.
    const float* add(const Header& header, const float* block) noexcept;

    std::uint32_t channels() const noexcept { return channels_; }
    std::uint32_t blockFrames() const noexcept { return blockFrames_; }

private:
    struct Slot {
        std::uint32_t sequence = 0;
        bool used = false;
        std::uint64_t fragments = 0; // bit per fragment received
        bool done = false;
    };
    std::uint32_t channels_;
    std::uint32_t blockFrames_;
    std::uint32_t perFragment_;
    std::uint64_t fullMask_;
    std::vector<Slot> slots_;
    std::vector<float> samples_; // slots × channels × blockFrames
};

} // namespace hep::netaudio
