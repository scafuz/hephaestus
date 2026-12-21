#pragma once

#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>

namespace hep::nodes {

// "hep.mix" — sums parallel branches, each at its own smoothed level, then
// applies the output level. Input port of branch b, channel c:
// b * channels + c. Pairs with "hep.split".
// Config: branches (2-8, default 2), channels (1-2, default 1).
// The eight branch levels are always declared, so the parameter list does
// not depend on the config; levels of missing branches do nothing.
class MixNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.mix";
    static constexpr std::uint32_t kMaxBranches = 8;
    // level_1 … level_8 are params 0 … 7.
    enum Param : std::uint32_t { kLevel = kMaxBranches };

    MixNode(std::uint32_t branches, std::uint32_t channels);
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    void addBranch(std::uint32_t branch, std::uint32_t frames, ConstAudioBus in, AudioBus out) noexcept;
    void applyLevel(std::uint32_t frames, AudioBus out) noexcept;

    NodeDescriptor descriptor_;
    std::uint32_t branches_;
    std::uint32_t channels_;
    std::array<dsp::LinearSmoother, kMaxBranches> branchGain_;
    dsp::LinearSmoother level_;
};

} // namespace hep::nodes
