#include "hep/control/graph_json.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <stdexcept>

namespace hep::control {
namespace {

using json = nlohmann::json;
using Severity = Diagnostic::Severity;

class GraphReader {
public:
    GraphParseResult read(std::string_view text) {
        json doc;
        try {
            doc = json::parse(text);
        } catch (const json::parse_error& e) {
            error("/", std::string("invalid JSON: ") + e.what());
            return finish(std::nullopt);
        }
        if (!doc.is_object()) {
            error("/", "graph document must be a JSON object");
            return finish(std::nullopt);
        }
        GraphDesc g;
        readVersion(doc);
        readIo(doc, g);
        readTempo(doc, g);
        readName(doc, g);
        readUi(doc, g);
        readNodes(doc, g);
        readConnections(doc, g);
        return finish(std::move(g));
    }

private:
    void error(std::string path, std::string message) {
        errors_.push_back({Severity::Error, std::move(path), std::move(message)});
    }

    GraphParseResult finish(std::optional<GraphDesc> g) {
        GraphParseResult r;
        r.errors = std::move(errors_);
        if (r.errors.empty()) {
            r.graph = std::move(g);
        }
        return r;
    }

    void readVersion(const json& doc) {
        const auto it = doc.find("version");
        if (it == doc.end() || !it->is_number_integer()) {
            error("/version", "missing integer 'version'");
        } else if (const auto v = it->get<std::int64_t>(); v != kGraphFormatVersion) {
            error("/version", "unsupported graph version " + std::to_string(v) + " (expected " +
                                  std::to_string(kGraphFormatVersion) + ")");
        }
    }

    std::uint32_t readUint(const json& obj, const char* key, const std::string& path) {
        const auto it = obj.find(key);
        if (it == obj.end() || !it->is_number_unsigned()) {
            error(path + "/" + key, std::string("missing non-negative integer '") + key + "'");
            return 0;
        }
        const auto v = it->get<std::uint64_t>();
        if (v > UINT32_MAX) {
            error(path + "/" + key, std::string("'") + key + "' is too large");
            return 0;
        }
        return static_cast<std::uint32_t>(v);
    }

    void readIo(const json& doc, GraphDesc& g) {
        const auto it = doc.find("io");
        if (it == doc.end() || !it->is_object()) {
            error("/io", "missing object 'io'");
            return;
        }
        g.numInputs = readUint(*it, "inputs", "/io");
        g.numOutputs = readUint(*it, "outputs", "/io");
    }

    // Optional display name: a string of at most kMaxGraphNameBytes once trimmed, no control characters.
    void readName(const json& doc, GraphDesc& g) {
        const auto it = doc.find("name");
        if (it == doc.end()) return;
        if (!it->is_string()) {
            error("/name", "'name' must be a string");
            return;
        }
        const auto& raw = it->get_ref<const std::string&>();
        const auto first = raw.find_first_not_of(" \t\r\n");
        const std::string name = first == std::string::npos ? std::string() : raw.substr(first, raw.find_last_not_of(" \t\r\n") - first + 1);
        const bool control = std::any_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; });
        if (name.size() > kMaxGraphNameBytes || control) {
            error("/name", "'name' must be at most " + std::to_string(kMaxGraphNameBytes) + " bytes, without control characters");
            return;
        }
        g.name = name;
    }

    // Optional "ui" object: the engine keeps it for the editors and never reads it.
    void readUi(const json& doc, GraphDesc& g) {
        const auto it = doc.find("ui");
        if (it == doc.end()) return;
        if (!it->is_object()) {
            error("/ui", "'ui' must be an object");
            return;
        }
        std::string text = it->dump();
        if (text.size() > kMaxGraphUiBytes) {
            error("/ui", "'ui' must be at most " + std::to_string(kMaxGraphUiBytes) + " bytes");
            return;
        }
        g.uiJson = std::move(text);
    }

    // Optional global tempo; absent = kDefaultTempoBpm.
    void readTempo(const json& doc, GraphDesc& g) {
        const auto it = doc.find("tempo");
        if (it == doc.end()) return;
        if (!it->is_number() || !std::isfinite(it->get<double>()) || it->get<double>() < kMinTempoBpm ||
            it->get<double>() > kMaxTempoBpm) {
            error("/tempo", "'tempo' must be a number of BPM between 30 and 300");
            return;
        }
        g.tempoBpm = it->get<double>();
    }

