#include "hep/control/midi_json.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <utility>

namespace hep::control {
namespace {

using json = nlohmann::json;
using namespace hep::midi;

constexpr std::array<std::pair<const char*, SourceType>, 3> kMessages{
    {{"cc", SourceType::ControlChange}, {"pc", SourceType::ProgramChange}, {"note", SourceType::Note}}};
constexpr std::array<std::pair<const char*, Action>, 7> kActions{
    {{"param", Action::Param}, {"bypass", Action::Bypass}, {"rig", Action::Rig}, {"tap", Action::Tap},
     {"snapshot", Action::Snapshot}, {"snapshot.next", Action::SnapshotNext}, {"snapshot.prev", Action::SnapshotPrev}}};
constexpr std::array<std::pair<const char*, Mode>, 2> kModes{{{"absolute", Mode::Absolute}, {"toggle", Mode::Toggle}}};

template <typename T, std::size_t N>
bool lookup(const std::array<std::pair<const char*, T>, N>& table, const std::string& name, T& out) {
    for (const auto& [key, value] : table) {
        if (name == key) {
            out = value;
            return true;
        }
    }
    return false;
}

template <typename T, std::size_t N> const char* nameOf(const std::array<std::pair<const char*, T>, N>& table, T value) {
    for (const auto& [key, v] : table) {
        if (v == value) return key;
    }
    return table[0].first;
}

class Reader {
public:
    MidiParseResult read(std::string_view text) {
        json doc;
        try {
            doc = json::parse(text);
        } catch (const json::exception& e) {
            return {std::nullopt, {{Diagnostic::Severity::Error, "", std::string("invalid JSON: ") + e.what()}}};
        }
        if (!doc.is_object()) return fail("", "must be an object");
        if (doc.contains("version") && doc["version"] != kMidiFileVersion) return fail("/version", "unsupported version");
        MidiSettings s;
        readPorts(doc, s);
        readMappings(doc, s);
        if (!errors_.empty()) return {std::nullopt, std::move(errors_)};
        return {std::move(s), {}};
    }

private:
    MidiParseResult fail(std::string path, std::string message) {
        errors_.push_back({Diagnostic::Severity::Error, std::move(path), std::move(message)});
        return {std::nullopt, std::move(errors_)};
    }
    void error(std::string path, std::string message) {
        errors_.push_back({Diagnostic::Severity::Error, std::move(path), std::move(message)});
    }
    const json* array(const json& doc, const char* key, std::size_t max) {
        const auto it = doc.find(key);
        if (it == doc.end()) return nullptr;
        if (!it->is_array() || it->size() > max) {
            error(std::string("/") + key, std::string("'") + key + "' must be an array of at most " + std::to_string(max));
            return nullptr;
        }
        return &*it;
    }
    int integer(const json& obj, const char* key, int fallback, const std::string& path) {
        const auto it = obj.find(key);
        if (it == obj.end()) return fallback;
        if (!it->is_number_integer()) {
            error(path + "/" + key, std::string("'") + key + "' must be an integer");
            return fallback;
        }
        return it->get<int>();
    }
    std::string text(const json& obj, const char* key, const std::string& path, bool required) {
        const auto it = obj.find(key);
        if (it == obj.end()) {
            if (required) error(path + "/" + key, std::string("missing string '") + key + "'");
            return {};
        }
        if (!it->is_string()) {
            error(path + "/" + key, std::string("'") + key + "' must be a string");
            return {};
        }
        return it->get<std::string>();
    }
    bool flag(const json& obj, const char* key, bool fallback, const std::string& path) {
        const auto it = obj.find(key);
        if (it == obj.end()) return fallback;
        if (!it->is_boolean()) {
            error(path + "/" + key, std::string("'") + key + "' must be true or false");
            return fallback;
        }
        return it->get<bool>();
    }

    void readPorts(const json& doc, MidiSettings& s) {
        const json* list = array(doc, "ports", kMaxPorts);
        if (list == nullptr) return;
        for (std::size_t i = 0; i < list->size(); ++i) {
            const json& p = (*list)[i];
            const std::string path = "/ports/" + std::to_string(i);
            if (!p.is_object()) {
                error(path, "port must be an object");
                continue;
            }
            PortSetting setting{text(p, "port", path, true), flag(p, "enabled", true, path), integer(p, "channel", kOmni, path)};
            if (setting.channel < kOmni || setting.channel > kChannels) error(path + "/channel", "channel must be 0 (any) or 1..16");
            s.ports.push_back(std::move(setting));
        }
    }

