// The messages a LIVE console needs beyond param.set (ADR-0005): param.batch
// recalls a snapshot in one go, graph.ui stores the console's own data (names,
// colours, snapshots) in the graph without recompiling it. Part of ProtocolHandler.
#include "hep/control/graph_json.hpp"
#include "hep/control/protocol.hpp"
#include "protocol_util.hpp"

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

} // namespace hep::control
