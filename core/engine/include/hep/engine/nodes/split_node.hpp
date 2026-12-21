#pragma once

#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.split" — sends its input to parallel branches, unchanged. Output port
// of branch b, channel c: b * channels + c. Pairs with "hep.mix".
// Config: branches (2-8, default 2), channels (1-2, default 1).
class SplitNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.split";

    SplitNode(std::uint32_t branches, std::uint32_t channels);
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec&) override {}
    void reset() noexcept override {}
    void setParam(std::uint32_t, double) noexcept override {}
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    NodeDescriptor descriptor_;
};

} // namespace hep::nodes
