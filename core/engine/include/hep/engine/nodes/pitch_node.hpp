#pragma once

#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.pitch" — pitch shifter / octaver, mono. Two read heads sweep a delay
// window at the speed that gives the wanted ratio, cross-faded with
// complementary raised-cosine gains (classic delay-line shifter: polyphonic,
// low CPU, a little grain on sustained notes). Window sets the trade-off:
// short = tighter tracking, long = smoother.
class PitchNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.pitch";
    enum Param : std::uint32_t { kInterval = 0, kDetune, kMix, kLevel, kWindow };
    static constexpr double kMaxWindowMs = 100.0;

    PitchNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

    // Both heads read up to one window back.
    std::uint32_t tailSamples() const noexcept override { return static_cast<std::uint32_t>(sampleRate_ * kMaxWindowMs * 0.001) + 1; }

private:
    void updateRatio() noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    double semitones_ = -12.0;
    double cents_ = 0.0;
    double windowMs_ = 50.0;
    double windowSamples_ = 2400.0;
    double step_ = 0.0;  // phase change per sample
    double phase_ = 0.0; // 0..1 position of head A in the window
    dsp::DelayLine line_;
    dsp::LinearSmoother mix_;
    dsp::LinearSmoother level_;
};

} // namespace hep::nodes
