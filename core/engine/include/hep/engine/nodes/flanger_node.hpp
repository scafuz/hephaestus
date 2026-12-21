#pragma once

#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/lfo.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.flanger" — stereo flanger: a short delay (Manual) swept by an LFO, with
// positive or negative feedback for the comb resonance. The right channel's
// LFO is offset by Stereo phase. For a mono source connect it to both inputs.
class FlangerNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.flanger";
    enum Param : std::uint32_t { kRate = 0, kDepth, kManual, kFeedback, kMix, kStereo };

    FlangerNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t tailSamples() const noexcept override { return static_cast<std::uint32_t>(sampleRate_ * 0.5); }

private:
    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    double rateHz_ = 0.3;
    double stereo_ = 0.25; // LFO offset in cycles
    dsp::Lfo lfo_;
    dsp::DelayLine line_[2];
    float fb_[2] = {0.0f, 0.0f};
    float polarity_ = 1.0f; // wet voice sign, follows sign(feedback) in kPolarityMs
    float polarityCoef_ = 1.0f;
    static constexpr double kPolarityMs = 5.0;
    dsp::LinearSmoother manualMs_;
    dsp::LinearSmoother depth_;
    dsp::LinearSmoother feedback_;
    dsp::LinearSmoother mix_;
};

} // namespace hep::nodes