    void readMappings(const json& doc, MidiSettings& s) {
        const json* list = array(doc, "mappings", kMaxMappings);
        if (list == nullptr) return;
        for (std::size_t i = 0; i < list->size(); ++i) {
            const std::string path = "/mappings/" + std::to_string(i);
            const std::size_t before = errors_.size();
            Mapping m = readMapping((*list)[i], path);
            if (errors_.size() != before) continue;
            if (const std::string why = checkMapping(m); !why.empty()) {
                error(path, why);
                continue;
            }
            s.mappings.push_back(std::move(m));
        }
    }

    Mapping readMapping(const json& j, const std::string& path) {
        Mapping m;
        if (!j.is_object()) {
            error(path, "mapping must be an object");
            return m;
        }
        m.source.port = text(j, "port", path, false);
        m.source.channel = integer(j, "channel", kOmni, path);
        m.source.number = integer(j, "number", -1, path);
        m.source.bank = integer(j, "bank", kAnyBank, path);
        if (!lookup(kMessages, text(j, "message", path, true), m.source.type)) error(path + "/message", "message must be cc, pc or note");
        if (!lookup(kActions, text(j, "action", path, true), m.action)) error(path + "/action", "action must be param, bypass, rig, tap, snapshot, snapshot.next or snapshot.prev");
        if (j.contains("mode") && !lookup(kModes, text(j, "mode", path, false), m.mode)) error(path + "/mode", "mode must be absolute or toggle");
        m.node = text(j, "node", path, false);
        m.param = text(j, "param", path, false);
        m.rig = text(j, "rig", path, false);
        m.snapshot = integer(j, "snapshot", m.snapshot, path);
        m.threshold = integer(j, "threshold", m.threshold, path);
        m.pickup = flag(j, "pickup", false, path);
        readRange(j, path, m);
        return m;
    }

    void readRange(const json& j, const std::string& path, Mapping& m) {
        const auto it = j.find("range");
        if (it == j.end()) return;
        if (!it->is_array() || it->size() != 2 || !(*it)[0].is_number() || !(*it)[1].is_number()) {
            error(path + "/range", "range must be [lo, hi]");
            return;
        }
        m.rangeLo = (*it)[0].get<double>();
        m.rangeHi = (*it)[1].get<double>();
    }

    std::vector<Diagnostic> errors_;
};

json mappingJson(const Mapping& m) {
    json j = {{"message", nameOf(kMessages, m.source.type)}, {"number", m.source.number}, {"action", nameOf(kActions, m.action)}};
    if (!m.source.port.empty()) j["port"] = m.source.port;
    if (m.source.channel != kOmni) j["channel"] = m.source.channel;
    if (m.source.bank != kAnyBank) j["bank"] = m.source.bank;
    if (!m.node.empty()) j["node"] = m.node;
    if (!m.param.empty()) j["param"] = m.param;
    if (!m.rig.empty()) j["rig"] = m.rig;
    if (m.action == Action::Snapshot) j["snapshot"] = m.snapshot;
    if (m.mode != Mode::Absolute) j["mode"] = nameOf(kModes, m.mode);
    if (m.rangeLo != 0.0 || m.rangeHi != 127.0) j["range"] = {m.rangeLo, m.rangeHi};
    if (m.threshold != Mapping{}.threshold) j["threshold"] = m.threshold;
    if (m.pickup) j["pickup"] = true;
    return j;
}

} // namespace

MidiParseResult parseMidiSettings(std::string_view text) { return Reader().read(text); }

std::string midiSettingsToJson(const midi::MidiSettings& settings, int indent) {
    json ports = json::array();
    for (const auto& p : settings.ports) {
        json j = {{"port", p.port}, {"enabled", p.enabled}};
        if (p.channel != midi::kOmni) j["channel"] = p.channel;
        ports.push_back(std::move(j));
    }
    json mappings = json::array();
    for (const auto& m : settings.mappings) mappings.push_back(mappingJson(m));
    const json doc = {{"version", kMidiFileVersion}, {"ports", std::move(ports)}, {"mappings", std::move(mappings)}};
    return doc.dump(indent, ' ', false, json::error_handler_t::replace);
}

} // namespace hep::control
