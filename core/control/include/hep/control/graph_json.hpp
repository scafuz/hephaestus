#pragma once

// JSON (de)serialisation of graphs and node catalogs — control plane only.
//
// Graph document, version 1 (ports are 0-based mono channels; UIs show them 1-based):
// {
//   "version": 1,
//   "io": { "inputs": 8, "outputs": 8 },
//   "nodes": [ { "id": "drive-01", "type": "hep.gain",
//                "config": { "channels": 2 }, "params": { "gain_db": -6 },
//                "sidechain": { "gain_db": { "source": "comp", "in": [0, 127], "out": [40, 127] } } } ],
//   "connections": [ { "from": "in:0", "to": "drive-01:0", "gainDb": 0 },
//                    { "from": "drive-01:0", "to": "out:0" } ]
// }

#include "hep/engine/graph_desc.hpp"
#include "hep/engine/node_registry.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hep::control {

inline constexpr int kGraphFormatVersion = 1;
inline constexpr std::size_t kMaxGraphNameBytes = 64; // optional display name of a graph (a rig)
inline constexpr std::size_t kMaxGraphUiBytes = 2 * 1024 * 1024; // optional "ui" object, kept as is (ADR-0005)

struct GraphParseResult {
    std::optional<GraphDesc> graph; // empty when errors is non-empty
    std::vector<Diagnostic> errors;
};

GraphParseResult parseGraphJson(std::string_view text);
std::string graphToJson(const GraphDesc& graph, int indent = 2);

// Every registered node type with its default configuration: ports and
// parameter descriptors. The UI builds its effect library and inspector from it.
std::string catalogToJson(const NodeRegistry& registry, int indent = 2);

// One node type as it appears in the catalog.
std::string descriptorJson(const NodeDescriptor& descriptor, int indent = 2);

// Diagnostics as a JSON array of { severity, path, message }.
std::string diagnosticsToJson(const std::vector<Diagnostic>& diagnostics, int indent = 2);

} // namespace hep::control
