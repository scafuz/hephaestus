#include "hep/control/protocol.hpp"
#include "hep/control/midi_service.hpp"

#include "hep/control/graph_json.hpp"
#include "json_limits.hpp"
#include "protocol_util.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <random>

namespace hep::control {
namespace {

// Every message but asset.import (a whole file) is small: graphs fit in far less.
constexpr std::size_t kMaxControlMessageBytes = 1024 * 1024;
// A graph document carries its "ui" object (up to kMaxGraphUiBytes): room for both.
constexpr std::size_t kMaxGraphMessageBytes = 4 * 1024 * 1024;

using json = nlohmann::json;
using detail::ack;
using detail::diagnosticsJson;
using detail::dumpSafe;
using detail::errorMessage;

double quantise(const ParamDescriptor& p, double value) {
    double v = std::clamp(value, p.minValue, p.maxValue);
    if (p.type == ParamType::Bool || p.type == ParamType::Trigger) return v >= 0.5 ? 1.0 : 0.0;
    if (p.step > 0.0) {
        v = p.minValue + std::round((v - p.minValue) / p.step) * p.step;
        v = std::clamp(std::round(v * 1e9) / 1e9, p.minValue, p.maxValue); // drop float noise: -2.9999999 → -3
    }
    return v;
}

bool isLocalHost(std::string_view host) { return host == "localhost" || host == "127.0.0.1" || host == "[::1]"; }

} // namespace

// ------------------------------------------------------------ ControlPlane --

ControlPlane::ControlPlane(Engine& engine, const NodeRegistry& registry, PrepareSpec spec, AssetStore* assets)
    : engine_(engine), registry_(registry), spec_(spec), assets_(assets) {}

ControlPlane::LoadResult ControlPlane::load(const GraphDesc& graph) {
    CompileResult result = compileGraph(graph, registry_, spec_, assets_);
    if (!result.ok()) return {false, std::move(result.errors), std::move(result.warnings)};
    std::vector<NodeInfo> nodes;
    for (std::uint32_t i = 0; i < result.graph->nodeCount(); ++i) {
        nodes.push_back({result.graph->nodeId(i), i, result.graph->nodeDescriptor(i)});
    }
    generation_ = engine_.publish(std::move(result.graph));
    graph_ = graph;
    nodes_ = std::move(nodes);
    return {true, {}, std::move(result.warnings)};
}

ControlPlane::LoadResult ControlPlane::prepare(const PrepareSpec& spec) {
    if (!(spec.sampleRate > 0.0) || !std::isfinite(spec.sampleRate) || spec.maxBlockFrames == 0) {
        return {false, {{Diagnostic::Severity::Error, "/", "sample rate and block size must be > 0"}}, {}};
    }
    const PrepareSpec previous = spec_;
    spec_ = spec;
    if (generation_ == 0) return {true, {}, {}}; // nothing loaded yet: the next load uses it
    const GraphDesc current = graph_;
    LoadResult result = load(current);
    if (!result.ok) spec_ = previous;
    return result;
}

ControlPlane::ParamOutcome ControlPlane::setParam(const std::string& nodeId, const std::string& paramId,
                                                  double value) {
    const auto node = std::find_if(nodes_.begin(), nodes_.end(), [&](const NodeInfo& n) { return n.id == nodeId; });
    if (node == nodes_.end()) return {false, 0.0, "unknown_node", "no node '" + nodeId + "'"};
    const auto index = node->descriptor.findParam(paramId);
    if (!index) return {false, 0.0, "unknown_param", "node '" + nodeId + "' has no parameter '" + paramId + "'"};
    if (!std::isfinite(value)) return {false, 0.0, "invalid_value", "value must be a finite number"};

    const ParamDescriptor& p = node->descriptor.params[*index];
    const double applied = quantise(p, value);
    if (!engine_.setParam(generation_, ParamAddress{node->index, *index}, applied)) {
        return {false, 0.0, "busy", "parameter queue full, retry"};
    }
    if (p.type != ParamType::Trigger) {
        for (NodeSpec& spec : graph_.nodes) {
            if (spec.id == nodeId) spec.params[paramId] = applied;
        }
    }
    return {true, applied, {}, {}};
}

ControlPlane::ParamOutcome ControlPlane::setBypass(const std::string& nodeId, bool bypassed) {
    const auto node = std::find_if(nodes_.begin(), nodes_.end(), [&](const NodeInfo& n) { return n.id == nodeId; });
    if (node == nodes_.end()) return {false, 0.0, "unknown_node", "no node '" + nodeId + "'"};
    if (!engine_.setBypass(generation_, node->index, bypassed)) return {false, 0.0, "busy", "parameter queue full, retry"};
    for (NodeSpec& spec : graph_.nodes) {
        if (spec.id == nodeId) spec.bypass = bypassed;
    }
    return {true, bypassed ? 1.0 : 0.0, {}, {}};
}

const NodeDescriptor* ControlPlane::descriptorOf(const std::string& nodeId) const {
    const auto node = std::find_if(nodes_.begin(), nodes_.end(), [&](const NodeInfo& n) { return n.id == nodeId; });
    return node != nodes_.end() ? &node->descriptor : nullptr;
}

std::optional<std::uint32_t> ControlPlane::nodeIndexOf(const std::string& nodeId) const {
    const auto node = std::find_if(nodes_.begin(), nodes_.end(), [&](const NodeInfo& n) { return n.id == nodeId; });
    if (node == nodes_.end()) return std::nullopt;
    return node->index;
}

double ControlPlane::setTempo(double bpm) {
    graph_.tempoBpm = std::clamp(bpm, kMinTempoBpm, kMaxTempoBpm);
    engine_.setTempo(graph_.tempoBpm);
    return graph_.tempoBpm;
}

// --------------------------------------------------------- ProtocolHandler --

ProtocolHandler::ProtocolHandler(ControlPlane& plane, const NodeRegistry& registry, TelemetryAggregator& telemetry,
                                 AudioHost& host, BlockPresetStore* presets)
    : plane_(plane), registry_(registry), telemetry_(telemetry), host_(host), presets_(presets) {}

ProtocolHandler::ProtocolHandler(ControlPlane& plane, const NodeRegistry& registry, TelemetryAggregator& telemetry,
                                 ServerInfo info, std::string setupJson, BlockPresetStore* presets)
    : plane_(plane), registry_(registry), telemetry_(telemetry),
      ownedHost_(std::make_unique<FixedAudioHost>(std::move(info), std::move(setupJson))), host_(*ownedHost_),
      presets_(presets) {}

std::string ProtocolHandler::graphMessage() const {
    return dumpSafe(json{{"type", "graph"},
                         {"generation", plane_.generation()},
                         {"graph", json::parse(graphToJson(plane_.graph(), -1))}});
}

std::vector<std::string> ProtocolHandler::welcome() const {
    json catalog = json::parse(catalogToJson(registry_, -1));
    catalog["type"] = "catalog";
    std::vector<std::string> out{helloMessage(), dumpSafe(catalog), setupMessage(), graphMessage(), assetsMessage(), presetsMessage()};
    if (midi_ != nullptr) out.push_back(midiMessage());
    if (rigs_ != nullptr) out.push_back(rigsListMessage());
    return out;
}

ProtocolHandler::Outgoing ProtocolHandler::handleGet(const std::string& what, const std::string& idJson) const {
    const auto all = welcome();
    const char* names[] = {"hello", "catalog", "setup", "graph", "assets", "presets"};
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (what == names[i]) return {{all[i]}, {}};
    }
    return {{errorMessage(idJson, "bad_request", "get: 'what' must be hello, catalog, setup, graph, assets or presets")}, {}};
}

