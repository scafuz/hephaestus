#include "hep/control/device_json.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

namespace hep::control {
namespace {

using json = nlohmann::json;
using Severity = Diagnostic::Severity;
namespace fs = std::filesystem;

constexpr std::uint64_t kMaxChannelValue = 1024;

class ProfileReader {
public:
    ProfileParseResult read(std::string_view text) {
        json doc;
        try {
            doc = json::parse(text);
        } catch (const json::parse_error& e) {
            error("/", std::string("invalid JSON: ") + e.what());
            return finish(std::nullopt);
        }
        if (!doc.is_object()) {
            error("/", "profile must be a JSON object");
            return finish(std::nullopt);
        }
        audio::IoProfile p;
        const auto v = doc.find("version");
        if (v == doc.end() || !v->is_number_integer() || v->get<std::int64_t>() != 1) {
            error("/version", "unsupported or missing profile version (expected 1)");
        }
        p.id = requiredString(doc, "id", "");
        p.name = optionalString(doc, "name", "");
        readMatch(doc, p.match);
        p.inputs = readBindings(doc, "inputs");
        p.outputs = readBindings(doc, "outputs");
        checkUnique(p.inputs, "inputs", false);
        checkUnique(p.outputs, "outputs", true);
        return finish(std::move(p));
    }

private:
    void error(std::string path, std::string msg) {
        errors_.push_back({Severity::Error, std::move(path), std::move(msg)});
    }

    ProfileParseResult finish(std::optional<audio::IoProfile> p) {
        ProfileParseResult r;
        r.errors = std::move(errors_);
        if (r.errors.empty()) r.profile = std::move(p);
        return r;
    }

    std::string requiredString(const json& obj, const char* key, const std::string& path) {
        const auto it = obj.find(key);
        if (it == obj.end() || !it->is_string() || it->get<std::string>().empty()) {
            error(path + "/" + key, std::string("missing non-empty string '") + key + "'");
            return {};
        }
        return it->get<std::string>();
    }

    std::string optionalString(const json& obj, const char* key, const std::string& path) {
        const auto it = obj.find(key);
        if (it == obj.end()) return {};
        if (!it->is_string()) {
            error(path + "/" + key, std::string("'") + key + "' must be a string");
            return {};
        }
        return it->get<std::string>();
    }

    std::optional<std::uint32_t> optUint(const json& obj, const char* key, const std::string& path) {
        const auto it = obj.find(key);
        if (it == obj.end()) return std::nullopt;
        if (!it->is_number_unsigned() || it->get<std::uint64_t>() > kMaxChannelValue) {
            error(path + "/" + key, std::string("'") + key + "' must be an integer in [0, 1024]");
            return std::nullopt;
        }
        return static_cast<std::uint32_t>(it->get<std::uint64_t>());
    }

    void readMatch(const json& doc, audio::ProfileMatch& m) {
        const auto it = doc.find("match");
        if (it == doc.end() || !it->is_object()) {
            error("/match", "missing object 'match'");
            return;
        }
        m.uid = optionalString(*it, "uid", "/match");
        m.nameContains = optionalString(*it, "nameContains", "/match");
        m.inputChannels = optUint(*it, "inputs", "/match");
        m.outputChannels = optUint(*it, "outputs", "/match");
        if (m.empty()) error("/match", "at least one of uid, nameContains, inputs, outputs is required");
    }

    std::vector<audio::PortBinding> readBindings(const json& doc, const char* key) {
        std::vector<audio::PortBinding> out;
        const std::string base = std::string("/") + key;
        const auto it = doc.find(key);
        if (it == doc.end()) return out; // nothing listed: auto mapping
        if (!it->is_array()) {
            error(base, std::string("'") + key + "' must be an array");
            return out;
        }
        for (std::size_t i = 0; i < it->size(); ++i) {
            const json& b = (*it)[i];
            const std::string path = base + "/" + std::to_string(i);
            if (!b.is_object()) {
                error(path, "binding must be an object");
                continue;
            }
            audio::PortBinding pb;
            pb.name = optionalString(b, "name", path);
            const auto port = optUint(b, "port", path);
            const auto ch = b.find("channel");
            if (!port || ch == b.end()) {
                error(path, "'port' and 'channel' are required ('channel': null = not used on this device)");
                continue;
            }
            pb.port = *port;
            if (!ch->is_null()) {
                const auto channel = optUint(b, "channel", path);
                if (!channel) continue;
                pb.channel = *channel;
            }
            out.push_back(std::move(pb));
        }
        return out;
    }

