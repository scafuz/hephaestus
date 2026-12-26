#include "hep/midi/parser.hpp"

namespace hep::midi {

namespace {

// Data bytes a channel status needs: program change and channel pressure take one.
std::uint8_t dataBytes(std::uint8_t status) noexcept {
    const std::uint8_t high = status & 0xF0;
    return (high == 0xC0 || high == 0xD0) ? 1 : 2;
}

bool realTime(std::uint8_t byte, Message& out) noexcept {
    switch (byte) {
    case 0xF8: out = {Kind::Clock, 0, 0, 0}; return true;
    case 0xFA: out = {Kind::Start, 0, 0, 0}; return true;
    case 0xFB: out = {Kind::Continue, 0, 0, 0}; return true;
    case 0xFC: out = {Kind::Stop, 0, 0, 0}; return true;
    case 0xFE: out = {Kind::ActiveSensing, 0, 0, 0}; return true;
    case 0xFF: out = {Kind::Reset, 0, 0, 0}; return true;
    default: return false; // 0xF9, 0xFD: undefined, ignored
    }
}

Message channelMessage(std::uint8_t status, const std::uint8_t* data) noexcept {
    const auto channel = static_cast<std::uint8_t>(status & 0x0F);
    switch (status & 0xF0) {
    case 0x80: return {Kind::NoteOff, channel, data[0], data[1]};
    case 0x90: return {data[1] == 0 ? Kind::NoteOff : Kind::NoteOn, channel, data[0], data[1]};
    case 0xA0: return {Kind::PolyPressure, channel, data[0], data[1]};
    case 0xB0: return {Kind::ControlChange, channel, data[0], data[1]};
    case 0xC0: return {Kind::ProgramChange, channel, data[0], 0};
    case 0xD0: return {Kind::ChannelPressure, channel, 0, data[0]};
    default: return {Kind::PitchBend, channel, data[0], data[1]};
    }
}

} // namespace

void Parser::reset() noexcept {
    status_ = 0;
    have_ = 0;
    sysex_ = false;
}

bool Parser::push(std::uint8_t byte, Message& out) noexcept {
    if (byte >= 0xF8) return realTime(byte, out); // anywhere, even inside a message or a SysEx
    if (byte & 0x80) {
        have_ = 0;
        sysex_ = byte == 0xF0;
        // System common (F1..F7) cancels running status; its data bytes are then ignored.
        status_ = byte < 0xF0 ? byte : 0;
        return false;
    }
    if (sysex_ || status_ == 0) return false; // SysEx body, or data with no status
    data_[have_++] = byte;
    if (have_ < dataBytes(status_)) return false;
    have_ = 0; // running status: the next data bytes reuse status_
    out = channelMessage(status_, data_);
    return true;
}

} // namespace hep::midi