ProtocolHandler::Outgoing ProtocolHandler::handleParam(const std::string& text, const std::string& idJson) {
    const json msg = json::parse(text);
    const auto node = msg.find("node");
    const auto param = msg.find("param");
    const auto value = msg.find("value");
    if (node == msg.end() || !node->is_string() || param == msg.end() || !param->is_string() || value == msg.end() ||
        !value->is_number()) {
        return {{errorMessage(idJson, "bad_request", "param.set needs string 'node', string 'param', number 'value'")}, {}};
    }
    const auto outcome = plane_.setParam(node->get<std::string>(), param->get<std::string>(), value->get<double>());
    if (!outcome.ok) return {{errorMessage(idJson, outcome.code, outcome.message)}, {}};
    const json changed = {{"type", "param"}, {"node", *node}, {"param", *param}, {"value", outcome.value}};
    return {{ack(idJson, {{"value", outcome.value}})}, {changed.dump()}};
}

ProtocolHandler::Outgoing ProtocolHandler::handleBypass(const std::string& text, const std::string& idJson) {
    const json msg = json::parse(text);
    const auto node = msg.find("node");
    const auto bypass = msg.find("bypass");
    if (node == msg.end() || !node->is_string() || bypass == msg.end() || !bypass->is_boolean()) {
        return {{errorMessage(idJson, "bad_request", "node.bypass needs string 'node', boolean 'bypass'")}, {}};
    }
    const auto outcome = plane_.setBypass(node->get<std::string>(), bypass->get<bool>());
    if (!outcome.ok) return {{errorMessage(idJson, outcome.code, outcome.message)}, {}};
    return {{ack(idJson)}, {json{{"type", "bypass"}, {"node", *node}, {"bypass", *bypass}}.dump()}};
}