    void checkUnique(const std::vector<audio::PortBinding>& bindings, const char* key, bool uniqueChannels) {
        std::set<std::uint32_t> ports;
        std::set<std::uint32_t> channels;
        for (std::size_t i = 0; i < bindings.size(); ++i) {
            const std::string path = std::string("/") + key + "/" + std::to_string(i);
            if (!ports.insert(bindings[i].port).second) {
                error(path + "/port", "port " + std::to_string(bindings[i].port) + " listed twice");
            }
            if (uniqueChannels && bindings[i].channel && !channels.insert(*bindings[i].channel).second) {
                error(path + "/channel", "output channel " + std::to_string(*bindings[i].channel) + " used twice");
            }
        }
    }

    std::vector<Diagnostic> errors_;
};

json diagnostics(const std::vector<Diagnostic>& ds) {
    json arr = json::array();
    for (const auto& d : ds) {
        arr.push_back({{"severity", d.severity == Severity::Error ? "error" : "warning"},
                       {"path", d.path},
                       {"message", d.message}});
    }
    return arr;
}

json deviceJson(const audio::DeviceInfo& d) {
    json rates = json::array();
    for (const auto& r : d.sampleRates) rates.push_back({{"min", r.minimum}, {"max", r.maximum}});
    return {{"uid", d.uid},
            {"name", d.name},
            {"manufacturer", d.manufacturer},
            {"transport", d.transport},
            {"driver", d.driver},
            {"inputs", d.inputChannels},
            {"outputs", d.outputChannels},
            {"fullDuplex", d.isFullDuplex()},
            {"sampleRates", rates},
            {"commonSampleRates", audio::commonSampleRates(d)},
            {"currentSampleRate", d.currentSampleRate},
            {"bufferFrames", {{"min", d.minBufferFrames}, {"max", d.maxBufferFrames}, {"current", d.currentBufferFrames}}},
            {"declaredLatencyFrames",
             {{"input", d.inputLatencyFrames},
              {"output", d.outputLatencyFrames},
              {"inputSafetyOffset", d.inputSafetyOffsetFrames},
              {"outputSafetyOffset", d.outputSafetyOffsetFrames}}},
            {"defaultInput", d.isDefaultInput},
            {"defaultOutput", d.isDefaultOutput}};
}

json portsJson(const std::vector<std::int32_t>& channels, const std::vector<std::string>& names) {
    json arr = json::array();
    for (std::size_t p = 0; p < channels.size(); ++p) {
        arr.push_back({{"port", p},
                       {"name", names[p]},
                       {"channel", channels[p] < 0 ? json(nullptr) : json(channels[p])}});
    }
    return arr;
}

json bindingsJson(const std::vector<audio::PortBinding>& bindings) {
    json arr = json::array();
    for (const auto& b : bindings) {
        json jb = {{"port", b.port}, {"channel", b.channel ? json(*b.channel) : json(nullptr)}};
        if (!b.name.empty()) jb["name"] = b.name;
        arr.push_back(std::move(jb));
    }
    return arr;
}

void loadDirectory(const std::string& directory, std::set<std::string>& ids, std::vector<audio::IoProfile>& profiles,
                   std::vector<Diagnostic>& errors) {
    std::error_code ec;
    if (!fs::is_directory(directory, ec)) return;
    std::vector<fs::path> files;
    for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code fileEc;
        if (it->is_regular_file(fileEc) && it->path().extension() == ".json") files.push_back(it->path());
    }
    if (ec) errors.push_back({Severity::Error, directory, "cannot list profile directory: " + ec.message()});
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
        std::ifstream in(file, std::ios::binary);
        if (!in) {
            errors.push_back({Severity::Error, file.string(), "cannot read profile file"});
            continue;
        }
        std::ostringstream text;
        text << in.rdbuf();
        auto parsed = parseIoProfile(text.str());
        if (!parsed.profile) {
            for (auto& e : parsed.errors) errors.push_back({Severity::Error, file.string() + e.path, e.message});
            continue;
        }
        if (!ids.insert(parsed.profile->id).second) {
            errors.push_back(
                {Severity::Error, file.string() + "/id", "duplicate profile id '" + parsed.profile->id + "'"});
            continue;
        }
        profiles.push_back(std::move(*parsed.profile));
    }
}

} // namespace

