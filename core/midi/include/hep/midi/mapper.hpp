#pragma once

// Received messages → what the engine must do, through the mappings
// (spec §7.2). Pure and single-threaded (the control thread): the caller
// applies the actions and answers the lookups about the current graph.
//
// Port filters come first (a disabled port, or a channel other than the
// port's, is ignored), then every matching mapping acts: one controller can
// drive several targets (a macro), several controllers the same target.
// Bank select (CC0/CC32) is tracked per port and channel for program changes.

#include "hep/engine/node_descriptor.hpp"
#include "hep/midi/mapping.hpp"
#include "hep/midi/message.hpp"
#include "hep/midi/tap_tempo.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hep::midi {

struct Command {
    Action action = Action::Param;
    std::string node;
    std::string param;
    std::string rig;
    double value = 0.0;   // Param: plain value; Tap: BPM (once two taps are close enough)
    bool bypass = false;  // Bypass
    int snapshot = 0;     // Snapshot: 1-based
};

// What the mapper needs to know about the current graph.
struct GraphLookup {
    // The parameter's descriptor; nullptr when the node or parameter is not in the graph.
    std::function<const ParamDescriptor*(const std::string& node, const std::string& param)> param;
    std::function<double(const std::string& node, const std::string& param)> value; // current plain value
    std::function<bool(const std::string& node)> bypassed;
};

class Mapper {
public:
    Mapper() = default;
    explicit Mapper(MidiSettings settings);

    const MidiSettings& settings() const noexcept { return settings_; }
    // New settings; toggle, pickup and bank state start over.
    void setSettings(MidiSettings settings);
    // A new graph (a rig was loaded): pickups must catch the new values again.
    void graphChanged();

    // Whether the port and channel filters let this message through.
    bool accepts(const std::string& port, const Message& m) const;
    // nowSeconds: a monotonic clock, for tap tempo.
    std::vector<Command> handle(const std::string& port, const Message& m, double nowSeconds, const GraphLookup& graph);

private:
    struct State {
        bool pressed = false; // toggles: last value was ≥ threshold
        bool caught = false;  // pickups: the controller has met the value
        int last = -1;        // pickups: last controller value
    };
    bool matches(const Mapping& map, const std::string& port, const Message& m) const;
    std::optional<Command> act(const Mapping& map, State& state, const Message& m, double now, const GraphLookup& graph);
    std::optional<Command> actParam(const Mapping& map, State& state, const Message& m, const GraphLookup& graph);
    std::optional<Command> actBypass(const Mapping& map, State& state, const Message& m, const GraphLookup& graph);
    int bankOf(const std::string& port, std::uint8_t channel) const;
    void trackBank(const std::string& port, const Message& m);

    MidiSettings settings_;
    std::vector<State> state_; // one per mapping
    std::map<std::pair<std::string, int>, int> banks_; // (port, channel) → CC0 × 128 + CC32
    TapTempo tap_;
};

// Controller value 0..127 → plain parameter value through the mapping's range.
double valueFor(const ParamDescriptor& p, const Mapping& map, int controller) noexcept;
// Inverse, for pickup and for MIDI out feedback: the controller value that gives `value`.
int controllerFor(const ParamDescriptor& p, const Mapping& map, double value) noexcept;
// True for a message that is a press: note-on, program change, CC ≥ threshold.
bool isPress(const Mapping& map, const Message& m) noexcept;

} // namespace hep::midi
