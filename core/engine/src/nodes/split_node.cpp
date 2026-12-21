#include "hep/engine/nodes/split_node.hpp"

#include <algorithm>

namespace hep::nodes {
namespace {

constexpr std::uint32_t kMinBranches = 2;
constexpr std::uint32_t kMaxBranches = 8;
constexpr std::uint32_t kMaxChannels = 2;

NodeDescriptor makeDescriptor(std::uint32_t branches, std::uint32_t channels) {
    NodeDescriptor d;
    d.typeId = SplitNode::kTypeId;
    d.name = "Split";
    d.category = "routing";
    d.description = "Sends the signal to parallel branches";
    d.numInputs = channels;
    d.numOutputs = channels * branches; // branch b, channel c → b * channels + c
    d.maxChannels = kMaxChannels;
    return d;
}

} // namespace

SplitNode::SplitNode(std::uint32_t branches, std::uint32_t channels) : descriptor_(makeDescriptor(branches, channels)) {}

std::unique_ptr<Node> SplitNode::create(const NodeConfig& config) {
    checkConfigKeys(config, {"branches", "channels"});
    return std::make_unique<SplitNode>(configUintValue(config, "branches", kMinBranches, kMinBranches, kMaxBranches),
                                       configUintValue(config, "channels", 1, 1, kMaxChannels));
}

void SplitNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const std::uint32_t channels = in.numChannels;
    if (channels == 0) return;
    for (std::uint32_t port = 0; port < out.numChannels; ++port) {
        const float* src = in.channels[port % channels];
        std::copy(src, src + ctx.frames, out.channels[port]);
    }
}

} // namespace hep::nodes