    // "assets": { "<slot>": "sha256:…" }. Ids are checked by the compiler, against the type's slots.
    void readAssets(const json& obj, const std::string& path, NodeSpec& spec) {
        const auto it = obj.find("assets");
        if (it == obj.end()) return;
        if (!it->is_object()) {
            error(path + "/assets", "'assets' must be an object of slot → asset id");
            return;
        }
        for (const auto& [slot, value] : it->items()) {
            if (value.is_string()) {
                spec.assets[slot] = value.get<std::string>();
            } else {
                error(path + "/assets/" + slot, "asset id must be a string");
            }
        }
    }

    // "sidechain": { "<param>": { "source": "<node>", "in": [lo, hi], "out": [lo, hi] } }.
    // Ranges are checked by the compiler; missing ones span the whole 0..127 scale.
    void readSidechains(const json& obj, const std::string& path, NodeSpec& spec) {
        const auto it = obj.find("sidechain");
        if (it == obj.end()) return;
        if (!it->is_object()) {
            error(path + "/sidechain", "'sidechain' must be an object of parameter → route");
            return;
        }
        for (const auto& [param, route] : it->items()) {
            const std::string rpath = path + "/sidechain/" + param;
            if (!route.is_object()) {
                error(rpath, "a sidechain must be an object");
                continue;
            }
            SidechainSpec sc;
            sc.source = readString(route, "source", rpath);
            const bool ok = readPair(route, "in", rpath, sc.map.inMin, sc.map.inMax) &&
                            readPair(route, "out", rpath, sc.map.outMin, sc.map.outMax) &&
                            readMs(route, "attack", rpath, sc.map.attackMs) && readMs(route, "release", rpath, sc.map.releaseMs);
            if (ok && !sc.source.empty()) spec.sidechains[param] = std::move(sc);
        }
    }

    // Optional response time in ms; its range is checked by the compiler.
    bool readMs(const json& obj, const char* key, const std::string& path, double& out) {
        const auto it = obj.find(key);
        if (it == obj.end()) return true;
        if (!it->is_number()) {
            error(path + "/" + key, std::string("'") + key + "' must be a number of ms");
            return false;
        }
        out = it->get<double>();
        return true;
    }

    bool readPair(const json& obj, const char* key, const std::string& path, double& lo, double& hi) {
        const auto it = obj.find(key);
        if (it == obj.end()) return true;
        if (!it->is_array() || it->size() != 2 || !(*it)[0].is_number() || !(*it)[1].is_number()) {
            error(path + "/" + key, std::string("'") + key + "' must be [min, max]");
            return false;
        }
        lo = (*it)[0].get<double>();
        hi = (*it)[1].get<double>();
        return true;
    }

    template <typename Map>
    void readNumberMap(const json& obj, const char* key, const std::string& path, Map& out) {
        const auto it = obj.find(key);
        if (it == obj.end()) {
            return;
        }
        if (!it->is_object()) {
            error(path + "/" + key, std::string("'") + key + "' must be an object");
            return;
        }
        for (const auto& [name, value] : it->items()) {
            if (value.is_boolean()) {
                out[name] = value.get<bool>() ? 1.0 : 0.0;
            } else if (value.is_number()) {
                out[name] = value.get<double>();
            } else {
                error(path + "/" + key + "/" + name, "value must be a number or boolean");
            }
        }
    }

    void readNodes(const json& doc, GraphDesc& g) {
        const auto it = doc.find("nodes");
        if (it == doc.end()) {
            return; // a pure routing graph has no nodes
        }
        if (!it->is_array()) {
            error("/nodes", "'nodes' must be an array");
            return;
        }
        for (std::size_t i = 0; i < it->size(); ++i) {
            const json& n = (*it)[i];
            const std::string path = "/nodes/" + std::to_string(i);
            if (!n.is_object()) {
                error(path, "node must be an object");
                continue;
            }
            NodeSpec spec;
            spec.id = readString(n, "id", path);
            spec.type = readString(n, "type", path);
            readNumberMap(n, "config", path, spec.config);
            readNumberMap(n, "params", path, spec.params);
            readAssets(n, path, spec);
            readSidechains(n, path, spec);
            if (const auto b = n.find("bypass"); b != n.end()) {
                if (b->is_boolean()) spec.bypass = b->get<bool>();
                else error(path + "/bypass", "'bypass' must be true or false");
            }
            g.nodes.push_back(std::move(spec));
        }
    }

