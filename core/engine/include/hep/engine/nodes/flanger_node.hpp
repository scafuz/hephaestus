#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/lfo.hpp"
#include "hep/dsp/mod_rate.hpp"
#include "hep/dsp/model_switch.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.flanger" — stereo flanger: a short delay (Manual) swept by an LFO, with
// positive or negative feedback for the comb resonance. The right channel's
// LFO is offset by Stereo phase. For a mono source connect it to both inputs.
// Models:
//  Classic      — the wet delay sweeps exponentially around Manual.
//  Through-zero — the dry path is a fixed reference delay (kTzReferenceMs, part
//                 of the effect, no latency declared) and the wet delay sweeps
//                 across it: the delay difference passes through zero, the
//                 tape "jet" (full cancellation there with negative feedback).
// Wet HPF keeps the lows out of the wet voice ("bass-safe"); at its minimum
// (20 Hz) the filter is bypassed.
class FlangerNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.flanger";
    enum Param : std::uint32_t { kModel = 0, kRate, kDepth, kManual, kFeedback, kMix, kStereo, kWetHpf, kSync, kDivision };
    enum Model : std::uint32_t { kClassic = 0, kThroughZero };
    static constexpr double kTzReferenceMs = 5.2; // ≥ the largest Manual: the sweep reaches zero difference
    static constexpr double kHpfOffHz = 20.0;

    FlangerNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t tailSamples() const noexcept override { return static_cast<std::uint32_t>(sampleRate_ * 0.5); }

private:
    double wetDelayMs(double manual, double depth, double mod) const noexcept;
    void clearModel() noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    double hpfHz_ = kHpfOffHz;
    double stereo_ = 0.25; // LFO offset in cycles
    dsp::Lfo lfo_;
    dsp::ModRate rate_;
    dsp::ModelSwitch model_;
    dsp::DelayLine line_[2];
    dsp::Biquad wetHpf_[2];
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
