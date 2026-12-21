#pragma once

// Files a node uses (ADR-0003): cabinet impulse responses and NAM models.
// A graph cites them by content hash ("sha256:<64 hex>"); the control layer
// reads, validates and decodes them, and hands them to the compiler through an
// AssetResolver. The engine never opens a file. Assets are immutable and
// shared: one decoded IR can feed any number of nodes and graphs.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hep {

enum class AssetKind : std::uint8_t { ImpulseResponse, NamModel };

// Protocol and file spelling: "ir", "nam".
std::string_view assetKindName(AssetKind kind) noexcept;
std::optional<AssetKind> parseAssetKind(std::string_view name) noexcept;

// "sha256:" followed by 64 lower-case hex digits: one spelling per file, and
// never a path (an id is safe to turn into a file name).
bool isValidAssetId(std::string_view id) noexcept;

struct ImpulseResponseData {
    double sampleRate = 0.0;                 // of the file; nodes resample at load
    std::vector<std::vector<float>> channels; // 1 or 2, equal lengths
};

struct NamModelData {
    std::string json; // the .nam file contents; NAM parses it
};

struct Asset {
    std::string id;   // "sha256:…"
    AssetKind kind = AssetKind::ImpulseResponse;
    std::string name; // original file name, for display
    ImpulseResponseData impulse; // kind == ImpulseResponse
    NamModelData nam;            // kind == NamModel
};

using AssetRef = std::shared_ptr<const Asset>;

// Slot id (as declared by the node type) → asset, as given to a node factory.
using NodeAssets = std::map<std::string, AssetRef, std::less<>>;

// Looks assets up by id. Control thread only.
class AssetResolver {
public:
    virtual ~AssetResolver() = default;
    // Null when the id is unknown or the file cannot be read.
    virtual AssetRef find(std::string_view id) const = 0;
};

} // namespace hep
