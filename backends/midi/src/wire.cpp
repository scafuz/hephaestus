#include "hep/midi_io/wire.hpp"

namespace hep::midi_io {
namespace {

// Bytes of a message by its status (running status is never produced here).
std::size_t lengthOf(std::uint8_t status) noexcept {
    if (status >= 0xF8) return 1;               // real-time
    if (status >= 0xF0) return 0;               // system common and SysEx: not used
    const std::uint8_t high = status & 0xF0;
    return (high == 0xC0 || high == 0xD0) ? 2 : 3;
}

std::size_t fill(std::uint8_t status, std::uint8_t d1, std::uint8_t d2, std::uint8_t out[3]) noexcept {
    const std::size_t n = lengthOf(status);
    out[0] = status;
    out[1] = d1 & 0x7F;
    out[2] = d2 & 0x7F;
    return n;
}

} // namespace

std::size_t umpWords(std::uint32_t first) noexcept {
    static constexpr std::uint8_t kWords[16] = {1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4};
    return kWords[first >> 28];
}

std::size_t umpToBytes(std::uint32_t first, std::uint8_t out[3]) noexcept {
    const std::uint32_t type = first >> 28;
    const auto status = static_cast<std::uint8_t>(first >> 16);
    const auto d1 = static_cast<std::uint8_t>(first >> 8);
    const auto d2 = static_cast<std::uint8_t>(first);
    if (type == 0x1 && status >= 0xF8) return fill(status, 0, 0, out);
    if (type == 0x2 && status >= 0x80 && status < 0xF0) return fill(status, d1, d2, out);
    return 0;
}

std::size_t shortMessageToBytes(std::uint32_t packed, std::uint8_t out[3]) noexcept {
    const auto status = static_cast<std::uint8_t>(packed);
    if (status < 0x80) return 0;
    return fill(status, static_cast<std::uint8_t>(packed >> 8), static_cast<std::uint8_t>(packed >> 16), out);
}

} // namespace hep::midi_io