ProfileParseResult parseIoProfile(std::string_view text) { return ProfileReader().read(text); }

std::string profileToJson(const audio::IoProfile& p, int indent) {
    json match = json::object();
    if (!p.match.uid.empty()) match["uid"] = p.match.uid;
    if (!p.match.nameContains.empty()) match["nameContains"] = p.match.nameContains;
    if (p.match.inputChannels) match["inputs"] = *p.match.inputChannels;
    if (p.match.outputChannels) match["outputs"] = *p.match.outputChannels;
    json doc = {{"version", 1}, {"id", p.id}, {"match", match},
                {"inputs", bindingsJson(p.inputs)}, {"outputs", bindingsJson(p.outputs)}};
    if (!p.name.empty()) doc["name"] = p.name;
    return doc.dump(indent);
}

std::string userProfileDirectory() {
#if defined(__APPLE__)
    const char* home = std::getenv("HOME");
    return home != nullptr && *home != '\0' ? std::string(home) + "/Library/Application Support/Hephaestus/devices"
                                            : std::string();
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg != nullptr && *xdg != '\0') {
        return std::string(xdg) + "/hephaestus/devices";
    }
    const char* home = std::getenv("HOME");
    return home != nullptr && *home != '\0' ? std::string(home) + "/.config/hephaestus/devices" : std::string();
#endif
}

std::vector<std::string> defaultProfileDirectories() {
    std::vector<std::string> dirs;
    if (std::string user = userProfileDirectory(); !user.empty()) dirs.push_back(std::move(user));
    dirs.emplace_back("configs/devices");
    return dirs;
}

std::vector<audio::IoProfile> loadProfiles(const std::vector<std::string>& directories,
                                           std::vector<Diagnostic>& errors) {
    std::vector<audio::IoProfile> profiles;
    std::set<std::string> ids;
    for (const auto& dir : directories) loadDirectory(dir, ids, profiles, errors);
    return profiles;
}

std::string saveProfile(const audio::IoProfile& profile, const std::string& directory) {
    if (directory.empty()) throw std::runtime_error("no profile directory available");
    if (profile.id.empty() || profile.id.find_first_of("/\\") != std::string::npos || profile.id[0] == '.') {
        throw std::runtime_error("invalid profile id '" + profile.id + "'");
    }
    std::error_code ec;
    fs::create_directories(directory, ec);
    if (ec) throw std::runtime_error("cannot create '" + directory + "': " + ec.message());
    const fs::path target = fs::path(directory) / (profile.id + ".json");
    const fs::path temp = fs::path(directory) / ("." + profile.id + ".json.tmp");
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << profileToJson(profile) << "\n";
        out.flush();
        if (!out) throw std::runtime_error("cannot write '" + temp.string() + "'");
    }
    fs::rename(temp, target, ec);
    if (ec) {
        fs::remove(temp, ec);
        throw std::runtime_error("cannot save '" + target.string() + "'");
    }
    return target.string();
}

std::string devicesToJson(const std::vector<audio::DeviceInfo>& devices, int indent) {
    json arr = json::array();
    for (const auto& d : devices) arr.push_back(deviceJson(d));
    return json{{"devices", arr}}.dump(indent);
}

std::string streamSetupToJson(const audio::StreamConfig& config, const audio::ChannelMap& map,
                              const std::vector<Diagnostic>& notes, int indent) {
    const json doc = {{"device", deviceJson(config.device)},
                      {"sampleRate", config.sampleRate},
                      {"bufferFrames", config.bufferFrames},
                      {"deviceInputs", config.inputChannels},
                      {"deviceOutputs", config.outputChannels},
                      {"profile", map.profileId},
                      {"inputPorts", portsJson(map.inputs, map.inputNames)},
                      {"outputPorts", portsJson(map.outputs, map.outputNames)},
                      {"notes", diagnostics(notes)}};
    return doc.dump(indent);
}

} // namespace hep::control
