#pragma once

#include "hep/engine/node.hpp"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace hep {

// Structural, non-automatable configuration (e.g. channel count). Changing it
// requires recompiling the graph.
using NodeConfig = std::map<std::string, double, std::less<>>;

// Factories throw std::invalid_argument on invalid configuration.
using NodeFactory = std::function<std::unique_ptr<Node>(const NodeConfig&)>;

class NodeRegistry {
public:
    // Registry with every node shipped with the engine.
    static NodeRegistry withBuiltins();

    // Throws std::invalid_argument if typeId is already registered.
    void add(std::string typeId, NodeFactory factory);

    bool contains(std::string_view typeId) const;

    // Throws std::invalid_argument for unknown types or invalid configuration.
    std::unique_ptr<Node> create(std::string_view typeId, const NodeConfig& config) const;

    std::vector<std::string> typeIds() const;

private:
    std::map<std::string, NodeFactory, std::less<>> factories_;
};

// Reads an integer config value in [minValue, maxValue], or returns fallback
// when absent. Throws std::invalid_argument when present but invalid.
std::uint32_t configUint(const NodeConfig& config, std::string_view key, std::uint32_t fallback,
                         std::uint32_t minValue, std::uint32_t maxValue);

} // namespace hep
