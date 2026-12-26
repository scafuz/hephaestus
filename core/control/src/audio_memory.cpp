#include "hep/control/audio_memory.hpp"
#include "hep/control/audio_host.hpp"
#include "hep/control/user_dirs.hpp"
#include "file_util.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>

namespace hep::control {
namespace {

using json = nlohmann::json;
namespace fs = std::filesystem;

constexpr std::uintmax_t kMaxFileBytes = 64u * 1024u;
constexpr std::size_t kMaxUidLength = 512;
constexpr int kVersion = 1;

bool valid(const AudioChoice& c) {
    return !c.device.empty() && c.device.size() <= kMaxUidLength && c.inputDevice.size() <= kMaxUidLength &&
           c.sampleRate > 0.0 && c.sampleRate <= kMaxRequestSampleRate && c.bufferFrames > 0 &&
           c.bufferFrames <= kMaxRequestBufferFrames;
}

std::optional<AudioChoice> choiceOf(const json& j) {
    if (!j.is_object()) return std::nullopt;
    const auto device = j.find("device");
    const auto rate = j.find("sampleRate");
    const auto frames = j.find("bufferFrames");
    const auto input = j.find("inputDevice");
    if (device == j.end() || !device->is_string()) return std::nullopt;
    if (rate == j.end() || !rate->is_number() || frames == j.end() || !frames->is_number_unsigned()) return std::nullopt;
    if (input != j.end() && !input->is_string()) return std::nullopt;
    const auto count = frames->get<std::uint64_t>();
    if (count > kMaxRequestBufferFrames) return std::nullopt;
    AudioChoice c{device->get<std::string>(), input != j.end() ? input->get<std::string>() : std::string(),
                  rate->get<double>(), static_cast<std::uint32_t>(count)};
    return valid(c) ? std::optional<AudioChoice>(std::move(c)) : std::nullopt;
}

std::string readText(const fs::path& file) {
    std::error_code ec;
    if (file.empty() || !fs::is_regular_file(fs::symlink_status(file, ec)) || ec) return {};
    if (fs::file_size(file, ec) > kMaxFileBytes || ec) return {};
    std::ifstream in(file, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

// {"version":1,"devices":[...]}, the most recent last. Bad entries are skipped.
std::vector<AudioChoice> parse(const std::string& text) {
    const json doc = json::parse(text, nullptr, false);
    if (!doc.is_object() || !doc.contains("devices") || !doc["devices"].is_array()) return {};
    std::vector<AudioChoice> out;
    for (const auto& entry : doc["devices"]) {
        auto c = choiceOf(entry);
        if (!c) continue;
        std::erase_if(out, [&](const AudioChoice& k) { return k.device == c->device; });
        out.push_back(std::move(*c));
    }
    if (out.size() > AudioMemory::kMaxDevices) out.erase(out.begin(), out.end() - AudioMemory::kMaxDevices);
    return out;
}

} // namespace

AudioMemory::AudioMemory(fs::path file) : file_(std::move(file)) {
    const std::string text = readText(file_);
    if (text.empty()) return;
    devices_ = parse(text);
    if (devices_.empty()) std::cerr << "audio: ignoring " << file_.string() << ": no usable setup\n";
}

fs::path AudioMemory::defaultFile() {
    const auto dirs = userDirectories();
    return dirs ? dirs->config / "audio.json" : fs::path();
}

std::optional<AudioChoice> AudioMemory::last() const {
    if (devices_.empty()) return std::nullopt;
    return devices_.back();
}

std::optional<AudioChoice> AudioMemory::forDevice(const std::string& device) const {
    const auto it = std::find_if(devices_.begin(), devices_.end(), [&](const AudioChoice& c) { return c.device == device; });
    if (it == devices_.end()) return std::nullopt;
    return *it;
}

bool AudioMemory::remember(const AudioChoice& choice) {
    if (!valid(choice)) return false;
    std::vector<AudioChoice> next;
    next.reserve(devices_.size() + 1);
    std::copy_if(devices_.begin(), devices_.end(), std::back_inserter(next),
                 [&](const AudioChoice& c) { return c.device != choice.device; });
    next.push_back(choice);
    if (next.size() > kMaxDevices) next.erase(next.begin(), next.begin() + static_cast<long>(next.size() - kMaxDevices));
    devices_ = std::move(next);
    return save();
}

bool AudioMemory::save() const {
    if (file_.empty()) return true;
    json devices = json::array();
    for (const auto& c : devices_) {
        devices.push_back({{"device", c.device}, {"inputDevice", c.inputDevice}, {"sampleRate", c.sampleRate},
                           {"bufferFrames", c.bufferFrames}});
    }
    const json doc = {{"version", kVersion}, {"devices", devices}};
    const std::string text = doc.dump(2) + "\n";
    std::error_code ec;
    fs::create_directories(file_.parent_path(), ec);
    return detail::writeAtomically(file_, {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
}

} // namespace hep::control
