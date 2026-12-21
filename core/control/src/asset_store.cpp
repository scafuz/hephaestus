#include "hep/control/asset_store.hpp"

#include "asset_decode.hpp"
#include "hep/control/encoding.hpp"

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>

namespace hep::control {

namespace {

using json = nlohmann::json;
namespace fs = std::filesystem;

constexpr int kIndexVersion = 1;
constexpr std::string_view kIdPrefix = "sha256:";

std::string extensionOf(AssetKind kind) { return kind == AssetKind::ImpulseResponse ? ".wav" : ".nam"; }

std::string hexOf(std::string_view id) { return std::string(id.substr(kIdPrefix.size())); }

json toJson(const AssetInfo& a) {
    return {{"id", a.id}, {"kind", assetKindName(a.kind)}, {"name", a.name}, {"bytes", a.bytes},
            {"sampleRate", a.sampleRate}, {"channels", a.channels}, {"seconds", a.seconds},
            {"metadata", json::parse(a.metadataJson, nullptr, false)}};
}

std::optional<AssetInfo> fromJson(const json& j) {
    if (!j.is_object() || !j.contains("id") || !j["id"].is_string() || !isValidAssetId(j["id"].get<std::string>())) {
        return std::nullopt;
    }
    const auto kind = parseAssetKind(j.value("kind", std::string()));
    if (!kind) return std::nullopt;
    AssetInfo a;
    a.id = j["id"].get<std::string>();
    a.kind = *kind;
    a.name = detail::displayName(j.value("name", std::string()));
    a.bytes = j.value("bytes", std::uint64_t{0});
    a.sampleRate = j.value("sampleRate", 0.0);
    a.channels = j.value("channels", 0u);
    a.seconds = j.value("seconds", 0.0);
    const auto meta = j.find("metadata");
    a.metadataJson = meta != j.end() && meta->is_object() ? meta->dump() : "{}";
    return a;
}

std::optional<std::vector<std::uint8_t>> readFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return std::nullopt;
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// Writes next to the target, then renames: a reader never sees half a file.
bool writeAtomically(const fs::path& target, std::span<const std::uint8_t> bytes) {
    const fs::path tmp = target.string() + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!f) return false;
    }
    std::error_code ec;
    fs::rename(tmp, target, ec);
    if (ec) fs::remove(tmp, ec);
    return !ec;
}

} // namespace

AssetStore::AssetStore(fs::path dir) : AssetStore(std::move(dir), Limits{}) {}

AssetStore::AssetStore(fs::path dir, Limits limits) : dir_(std::move(dir)), limits_(limits) {
    std::error_code ec;
    fs::create_directories(dir_, ec);
    loadIndex();
}

fs::path AssetStore::fileOf(const AssetInfo& info) const { return dir_ / (hexOf(info.id) + extensionOf(info.kind)); }

void AssetStore::loadIndex() {
    const auto bytes = readFile(dir_ / "index.json");
    if (!bytes) return;
    const json doc = json::parse(bytes->begin(), bytes->end(), nullptr, false);
    if (doc.is_discarded() || !doc.contains("assets") || !doc["assets"].is_array()) return;
    for (const json& entry : doc["assets"]) {
        if (auto info = fromJson(entry)) index_.emplace(info->id, std::move(*info));
    }
}

bool AssetStore::saveIndex(std::string& error) const {
    json assets = json::array();
    for (const auto& [id, info] : index_) assets.push_back(toJson(info));
    const std::string text = json{{"version", kIndexVersion}, {"assets", std::move(assets)}}.dump(2);
    if (writeAtomically(dir_ / "index.json", {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()})) return true;
    error = "cannot write the asset index in " + dir_.string();
    return false;
}

AssetStore::ImportResult AssetStore::import(std::string_view fileName, std::span<const std::uint8_t> bytes) {
    ImportResult r;
    const auto fail = [&](std::string code, std::string message) {
        r.code = std::move(code);
        r.message = std::move(message);
        return r;
    };
    if (bytes.size() > limits_.maxBytes) {
        return fail("too_large", "the file is larger than " + std::to_string(limits_.maxBytes >> 20) + " MB");
    }
    const auto kind = detail::kindFromName(fileName);
    if (!kind) return fail("invalid_asset", "unknown file type: expected an IR (.wav) or a NAM model (.nam)");
    detail::Decoded decoded = detail::decodeAsset(*kind, bytes, limits_.maxIrSeconds);
    if (!decoded.error.empty()) return fail("invalid_asset", decoded.error);

    AssetInfo info = std::move(decoded.info);
    info.id = std::string(kIdPrefix) + sha256Hex(bytes);
    info.name = detail::displayName(fileName);
    info.bytes = bytes.size();

    const std::lock_guard lock(mutex_);
    if (const auto it = index_.find(info.id); it != index_.end()) {
        r.ok = true;
        r.existed = true;
        r.info = it->second;
        return r;
    }
    if (!writeAtomically(fileOf(info), bytes)) return fail("io_error", "cannot write the file in " + dir_.string());
    index_.emplace(info.id, info);
    std::string error;
    if (!saveIndex(error)) {
        index_.erase(info.id);
        return fail("io_error", error);
    }
    decoded.asset->id = info.id;
    decoded.asset->name = info.name;
    cache_[info.id] = decoded.asset;
    r.ok = true;
    r.info = std::move(info);
    return r;
}

std::vector<AssetInfo> AssetStore::list() const {
    const std::lock_guard lock(mutex_);
    std::vector<AssetInfo> out;
    out.reserve(index_.size());
    for (const auto& [id, info] : index_) out.push_back(info);
    return out;
}

std::optional<AssetInfo> AssetStore::info(std::string_view id) const {
    const std::lock_guard lock(mutex_);
    const auto it = index_.find(id);
    return it == index_.end() ? std::nullopt : std::optional<AssetInfo>(it->second);
}

AssetRef AssetStore::find(std::string_view id) const {
    if (!isValidAssetId(id)) return nullptr;
    const std::lock_guard lock(mutex_);
    const auto it = index_.find(id);
    if (it == index_.end()) return nullptr;
    if (const auto cached = cache_.find(id); cached != cache_.end()) {
        if (AssetRef live = cached->second.lock()) return live;
    }
    const auto bytes = readFile(fileOf(it->second));
    if (!bytes || std::string(kIdPrefix) + sha256Hex(*bytes) != it->second.id) return nullptr; // missing or altered
    detail::Decoded decoded = detail::decodeAsset(it->second.kind, *bytes, limits_.maxIrSeconds);
    if (!decoded.error.empty()) return nullptr;
    decoded.asset->id = it->second.id;
    decoded.asset->name = it->second.name;
    cache_[std::string(id)] = decoded.asset;
    return decoded.asset;
}

std::string assetInfoJson(const AssetInfo& info) { return toJson(info).dump(); }

fs::path AssetStore::defaultDirectory() {
    const char* home = std::getenv("HOME");
    const fs::path base = home ? fs::path(home) : fs::current_path();
#ifdef __APPLE__
    return base / "Library" / "Application Support" / "Hephaestus" / "assets";
#else
    const char* xdg = std::getenv("XDG_DATA_HOME");
    return (xdg && *xdg ? fs::path(xdg) : base / ".local" / "share") / "hephaestus" / "assets";
#endif
}

} // namespace hep::control
