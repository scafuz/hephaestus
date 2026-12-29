#include "hep/engine/node_registry.hpp"
#include "hep/engine/nodes/amp_node.hpp"
#include "hep/engine/nodes/cabsim_node.hpp"
#include "hep/engine/nodes/comp_node.hpp"
#include "hep/engine/nodes/delay_node.hpp"
#include "hep/engine/nodes/drive_node.hpp"
#include "hep/engine/nodes/dual_mono_node.hpp"
#include "hep/engine/nodes/gain_node.hpp"
#include "hep/engine/nodes/gate_node.hpp"
#include "hep/engine/nodes/ir_node.hpp"
#include "hep/engine/nodes/nam_node.hpp"
#include "hep/engine/nodes/tuner_node.hpp"
#include "hep/engine/nodes/autotune_node.hpp"
#include "hep/engine/nodes/pitch_node.hpp"
#include "hep/engine/nodes/rotary_node.hpp"
#include "hep/engine/nodes/tremolo_node.hpp"
#include "hep/engine/nodes/phaser_node.hpp"
#include "hep/engine/nodes/flanger_node.hpp"
#include "hep/engine/nodes/chorus_node.hpp"
#include "hep/engine/nodes/wah_node.hpp"
#include "hep/engine/nodes/eq_node.hpp"
#include "hep/engine/nodes/bus_node.hpp"
#include "hep/engine/nodes/feedback_node.hpp"
#include "hep/engine/nodes/matrix_node.hpp"
#include "hep/engine/nodes/strip_node.hpp"
#include "hep/engine/nodes/geq_node.hpp"
#include "hep/engine/nodes/limiter_node.hpp"
#include "hep/engine/nodes/mix_node.hpp"
#include "hep/engine/nodes/pan_node.hpp"
#include "hep/engine/nodes/preamp_node.hpp"
#include "hep/engine/nodes/reverb_node.hpp"
#include "hep/engine/nodes/split_node.hpp"
#include "hep/engine/nodes/synth_node.hpp"
#include "hep/engine/nodes/vocoder_node.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace hep {

NodeRegistry NodeRegistry::withBuiltins() {
    NodeRegistry r;
    // Mono effects are wrapped so that config "channels": 2 runs them as dual mono.
    r.add(nodes::GainNode::kTypeId, &nodes::GainNode::create);
    r.add(nodes::PanNode::kTypeId, &nodes::PanNode::create);
    r.add(nodes::SplitNode::kTypeId, &nodes::SplitNode::create);
    r.add(nodes::MixNode::kTypeId, &nodes::MixNode::create);
    r.add(nodes::GateNode::kTypeId, nodes::DualMonoNode::wrap(&nodes::GateNode::create));
    r.add(nodes::CompNode::kTypeId, nodes::DualMonoNode::wrap(&nodes::CompNode::create));
    r.add(nodes::DriveNode::kTypeId, nodes::DualMonoNode::wrap(&nodes::DriveNode::create));
    r.add(nodes::PreampNode::kTypeId, nodes::DualMonoNode::wrap(&nodes::PreampNode::create));
    r.add(nodes::AmpNode::kTypeId, nodes::DualMonoNode::wrap(&nodes::AmpNode::create));
    r.add(nodes::CabSimNode::kTypeId, nodes::DualMonoNode::wrap(&nodes::CabSimNode::create));
    r.add(nodes::IrNode::kTypeId, AssetNodeFactory(&nodes::IrNode::create));
    r.add(nodes::NamNode::kTypeId, nodes::DualMonoNode::wrap(AssetNodeFactory(&nodes::NamNode::create)));
    r.add(nodes::DelayNode::kTypeId, &nodes::DelayNode::create);
    r.add(nodes::ReverbNode::kTypeId, &nodes::ReverbNode::create);
    r.add(nodes::VocoderNode::kTypeId, &nodes::VocoderNode::create);
    r.add(nodes::LimiterNode::kTypeId, &nodes::LimiterNode::create);
    r.add(nodes::EqNode::kTypeId, nodes::DualMonoNode::wrap(&nodes::EqNode::create));
    r.add(nodes::GraphicEqNode::kGuitarTypeId, nodes::DualMonoNode::wrap(&nodes::GraphicEqNode::createGuitar));
    r.add(nodes::GraphicEqNode::kBassTypeId, nodes::DualMonoNode::wrap(&nodes::GraphicEqNode::createBass));
    r.add(nodes::FeedbackNode::kTypeId, nodes::DualMonoNode::wrap(&nodes::FeedbackNode::create));
    r.add(nodes::WahNode::kTypeId, nodes::DualMonoNode::wrap(&nodes::WahNode::create));
    r.add(nodes::ChorusNode::kTypeId, &nodes::ChorusNode::create);
    r.add(nodes::FlangerNode::kTypeId, &nodes::FlangerNode::create);
    r.add(nodes::PhaserNode::kTypeId, &nodes::PhaserNode::create);
    r.add(nodes::TremoloNode::kTypeId, &nodes::TremoloNode::create);
    r.add(nodes::RotaryNode::kTypeId, &nodes::RotaryNode::create);
    r.add(nodes::PitchNode::kTypeId, nodes::DualMonoNode::wrap(&nodes::PitchNode::create));
    r.add(nodes::AutotuneNode::kTypeId, nodes::DualMonoNode::wrap(&nodes::AutotuneNode::create));
    r.add(nodes::TunerNode::kTypeId, nodes::DualMonoNode::wrap(&nodes::TunerNode::create));
    r.add(nodes::SynthNode::kTypeId, &nodes::SynthNode::create);
    // Console (Hephaestus LIVE, ADR-0005).
    r.add(nodes::StripNode::kTypeId, &nodes::StripNode::create);
    r.add(nodes::BusNode::kTypeId, &nodes::BusNode::create);
    r.add(nodes::MatrixNode::kTypeId, &nodes::MatrixNode::create);
    return r;
}

