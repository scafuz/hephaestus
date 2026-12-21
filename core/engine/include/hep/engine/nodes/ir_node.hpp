#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/partitioned_convolver.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/asset.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>
#include <vector>

namespace hep::nodes {

// "hep.ir" — convolution with an impulse response from the asset store
// (ADR-0003): cabinets, rooms, acoustic bodies. Zero latency. Mono or stereo
// line (from the wiring); a stereo IR keeps its sides on a stereo line and is
// summed on a mono one. Without an IR the signal passes through unchanged.
class IrNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.ir";
    static constexpr std::uint32_t kMaxChannels = 2;
    enum Param : std::uint32_t { kMix = 0, kLevel, kLowCut, kHighCut, kCount };

    IrNode(AssetRef ir, std::uint32_t channels);
    static std::unique_ptr<Node> create(const NodeConfig& config, const NodeAssets& assets);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t tailSamples() const noexcept override { return tail_; }

private:
    struct Channel {
        dsp::PartitionedConvolver conv;
        dsp::Biquad lowCut, highCut;
        std::vector<float> wet;
    };
    void updateFilters() noexcept;
    bool smoothing() const noexcept;

    AssetRef ir_;
    std::uint32_t channels_;
    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    float irGain_ = 1.0f;
    std::uint32_t tail_ = 0;
    bool loaded_ = false;
    std::array<Channel, kMaxChannels> ch_;
    std::array<dsp::LinearSmoother, kCount> values_{};
    dsp::ControlRate control_;
    bool dirty_ = true;
};

} // namespace hep::nodes
