#include "hep/control/block_presets.hpp"
#include "hep/control/asset_store.hpp"
#include "file_util.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <utility>

namespace hep::control {
namespace {

namespace fs = std::filesystem;
using json = nlohmann::json;

constexpr int kFileVersion = 1;
constexpr std::uintmax_t kMaxFileBytes = 4u << 20;

// Type ids are file names here: letters, digits, '.', '_', '-' only, no leading dot.
bool validType(const std::string& type) {
    if (type.empty() || type.size() > 64 || type.front() == '.') return false;
    return std::all_of(type.begin(), type.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
    });
}

std::string trimmed(const std::string& s) {
    const auto first = s.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    return s.substr(first, s.find_last_not_of(' ') - first + 1);
}

// No control characters (they break lists and files); UTF-8 bytes ≥ 0x80 are fine.
bool validName(const std::string& name) {
    if (name.empty() || name.size() > BlockPresetStore::kMaxNameBytes) return false;
    return std::none_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; });
}

json toJson(const BlockPreset& p) {
    json j = {{"name", p.name}, {"params", p.params}};
    if (!p.assets.empty()) j["assets"] = p.assets;
    return j;
}

// One preset from a file; false when malformed.
bool fromJson(const json& j, BlockPreset& out) {
    if (!j.is_object() || !j.contains("name") || !j["name"].is_string() || !j.contains("params") || !j["params"].is_object()) return false;
    out.name = j["name"].get<std::string>();
    for (const auto& [id, v] : j["params"].items()) {
        if (!v.is_number() || !std::isfinite(v.get<double>())) return false;
        out.params[id] = v.get<double>();
    }
    if (const auto a = j.find("assets"); a != j.end()) {
        if (!a->is_object()) return false;
        for (const auto& [slot, id] : a->items()) {
            if (!id.is_string()) return false;
            out.assets[slot] = id.get<std::string>();
        }
    }
    return validName(out.name);
}

void sortByName(std::vector<BlockPreset>& list) {
    std::sort(list.begin(), list.end(), [](const BlockPreset& a, const BlockPreset& b) { return a.name < b.name; });
}

void readFile(const fs::path& file, std::map<std::string, std::vector<BlockPreset>>& out) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(file, ec)) || fs::file_size(file, ec) > kMaxFileBytes || ec) return;
    std::ifstream in(file, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    try {
        const json doc = json::parse(text.str());
        const std::string type = doc.value("type", "");
        if (!validType(type) || file.stem().string() != type || !doc.contains("presets") || !doc["presets"].is_array()) return;
        std::vector<BlockPreset> list;
        for (const json& j : doc["presets"]) {
            BlockPreset p;
            if (fromJson(j, p) && list.size() < BlockPresetStore::kMaxPresetsPerType) list.push_back(std::move(p));
        }
        if (list.empty()) return;
        sortByName(list);
        out[type] = std::move(list);
    } catch (const json::exception&) {
        // unreadable file: skipped, as the asset index does
    }
}

} // namespace

BlockPresetStore::BlockPresetStore(fs::path dir) : dir_(std::move(dir)) {
    std::error_code ec;
    fs::create_directories(dir_, ec);
    for (const auto& entry : fs::directory_iterator(dir_, ec)) {
        if (entry.path().extension() == ".json") readFile(entry.path(), presets_);
    }
}

fs::path BlockPresetStore::defaultDirectory() { return AssetStore::defaultDirectory().parent_path() / "presets" / "blocks"; }

bool BlockPresetStore::write(const std::string& type) const {
    const fs::path file = dir_ / (type + ".json");
    const auto it = presets_.find(type);
    if (it == presets_.end()) {
        std::error_code ec;
        fs::remove(file, ec);
        return !ec;
    }
    json list = json::array();
    for (const BlockPreset& p : it->second) list.push_back(toJson(p));
    const std::string text = json{{"version", kFileVersion}, {"type", type}, {"presets", std::move(list)}}
                                 .dump(2, ' ', false, json::error_handler_t::replace);
    return detail::writeAtomically(file, {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
}

BlockPresetStore::Result BlockPresetStore::save(const std::string& type, BlockPreset preset) {
    if (!validType(type)) return {false, "invalid_type", "not a block type: " + type};
    preset.name = trimmed(preset.name);
    if (!validName(preset.name)) return {false, "invalid_name", "a preset name is 1 to 64 characters, no control characters"};
    if (preset.params.size() > kMaxParams) return {false, "invalid_value", "too many parameters"};
    for (const auto& [id, v] : preset.params) {
        if (!std::isfinite(v)) return {false, "invalid_value", "parameter " + id + " is not a finite number"};
    }
    auto list = presets_[type]; // a copy: the store changes only once the file is written
    const auto same = std::find_if(list.begin(), list.end(), [&](const BlockPreset& p) { return p.name == preset.name; });
    if (same != list.end()) {
        *same = std::move(preset);
    } else {
        if (list.size() >= kMaxPresetsPerType) return {false, "too_many", "at most 256 presets per block type"};
        list.push_back(std::move(preset));
    }
    sortByName(list);
    auto previous = std::exchange(presets_[type], std::move(list));
    if (write(type)) return {true, {}, {}};
    if (previous.empty()) presets_.erase(type);
    else presets_[type] = std::move(previous);
    return {false, "io_error", "cannot write the presets file"};
}

BlockPresetStore::Result BlockPresetStore::remove(const std::string& type, const std::string& name) {
    const auto it = presets_.find(type);
    if (it == presets_.end()) return {false, "not_found", "no preset named " + name};
    const auto same = std::find_if(it->second.begin(), it->second.end(), [&](const BlockPreset& p) { return p.name == name; });
    if (same == it->second.end()) return {false, "not_found", "no preset named " + name};
    const std::vector<BlockPreset> previous = it->second;
    it->second.erase(same);
    if (it->second.empty()) presets_.erase(it);
    if (write(type)) return {true, {}, {}};
    presets_[type] = previous;
    return {false, "io_error", "cannot write the presets file"};
}

std::string blockPresetsJson(const BlockPresetStore& store) {
    json out = json::object();
    for (const auto& [type, list] : store.all()) {
        json arr = json::array();
        for (const BlockPreset& p : list) arr.push_back(toJson(p));
        out[type] = std::move(arr);
    }
    return out.dump(-1, ' ', false, json::error_handler_t::replace);
}

} // namespace hep::control
