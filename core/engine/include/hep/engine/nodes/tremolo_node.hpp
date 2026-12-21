#pragma once

#include "hep/dsp/lfo.hpp"
#include "hep/dsp/one_pole.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.tremolo" — stereo amplitude modulation. Gain swings between 1 and
// 1 − depth; the right channel's LFO is offset by Stereo (180° = auto-pan).
// The modulation is low-passed (~2 ms) so the square shape does not click.
class TremoloNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.tremolo";
    enum Param : std::uint32_t { kRate = 0, kDepth, kShape, kStereo, kLevel };

    TremoloNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    double rateHz_ = 5.2;
    double stereo_ = 0.0;
    dsp::LfoShape shape_ = dsp::LfoShape::Sine;
    dsp::Lfo lfo_;
    dsp::OnePoleLowpass soften_[2];
    dsp::LinearSmoother depth_;
    dsp::LinearSmoother level_;
};

} // namespace hep::nodes
