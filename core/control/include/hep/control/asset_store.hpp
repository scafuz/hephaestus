#pragma once

// Content-addressed store of the files nodes use (ADR-0003): cabinet IRs
// (.wav) and NAM models (.nam). A file is validated before anything is written,
// stored as <sha256>.<ext> next to an index.json of metadata, and served to
// the graph compiler as decoded, shared, immutable data. Control thread only.

#include "hep/engine/asset.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hep::control {

struct AssetInfo {
    std::string id;   // "sha256:…"
    AssetKind kind = AssetKind::ImpulseResponse;
    std::string name; // original file name (display only)
    std::uint64_t bytes = 0;
    double sampleRate = 0.0;    // IR: of the file; NAM: the model's (48 kHz when unstated)
    std::uint32_t channels = 0; // IR only
    double seconds = 0.0;       // IR only
    std::string metadataJson = "{}"; // NAM: architecture, version and known metadata fields
    std::string category;   // a path of the library tree (asset_categories.hpp), "" = not filed
    std::string collection; // the pack it came from, e.g. "Celestion Vox" (display only)
    // Where a downloaded file came from, kept for attribution: source, url
    // (https only), creator, license, title. Other keys are dropped.
    std::map<std::string, std::string> origin;
};

class AssetStore final : public AssetResolver {
public:
    struct Limits {
        std::uint64_t maxBytes = 32ull << 20; // any file
        double maxIrSeconds = 10.0;
    };

    struct ImportResult {
        bool ok = false;
        bool existed = false; // the same file was already in the store
        std::string code;     // "invalid_asset", "too_large", "io_error" when !ok
        std::string message;
        AssetInfo info;
    };

    // Creates the directory if needed and reads its index (unreadable entries are skipped).
    explicit AssetStore(std::filesystem::path dir);
    AssetStore(std::filesystem::path dir, Limits limits);

    // Where an imported file is filed.
    struct Placement {
        std::string category;
        std::string collection;
        std::map<std::string, std::string> origin; // see AssetInfo::origin
    };

    // Kind from the extension (.wav → IR, .nam → NAM), then checked against the
    // bytes. A file already in the store keeps its entry; a placement given now
    // fills only what it lacks. Codes: invalid_asset, invalid_category,
    // too_large, io_error.
    ImportResult import(std::string_view fileName, std::span<const std::uint8_t> bytes, const Placement& placement = {});

    // Rename, move to another category or collection: the file is untouched.
    struct Update {
        std::optional<std::string> name;
        std::optional<std::string> category;
        std::optional<std::string> collection;
    };
    struct ChangeResult {
        bool ok = false;
        std::string code; // not_found, invalid_category, invalid_name, io_error
        std::string message;
        AssetInfo info;
    };
    ChangeResult update(std::string_view id, const Update& update);
    // Deletes the file and its entry. Graphs already running keep their copy.
    ChangeResult remove(std::string_view id);

    std::vector<AssetInfo> list() const;
    std::optional<AssetInfo> info(std::string_view id) const;
    const std::filesystem::path& directory() const noexcept { return dir_; }
    const Limits& limits() const noexcept { return limits_; }

    // Decoded asset; null if unknown, unreadable or no longer matching its hash.
    AssetRef find(std::string_view id) const override;

    // Default location: macOS ~/Library/Application Support/Hephaestus/assets,
    // elsewhere $XDG_DATA_HOME/hephaestus/assets (or ~/.local/share/…).
    static std::filesystem::path defaultDirectory();

private:
    std::filesystem::path fileOf(const AssetInfo& info) const;
    void loadIndex();
    bool saveIndex(std::string& error) const;

    std::filesystem::path dir_;
    Limits limits_;
    mutable std::mutex mutex_;
    std::map<std::string, AssetInfo, std::less<>> index_;
    mutable std::map<std::string, std::weak_ptr<const Asset>, std::less<>> cache_;
};

// { id, kind, name, bytes, sampleRate, channels, seconds, metadata } as JSON text.
std::string assetInfoJson(const AssetInfo& info);

} // namespace hep::control
