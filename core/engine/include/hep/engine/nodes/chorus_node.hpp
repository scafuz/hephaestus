#pragma once

#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/lfo.hpp"
#include "hep/dsp/one_pole.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.chorus" — mono in, stereo out. One modulated delay voice per side; the
// right voice's LFO is offset by Spread (0 % = mono, 100 % = opposite phase).
// Optional feedback, low-pass on the wet signal, dry/wet mix.
class ChorusNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.chorus";
    enum Param : std::uint32_t { kRate = 0, kDepth, kDelay, kSpread, kFeedback, kTone, kMix, kShape };
    static constexpr double kMaxDelayMs = 30.0;

    explicit ChorusNode(std::uint32_t inputs = 1); // 1 = mono in, 2 = stereo in
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t tailSamples() const noexcept override;
    static constexpr double kTailMarginS = 0.05; // modulation depth and tone filter

private:
    NodeDescriptor descriptor_;
    std::uint32_t inputs_ = 1;
    double sampleRate_ = 48000.0;
    double rateHz_ = 0.8;
    double toneHz_ = 6000.0;
    double spread_ = 0.4; // LFO offset in cycles, 0..0.5
    dsp::LfoShape shape_ = dsp::LfoShape::Sine;
    dsp::Lfo lfo_;
    dsp::DelayLine line_[2];
    dsp::OnePoleLowpass tone_[2];
    float fb_[2] = {0.0f, 0.0f};
    dsp::LinearSmoother delayMs_;
    dsp::LinearSmoother depthMs_;
    dsp::LinearSmoother feedback_;
    dsp::LinearSmoother mix_;
};

} // namespace hep::nodes