void NodeRegistry::add(std::string typeId, NodeFactory factory) {
    if (!factory) {
        throw std::invalid_argument("NodeRegistry::add: empty factory for '" + typeId + "'");
    }
    add(std::move(typeId), AssetNodeFactory([f = std::move(factory)](const NodeConfig& c, const NodeAssets&) { return f(c); }));
}

void NodeRegistry::add(std::string typeId, AssetNodeFactory factory) {
    if (!factory) {
        throw std::invalid_argument("NodeRegistry::add: empty factory for '" + typeId + "'");
    }
    const std::string id = typeId;
    if (!factories_.emplace(std::move(typeId), std::move(factory)).second) {
        throw std::invalid_argument("NodeRegistry::add: duplicate type '" + id + "'");
    }
}

bool NodeRegistry::contains(std::string_view typeId) const { return factories_.find(typeId) != factories_.end(); }

std::unique_ptr<Node> NodeRegistry::create(std::string_view typeId, const NodeConfig& config,
                                           const NodeAssets& assets) const {
    const auto it = factories_.find(typeId);
    if (it == factories_.end()) {
        throw std::invalid_argument("unknown node type '" + std::string(typeId) + "'");
    }
    auto node = it->second(config, assets);
    if (!node) {
        throw std::invalid_argument("factory for '" + std::string(typeId) + "' returned null");
    }
    return node;
}

std::vector<std::string> NodeRegistry::typeIds() const {
    std::vector<std::string> ids;
    ids.reserve(factories_.size());
    for (const auto& [id, factory] : factories_) {
        ids.push_back(id);
    }
    return ids;
}

std::uint32_t configUint(const NodeConfig& config, std::string_view key, std::uint32_t fallback,
                         std::uint32_t minValue, std::uint32_t maxValue) {
    checkConfigKeys(config, {key});
    return configUintValue(config, key, fallback, minValue, maxValue);
}

void checkConfigKeys(const NodeConfig& config, std::initializer_list<std::string_view> known) {
    for (const auto& [k, v] : config) {
        if (std::find(known.begin(), known.end(), k) == known.end()) {
            throw std::invalid_argument("unknown config key '" + k + "'");
        }
    }
}

std::uint32_t configUintValue(const NodeConfig& config, std::string_view key, std::uint32_t fallback,
                              std::uint32_t minValue, std::uint32_t maxValue) {
    const auto it = config.find(key);
    if (it == config.end()) {
        return fallback;
    }
    const double v = it->second;
    if (!std::isfinite(v) || v != std::floor(v) || v < minValue || v > maxValue) {
        throw std::invalid_argument("config '" + std::string(key) + "' must be an integer in [" +
                                    std::to_string(minValue) + ", " + std::to_string(maxValue) + "]");
    }
    return static_cast<std::uint32_t>(v);
}

} // namespace hep
