// The block preset messages of the UI protocol: the user's list, save, remove.
// Part of ProtocolHandler. Factory presets ship with the UI, not here.
#include "hep/control/protocol.hpp"
#include "protocol_util.hpp"

#include <algorithm>
#include <cmath>
#include <memory>

namespace hep::control {
namespace {

using detail::ack;
using detail::dumpSafe;
using detail::errorMessage;
using json = nlohmann::json;

bool isAssetId(const std::string& id) {
    constexpr std::string_view kPrefix = "sha256:";
    if (id.size() != kPrefix.size() + 64 || id.compare(0, kPrefix.size(), kPrefix) != 0) return false;
    return std::all_of(id.begin() + static_cast<std::ptrdiff_t>(kPrefix.size()), id.end(),
                       [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::string textField(const json& msg, const char* key) {
    const auto it = msg.find(key);
    return it != msg.end() && it->is_string() ? it->get<std::string>() : std::string();
}

} // namespace

std::string ProtocolHandler::presetsMessage() const {
    const json list = presets_ ? json::parse(blockPresetsJson(*presets_)) : json::object();
    return dumpSafe(json{{"type", "presets"}, {"presets", list}});
}

// { type: "preset.save", nodeType, name, params: {id: number}, assets?: {slot: "sha256:…"} }:
// checked against the type's descriptor, stored (same name = replaced); every client gets the list.
ProtocolHandler::Outgoing ProtocolHandler::handlePresetSave(const std::string& text, const std::string& idJson) {
    if (!presets_) return {{errorMessage(idJson, "unsupported", "this server keeps no presets")}, {}};
    const json msg = json::parse(text);
    const std::string type = textField(msg, "nodeType");
    const auto ids = registry_.typeIds();
    if (std::find(ids.begin(), ids.end(), type) == ids.end()) return {{errorMessage(idJson, "unknown_type", "unknown block type '" + type + "'")}, {}};
    const auto params = msg.find("params");
    const auto assets = msg.find("assets");
    if (!msg.contains("name") || !msg["name"].is_string() || params == msg.end() || !params->is_object() ||
        (assets != msg.end() && !assets->is_object())) {
        return {{errorMessage(idJson, "bad_request", "preset.save needs nodeType, name (string), params (object), assets (object, optional)")}, {}};
    }
    const NodeDescriptor d = registry_.create(type, {})->descriptor();
    BlockPreset preset{msg["name"].get<std::string>(), {}, {}};
    for (const auto& [id, value] : params->items()) {
        if (!d.findParam(id)) return {{errorMessage(idJson, "unknown_param", type + " has no parameter '" + id + "'")}, {}};
        if (!value.is_number()) return {{errorMessage(idJson, "bad_request", "parameter '" + id + "' must be a number")}, {}};
        preset.params[id] = value.get<double>();
    }
    if (assets != msg.end()) {
        for (const auto& [slot, value] : assets->items()) {
            const bool known = std::any_of(d.assets.begin(), d.assets.end(), [&](const AssetSlotDescriptor& a) { return a.id == slot; });
            if (!known || !value.is_string() || !isAssetId(value.get<std::string>())) {
                return {{errorMessage(idJson, "invalid_value", "asset '" + slot + "': no such slot, or not a sha256 id")}, {}};
            }
            preset.assets[slot] = value.get<std::string>();
        }
    }
    const auto r = presets_->save(type, std::move(preset));
    if (!r.ok) return {{errorMessage(idJson, r.code, r.message)}, {}};
    return {{ack(idJson)}, {presetsMessage()}};
}

// { type: "preset.remove", nodeType, name }
ProtocolHandler::Outgoing ProtocolHandler::handlePresetRemove(const std::string& text, const std::string& idJson) {
    if (!presets_) return {{errorMessage(idJson, "unsupported", "this server keeps no presets")}, {}};
    const json msg = json::parse(text);
    const auto r = presets_->remove(textField(msg, "nodeType"), textField(msg, "name"));
    if (!r.ok) return {{errorMessage(idJson, r.code, r.message)}, {}};
    return {{ack(idJson)}, {presetsMessage()}};
}

} // namespace hep::control
