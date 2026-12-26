#pragma once

// MIDI settings ↔ JSON (docs/midi.md). The same document is the saved file
// (<config>/midi.json) and what the protocol carries.
//
// { "version": 1,
//   "ports": [ { "port": "FCB1010", "enabled": true, "channel": 0 } ],
//   "mappings": [ { "port": "", "channel": 1, "message": "cc", "number": 20,
//                   "action": "bypass", "node": "drive1", "mode": "toggle", "threshold": 64 } ] }
//
// channel: 0 = any, else 1..16. message: "cc", "pc", "note". action: "param"
// (node, param), "bypass" (node), "rig" (rig), "tap". Optional: "bank"
// (program changes, 0..16383), "mode" ("absolute" | "toggle"), "range"
// [lo, hi] on 0..127 of the knob's travel, "threshold" (1..127), "pickup".

#include "hep/engine/graph_desc.hpp"
#include "hep/midi/mapping.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hep::control {

inline constexpr int kMidiFileVersion = 1;

struct MidiParseResult {
    std::optional<midi::MidiSettings> settings; // empty when errors is non-empty
    std::vector<Diagnostic> errors;
};

// A document with optional "ports" and "mappings" (missing = none).
MidiParseResult parseMidiSettings(std::string_view text);
std::string midiSettingsToJson(const midi::MidiSettings& settings, int indent = -1);

} // namespace hep::control
