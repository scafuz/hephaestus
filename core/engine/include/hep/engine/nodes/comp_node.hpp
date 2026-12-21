#pragma once

#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.comp" — feed-forward compressor, mono. Detector (peak or RMS 10 ms) →
// static curve in dB with a soft knee → attack/release ballistics on the gain
// in dB → makeup. Publishes the gain reduction as meter "gr" (dB ≤ 0, the
// deepest value of each block). Latency: 0 samples.
class CompNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.comp";
    enum Param : std::uint32_t { kThreshold = 0, kRatio, kAttack, kRelease, kKnee, kMakeup, kDetector };
    enum Detector : std::uint32_t { kPeak = 0, kRms };

    CompNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    float detectDb(float x) noexcept;
    float staticGainDb(float levelDb) const noexcept;
    void updateBallistics() noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    double attackMs_ = 8.0;
    double releaseMs_ = 120.0;
    float thresholdDb_ = -24.0f;
    float slope_ = 1.0f - 1.0f / 4.0f; // 1 − 1/ratio
    float kneeDb_ = 6.0f;
    Detector detector_ = kRms;
    float attackCoef_ = 0.0f;
    float releaseCoef_ = 0.0f;
    float rmsCoef_ = 0.0f;
    float meanSquare_ = 0.0f;
    float gainDb_ = 0.0f; // smoothed gain reduction, ≤ 0
    dsp::LinearSmoother makeup_; // linear
};

} // namespace hep::nodes
