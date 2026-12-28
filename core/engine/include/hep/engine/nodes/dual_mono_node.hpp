#pragma once

#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>
#include <cstdint>
#include <memory>

namespace hep::nodes {

// Runs a mono node (1 in, 1 out) on one or two channels. With config
// "channels": 2 it holds two instances that get the same parameters (dual
// mono): a mono effect placed after a stereo one keeps the stereo image.
// Gain-reduction meters report the deeper of the two; other meters the left.
class DualMonoNode final : public Node {
public:
    static constexpr std::uint32_t kMaxChannels = 2;

    // Wraps a mono factory: the result reads and strips "channels".
    static NodeFactory wrap(NodeFactory mono);
    // Same for a type with asset slots: every channel gets the same assets.
    static AssetNodeFactory wrap(AssetNodeFactory mono);

    DualMonoNode(std::array<std::unique_ptr<Node>, kMaxChannels> instances, std::uint32_t channels);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t latencySamples() const noexcept override { return instances_[0]->latencySamples(); }
    std::uint32_t tailSamples() const noexcept override { return instances_[0]->tailSamples(); }
    // The first channel's (a display of the left side is enough).
    const Analysis* analysis() const noexcept override { return instances_[0]->analysis(); }

private:
    std::array<std::unique_ptr<Node>, kMaxChannels> instances_;
    std::uint32_t channels_;
    NodeDescriptor descriptor_;
};

} // namespace hep::nodes
