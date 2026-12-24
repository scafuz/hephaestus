#pragma once

// Input frames waiting for the output side, when capture and playback are two
// streams (WASAPI endpoints): the capture side pushes whatever packets the
// driver delivers, the output callback pops exactly the frames it needs.
// Single-threaded (both sides run on the audio thread); real-time safe after
// prepare(): no allocation, no locks.
//
// Clock differences between the two streams show up as a fifo that drains or
// fills: missing frames become silence, a full fifo drops its oldest frames,
// and trimTo() bounds the latency. Each returns how many frames it lost so the
// stream can count the glitch.

#include "hep/audio/sample_format.hpp"

#include <cstdint>
#include <vector>

namespace hep::audio {

class CaptureFifo {
public:
    // Allocates: call before streaming.
    void prepare(std::uint32_t channels, std::uint32_t capacityFrames);
    void reset() noexcept;

    std::uint32_t size() const noexcept { return size_; }
    std::uint32_t capacity() const noexcept { return capacity_; }

    // Interleaved driver frames (all channels). Returns the frames dropped to make room.
    std::uint32_t push(SampleFormat format, const void* interleaved, std::uint32_t frames) noexcept;
    // A packet the driver marked silent. Returns the frames dropped to make room.
    std::uint32_t pushSilence(std::uint32_t frames) noexcept;

    // Planar output, one buffer per channel. Returns the frames that were missing (zero-filled).
    std::uint32_t pop(float* const* out, std::uint32_t frames) noexcept;

    // Drops the oldest frames above `frames`. Returns how many were dropped.
    std::uint32_t trimTo(std::uint32_t frames) noexcept;

private:
    std::uint32_t makeRoom(std::uint32_t frames) noexcept;

    std::vector<std::vector<float>> rings_;
    std::uint32_t capacity_ = 0;
    std::uint32_t read_ = 0; // index of the oldest frame
    std::uint32_t size_ = 0;
};

} // namespace hep::audio
