#include "hep/control/asset_store.hpp"

#include "asset_decode.hpp"
#include "hep/control/asset_categories.hpp"
#include "hep/control/encoding.hpp"

#include <nlohmann/json.hpp>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <random>
#include <stdexcept>
#include <system_error>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace hep::control {

namespace {

using json = nlohmann::json;
namespace fs = std::filesystem;

constexpr int kIndexVersion = 1;
constexpr std::string_view kIdPrefix = "sha256:";

std::string extensionOf(AssetKind kind) { return kind == AssetKind::ImpulseResponse ? ".wav" : ".nam"; }

std::string hexOf(std::string_view id) { return std::string(id.substr(kIdPrefix.size())); }

constexpr std::uintmax_t kMaxIndexBytes = 16u << 20;
constexpr double kMaxSampleRate = 384000.0;
constexpr unsigned kMaxChannels = 2;
constexpr double kMaxSeconds = 3600.0;

// A number from the index in [0, max], else 0: the index is a file on disk and
// its values reach the UI.
double boundedNumber(const json& j, const char* key, double max) {
    const auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return 0.0;
    const double v = it->get<double>();
    return std::isfinite(v) && v >= 0.0 && v <= max ? v : 0.0;
}

std::string textOf(const json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

json toJson(const AssetInfo& a) {
    return {{"id", a.id}, {"kind", assetKindName(a.kind)}, {"name", a.name}, {"bytes", a.bytes},
            {"sampleRate", a.sampleRate}, {"channels", a.channels}, {"seconds", a.seconds},
            {"metadata", json::parse(a.metadataJson, nullptr, false)}, {"category", a.category},
            {"collection", a.collection}, {"origin", a.origin}};
}

std::optional<AssetInfo> fromJson(const json& j) {
    if (!j.is_object() || !j.contains("id") || !j["id"].is_string() || !isValidAssetId(j["id"].get<std::string>())) {
        return std::nullopt;
    }
    const auto kind = parseAssetKind(textOf(j, "kind"));
    if (!kind) return std::nullopt;
    AssetInfo a;
    a.id = j["id"].get<std::string>();
    a.kind = *kind;
    a.name = detail::displayName(textOf(j, "name"));
    a.bytes = static_cast<std::uint64_t>(boundedNumber(j, "bytes", static_cast<double>(std::numeric_limits<std::uint32_t>::max())));
    a.sampleRate = boundedNumber(j, "sampleRate", kMaxSampleRate);
    a.channels = static_cast<std::uint32_t>(boundedNumber(j, "channels", kMaxChannels));
    a.seconds = boundedNumber(j, "seconds", kMaxSeconds);
    a.category = textOf(j, "category");
    if (!isValidCategory(a.kind, a.category)) a.category.clear(); // a tree that changed: back to "not filed"
    a.collection = detail::cleanText(textOf(j, "collection"));
    if (const auto o = j.find("origin"); o != j.end() && o->is_object()) {
        std::map<std::string, std::string> raw;
        for (const auto& [key, value] : o->items()) {
            if (value.is_string()) raw.emplace(key, value.get<std::string>());
        }
        a.origin = detail::cleanOrigin(raw);
    }
    const auto meta = j.find("metadata");
    a.metadataJson = meta != j.end() && meta->is_object() ? meta->dump() : "{}";
    return a;
}

// A regular file (not a link, not a device) of at most `maxBytes`.
std::optional<std::vector<std::uint8_t>> readFile(const fs::path& p, std::uintmax_t maxBytes) {
    std::error_code ec;
    const auto status = fs::symlink_status(p, ec);
    if (ec || !fs::is_regular_file(status)) return std::nullopt;
    const auto size = fs::file_size(p, ec);
    if (ec || size > maxBytes) return std::nullopt;
    std::ifstream f(p, std::ios::binary);
    if (!f) return std::nullopt;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    f.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (static_cast<std::uintmax_t>(f.gcount()) != size) return std::nullopt;
    return bytes;
}

bool hasSize(const fs::path& p, std::uintmax_t size) {
    std::error_code ec;
    return fs::is_regular_file(fs::symlink_status(p, ec)) && fs::file_size(p, ec) == size && !ec;
}

// A temporary name no other writer (thread or process) uses.
fs::path temporaryNameFor(const fs::path& target) {
    static std::atomic<std::uint64_t> counter{0};
    std::random_device rd;
    const std::uint64_t r = (std::uint64_t{rd()} << 32) ^ rd() ^ counter.fetch_add(1);
    return target.string() + "." + std::to_string(r) + ".tmp";
}

// Writes a fresh file next to the target (created exclusively: an existing
// file or link there is never followed), flushes it to disk, then renames it:
// a reader never sees half a file, even after a crash.
bool writeAtomically(const fs::path& target, std::span<const std::uint8_t> bytes) {
    const fs::path tmp = temporaryNameFor(target);
    std::FILE* f = std::fopen(tmp.string().c_str(), "wbx");
    if (!f) return false;
    bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size() && std::fflush(f) == 0;
#ifndef _WIN32
    ok = ok && ::fsync(::fileno(f)) == 0;
#endif
    ok = std::fclose(f) == 0 && ok;
    std::error_code ec;
    if (ok) fs::rename(tmp, target, ec);
    if (!ok || ec) fs::remove(tmp, ec);
    return ok && !ec;
}

} // namespace

AssetStore::AssetStore(fs::path dir) : AssetStore(std::move(dir), Limits{}) {}

AssetStore::AssetStore(fs::path dir, Limits limits) : dir_(std::move(dir)), limits_(limits) {
    std::error_code ec;
    if (fs::create_directories(dir_, ec)) fs::permissions(dir_, fs::perms::owner_all, fs::perm_options::replace, ec); // private
    loadIndex();
}

fs::path AssetStore::fileOf(const AssetInfo& info) const { return dir_ / (hexOf(info.id) + extensionOf(info.kind)); }

void AssetStore::loadIndex() {
    const auto bytes = readFile(dir_ / "index.json", kMaxIndexBytes);
    if (!bytes) return;
    const json doc = json::parse(bytes->begin(), bytes->end(), nullptr, false);
    if (doc.is_discarded() || !doc.is_object() || !doc.contains("assets") || !doc["assets"].is_array()) return;
    for (const json& entry : doc["assets"]) {
        if (auto info = fromJson(entry)) index_.emplace(info->id, std::move(*info));
    }
}

bool AssetStore::saveIndex(std::string& error) const {
    json assets = json::array();
    for (const auto& [id, info] : index_) assets.push_back(toJson(info));
    const std::string text =
        json{{"version", kIndexVersion}, {"assets", std::move(assets)}}.dump(2, ' ', false, json::error_handler_t::replace);
    if (writeAtomically(dir_ / "index.json", {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()})) return true;
    error = "cannot write the asset index"; // no paths: this text reaches clients
    return false;
}

AssetStore::ImportResult AssetStore::import(std::string_view fileName, std::span<const std::uint8_t> bytes,
                                            const Placement& placement) {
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
    if (!isValidCategory(*kind, placement.category)) return fail("invalid_category", "unknown category '" + detail::cleanText(placement.category) + "'");

    AssetInfo info = std::move(decoded.info);
    info.category = placement.category;
    info.collection = detail::cleanText(placement.collection);
    info.origin = detail::cleanOrigin(placement.origin);
    if (info.kind == AssetKind::ImpulseResponse) info.metadataJson = detail::irMetadataJson(decoded.asset->impulse);
    info.id = std::string(kIdPrefix) + sha256Hex(bytes);
    info.name = detail::displayName(fileName);
    info.bytes = bytes.size();

    const std::lock_guard lock(mutex_);
    if (const auto it = index_.find(info.id); it != index_.end()) {
        // Known: repair the file if it went missing or was cut short.
        if (!hasSize(fileOf(it->second), bytes.size()) && !writeAtomically(fileOf(it->second), bytes)) {
            return fail("io_error", "cannot write the file to the asset store");
        }
        AssetInfo& known = it->second;
        if ((known.category.empty() && !info.category.empty()) || (known.collection.empty() && !info.collection.empty()) ||
            (known.origin.empty() && !info.origin.empty())) {
            const AssetInfo before = known;
            if (known.category.empty()) known.category = info.category;
            if (known.collection.empty()) known.collection = info.collection;
            if (known.origin.empty()) known.origin = info.origin;
            if (std::string error; !saveIndex(error)) {
                known = before;
                return fail("io_error", error);
            }
        }
        r.ok = true;
        r.existed = true;
        r.info = known;
        return r;
    }
    if (!writeAtomically(fileOf(info), bytes)) return fail("io_error", "cannot write the file to the asset store");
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

AssetStore::ChangeResult AssetStore::update(std::string_view id, const Update& u) {
    ChangeResult r;
    const auto fail = [&](std::string code, std::string message) {
        r.code = std::move(code);
        r.message = std::move(message);
        return r;
    };
    const std::lock_guard lock(mutex_);
    const auto it = index_.find(id);
    if (it == index_.end()) return fail("not_found", "no such file in the library");
    AssetInfo next = it->second;
    if (u.name) {
        next.name = detail::cleanText(*u.name);
        if (next.name.empty()) return fail("invalid_name", "the name is empty");
    }
    if (u.category) {
        if (!isValidCategory(next.kind, *u.category)) return fail("invalid_category", "unknown category '" + detail::cleanText(*u.category) + "'");
        next.category = *u.category;
    }
    if (u.collection) next.collection = detail::cleanText(*u.collection);
    const AssetInfo before = it->second;
    it->second = next;
    if (std::string error; !saveIndex(error)) {
        it->second = before;
        return fail("io_error", error);
    }
    if (const auto cached = cache_.find(id); cached != cache_.end()) cache_.erase(cached); // the next find carries the new name
    r.ok = true;
    r.info = std::move(next);
    return r;
}

AssetStore::ChangeResult AssetStore::remove(std::string_view id) {
    ChangeResult r;
    const std::lock_guard lock(mutex_);
    const auto it = index_.find(id);
    if (it == index_.end()) {
        r.code = "not_found";
        r.message = "no such file in the library";
        return r;
    }
    const AssetInfo info = it->second;
    index_.erase(it);
    if (std::string error; !saveIndex(error)) {
        index_.emplace(info.id, info);
        r.code = "io_error";
        r.message = error;
        return r;
    }
    std::error_code ec;
    fs::remove(fileOf(info), ec); // an orphan file is harmless: the index no longer cites it
    if (const auto cached = cache_.find(info.id); cached != cache_.end()) cache_.erase(cached);
    r.ok = true;
    r.info = info;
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
    const auto bytes = readFile(fileOf(it->second), limits_.maxBytes);
    if (!bytes || std::string(kIdPrefix) + sha256Hex(*bytes) != it->second.id) return nullptr; // missing or altered
    detail::Decoded decoded = detail::decodeAsset(it->second.kind, *bytes, limits_.maxIrSeconds);
    if (!decoded.error.empty()) return nullptr;
    decoded.asset->id = it->second.id;
    decoded.asset->name = it->second.name;
    std::erase_if(cache_, [](const auto& entry) { return entry.second.expired(); });
    cache_[std::string(id)] = decoded.asset;
    return decoded.asset;
}

std::string assetInfoJson(const AssetInfo& info) { return toJson(info).dump(-1, ' ', false, json::error_handler_t::replace); }

fs::path AssetStore::defaultDirectory() {
    const char* home = std::getenv("HOME");
    if (!home || !*home) throw std::runtime_error("HOME is not set: pass the asset folder explicitly (--assets DIR)");
    const fs::path base(home);
#ifdef __APPLE__
    return base / "Library" / "Application Support" / "Hephaestus" / "assets";
#else
    const char* xdg = std::getenv("XDG_DATA_HOME");
    return (xdg && *xdg ? fs::path(xdg) : base / ".local" / "share") / "hephaestus" / "assets";
#endif
}

} // namespace hep::control