ProtocolHandler::Outgoing ProtocolHandler::handleTempo(const std::string& text, const std::string& idJson) {
    const json msg = json::parse(text);
    const auto bpm = msg.find("bpm");
    if (bpm == msg.end() || !bpm->is_number() || !std::isfinite(bpm->get<double>())) {
        return {{errorMessage(idJson, "bad_request", "tempo.set needs number 'bpm'")}, {}};
    }
    const double applied = plane_.setTempo(bpm->get<double>());
    return {{ack(idJson, {{"bpm", applied}})}, {json{{"type", "tempo"}, {"bpm", applied}}.dump()}};
}

ProtocolHandler::Outgoing ProtocolHandler::handleGraphLoad(const std::string& text, const std::string& idJson) {
    const json msg = json::parse(text);
    const auto graph = msg.find("graph");
    if (graph == msg.end() || !graph->is_object()) {
        return {{errorMessage(idJson, "bad_request", "graph.load needs object 'graph'")}, {}};
    }
    auto parsed = parseGraphJson(graph->dump());
    if (!parsed.graph) return {{errorMessage(idJson, "invalid_graph", "graph document is invalid", parsed.errors)}, {}};
    const auto compiled = plane_.load(*parsed.graph);
    if (!compiled.ok) return {{errorMessage(idJson, "invalid_graph", "graph does not compile", compiled.errors)}, {}};
    if (midi_ != nullptr) midi_->graphChanged();
    return {{ack(idJson, {{"generation", plane_.generation()}, {"warnings", diagnosticsJson(compiled.warnings)}})},
            {graphMessage()}};
}

ProtocolHandler::Outgoing ProtocolHandler::handle(std::string_view message) {
    try {
        return dispatch(message);
    } catch (const std::exception& e) {
        // Nothing a client sends may take the server down (e.g. bad_alloc compiling a graph).
        return {{errorMessage("null", "internal_error", std::string("request failed: ") + e.what())}, {}};
    }
}

