#pragma once

// MIDI 1.0 messages as the engine uses them (spec §7.2). Channels are 0..15
// here; people see 1..16. Program numbers are bytes 0..127; the editor shows
// them as 1..128 (docs/midi.md).

#include <cstdint>

namespace hep::midi {

inline constexpr std::uint8_t kChannels = 16;
inline constexpr std::uint8_t kMaxData = 127;

enum class Kind : std::uint8_t {
    NoteOff,
    NoteOn, // velocity > 0; a note-on with velocity 0 arrives as NoteOff
    PolyPressure,
    ControlChange,
    ProgramChange,
    ChannelPressure,
    PitchBend, // value() = 0..16383, centre 8192
    Clock,
    Start,
    Continue,
    Stop,
    ActiveSensing,
    Reset,
};

struct Message {
    Kind kind = Kind::ControlChange;
    std::uint8_t channel = 0; // 0..15, channel messages only
    std::uint8_t data1 = 0;   // note, controller or program number
    std::uint8_t data2 = 0;   // velocity, controller value, pressure

    int value() const noexcept { return kind == Kind::PitchBend ? data1 | (data2 << 7) : data2; }
    bool isChannel() const noexcept { return kind <= Kind::PitchBend; }

    static Message cc(std::uint8_t channel, std::uint8_t number, std::uint8_t value) noexcept {
        return {Kind::ControlChange, channel, number, value};
    }
    static Message program(std::uint8_t channel, std::uint8_t number) noexcept {
        return {Kind::ProgramChange, channel, number, 0};
    }
    static Message noteOn(std::uint8_t channel, std::uint8_t note, std::uint8_t velocity) noexcept {
        return {Kind::NoteOn, channel, note, velocity};
    }
    static Message noteOff(std::uint8_t channel, std::uint8_t note) noexcept { return {Kind::NoteOff, channel, note, 0}; }
};

} // namespace hep::midi