    std::string readString(const json& obj, const char* key, const std::string& path) {
        const auto it = obj.find(key);
        if (it == obj.end() || !it->is_string()) {
            error(path + "/" + key, std::string("missing string '") + key + "'");
            return {};
        }
        return it->get<std::string>();
    }

    // "in:3", "out:0" or "<nodeId>:<port>".
    std::optional<Endpoint> parseEndpoint(const std::string& text, const std::string& path) {
        const auto colon = text.rfind(':');
        std::uint32_t port = 0;
        if (colon == std::string::npos || colon == 0) {
            error(path, "endpoint '" + text + "' must look like 'node:port', 'in:N' or 'out:N'");
            return std::nullopt;
        }
        const char* first = text.data() + colon + 1;
        const char* last = text.data() + text.size();
        const auto [end, ec] = std::from_chars(first, last, port);
        if (ec != std::errc{} || end != last || first == last) {
            error(path, "invalid port number in '" + text + "'");
            return std::nullopt;
        }
        const std::string name = text.substr(0, colon);
        if (name == "in") {
            return Endpoint::graphInput(port);
        }
        if (name == "out") {
            return Endpoint::graphOutput(port);
        }
        return Endpoint::node(name, port);
    }

    void readConnections(const json& doc, GraphDesc& g) {
        const auto it = doc.find("connections");
        if (it == doc.end()) {
            return;
        }
        if (!it->is_array()) {
            error("/connections", "'connections' must be an array");
            return;
        }
        for (std::size_t i = 0; i < it->size(); ++i) {
            const json& c = (*it)[i];
            const std::string path = "/connections/" + std::to_string(i);
            if (!c.is_object()) {
                error(path, "connection must be an object");
                continue;
            }
            const auto from = parseEndpoint(readString(c, "from", path), path + "/from");
            const auto to = parseEndpoint(readString(c, "to", path), path + "/to");
            double gainDb = 0.0;
            if (const auto gi = c.find("gainDb"); gi != c.end()) {
                if (!gi->is_number()) {
                    error(path + "/gainDb", "'gainDb' must be a number");
                    continue;
                }
                gainDb = gi->get<double>();
            }
            if (from && to) {
                g.connections.push_back({*from, *to, gainDb});
            }
        }
    }

    std::vector<Diagnostic> errors_;
};

std::string endpointToString(const Endpoint& e) {
    switch (e.kind) {
    case Endpoint::Kind::GraphInput: return "in:" + std::to_string(e.port);
    case Endpoint::Kind::GraphOutput: return "out:" + std::to_string(e.port);
    case Endpoint::Kind::Node: break;
    }
    return e.nodeId + ":" + std::to_string(e.port);
}

const char* paramTypeName(ParamType t) {
    switch (t) {
    case ParamType::Continuous: return "continuous";
    case ParamType::Bool: return "bool";
    case ParamType::Enum: return "enum";
    case ParamType::Trigger: return "trigger";
    }
    return "continuous";
}

const char* meterKindName(MeterKind k) {
    switch (k) {
    case MeterKind::Level: return "level";
    case MeterKind::GainReduction: return "gainReduction";
    case MeterKind::Value: return "value";
    }
    return "value";
}

json portNames(const std::vector<std::string>& names, std::uint32_t count, const char* prefix) {
    json arr = json::array();
    for (std::uint32_t i = 0; i < count; ++i) {
        arr.push_back(i < names.size() ? names[i] : std::string(prefix) + " " + std::to_string(i + 1));
    }
    return arr;
}

json inputRoles(const NodeDescriptor& d) {
    json roles = json::array();
    for (std::uint32_t i = 0; i < d.numInputs; ++i) {
        const bool aux = i < d.inputRoles.size() && d.inputRoles[i] == PortRole::Aux;
        roles.push_back(aux ? "aux" : "main");
    }
    return roles;
}

json paramToJson(const ParamDescriptor& p) {
    json jp = {{"id", p.id},
               {"name", p.name},
               {"unit", p.unit},
               {"type", paramTypeName(p.type)},
               {"min", p.minValue},
               {"max", p.maxValue},
               {"default", p.defaultValue},
               {"taper", p.taper == ParamTaper::Logarithmic ? "log" : "linear"},
               {"step", p.step},
               {"decimals", p.decimals},
               {"group", p.group},
               {"smoothingMs", p.smoothingMs},
               {"automatable", p.automatable}};
    if (!p.enumLabels.empty()) jp["enumLabels"] = p.enumLabels;
    if (!p.description.empty()) jp["description"] = p.description;
    return jp;
}

