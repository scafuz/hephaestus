#pragma once

// UI ↔ engine protocol, version 1: JSON text messages, transport-agnostic
// (WebSocket today; the plugin WebView bridge and dspd use the same handler).
// Specification: docs/protocol/ui-engine-v1.md.
//
// Everything here runs on the control thread. The transport only moves text.

#include "hep/control/asset_store.hpp"
#include "hep/control/audio_host.hpp"
#include "hep/control/block_presets.hpp"
#include "hep/control/telemetry_json.hpp"
#include "hep/engine/compiled_graph.hpp"
#include "hep/engine/engine.hpp"
#include "hep/engine/node_registry.hpp"
#include "hep/midi/mapper.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hep::control {

inline constexpr int kProtocolVersion = 1;
// Most parameters one param.batch may carry (a LIVE snapshot); well under the engine queue.
inline constexpr std::size_t kMaxParamBatch = 2048;

class MidiService;
class RigStore;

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
    // Bypass on or off, with the engine's crossfade; the document keeps it.
    ParamOutcome setBypass(const std::string& nodeId, bool bypassed);

    // New stream (rate, block size): recompiles and republishes the current
    // graph, live parameter values included. Call with the stream stopped. On
    // error nothing changes.
    LoadResult prepare(const PrepareSpec& spec);

    // Global tempo (tap tempo, ±, later MIDI clock). Returns the applied BPM.
    double setTempo(double bpm);
    // The graph's "ui" object (an editor's data, e.g. a LIVE show): stored, never compiled.
    void setUi(std::string uiJson) { graph_.uiJson = std::move(uiJson); }

    const GraphDesc& graph() const noexcept { return graph_; }
    // Descriptor of a node of the current graph; nullptr when there is none.
    const NodeDescriptor* descriptorOf(const std::string& nodeId) const;
    // Index of a node in the compiled graph (ParamAddress::nodeIndex); empty when there is none.
    std::optional<std::uint32_t> nodeIndexOf(const std::string& nodeId) const;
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

class ProtocolHandler {
public:
    // host: the running stream and the devices it can switch to; must outlive the handler.
    // presets (optional): the user's block presets; without it the list is empty and saving is refused.
    ProtocolHandler(ControlPlane& plane, const NodeRegistry& registry, TelemetryAggregator& telemetry, AudioHost& host,
                    BlockPresetStore* presets = nullptr);
    // A fixed stream that cannot be switched. setupJson: the setup document, or "null".
    ProtocolHandler(ControlPlane& plane, const NodeRegistry& registry, TelemetryAggregator& telemetry,
                    ServerInfo info, std::string setupJson, BlockPresetStore* presets = nullptr);

    struct Outgoing {
        std::vector<std::string> reply;     // to the sender only
        std::vector<std::string> broadcast; // to every client, sender included
    };

    // Messages for a client that just connected: hello, catalog, setup, graph, assets, presets
    // (then midi and rigs once attached).
    std::vector<std::string> welcome() const;
    Outgoing handle(std::string_view message);

    // What this unit is (unitToJson in unit_profile.hpp): hello then carries its
    // "unit" and "capabilities". Without it hello has neither.
    void setUnit(std::string unitJson) { unitJson_ = std::move(unitJson); }

    // MIDI and the rig library (protocol_midi.cpp); both must outlive the handler.
    // Without them the midi.* and rig.* messages answer 'unavailable'.
    void attachMidi(MidiService* midi, RigStore* rigs);
    // A message from an input port (control thread): what it changed, for every client.
    Outgoing midiInput(const std::string& port, const midi::Message& message, double nowSeconds);
    // The connected input ports changed: the midi message for every client.
    std::string midiMessage() const;
    std::string rigsListMessage() const;

    std::string graphMessage() const;
    // What every client must get after the stream changed: hello, setup, graph.
    std::vector<std::string> audioChanged() const;
    std::string assetsMessage() const;
    std::string presetsMessage() const;

private:
    Outgoing dispatch(std::string_view message);
    Outgoing handleGet(const std::string& what, const std::string& idJson) const;
    Outgoing handleParam(const std::string& text, const std::string& idJson);
    Outgoing handleGraphLoad(const std::string& text, const std::string& idJson);
    Outgoing handleTempo(const std::string& text, const std::string& idJson);
    Outgoing handleBypass(const std::string& text, const std::string& idJson);
    Outgoing handleParamBatch(const std::string& text, const std::string& idJson);
    Outgoing handleGraphUi(const std::string& text, const std::string& idJson);
    Outgoing handleSnapshotRecall(const std::string& text, const std::string& idJson);
    // Recalls a snapshot of the LIVE show in the graph's ui (ADR-0005): applies the
    // values that differ, stores it as current; broadcasts 'params' and 'ui'.
    enum class SnapshotStep { Absolute, Next, Previous };
    struct SnapshotResult {
        std::string code;     // empty: recalled; else no_show or not_found
        std::size_t applied = 0;
    };
    SnapshotResult recallSnapshot(SnapshotStep step, long long index, std::vector<std::string>& broadcast);
    Outgoing handleMidi(const std::string& type, const std::string& text, const std::string& idJson);
    Outgoing handleMidiSettings(const std::string& text, const std::string& idJson);
    Outgoing handleMidiLearn(const std::string& text, const std::string& idJson);
    Outgoing handleRig(const std::string& type, const std::string& text, const std::string& idJson);
    Outgoing loadRig(const std::string& name, const std::string& idJson);
    void applyMidi(const std::vector<midi::Command>& commands, Outgoing& out);
    Outgoing handleAssetImport(const std::string& text, const std::string& idJson);
    Outgoing handleAssetUpdate(const std::string& text, const std::string& idJson);
    Outgoing handleAssetRemove(const std::string& text, const std::string& idJson);
    Outgoing handlePresetSave(const std::string& text, const std::string& idJson);
    Outgoing handlePresetRemove(const std::string& text, const std::string& idJson);
    Outgoing handleDeviceSelect(const std::string& text, const std::string& idJson);
    std::string helloMessage() const;
    std::string setupMessage() const;

    ControlPlane& plane_;
    const NodeRegistry& registry_;
    TelemetryAggregator& telemetry_;
    std::unique_ptr<AudioHost> ownedHost_; // the fixed host, when built from info + setup
    AudioHost& host_;
    BlockPresetStore* presets_ = nullptr;
    MidiService* midi_ = nullptr;
    std::string unitJson_;
    RigStore* rigs_ = nullptr;
};

// Access control for the local transport, two layers:
//  1. Origin: only local pages (no header = native client, "null"/file:// =
//     local file, http(s)://localhost|127.0.0.1|[::1]:port, and the desktop
//     app's own page, kAppOriginMac / kAppOriginWindows).
//  2. Session token, required in the connection URL (?token=...): an origin
//     can be faked by sandboxed iframes ("null") or by any page served on
//     another local port, the token cannot. It is printed by the server at start.
inline constexpr const char* kAppOriginMac = "hephaestus://app";            // WKWebView custom scheme
inline constexpr const char* kAppOriginWindows = "https://hephaestus.localhost"; // WebView2 virtual host
bool isAllowedOrigin(std::string_view origin);

// 128 random bits as 32 hex characters.
std::string generateSessionToken();

// True if the request URI ("/path?a=1&token=...") carries exactly `token`.
// Constant-time comparison.
bool uriHasToken(std::string_view uri, std::string_view token);

} // namespace hep::control
