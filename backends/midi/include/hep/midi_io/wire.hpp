#pragma once

// What the platform APIs hand over → MIDI 1.0 bytes for hep::midi::Parser.
// Pure, testable on any platform.

#include <cstddef>
#include <cstdint>

namespace hep::midi_io {

// Words of the Universal MIDI Packet that starts with `first` (its message type).
std::size_t umpWords(std::uint32_t first) noexcept;

// One UMP (MIDI 1.0 protocol, as CoreMIDI delivers with kMIDIProtocol_1_0) →
// bytes. System real-time and MIDI 1.0 channel voice messages give 1 to 3
// bytes; anything else (SysEx, utility, MIDI 2.0) gives 0.
std::size_t umpToBytes(std::uint32_t first, std::uint8_t out[3]) noexcept;

// A WinMM short message (MIM_DATA dwParam1: status | data1 << 8 | data2 << 16) → bytes.
std::size_t shortMessageToBytes(std::uint32_t packed, std::uint8_t out[3]) noexcept;

} // namespace hep::midi_io
