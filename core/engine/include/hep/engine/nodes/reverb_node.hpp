#pragma once

#include "hep/dsp/delay_line.hpp"
#include "hep/dsp/one_pole.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

#include <array>

namespace hep::nodes {

// "hep.reverb" — mono in, stereo out. Schroeder/Moorer topology in the
// Freeverb arrangement (8 damped parallel combs + 4 series all-passes per side,
// right side detuned by a spread), with pre-delay. Delay lengths are scaled
// from 44.1 kHz to the running rate.
class ReverbNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.reverb";
    enum Param : std::uint32_t { kDecay = 0, kDamping, kPreDelayMs, kMix, kWidth };
    static constexpr std::size_t kCombs = 8;
    static constexpr std::size_t kAllpasses = 4;

    explicit ReverbNode(std::uint32_t inputs = 1); // 1 = mono in, 2 = stereo in
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;
    std::uint32_t tailSamples() const noexcept override;

private:
    struct Comb {
        dsp::DelayLine line;
        std::uint32_t length = 1;
        float store = 0.0f;
    };
    struct Allpass {
        dsp::DelayLine line;
        std::uint32_t length = 1;
    };
    struct Side {
        std::array<Comb, kCombs> combs;
        std::array<Allpass, kAllpasses> allpasses;
    };

    float runSide(Side& side, float input, float feedback, float damp) noexcept;

    NodeDescriptor descriptor_;
    std::uint32_t inputs_ = 1;
    double sampleRate_ = 48000.0;
    std::array<Side, 2> sides_;
    dsp::DelayLine preDelay_;
    dsp::LinearSmoother preDelaySamples_;
    dsp::LinearSmoother feedback_;
    dsp::LinearSmoother damp_;
    dsp::LinearSmoother mix_;
    dsp::LinearSmoother width_;
};

} // namespace hep::nodes
