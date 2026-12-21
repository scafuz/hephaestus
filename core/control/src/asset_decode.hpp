#pragma once

// Decoding and validation of asset files (internal to hep_control): what the
// store accepts is decided here, before anything touches the disk.

#include "hep/control/asset_store.hpp"

#include <memory>
#include <optional>
#include <span>
#include <map>
#include <string>
#include <string_view>

namespace hep::control::detail {

struct Decoded {
    std::string error; // empty on success
    AssetInfo info;    // kind, sampleRate, channels, seconds, metadataJson (id, name, bytes left to the caller)
    std::shared_ptr<Asset> asset;
};

// .wav → IR, .nam → NAM (case-insensitive); anything else: none.
std::optional<AssetKind> kindFromName(std::string_view fileName);

// Text for display (names, collections): valid UTF-8 without controls or
// direction marks, no surrounding spaces, at most 120 bytes. May be empty.
std::string cleanText(std::string_view raw);

// AssetInfo::origin as stored: known keys only, cleaned text, url only if https.
std::map<std::string, std::string> cleanOrigin(const std::map<std::string, std::string>& raw);

// File name for display: cleanText of the part after any directory; "untitled" if empty.
std::string displayName(std::string_view raw);

Decoded decodeAsset(AssetKind kind, std::span<const std::uint8_t> bytes, double maxIrSeconds);

// { response: { minHz, maxHz, db[] } }: the IR's magnitude (mean of its
// channels, 0.1 dB steps) for the UI. Computed once, at import.
std::string irMetadataJson(const ImpulseResponseData& ir);

} // namespace hep::control::detail
