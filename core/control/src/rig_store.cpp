#include "hep/control/rig_store.hpp"
#include "hep/control/block_presets.hpp"
#include "hep/control/graph_json.hpp"
#include "file_util.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <optional>
#include <sstream>

namespace hep::control {
namespace {

namespace fs = std::filesystem;

constexpr std::uintmax_t kMaxFileBytes = 8u << 20;
constexpr const char* kPrefix = "rig-";

std::string trimmed(const std::string& s) {
    const auto first = s.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    return s.substr(first, s.find_last_not_of(' ') - first + 1);
}

bool validName(const std::string& name) {
    if (name.empty() || name.size() > RigStore::kMaxNameBytes) return false;
    return std::none_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; });
}

std::string hex(const std::string& bytes) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    for (const char c : bytes) {
        const auto b = static_cast<unsigned char>(c);
        out += kDigits[b >> 4];
        out += kDigits[b & 0xF];
    }
    return out;
}

std::optional<GraphDesc> readRig(const fs::path& file) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(file, ec)) || fs::file_size(file, ec) > kMaxFileBytes || ec) return std::nullopt;
    std::ifstream in(file, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    auto parsed = parseGraphJson(text.str());
    if (!parsed.graph || !validName(parsed.graph->name)) return std::nullopt;
    if (file.filename().string() != kPrefix + hex(parsed.graph->name) + ".json") return std::nullopt; // renamed by hand
    return std::move(parsed.graph);
}

} // namespace

RigStore::RigStore(fs::path dir) : dir_(std::move(dir)) {
    std::error_code ec;
    fs::create_directories(dir_, ec);
    for (const auto& entry : fs::directory_iterator(dir_, ec)) {
        const std::string file = entry.path().filename().string();
        if (file.rfind(kPrefix, 0) != 0 || entry.path().extension() != ".json" || rigs_.size() >= kMaxRigs) continue;
        if (auto graph = readRig(entry.path())) rigs_[graph->name] = std::move(*graph);
    }
}

fs::path RigStore::defaultDirectory() { return BlockPresetStore::defaultDirectory().parent_path() / "rigs"; }

fs::path RigStore::fileOf(const std::string& name) const { return dir_ / (kPrefix + hex(name) + ".json"); }

std::vector<std::string> RigStore::names() const {
    std::vector<std::string> out;
    for (const auto& [name, graph] : rigs_) out.push_back(name);
    return out; // std::map keeps them sorted
}

const GraphDesc* RigStore::find(const std::string& name) const {
    const auto it = rigs_.find(trimmed(name));
    return it != rigs_.end() ? &it->second : nullptr;
}

RigStore::Result RigStore::save(const std::string& rawName, GraphDesc graph) {
    const std::string name = trimmed(rawName);
    if (!validName(name)) return {false, "invalid_name", "a rig name is 1 to 64 bytes, no control characters"};
    if (!rigs_.count(name) && rigs_.size() >= kMaxRigs) return {false, "too_many", "the rig library is full"};
    graph.name = name;
    const std::string text = graphToJson(graph, 2);
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(text.data());
    if (!detail::writeAtomically(fileOf(name), {bytes, text.size()})) return {false, "io_error", "cannot write the rig file"};
    rigs_[name] = std::move(graph);
    return {true, {}, {}};
}

RigStore::Result RigStore::remove(const std::string& rawName) {
    const std::string name = trimmed(rawName);
    if (!rigs_.count(name)) return {false, "not_found", "no rig named '" + name + "'"};
    std::error_code ec;
    fs::remove(fileOf(name), ec);
    if (ec) return {false, "io_error", "cannot delete the rig file"};
    rigs_.erase(name);
    return {true, {}, {}};
}

std::string rigsMessage(const RigStore& store) {
    return nlohmann::json{{"type", "rigs"}, {"rigs", store.names()}}.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace hep::control
