#pragma once

#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/lfo.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/dsp/svf.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>

namespace hep::nodes {

// "hep.phaser" — stereo phaser: 4 to 12 first-order all-pass stages swept
// exponentially around Centre by an LFO, with feedback. Each pair of stages
// adds one notch when mixed with the dry signal. Right LFO offset by Stereo.
class PhaserNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.phaser";
    enum Param : std::uint32_t { kStages = 0, kRate, kDepth, kCentre, kFeedback, kMix, kStereo };
    static constexpr std::uint32_t kMaxStages = 12;

    PhaserNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

    std::uint32_t tailSamples() const noexcept override { return static_cast<std::uint32_t>(sampleRate_ * 0.2); } // feedback ≤ 90 % through short all-passes

private:
    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    std::uint32_t stages_ = 6;
    double rateHz_ = 0.5;
    double depth_ = 0.8;
    double centreHz_ = 700.0;
    double stereo_ = 0.25;
    dsp::Lfo lfo_;
    dsp::ControlRate control_;
    std::array<std::array<dsp::Allpass1, kMaxStages>, 2> allpass_{};
    float coef_[2] = {0.0f, 0.0f};
    float last_[2] = {0.0f, 0.0f};
    dsp::LinearSmoother feedback_;
    dsp::LinearSmoother mix_;
};

} // namespace hep::nodes
