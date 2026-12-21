#pragma once

#include "hep/engine/asset.hpp"
#include "hep/engine/node.hpp"

#include <functional>
#include <initializer_list>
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
// For types with asset slots: also gets the resolved files (empty when none is set);
// throws std::invalid_argument when a file cannot be used (e.g. unsupported model).
using AssetNodeFactory = std::function<std::unique_ptr<Node>(const NodeConfig&, const NodeAssets&)>;

class NodeRegistry {
public:
    // Registry with every node shipped with the engine.
    static NodeRegistry withBuiltins();

    // Throws std::invalid_argument if typeId is already registered.
    void add(std::string typeId, NodeFactory factory);
    void add(std::string typeId, AssetNodeFactory factory);

    bool contains(std::string_view typeId) const;

    // Throws std::invalid_argument for unknown types or invalid configuration.
    std::unique_ptr<Node> create(std::string_view typeId, const NodeConfig& config, const NodeAssets& assets = {}) const;

    std::vector<std::string> typeIds() const;

private:
    std::map<std::string, AssetNodeFactory, std::less<>> factories_;
};

// Reads an integer config value in [minValue, maxValue], or returns fallback
// when absent. Throws std::invalid_argument when present but invalid.
std::uint32_t configUint(const NodeConfig& config, std::string_view key, std::uint32_t fallback,
                         std::uint32_t minValue, std::uint32_t maxValue);

// For types with several config keys: every key of config must be one of
// `known` (std::invalid_argument otherwise) ...
void checkConfigKeys(const NodeConfig& config, std::initializer_list<std::string_view> known);

// ... then each is read like configUint, without the key check.
std::uint32_t configUintValue(const NodeConfig& config, std::string_view key, std::uint32_t fallback,
                              std::uint32_t minValue, std::uint32_t maxValue);

} // namespace hep
