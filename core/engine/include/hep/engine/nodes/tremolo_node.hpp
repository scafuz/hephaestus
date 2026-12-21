#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/lfo.hpp"
#include "hep/dsp/mod_rate.hpp"
#include "hep/dsp/model_switch.hpp"
#include "hep/dsp/one_pole.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.tremolo" — stereo amplitude modulation; the right channel's LFO is
// offset by Stereo (180° = auto-pan). Models:
//  Bias     — gain swings between 1 and 1 − depth, low-passed (~2 ms) so the
//             square and S&H shapes do not click (valve bias tremolo).
//  Optical  — the LFO lights a lamp; a photocell follows it fast when it
//             brightens and slowly when it dims: sharp dips, lazy recovery.
//  Harmonic — an ~800 Hz crossover; lows and highs are modulated in antiphase.
class TremoloNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.tremolo";
    enum Param : std::uint32_t { kModel = 0, kRate, kDepth, kShape, kStereo, kLevel, kSync, kDivision };
    enum Model : std::uint32_t { kBias = 0, kOptical, kHarmonic };
    static constexpr double kCrossoverHz = 800.0;
    static constexpr double kCellAttackMs = 3.0;  // photocell response to a brighter lamp
    static constexpr double kCellReleaseMs = 60.0; // and to a dimmer one

    TremoloNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    float modelOut(int c, float x, float lfo01, float depth) noexcept;
    void clearModel() noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    double stereo_ = 0.0;
    dsp::LfoShape shape_ = dsp::LfoShape::Sine;
    dsp::ModRate rate_;
    dsp::ModelSwitch model_;
    dsp::Lfo lfo_;
    dsp::OnePoleLowpass soften_[2];
    dsp::OnePoleLowpass softenHigh_[2];
    dsp::Biquad crossover_[2];
    float cell_[2] = {0.0f, 0.0f};
    float cellAttack_ = 1.0f;
    float cellRelease_ = 1.0f;
    dsp::LinearSmoother depth_;
    dsp::LinearSmoother level_;
};

} // namespace hep::nodes
