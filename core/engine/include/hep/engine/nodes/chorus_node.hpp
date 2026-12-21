#pragma once

#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/lfo.hpp"
#include "hep/dsp/mod_rate.hpp"
#include "hep/dsp/model_switch.hpp"
#include "hep/dsp/one_pole.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.chorus" — mono in, stereo out. One modulated delay voice per side; the
// right voice's LFO is offset by Spread (0 % = mono, 100 % = opposite phase).
// Optional feedback, low-pass on the wet signal, dry/wet mix. Models:
//  Classic   — one voice per side, the sides offset by Spread.
//  Tri       — three voices per side, 120° apart: denser, a beating shimmer.
//  Dimension — two voices in antiphase, depth cut to a fraction (almost no
//              pitch wobble), each side subtracts part of the other: wide.
//  Vibrato   — the modulated voice only; Mix and Feedback are ignored.
class ChorusNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.chorus";
    enum Param : std::uint32_t { kModel = 0, kRate, kDepth, kDelay, kSpread, kFeedback, kTone, kMix, kShape, kSync, kDivision };
    enum Model : std::uint32_t { kClassic = 0, kTri, kDimension, kVibrato };
    static constexpr double kDimensionDepth = 0.12; // fraction of Depth used by Dimension
    static constexpr float kDimensionCross = 0.4f;  // share of the other side subtracted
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
    struct Frame {
        double centre;
        double depth;
        float fb;
        float mix;
        double cycles;
    };
    float voice(int c, double cyclesAt, const Frame& f) const noexcept;
    void wetPair(const Frame& f, float wet[2]) noexcept;
    void clearModel() noexcept;

    NodeDescriptor descriptor_;
    std::uint32_t inputs_ = 1;
    double sampleRate_ = 48000.0;
    double toneHz_ = 6000.0;
    double spread_ = 0.4; // LFO offset in cycles, 0..0.5
    dsp::LfoShape shape_ = dsp::LfoShape::Sine;
    dsp::Lfo lfo_;
    dsp::ModRate rate_;
    dsp::ModelSwitch model_;
    dsp::DelayLine line_[2];
    dsp::OnePoleLowpass tone_[2];
    float fb_[2] = {0.0f, 0.0f};
    dsp::LinearSmoother delayMs_;
    dsp::LinearSmoother depthMs_;
    dsp::LinearSmoother feedback_;
    dsp::LinearSmoother mix_;
};

} // namespace hep::nodes
