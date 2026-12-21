#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.rotary" — rotating speaker, mono in, stereo out. A crossover splits
// the signal: the horn (highs) gets Doppler (modulated delay) and amplitude
// modulation, the drum (lows) amplitude modulation only. Two virtual mics,
// `width` apart around the cabinet, give the stereo image. Horn and drum
// accelerate with separate inertia (the drum is 3× slower). Meters: rotor
// speeds in Hz.
class RotaryNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.rotary";
    enum Param : std::uint32_t { kSpeed = 0, kHornSlow, kHornFast, kDrumSlow, kDrumFast, kAccel, kDrive, kBalance, kWidth, kMix };
    enum Speed : std::uint32_t { kSlow = 0, kFast, kBrake };

    explicit RotaryNode(std::uint32_t inputs = 1); // 1 = mono in, 2 = stereo in
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

    std::uint32_t tailSamples() const noexcept override { return static_cast<std::uint32_t>(sampleRate_ * kTailS); }
    static constexpr double kTailS = 0.05; // short Doppler delay lines and crossover

private:
    struct Rotor {
        double hz = 0.0;
        double phase = 0.0;
        double coef = 0.0; // per-sample approach to the target speed
    };
    double target(bool horn) const noexcept;
    void updateInertia() noexcept;

    NodeDescriptor descriptor_;
    std::uint32_t inputs_ = 1;
    double sampleRate_ = 48000.0;
    Speed speed_ = kSlow;
    double hornSlow_ = 0.8, hornFast_ = 6.6, drumSlow_ = 0.7, drumFast_ = 5.8;
    double accelS_ = 1.2;
    double width_ = 0.25; // mic offset in cycles
    float driveGain_ = 1.0f;
    float driveNorm_ = 1.0f;
    Rotor horn_, drum_;
    dsp::Biquad lowpass_, highpass_;
    dsp::DelayLine hornLine_;
    dsp::LinearSmoother hornLevel_, drumLevel_, mix_;
};

} // namespace hep::nodes