json descriptorToJson(const NodeDescriptor& d) {
    json params = json::array();
    for (const ParamDescriptor& p : d.params) params.push_back(paramToJson(p));
    json meters = json::array();
    for (const MeterDescriptor& m : d.meters) {
        meters.push_back({{"id", m.id}, {"name", m.name}, {"unit", m.unit}, {"kind", meterKindName(m.kind)},
                          {"min", m.minValue}, {"max", m.maxValue}});
    }
    json assets = json::array();
    for (const AssetSlotDescriptor& a : d.assets) {
        assets.push_back({{"id", a.id}, {"name", a.name}, {"kind", assetKindName(a.kind)}, {"description", a.description}});
    }
    return {{"type", d.typeId},
            {"name", d.name},
            {"category", d.category},
            {"version", d.version},
            {"description", d.description},
            {"inputs", d.numInputs},
            {"outputs", d.numOutputs},
            {"maxChannels", d.maxChannels},
            {"inputNames", portNames(d.inputNames, d.numInputs, "In")},
            {"inputRoles", inputRoles(d)},
            {"outputNames", portNames(d.outputNames, d.numOutputs, "Out")},
            {"params", std::move(params)},
            {"meters", std::move(meters)},
            {"assets", std::move(assets)}};
}

} // namespace

std::string descriptorJson(const NodeDescriptor& descriptor, int indent) { return descriptorToJson(descriptor).dump(indent); }

GraphParseResult parseGraphJson(std::string_view text) { return GraphReader().read(text); }

std::string graphToJson(const GraphDesc& graph, int indent) {
    json nodes = json::array();
    for (const NodeSpec& n : graph.nodes) {
        json jn = {{"id", n.id}, {"type", n.type}};
        if (!n.config.empty()) {
            jn["config"] = json(n.config);
        }
        if (!n.params.empty()) {
            jn["params"] = json(n.params);
        }
        if (!n.assets.empty()) {
            jn["assets"] = json(n.assets);
        }
        if (!n.sidechains.empty()) {
            json sc = json::object();
            for (const auto& [param, s] : n.sidechains) {
                sc[param] = {{"source", s.source},
                             {"in", {s.map.inMin, s.map.inMax}},
                             {"out", {s.map.outMin, s.map.outMax}}};
                if (s.map.attackMs != kSidechainAttackMs) sc[param]["attack"] = s.map.attackMs;
                if (s.map.releaseMs != kSidechainReleaseMs) sc[param]["release"] = s.map.releaseMs;
            }
            jn["sidechain"] = std::move(sc);
        }
        if (n.bypass) {
            jn["bypass"] = true;
        }
        nodes.push_back(std::move(jn));
    }
    json connections = json::array();
    for (const Connection& c : graph.connections) {
        json jc = {{"from", endpointToString(c.from)}, {"to", endpointToString(c.to)}};
        if (c.gainDb != 0.0) {
            jc["gainDb"] = c.gainDb;
        }
        connections.push_back(std::move(jc));
    }
    json doc = {{"version", kGraphFormatVersion},
                {"io", {{"inputs", graph.numInputs}, {"outputs", graph.numOutputs}}},
                {"nodes", std::move(nodes)},
                {"connections", std::move(connections)}};
    if (graph.tempoBpm != kDefaultTempoBpm) doc["tempo"] = graph.tempoBpm;
    if (!graph.name.empty()) doc["name"] = graph.name;
    if (!graph.uiJson.empty()) {
        json ui = json::parse(graph.uiJson, nullptr, false);
        if (ui.is_object()) doc["ui"] = std::move(ui);
    }
    return doc.dump(indent);
}

std::string catalogToJson(const NodeRegistry& registry, int indent) {
    json types = json::array();
    for (const std::string& id : registry.typeIds()) {
        types.push_back(descriptorToJson(registry.create(id, {})->descriptor()));
    }
    return json{{"version", kGraphFormatVersion}, {"nodeTypes", std::move(types)}}.dump(indent);
}

std::string diagnosticsToJson(const std::vector<Diagnostic>& diagnostics, int indent) {
    json arr = json::array();
    for (const Diagnostic& d : diagnostics) {
        arr.push_back({{"severity", d.severity == Severity::Error ? "error" : "warning"},
                       {"path", d.path},
                       {"message", d.message}});
    }
    return arr.dump(indent);
}

} // namespace hep::control
