#pragma once

// UI ↔ engine protocol, version 1: JSON text messages, transport-agnostic
// (WebSocket today; the plugin WebView bridge and dspd use the same handler).
// Specification: docs/protocol/ui-engine-v1.md.
//
// Everything here runs on the control thread. The transport only moves text.

#include "hep/control/asset_store.hpp"
#include "hep/control/block_presets.hpp"
#include "hep/control/telemetry_json.hpp"
#include "hep/engine/compiled_graph.hpp"
#include "hep/engine/engine.hpp"
#include "hep/engine/node_registry.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hep::control {

inline constexpr int kProtocolVersion = 1;

// Owns the editable graph document and keeps it in step with the engine: the
// current document (with live parameter values) is what a preset save stores.
class ControlPlane {
public:
    // `assets` (optional) resolves and imports the files graphs cite; without it
    // a graph citing an asset does not compile and imports are refused.
    ControlPlane(Engine& engine, const NodeRegistry& registry, PrepareSpec spec, AssetStore* assets = nullptr);

    struct LoadResult {
        bool ok = false;
        std::vector<Diagnostic> errors;
        std::vector<Diagnostic> warnings;
    };
    // Compiles and publishes. On error nothing changes and errors are returned.
    LoadResult load(const GraphDesc& graph);

    struct ParamOutcome {
        bool ok = false;
        double value = 0.0;    // value actually applied (clamped, quantised)
        std::string code;      // error code when !ok
        std::string message;
    };
    ParamOutcome setParam(const std::string& nodeId, const std::string& paramId, double value);

    // Global tempo (tap tempo, ±, later MIDI clock). Returns the applied BPM.
    double setTempo(double bpm);

    const GraphDesc& graph() const noexcept { return graph_; }
    std::uint64_t generation() const noexcept { return generation_; }
    const PrepareSpec& spec() const noexcept { return spec_; }
    AssetStore* assets() const noexcept { return assets_; }

private:
    struct NodeInfo {
        std::string id;
        std::uint32_t index = 0;
        NodeDescriptor descriptor;
    };

    Engine& engine_;
    const NodeRegistry& registry_;
    PrepareSpec spec_;
    AssetStore* assets_ = nullptr;
    GraphDesc graph_;
    std::uint64_t generation_ = 0;
    std::vector<NodeInfo> nodes_;
};

// Static facts about the running host, sent in "hello".
struct ServerInfo {
    std::string mode;   // "live" or "sim"
    std::string device; // device name, empty in sim
    double sampleRate = 0.0;
    std::uint32_t bufferFrames = 0;
};

class ProtocolHandler {
public:
    // setupJson: the negotiated stream setup document, or "null" (simulation).
    // presets (optional): the user's block presets; without it the list is empty and saving is refused.
    ProtocolHandler(ControlPlane& plane, const NodeRegistry& registry, TelemetryAggregator& telemetry,
                    ServerInfo info, std::string setupJson, BlockPresetStore* presets = nullptr);

    struct Outgoing {
        std::vector<std::string> reply;     // to the sender only
        std::vector<std::string> broadcast; // to every client, sender included
    };

    // Messages for a client that just connected: hello, catalog, setup, graph, assets, presets.
    std::vector<std::string> welcome() const;
    Outgoing handle(std::string_view message);

    std::string graphMessage() const;
    std::string assetsMessage() const;
    std::string presetsMessage() const;

private:
    Outgoing dispatch(std::string_view message);
    Outgoing handleGet(const std::string& what, const std::string& idJson) const;
    Outgoing handleParam(const std::string& text, const std::string& idJson);
    Outgoing handleGraphLoad(const std::string& text, const std::string& idJson);
    Outgoing handleTempo(const std::string& text, const std::string& idJson);
    Outgoing handleAssetImport(const std::string& text, const std::string& idJson);
    Outgoing handleAssetUpdate(const std::string& text, const std::string& idJson);
    Outgoing handleAssetRemove(const std::string& text, const std::string& idJson);
    Outgoing handlePresetSave(const std::string& text, const std::string& idJson);
    Outgoing handlePresetRemove(const std::string& text, const std::string& idJson);

    ControlPlane& plane_;
    const NodeRegistry& registry_;
    TelemetryAggregator& telemetry_;
    ServerInfo info_;
    std::string setupJson_;
    BlockPresetStore* presets_ = nullptr;
};

// Access control for the local transport, two layers:
//  1. Origin: only local pages (no header = native client, "null"/file:// =
//     local file, http(s)://localhost|127.0.0.1|[::1]:port).
//  2. Session token, required in the connection URL (?token=...): an origin
//     can be faked by sandboxed iframes ("null") or by any page served on
//     another local port, the token cannot. It is printed by the server at start.
bool isAllowedOrigin(std::string_view origin);

// 128 random bits as 32 hex characters.
std::string generateSessionToken();

// True if the request URI ("/path?a=1&token=...") carries exactly `token`.
// Constant-time comparison.
bool uriHasToken(std::string_view uri, std::string_view token);

} // namespace hep::control