ProtocolHandler::Outgoing ProtocolHandler::dispatch(std::string_view message) {
    // Shape first: a deep or value-heavy document must not reach the DOM parser.
    // An asset.import is one long base64 string, so few values whatever its size.
    if (!detail::jsonShapeWithin(message, {})) {
        return {{errorMessage("null", "bad_request", "message is not valid JSON or is too deeply nested or too large")}, {}};
    }
    json msg;
    try {
        msg = json::parse(message);
    } catch (const json::parse_error&) {
        return {{errorMessage("null", "bad_request", "message is not valid JSON")}, {}};
    }
    std::string idJson = "null";
    if (msg.is_object()) {
        if (const auto id = msg.find("id"); id != msg.end() && (id->is_number_integer() || id->is_string())) {
            idJson = id->dump();
        }
    }
    const auto type = msg.is_object() ? msg.find("type") : msg.end();
    if (!msg.is_object() || type == msg.end() || !type->is_string()) {
        return {{errorMessage(idJson, "bad_request", "message must be an object with a string 'type'")}, {}};
    }
    const std::string t = type->get<std::string>();
    const bool graphDocument = t == "graph.load" || t == "graph.ui" || t == "rig.save";
    if (t != "asset.import" && message.size() > (graphDocument ? kMaxGraphMessageBytes : kMaxControlMessageBytes)) {
        return {{errorMessage(idJson, "too_large", "message too large")}, {}};
    }
    const std::string text(message);
    if (t == "ping") return {{json{{"type", "pong"}, {"id", json::parse(idJson)}}.dump()}, {}};
    if (t == "param.set") return handleParam(text, idJson);
    if (t == "param.batch") return handleParamBatch(text, idJson);
    if (t == "graph.ui") return handleGraphUi(text, idJson);
    if (t == "snapshot.recall") return handleSnapshotRecall(text, idJson);
    if (t == "graph.load") return handleGraphLoad(text, idJson);
    if (t == "tempo.set") return handleTempo(text, idJson);
    if (t == "node.bypass") return handleBypass(text, idJson);
    if (t == "device.list") return {{ack(idJson, json::parse(host_.devicesJson()))}, {}};
    if (t == "device.select") return handleDeviceSelect(text, idJson);
    if (t == "asset.list") return {{assetsMessage()}, {}};
    if (t == "asset.import") return handleAssetImport(text, idJson);
    if (t == "asset.update") return handleAssetUpdate(text, idJson);
    if (t == "asset.remove") return handleAssetRemove(text, idJson);
    if (t == "preset.list") return {{presetsMessage()}, {}};
    if (t == "preset.save") return handlePresetSave(text, idJson);
    if (t == "preset.remove") return handlePresetRemove(text, idJson);
    if (t.rfind("midi.", 0) == 0) return handleMidi(t, text, idJson);
    if (t.rfind("rig.", 0) == 0) return handleRig(t, text, idJson);
    if (t == "telemetry.reset") {
        telemetry_.resetHolds();
        return {{ack(idJson)}, {}};
    }
    if (t == "get") {
        const auto what = msg.find("what");
        return handleGet(what != msg.end() && what->is_string() ? what->get<std::string>() : "", idJson);
    }
    return {{errorMessage(idJson, "unknown_type", "unknown message type '" + t + "'")}, {}};
}

std::string generateSessionToken() {
    std::random_device rd;
    std::array<std::uint32_t, 4> words{};
    for (auto& w : words) w = rd();
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    for (std::uint32_t w : words) {
        for (int shift = 28; shift >= 0; shift -= 4) out += kHex[(w >> shift) & 0xFu];
    }
    return out;
}

bool uriHasToken(std::string_view uri, std::string_view token) {
    if (token.empty()) return false;
    const std::size_t q = uri.find('?');
    if (q == std::string_view::npos) return false;
    std::string_view query = uri.substr(q + 1);
    while (!query.empty()) {
        const std::size_t amp = query.find('&');
        const std::string_view item = query.substr(0, amp);
        query = amp == std::string_view::npos ? std::string_view{} : query.substr(amp + 1);
        if (item.substr(0, 6) != "token=") continue;
        const std::string_view given = item.substr(6);
        if (given.size() != token.size()) return false;
        unsigned diff = 0;
        for (std::size_t i = 0; i < token.size(); ++i) {
            diff |= static_cast<unsigned>(static_cast<unsigned char>(given[i]) ^ static_cast<unsigned char>(token[i]));
        }
        return diff == 0;
    }
    return false;
}

bool isAllowedOrigin(std::string_view origin) {
    if (origin.empty() || origin == "null" || origin == "file://") return true;
    if (origin == kAppOriginMac || origin == kAppOriginWindows) return true;
    std::string_view rest;
    if (origin.substr(0, 7) == "http://") {
        rest = origin.substr(7);
    } else if (origin.substr(0, 8) == "https://") {
        rest = origin.substr(8);
    } else {
        return false;
    }
    // host[:port], nothing else: an Origin never has a path or credentials.
    const std::size_t colon = rest.rfind(':');
    const bool hasPort = colon != std::string_view::npos && rest.find(']', colon) == std::string_view::npos;
    const std::string_view host = hasPort ? rest.substr(0, colon) : rest;
    if (hasPort) {
        const std::string_view port = rest.substr(colon + 1);
        if (port.empty() || port.size() > 5 ||
            !std::all_of(port.begin(), port.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            return false;
        }
    }
    return isLocalHost(host);
}

} // namespace hep::control
