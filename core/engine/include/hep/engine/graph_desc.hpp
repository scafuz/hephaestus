#pragma once

// Editable, serialisable description of a processing graph (the "document"
// the UI edits). Compiled into an immutable CompiledGraph off the audio thread.
//
// Ports are mono channels, 0-based. Stereo is a logical pair of ports (spec §4).
// Several connections into the same input port are summed, each with its own
// explicit gain: there is no implicit +6 dB summing.

#include "hep/engine/node_registry.hpp"
#include "hep/engine/sidechain.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace hep {

struct Endpoint {
    enum class Kind : std::uint8_t { GraphInput, GraphOutput, Node };

    Kind kind = Kind::Node;
    std::string nodeId; // only for Kind::Node
    std::uint32_t port = 0;

    static Endpoint graphInput(std::uint32_t p) { return {Kind::GraphInput, {}, p}; }
    static Endpoint graphOutput(std::uint32_t p) { return {Kind::GraphOutput, {}, p}; }
    static Endpoint node(std::string id, std::uint32_t p) { return {Kind::Node, std::move(id), p}; }
};

struct NodeSpec {
    std::string id;   // unique within the graph; "in" and "out" are reserved
    std::string type; // registry type id
    NodeConfig config;
    std::map<std::string, double, std::less<>> params; // plain values; missing → default
    std::map<std::string, std::string, std::less<>> assets = {}; // slot id → asset id ("sha256:…")
    std::map<std::string, SidechainSpec, std::less<>> sidechains = {}; // param id → its sidechain
    bool bypass = false; // inputs go straight to the outputs (the node does not run)
};

struct Connection {
    Endpoint from;
    Endpoint to;
    double gainDb = 0.0;
};

struct GraphDesc {
    std::uint32_t numInputs = 0;
    std::uint32_t numOutputs = 0;
    std::vector<NodeSpec> nodes;
    std::vector<Connection> connections;
    double tempoBpm = 120.0; // global tempo saved with the graph (kMinTempoBpm..kMaxTempoBpm)
    std::string name;        // optional display name (a rig's), trimmed; empty = untitled
    std::string uiJson;      // optional "ui" object, kept for the editors (e.g. a LIVE console); empty = none
};

struct Diagnostic {
    enum class Severity : std::uint8_t { Error, Warning };

    Severity severity = Severity::Error;
    std::string path;    // JSON-pointer-like location, e.g. "/connections/3/to"
    std::string message; // human readable, English
};

} // namespace hep
