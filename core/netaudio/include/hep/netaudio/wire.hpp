#pragma once

// hep_netaudio wire format (ADR-0006 §5): audio blocks between a plugin and a
// unit over UDP. Little-endian. One datagram = a header, planar float32 samples
// for a range of frames of one block, and a 64-bit SipHash-2-4 tag keyed with
// the session key, so nobody else on the LAN can inject audio into a session.
//
//   0  magic "HEPA"         4  version (1)   5  kind   6  channels   7  flags
//   8  session id (u32)     12 block sequence (u32)
//   16 block frames (u16)   18 first frame (u16)   20 frames here (u16)   22 reserved
//   24 samples: channel 0 [frames here], channel 1 ..., then the 8-byte tag

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace hep::netaudio {

inline constexpr std::uint32_t kMagic = 0x41504548; // "HEPA" read as little-endian
inline constexpr std::uint8_t kVersion = 1;
inline constexpr std::size_t kHeaderBytes = 24;
inline constexpr std::size_t kTagBytes = 8;
// Fits a 1500-byte Ethernet MTU with IPv6 and UDP headers: no jumbo frames.
inline constexpr std::size_t kMaxDatagram = 1400;
inline constexpr std::uint32_t kMaxChannels = 16;
inline constexpr std::uint32_t kMaxBlockFrames = 4096;

using SessionKey = std::array<std::uint8_t, 16>;

enum class Kind : std::uint8_t {
    ToUnit = 1,   // the DAW's input, to process
    FromUnit = 2, // processed, same sequence
};

enum Flags : std::uint8_t {
    kOffline = 1, // a bounce: the plugin waits for every block
};

struct Header {
    Kind kind = Kind::ToUnit;
    std::uint8_t channels = 0;
    std::uint8_t flags = 0;
    std::uint32_t session = 0;
    std::uint32_t sequence = 0;
    std::uint16_t blockFrames = 0;
    std::uint16_t firstFrame = 0;
    std::uint16_t frames = 0;
};

// Frames of one channel set that fit one datagram.
std::uint32_t framesPerDatagram(std::uint32_t channels) noexcept;

// Writes header, the frames [firstFrame, firstFrame + frames) of `planar`
// (channels × blockFrames samples) and the tag into `out`. Returns the
// datagram size, 0 if it does not fit or the header is inconsistent.
std::size_t encode(const Header& header, const float* planar, const SessionKey& key, std::span<std::uint8_t> out) noexcept;

// A datagram checked (size, magic, version, ranges, tag) and its header; the
// samples are copied into `planar` (channels × blockFrames) at their frames.
std::optional<Header> decode(std::span<const std::uint8_t> datagram, const SessionKey& key, float* planar,
                             std::size_t planarCapacity) noexcept;

// SipHash-2-4 (Aumasson & Bernstein), 64-bit.
std::uint64_t siphash24(const SessionKey& key, std::span<const std::uint8_t> data) noexcept;

} // namespace hep::netaudio
