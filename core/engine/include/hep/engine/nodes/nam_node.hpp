#pragma once

#include "hep/dsp/nam_processor.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/asset.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>
#include <memory>
#include <vector>

namespace hep::nodes {

// "hep.nam" — a Neural Amp Modeler capture (A1 or A2 WaveNet) from the asset
// store (ADR-0003). The model loads at prepare (control thread); at another
// engine rate it runs through a fixed-latency resampler. Output normalised to
// the model's measured loudness when known (−18 dB reference, as NAM's own
// plugin). Without a model the signal passes through. Mono, dual mono on a
// stereo line.
class NamNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.nam";
    static constexpr double kLoudnessTargetDb = -18.0;
    enum Param : std::uint32_t { kInput = 0, kOutput, kNormalize, kCount };

    explicit NamNode(AssetRef model);
    ~NamNode() override;
    static std::unique_ptr<Node> create(const NodeConfig& config, const NodeAssets& assets);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t latencySamples() const noexcept override;

private:
    AssetRef model_;
    NodeDescriptor descriptor_;
    std::unique_ptr<dsp::NamProcessor> processor_;
    double normalisationDb_ = 0.0;
    std::array<double, kCount> targets_{};
    dsp::LinearSmoother inGain_, outGain_;
};

} // namespace hep::nodes
