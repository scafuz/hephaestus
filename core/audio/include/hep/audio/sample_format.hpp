#pragma once

// Sample formats audio drivers use (ASIO buffers, WASAPI frames) to and from
// the engine's planar float. Little-endian, as on every target. Real-time
// safe: no allocation, no locks.
//
// `stride` is in samples: 1 for a channel's own buffer (ASIO), the channel
// count for interleaved frames (WASAPI), with `data` pointing at the channel's
// first sample.

#include <cstdint>

namespace hep::audio {

enum class SampleFormat {
    Int16,
    Int24,     // packed, 3 bytes
    Int32,
    Int24In32, // 24 significant bits in the low part of a 32-bit word (ASIO Int32LSB24)
    Float32,
};

std::uint32_t bytesPerSample(SampleFormat format) noexcept;

// Driver samples to floats in [-1, 1).
void toFloat(SampleFormat format, const void* data, std::uint32_t stride, float* out, std::uint32_t frames) noexcept;

// Floats to driver samples, clipped to the format's range (never wrapped).
void fromFloat(const float* in, std::uint32_t frames, SampleFormat format, void* data, std::uint32_t stride) noexcept;

} // namespace hep::audio
