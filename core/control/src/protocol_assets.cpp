// The asset messages of the UI protocol (ADR-0003): the library list, import,
// rename / move, remove. Part of ProtocolHandler.
#include "hep/control/asset_categories.hpp"
#include "hep/control/encoding.hpp"
#include "hep/control/protocol.hpp"
#include "protocol_util.hpp"

#include <algorithm>
#include <map>
#include <optional>

namespace hep::control {
namespace {

using detail::ack;
using detail::dumpSafe;
using detail::errorMessage;
using json = nlohmann::json;

// Optional string field: nullopt when absent, false in `ok` when not a string.
std::optional<std::string> optionalText(const json& msg, const char* key, bool& ok) {
    const auto it = msg.find(key);
    if (it == msg.end()) return std::nullopt;
    if (!it->is_string()) {
        ok = false;
        return std::nullopt;
    }
    return it->get<std::string>();
}

// Optional object of strings: false when present but malformed. Size is bounded by the message limit.
bool originOf(const json& msg, std::map<std::string, std::string>& out) {
    const auto it = msg.find("origin");
    if (it == msg.end()) return true;
    if (!it->is_object()) return false;
    for (const auto& [key, value] : it->items()) {
        if (!value.is_string()) return false;
        out.emplace(key, value.get<std::string>());
    }
    return true;
}

bool graphCites(const GraphDesc& graph, std::string_view id) {
    return std::any_of(graph.nodes.begin(), graph.nodes.end(), [&](const NodeSpec& n) {
        return std::any_of(n.assets.begin(), n.assets.end(), [&](const auto& slot) { return slot.second == id; });
    });
}

} // namespace

std::string ProtocolHandler::assetsMessage() const {
    json list = json::array();
    if (plane_.assets()) {
        for (const AssetInfo& a : plane_.assets()->list()) list.push_back(json::parse(assetInfoJson(a)));
    }
    return dumpSafe(json{{"type", "assets"}, {"categories", {{"ir", irCategories()}, {"nam", namCategories()}}}, {"assets", std::move(list)}});
}

// { type: "asset.import", name: "cab.wav", data: <base64>, category?, collection? }:
// validated, stored, acknowledged with the asset; every client gets the new list.
ProtocolHandler::Outgoing ProtocolHandler::handleAssetImport(const std::string& messageText, const std::string& idJson) {
    const json msg = json::parse(messageText);
    AssetStore* store = plane_.assets();
    if (!store) return {{errorMessage(idJson, "unsupported", "this server has no asset store")}, {}};
    const auto name = msg.find("name");
    const auto data = msg.find("data");
    bool ok = true;
    const auto category = optionalText(msg, "category", ok);
    const auto collection = optionalText(msg, "collection", ok);
    AssetStore::Placement place{category.value_or(""), collection.value_or(""), {}};
    ok = originOf(msg, place.origin) && ok;
    if (name == msg.end() || !name->is_string() || data == msg.end() || !data->is_string() || !ok) {
        return {{errorMessage(idJson, "bad_request", "asset.import needs string 'name' and base64 'data' (category, collection: strings; origin: object of strings)")}, {}};
    }
    const std::string& text = data->get_ref<const std::string&>();
    if (text.size() / 4 * 3 > store->limits().maxBytes + 3) {
        return {{errorMessage(idJson, "too_large", "the file is too large")}, {}};
    }
    const auto bytes = base64Decode(text);
    if (!bytes) return {{errorMessage(idJson, "bad_request", "'data' is not valid base64")}, {}};
    const auto r = store->import(name->get<std::string>(), *bytes, place);
    if (!r.ok) return {{errorMessage(idJson, r.code, r.message)}, {}};
    return {{ack(idJson, {{"asset", json::parse(assetInfoJson(r.info))}, {"existed", r.existed}})}, {assetsMessage()}};
}

// { type: "asset.update", asset: "sha256:…", name?, category?, collection? }
ProtocolHandler::Outgoing ProtocolHandler::handleAssetUpdate(const std::string& messageText, const std::string& idJson) {
    const json msg = json::parse(messageText);
    AssetStore* store = plane_.assets();
    if (!store) return {{errorMessage(idJson, "unsupported", "this server has no asset store")}, {}};
    bool ok = true;
    const auto id = optionalText(msg, "asset", ok);
    AssetStore::Update u;
    u.name = optionalText(msg, "name", ok);
    u.category = optionalText(msg, "category", ok);
    u.collection = optionalText(msg, "collection", ok);
    if (!id || !ok) return {{errorMessage(idJson, "bad_request", "asset.update needs string 'asset' (name, category, collection: strings)")}, {}};
    const auto r = store->update(*id, u);
    if (!r.ok) return {{errorMessage(idJson, r.code, r.message)}, {}};
    return {{ack(idJson, {{"asset", json::parse(assetInfoJson(r.info))}})}, {assetsMessage()}};
}

// { type: "asset.remove", asset: "sha256:…" }: refused while the graph uses it.
ProtocolHandler::Outgoing ProtocolHandler::handleAssetRemove(const std::string& messageText, const std::string& idJson) {
    const json msg = json::parse(messageText);
    AssetStore* store = plane_.assets();
    if (!store) return {{errorMessage(idJson, "unsupported", "this server has no asset store")}, {}};
    bool ok = true;
    const auto id = optionalText(msg, "asset", ok);
    if (!id || !ok) return {{errorMessage(idJson, "bad_request", "asset.remove needs string 'asset'")}, {}};
    if (graphCites(plane_.graph(), *id)) return {{errorMessage(idJson, "in_use", "the current graph uses this file")}, {}};
    const auto r = store->remove(*id);
    if (!r.ok) return {{errorMessage(idJson, r.code, r.message)}, {}};
    return {{ack(idJson, {{"asset", json::parse(assetInfoJson(r.info))}})}, {assetsMessage()}};
}

} // namespace hep::control
