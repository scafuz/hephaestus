#pragma once

#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.limiter" — stereo brickwall peak limiter. The gain drops instantly to
// whatever keeps the sample at or below the ceiling (no look-ahead, so no
// latency and no overs) and recovers with the release time. Link blends the
// two channels' detectors: 100 % keeps the stereo image. Meter "gr".
class LimiterNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.limiter";
    enum Param : std::uint32_t { kCeiling = 0, kInput, kRelease, kLink };

    LimiterNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    double releaseMs_ = 50.0;
    float ceiling_ = 0.891f;
    float link_ = 1.0f;
    float releaseCoef_ = 0.0f;
    float env_[2] = {1.0f, 1.0f}; // linear gain per channel, ≤ 1
    dsp::LinearSmoother inputGain_;
};

} // namespace hep::nodes
