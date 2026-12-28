#pragma once

// The user's rig library on the engine side: whole graph documents saved
// under a name, so a MIDI program change can recall a rig with no editor
// open (spec §7.2). One file per rig in the store directory, named from the
// rig name's bytes (rig-<hex>.json), holding the graph document itself;
// rewritten atomically. Factory rigs ship with the UI and are saved here
// when the player puts them in the library. Control thread only.

#include "hep/engine/graph_desc.hpp"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace hep::control {

class RigStore {
public:
    static constexpr std::size_t kMaxNameBytes = 64;
    static constexpr std::size_t kMaxRigs = 10000; // as many as a player keeps; a bound so a full disk folder cannot exhaust memory

    struct Result {
        bool ok = false;
        std::string code; // invalid_name, too_many, not_found, io_error
        std::string message;
    };

    // Creates the directory if needed and reads every rig file (unreadable ones are skipped).
    explicit RigStore(std::filesystem::path dir);
    // Next to the block presets.
    static std::filesystem::path defaultDirectory();

    std::vector<std::string> names() const; // sorted
    const GraphDesc* find(const std::string& name) const;

    // Adds or replaces (same name, after trimming); the saved graph takes the name.
    Result save(const std::string& name, GraphDesc graph);
    Result remove(const std::string& name);

private:
    std::filesystem::path fileOf(const std::string& name) const;

    std::filesystem::path dir_;
    std::map<std::string, GraphDesc> rigs_;
};

// {"type":"rigs","rigs":["name", …]}
std::string rigsMessage(const RigStore& store);

} // namespace hep::control
