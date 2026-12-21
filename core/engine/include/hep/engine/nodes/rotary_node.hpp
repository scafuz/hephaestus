#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/model_switch.hpp"
#include "hep/dsp/one_pole.hpp"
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
// Models: Open (the cabinet as above) and Closed (louvres shut: a darker
// wet sound, a narrower image, the two mics bleeding into each other, less
// room). Mic distance: close mics hear more AM and Doppler; far mics less of
// both, a wider angle and more of the room (two early reflections, a
// different one per side) — default 40 cm = the reference AM and Doppler.
class RotaryNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.rotary";
    enum Param : std::uint32_t {
        kModel = 0, kSpeed, kHornSlow, kHornFast, kDrumSlow, kDrumFast, kAccel, kDrive, kBalance, kWidth, kMix, kMicDistance
    };
    enum Model : std::uint32_t { kOpen = 0, kClosed };
    static constexpr double kClosedToneHz = 2500.0; // low-pass on the closed cabinet's wet sound
    static constexpr double kClosedWidth = 0.5;     // mic angle scale
    static constexpr float kClosedBleed = 0.25f;    // share of the other mic in each side
    static constexpr float kClosedRoom = 0.3f;      // room pickup of the closed cabinet, × Open's
    static constexpr float kRoomLevel = 0.5f;       // room pickup at 100 cm
    static constexpr double kRoomMs[2] = {11.3, 16.9}; // early reflection reaching each mic
    enum Speed : std::uint32_t { kSlow = 0, kFast, kBrake };

    explicit RotaryNode(std::uint32_t inputs = 1); // 1 = mono in, 2 = stereo in
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

    std::uint32_t tailSamples() const noexcept override { return static_cast<std::uint32_t>(sampleRate_ * kTailS); }
    static constexpr double kTailS = 0.05; // short Doppler delay lines, room reflections and crossover

private:
    struct Rotor {
        double hz = 0.0;
        double phase = 0.0;
        double coef = 0.0; // per-sample approach to the target speed
    };
    double target(bool horn) const noexcept;
    void rotorWet(double micOffset, double swingMs, float amScale, float low, float hl, float dl, float wet[2]) const noexcept;
    void clearModel() noexcept;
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
    dsp::DelayLine room_;
    dsp::LinearSmoother hornLevel_, drumLevel_, mix_;
    dsp::LinearSmoother distance_; // mic distance 0..1 (10..100 cm)
    dsp::ModelSwitch model_;
    dsp::OnePoleLowpass closedTone_[2];
};

} // namespace hep::nodes
