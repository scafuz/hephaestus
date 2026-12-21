#pragma once

#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/lfo.hpp"
#include "hep/dsp/mod_rate.hpp"
#include "hep/dsp/model_switch.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/dsp/svf.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>

namespace hep::nodes {

// "hep.phaser" — stereo phaser: 4 to 12 first-order all-pass stages swept
// exponentially around Centre by an LFO, with feedback. Each pair of stages
// adds one notch when mixed with the dry signal. Right LFO offset by Stereo.
// Models:
//  Classic — `stages` equal stages, all at the swept frequency, with feedback.
//  Vibe    — four stages at staggered, unequal frequencies (kVibeRatios ×
//            the swept frequency), no feedback, driven through a photocell
//            model: the cell follows the lamp fast when it brightens and
//            slowly when it dims, and its response is bent (more time spent
//            low). Stages and Feedback are ignored.
class PhaserNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.phaser";
    enum Param : std::uint32_t { kModel = 0, kStages, kRate, kDepth, kCentre, kFeedback, kMix, kStereo, kShape, kSync, kDivision };
    enum Model : std::uint32_t { kClassic = 0, kVibe };
    static constexpr std::uint32_t kVibeStages = 4;
    static constexpr std::array<double, kVibeStages> kVibeRatios = {0.15, 0.6, 2.5, 9.0};
    static constexpr double kCellAttackMs = 4.0;
    static constexpr double kCellReleaseMs = 45.0;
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
    void updateCoefficients() noexcept;
    float processClassic(int c, float x, float fb) noexcept;
    float processVibe(int c, float x) noexcept;
    void clearModel() noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    std::uint32_t stages_ = 6;
    dsp::LfoShape shape_ = dsp::LfoShape::Sine;
    double depth_ = 0.8;
    double centreHz_ = 700.0;
    double stereo_ = 0.25;
    dsp::Lfo lfo_;
    dsp::ModRate rate_;
    dsp::ModelSwitch model_;
    dsp::ControlRate control_;
    std::array<std::array<dsp::Allpass1, kMaxStages>, 2> allpass_{};
    float coef_[2] = {0.0f, 0.0f};
    std::array<std::array<float, kVibeStages>, 2> vibeCoef_{};
    double cell_[2] = {0.0, 0.0};
    double cellAttack_ = 1.0;
    double cellRelease_ = 1.0;
    float last_[2] = {0.0f, 0.0f};
    dsp::LinearSmoother feedback_;
    dsp::LinearSmoother mix_;
};

} // namespace hep::nodes
