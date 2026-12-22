#pragma once

#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/delay_parts.hpp" // EnvelopeFollower (ducking)
#include "hep/dsp/model_switch.hpp"
#include "hep/dsp/reverb_blocks.hpp"
#include "hep/dsp/reverb_fdn.hpp"
#include "hep/dsp/reverb_spring.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/dsp/svf.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>

namespace hep::nodes {

// "hep.reverb" — mono (or stereo, fed as mid) in, stereo out. Models:
// Room / Hall / Plate / Ambient / Shimmer run an 8-line feedback delay network
// (dsp::FdnTank) behind series all-pass diffusers, with tapped early
// reflections for Room and Hall and an octave-up shifter in the loop for
// Shimmer; Spring is a dispersive delay loop (dsp::SpringTank). `decay` is the
// RT60 in seconds; `bass` multiplies it under `crossover` (FDN models). Mix
// keeps the dry at unity up to 50 % (dsp::mixGains), Kill Dry removes it;
// ducking lowers the reverb while you play. The dry path keeps the input's
// stereo image.
class ReverbNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.reverb";
    enum Param : std::uint32_t {
        kModel = 0, kDecay, kSize, kPreDelayMs, kMix, kShimmer, kDamping, kLowCut, kHighCut,
        kDiffusion, kModulation, kWidth, kSync, kDivision, kKillDry, kBass, kCrossover, kDucking
    };
    static constexpr double kMaxPreDelayMs = 500.0;
    static constexpr std::size_t kDiffusers = 4;

    explicit ReverbNode(std::uint32_t inputs = 1); // 1 = mono in, 2 = stereo in
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t tailSamples() const noexcept override;

private:
    // Control-rate parameter values, read once per control tick.
    struct Controls {
        double decay;
        double size;
        double damping;
        double diffusion;
        double modulation;
        double shimmer;
        double bass;
        double crossover;
    };

    void updateControls(bool snap) noexcept;
    void configureFdn(const Controls& c, bool snap) noexcept;
    void configureSpring(const Controls& c, bool snap) noexcept;
    void configureDiffusers() noexcept;
    void clearTanks() noexcept;
    void updatePreDelayTarget(double tempoBpm) noexcept;
    dsp::StereoSample renderWet(float input, float preDelaySamples) noexcept;
    dsp::StereoSample earlyReflections(float preDelaySamples) const noexcept;

    NodeDescriptor descriptor_;
    std::uint32_t inputs_ = 1;
    double sampleRate_ = 48000.0;

    dsp::DelayLine preLine_; // pre-delay, also read by the early-reflection taps
    std::array<dsp::DiffuserAllpass, kDiffusers> diffusers_;
    std::array<std::uint32_t, kDiffusers> diffuserDelay_{1, 1, 1, 1};
    std::array<float, kDiffusers> diffuserGain_{};
    std::array<dsp::DiffuserAllpass, 2> onsetLeft_;
    std::array<dsp::DiffuserAllpass, 2> onsetRight_;
    std::array<std::uint32_t, 2> onsetLeftDelay_{1, 1};
    std::array<std::uint32_t, 2> onsetRightDelay_{1, 1};
    dsp::FdnTank fdn_;
    dsp::SpringTank spring_;
    std::array<dsp::Svf, 2> lowCut_;
    std::array<dsp::Svf, 2> highCut_;
    dsp::ModelSwitch switch_;
    dsp::ControlRate control_;

    std::array<float, 8> erLeft_{};  // tap offsets in samples
    std::array<float, 8> erRight_{};
    float erLevel_ = 0.0f;
    float onsetLevel_ = 0.0f;
    float wetGain_ = 1.0f;
    dsp::EnvelopeFollower ducker_;
    float duckDepth_ = 1.0f; // wet gain at full ducking (1 = off)
    bool killDry_ = false;

    std::uint32_t model_ = 1;
    bool sync_ = false;
    std::uint32_t division_ = 3;
    double preDelayMs_ = 15.0;
    double tempoBpm_ = 120.0; // last ProcessContext::tempoBpm

    // Per-sample smoothers.
    dsp::LinearSmoother preDelaySamples_;
    dsp::LinearSmoother mix_;
    dsp::LinearSmoother width_;
    // Control-rate smoothers (one step per kControlInterval samples).
    dsp::LinearSmoother decay_;
    dsp::LinearSmoother size_;
    dsp::LinearSmoother damping_;
    dsp::LinearSmoother diffusion_;
    dsp::LinearSmoother modulation_;
    dsp::LinearSmoother shimmer_;
    dsp::LinearSmoother lowCutHz_;
    dsp::LinearSmoother highCutHz_;
    dsp::LinearSmoother bass_;
    dsp::LinearSmoother crossoverHz_;
};

} // namespace hep::nodes
