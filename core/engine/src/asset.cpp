#include "hep/engine/asset.hpp"

namespace hep {

namespace {
constexpr std::string_view kIdPrefix = "sha256:";
constexpr std::size_t kHexDigits = 64;
} // namespace

std::string_view assetKindName(AssetKind kind) noexcept {
    switch (kind) {
    case AssetKind::ImpulseResponse: return "ir";
    case AssetKind::NamModel: return "nam";
    }
    return "ir";
}

std::optional<AssetKind> parseAssetKind(std::string_view name) noexcept {
    if (name == "ir") return AssetKind::ImpulseResponse;
    if (name == "nam") return AssetKind::NamModel;
    return std::nullopt;
}

bool isValidAssetId(std::string_view id) noexcept {
    if (id.size() != kIdPrefix.size() + kHexDigits || id.substr(0, kIdPrefix.size()) != kIdPrefix) return false;
    for (const char c : id.substr(kIdPrefix.size())) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

} // namespace hep
