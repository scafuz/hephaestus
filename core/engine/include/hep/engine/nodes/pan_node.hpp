#pragma once

#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.pan" — mono → stereo constant-power panner.
// Law: L = cos(θ), R = sin(θ), θ = (pan + 1)·π/4, so the centre is -3 dB on
// each side and L² + R² = 1 everywhere: summing back to mono never adds +6 dB.
class PanNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.pan";
    enum Param : std::uint32_t { kPan = 0 };

    explicit PanNode(std::uint32_t inputs = 1); // 1 = mono in, 2 = stereo in
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    NodeDescriptor descriptor_;
    std::uint32_t inputs_ = 1;
    dsp::LinearSmoother left_;
    dsp::LinearSmoother right_;
};

} // namespace hep::nodes
