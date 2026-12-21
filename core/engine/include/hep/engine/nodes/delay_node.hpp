#pragma once

#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/one_pole.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.delay" — mono in, stereo out. Digital delay with damped feedback
// ("analog-ish" repeats darken), optional ping-pong, dry/wet mix. Time changes
// glide (tape-like pitch bend) instead of clicking. Tail: until repeats die.
class DelayNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.delay";
    enum Param : std::uint32_t { kTimeMs = 0, kFeedback, kTone, kMix, kPingPong };
    static constexpr double kMaxTimeMs = 2000.0;

    explicit DelayNode(std::uint32_t inputs = 1); // 1 = mono in, 2 = stereo in
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t tailSamples() const noexcept override;

private:
    NodeDescriptor descriptor_;
    std::uint32_t inputs_ = 1;
    double sampleRate_ = 48000.0;
    dsp::DelayLine left_;
    dsp::DelayLine right_;
    dsp::OnePoleLowpass dampL_;
    dsp::OnePoleLowpass dampR_;
    dsp::LinearSmoother timeSamples_;
    dsp::LinearSmoother feedback_;
    dsp::LinearSmoother mix_;
    double toneHz_ = 4000.0;
    bool pingPong_ = false;
};

} // namespace hep::nodes
