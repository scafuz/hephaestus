#pragma once

// MIDI mappings (spec §7.2): a source (port, channel, message, number,
// optional bank) drives a target (a parameter, a block's bypass, a rig, tap
// tempo). Plain data; the JSON form is in hep/control/midi_json.hpp.
//
// Values travel on the 0..127 scale of the sidechain (sidechain.hpp): `range`
// [lo, hi] spans the parameter's travel as its knob shows it (log taper,
// steps, enum choices), lo > hi inverts.

#include "hep/midi/message.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hep::midi {

inline constexpr int kOmni = 0;           // channel: any (else 1..16)
inline constexpr int kAnyBank = -1;       // bank: any (else 0..16383, CC0 × 128 + CC32)
inline constexpr std::size_t kMaxMappings = 512;
inline constexpr std::size_t kMaxPorts = 64;

enum class SourceType : std::uint8_t { ControlChange, ProgramChange, Note };

struct Source {
    std::string port;  // input port name; empty = any port
    int channel = kOmni;
    SourceType type = SourceType::ControlChange;
    int number = 0;    // controller, program (byte 0..127) or note
    int bank = kAnyBank; // program changes only
};

// Snapshot*: a LIVE show's snapshots (ADR-0005): number `snapshot`, the next, the previous.
enum class Action : std::uint8_t { Param, Bypass, Rig, Tap, Snapshot, SnapshotNext, SnapshotPrev };
inline constexpr int kMaxSnapshot = 999;

// Absolute: the value follows the controller (latching and momentary pedals;
// for a switch, ≥ threshold = on). Toggle: every press flips it.
enum class Mode : std::uint8_t { Absolute, Toggle };

struct Mapping {
    Source source;
    Action action = Action::Param;
    std::string node;  // Param, Bypass
    std::string param; // Param
    std::string rig;   // Rig: name in the rig library
    int snapshot = 1;  // Snapshot: 1..kMaxSnapshot
    Mode mode = Mode::Absolute;
    double rangeLo = 0.0; // Param: travel 0..127 at controller 0
    double rangeHi = 127.0; // and at 127
    int threshold = 64;   // switches and toggles: a press is a value ≥ threshold
    bool pickup = false;  // Param, Absolute: wait until the controller reaches the value (no jump)
};

// Per input port: whether it is listened to and which channel (kOmni = all).
struct PortSetting {
    std::string port;
    bool enabled = true;
    int channel = kOmni;
};

struct MidiSettings {
    std::vector<PortSetting> ports; // ports not listed: enabled, omni
    std::vector<Mapping> mappings;

    const PortSetting* port(const std::string& name) const;
};

// Empty when usable, else why not (English).
std::string checkMapping(const Mapping& m);

// The source a received message would match exactly (MIDI learn).
// Only CC, program change and note-on teach.
bool learnSource(const std::string& port, const Message& m, Source& out);

} // namespace hep::midi
