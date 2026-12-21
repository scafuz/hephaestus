#include "hep/engine/nodes/dual_mono_node.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

namespace hep::nodes {

NodeFactory DualMonoNode::wrap(NodeFactory mono) {
    AssetNodeFactory withAssets = wrap(AssetNodeFactory([m = std::move(mono)](const NodeConfig& c, const NodeAssets&) { return m(c); }));
    return [w = std::move(withAssets)](const NodeConfig& config) { return w(config, {}); };
}

AssetNodeFactory DualMonoNode::wrap(AssetNodeFactory mono) {
    return [mono = std::move(mono)](const NodeConfig& config, const NodeAssets& assets) -> std::unique_ptr<Node> {
        const std::uint32_t channels = configUint(config, "channels", 1, 1, kMaxChannels);
        NodeConfig rest = config;
        rest.erase("channels");
        std::array<std::unique_ptr<Node>, kMaxChannels> instances;
        for (std::uint32_t c = 0; c < channels; ++c) instances[c] = mono(rest, assets);
        const NodeDescriptor& d = instances[0]->descriptor();
        if (d.numInputs != 1 || d.numOutputs != 1) {
            throw std::invalid_argument("'" + d.typeId + "' is not a mono node: it cannot run as dual mono");
        }
        return std::make_unique<DualMonoNode>(std::move(instances), channels);
    };
}

DualMonoNode::DualMonoNode(std::array<std::unique_ptr<Node>, kMaxChannels> instances, std::uint32_t channels)
    : instances_(std::move(instances)), channels_(channels), descriptor_(instances_[0]->descriptor()) {
    descriptor_.numInputs = channels;
    descriptor_.numOutputs = channels;
    descriptor_.maxChannels = kMaxChannels;
    if (channels == 2) {
        descriptor_.inputNames = {"L", "R"};
        descriptor_.outputNames = {"L", "R"};
    }
}

void DualMonoNode::prepare(const PrepareSpec& spec) {
    for (std::uint32_t c = 0; c < channels_; ++c) instances_[c]->prepare(spec);
}

void DualMonoNode::reset() noexcept {
    for (std::uint32_t c = 0; c < channels_; ++c) instances_[c]->reset();
}

void DualMonoNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    for (std::uint32_t c = 0; c < channels_; ++c) instances_[c]->setParam(paramIndex, value);
}

void DualMonoNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    for (std::uint32_t c = 0; c < channels_; ++c) {
        const float* ip[1] = {in.channels[c]};
        float* op[1] = {out.channels[c]};
        instances_[c]->process(ctx, {ip, 1}, {op, 1});
    }
    for (std::uint32_t m = 0; m < descriptor_.meters.size(); ++m) {
        float v = instances_[0]->meter(m);
        if (descriptor_.meters[m].kind == MeterKind::GainReduction) {
            for (std::uint32_t c = 1; c < channels_; ++c) v = std::min(v, instances_[c]->meter(m));
        }
        setMeter(m, v);
    }
}

} // namespace hep::nodes
