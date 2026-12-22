#pragma once

// The user's block presets: named parameter sets (and asset choices) for one
// block type, saved from the editor to start a block from a known sound
// instead of its defaults. One JSON file per type in the store directory
// (<type>.json), rewritten atomically on every change. Factory presets are
// not here: they ship with the UI (ui/presets/). Control thread only.

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace hep::control {

struct BlockPreset {
    std::string name;                          // shown to the user, unique per type
    std::map<std::string, double> params;      // param id → value in real units (enum: index)
    std::map<std::string, std::string> assets; // asset slot → "sha256:…"
};

class BlockPresetStore {
public:
    static constexpr std::size_t kMaxNameBytes = 64;
    static constexpr std::size_t kMaxPresetsPerType = 256;
    static constexpr std::size_t kMaxParams = 128;

    struct Result {
        bool ok = false;
        std::string code; // invalid_name, invalid_type, invalid_value, too_many, not_found, io_error
        std::string message;
    };

    // Creates the directory if needed and reads every <type>.json (unreadable files are skipped).
    explicit BlockPresetStore(std::filesystem::path dir);

    // The user's presets folder: next to the asset store.
    static std::filesystem::path defaultDirectory();

    // type → presets, sorted by name.
    const std::map<std::string, std::vector<BlockPreset>>& all() const noexcept { return presets_; }

    // Adds or replaces (same name, after trimming) and writes the type's file.
    Result save(const std::string& type, BlockPreset preset);
    Result remove(const std::string& type, const std::string& name);

private:
    bool write(const std::string& type) const;

    std::filesystem::path dir_;
    std::map<std::string, std::vector<BlockPreset>> presets_;
};

// {"hep.delay": [{name, params, assets}], …}
std::string blockPresetsJson(const BlockPresetStore& store);

} // namespace hep::control
