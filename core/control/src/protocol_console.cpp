// The messages a LIVE console needs beyond param.set (ADR-0005): param.batch
// recalls a snapshot in one go, graph.ui stores the console's own data (names,
// colours, snapshots) in the graph without recompiling it. Part of ProtocolHandler.
#include "hep/control/graph_json.hpp"
#include "hep/control/protocol.hpp"
#include "protocol_util.hpp"

#include <algorithm>
#include <cmath>

namespace hep::control {
namespace {

using detail::ack;
using detail::dumpSafe;
using detail::errorMessage;
using json = nlohmann::json;

bool validEntry(const json& e) {
    if (!e.is_object()) return false;
    const auto node = e.find("node"), param = e.find("param"), value = e.find("value");
    return node != e.end() && node->is_string() && param != e.end() && param->is_string() && value != e.end() &&
           value->is_number();
}

// The value a node's parameter has now: the graph's, else its default; NaN when unknown.
double currentValue(const ControlPlane& plane, const std::string& nodeId, const std::string& paramId) {
    const auto& nodes = plane.graph().nodes;
    const auto node = std::find_if(nodes.begin(), nodes.end(), [&](const NodeSpec& n) { return n.id == nodeId; });
    if (node == nodes.end()) return std::nan("");
    if (const auto it = node->params.find(paramId); it != node->params.end()) return it->second;
    const NodeDescriptor* d = plane.descriptorOf(nodeId);
    if (d == nullptr) return std::nan("");
    const auto p = std::find_if(d->params.begin(), d->params.end(), [&](const ParamDescriptor& x) { return x.id == paramId; });
    return p != d->params.end() ? p->defaultValue : std::nan("");
}

} // namespace

ProtocolHandler::Outgoing ProtocolHandler::handleParamBatch(const std::string& text, const std::string& idJson) {
    const json msg = json::parse(text);
    const auto params = msg.find("params");
    const bool shaped = params != msg.end() && params->is_array() && params->size() <= kMaxParamBatch &&
                        std::all_of(params->begin(), params->end(), validEntry);
    if (!shaped) {
        return {{errorMessage(idJson, "bad_request",
                              "param.batch needs 'params': at most " + std::to_string(kMaxParamBatch) +
                                  " objects with string 'node', string 'param', number 'value'")},
                {}};
    }
    json changed = json::array();
    json errors = json::array();
    for (std::size_t i = 0; i < params->size(); ++i) {
        const json& e = (*params)[i];
        const auto outcome = plane_.setParam(e["node"].get<std::string>(), e["param"].get<std::string>(), e["value"].get<double>());
        if (outcome.ok) {
            changed.push_back({{"node", e["node"]}, {"param", e["param"]}, {"value", outcome.value}});
        } else {
            errors.push_back({{"index", i}, {"code", outcome.code}, {"message", outcome.message}});
        }
    }
    Outgoing out{{ack(idJson, {{"applied", changed.size()}, {"errors", errors}})}, {}};
    if (!changed.empty()) out.broadcast.push_back(dumpSafe(json{{"type", "params"}, {"params", std::move(changed)}}));
    return out;
}

ProtocolHandler::Outgoing ProtocolHandler::handleGraphUi(const std::string& text, const std::string& idJson) {
    const json msg = json::parse(text);
    const auto ui = msg.find("ui");
    if (ui == msg.end() || !ui->is_object()) return {{errorMessage(idJson, "bad_request", "graph.ui needs object 'ui'")}, {}};
    std::string uiJson = dumpSafe(*ui);
    if (uiJson.size() > kMaxGraphUiBytes) {
        return {{errorMessage(idJson, "too_large", "'ui' must be at most " + std::to_string(kMaxGraphUiBytes) + " bytes")}, {}};
    }
    plane_.setUi(std::move(uiJson));
    return {{ack(idJson)}, {dumpSafe(json{{"type", "ui"}, {"ui", *ui}})}};
}

ProtocolHandler::SnapshotResult ProtocolHandler::recallSnapshot(SnapshotStep step, long long index,
                                                                std::vector<std::string>& broadcast) {
    json ui = json::parse(plane_.graph().uiJson, nullptr, false);
    const auto kind = ui.is_object() ? ui.find("kind") : ui.end();
    if (!ui.is_object() || kind == ui.end() || !kind->is_string() || kind->get<std::string>() != "live") return {"no_show", 0};
    const auto snapshots = ui.find("snapshots");
    if (snapshots == ui.end() || !snapshots->is_array()) return {"not_found", 0};
    // Clamped, so stepping from a stored value at the integer limits cannot overflow.
    const auto size = static_cast<long long>(snapshots->size());
    const auto stored = ui.contains("current") && ui["current"].is_number_integer() ? ui["current"].get<long long>() : -1LL;
    const long long current = std::clamp(stored, -1LL, size);
    if (step == SnapshotStep::Next) index = current + 1;
    if (step == SnapshotStep::Previous) index = current - 1;
    if (index < 0 || index >= size) return {"not_found", 0};
    const json& snap = (*snapshots)[static_cast<std::size_t>(index)];
    json changed = json::array();
    const auto values = snap.find("values");
    if (values != snap.end() && values->is_object()) {
        for (const auto& [nodeId, params] : values->items()) {
            if (!params.is_object()) continue;
            for (const auto& [paramId, value] : params.items()) {
                if (!value.is_number() || currentValue(plane_, nodeId, paramId) == value.get<double>()) continue;
                const auto outcome = plane_.setParam(nodeId, paramId, value.get<double>()); // a node gone since: skipped
                if (outcome.ok) changed.push_back({{"node", nodeId}, {"param", paramId}, {"value", outcome.value}});
            }
        }
    }
    ui["current"] = index;
    plane_.setUi(dumpSafe(ui));
    const std::size_t applied = changed.size();
    if (applied > 0) broadcast.push_back(dumpSafe(json{{"type", "params"}, {"params", std::move(changed)}}));
    broadcast.push_back(dumpSafe(json{{"type", "ui"}, {"ui", std::move(ui)}}));
    return {{}, applied};
}

ProtocolHandler::Outgoing ProtocolHandler::handleSnapshotRecall(const std::string& text, const std::string& idJson) {
    const json msg = json::parse(text);
    const auto index = msg.find("index");
    if (index == msg.end() || !index->is_number_integer()) {
        return {{errorMessage(idJson, "bad_request", "snapshot.recall needs integer 'index' (0 = the first snapshot)")}, {}};
    }
    Outgoing out;
    const auto result = recallSnapshot(SnapshotStep::Absolute, index->get<long long>(), out.broadcast);
    if (result.code == "no_show") return {{errorMessage(idJson, "no_show", "the graph is not a LIVE show")}, {}};
    if (!result.code.empty()) return {{errorMessage(idJson, "not_found", "no such snapshot")}, {}};
    out.reply.push_back(ack(idJson, {{"applied", result.applied}}));
    return out;
}

} // namespace hep::control
