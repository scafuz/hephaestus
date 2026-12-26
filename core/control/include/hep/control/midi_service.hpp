#pragma once

// MIDI on the control thread: the settings (saved to a file), the mapper,
// MIDI learn, the connected input ports and the activity shown in the editor.
// It decides what a received message does; the protocol handler applies the
// commands to the graph and tells the clients (protocol_midi.cpp).

#include "hep/control/protocol.hpp"
#include "hep/midi/mapper.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace hep::control {

class MidiService {
public:
    // settingsFile: read now if it exists (a broken file is reported on stderr and ignored),
    // rewritten on every change; empty path = nothing saved (tests).
    MidiService(const ControlPlane& plane, std::filesystem::path settingsFile);

    // The default settings file: <config>/midi.json.
    static std::filesystem::path defaultFile();

    struct Received {
        std::vector<midi::Command> commands;
        bool learned = false;  // a mapping was made from this message (settings changed)
        bool activity = false; // worth showing in the editor (at most every kActivityMs per port)
    };
    Received receive(const std::string& port, const midi::Message& m, double nowSeconds);

    const midi::MidiSettings& settings() const noexcept { return mapper_.settings(); }
    // Replaces the settings and saves them; false (nothing changes) when they could not be written.
    bool setSettings(midi::MidiSettings settings);
    // The next CC, program change or note-on becomes the source of `pending` (its source is ignored):
    // its channel and number, from any port.
    void learn(midi::Mapping pending);
    void cancelLearn();
    bool learning() const noexcept { return learn_.has_value(); }

    // Connected input ports, as the MIDI backend names them; true when the list changed.
    bool setConnectedPorts(std::vector<std::string> ports);
    void graphChanged() { mapper_.graphChanged(); }

    // {"type":"midi", "ports":[{port, connected, enabled, channel}], "mappings":[…], "learning": mapping|null}
    std::string stateMessage() const;
    // {"type":"midi.activity", port, message, channel, number, value}
    static std::string activityMessage(const std::string& port, const midi::Message& m);

    static constexpr double kActivityMs = 50.0;

private:
    midi::GraphLookup lookup() const;
    bool save(const midi::MidiSettings& settings) const;

    const ControlPlane& plane_;
    std::filesystem::path file_;
    midi::Mapper mapper_;
    std::optional<midi::Mapping> learn_;
    std::vector<std::string> connected_;
    std::map<std::string, double> lastActivity_; // port → seconds
};

} // namespace hep::control
