#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/model_switch.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"

namespace hep::nodes {

// "hep.comp" — feed-forward compressor, mono, five models (Studio VCA, Opto,
// FET, Bus, Sustainer). Detector (optional sidechain high-pass, peak or RMS
// 10 ms) → static curve in dB with a soft knee → ballistics on the gain
// reduction (one stage, or two for program-dependent release) → gain element
// (FET: tanh colour) → makeup → parallel mix with the dry signal. A model
// change crossfades through the dry signal (dsp::ModelSwitch). Publishes the
// gain reduction as meter "gr" (dB ≤ 0, the deepest of each block).
// Latency: 0 samples.
class CompNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.comp";
    enum Param : std::uint32_t {
        kModel = 0, kThreshold, kRatio, kAttack, kRelease, kKnee, kMakeup, kMix, kScHpf, kReleaseMode, kDetector
    };
    enum Model : std::uint32_t { kStudioVca = 0, kOpto, kFet, kBus, kSustainer, kModelCount };
    enum Detector : std::uint32_t { kPeak = 0, kRms };
    enum ReleaseMode : std::uint32_t { kManual = 0, kAuto };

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
    float reductionDb(float levelDb) noexcept; // ballistics, returns GR ≥ 0 dB
    float wetSample(float x, float reduction) noexcept;
    void updateBallistics() noexcept;
    void updateSidechain() noexcept;
    void clearModelState() noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    std::uint32_t model_ = 0;  // requested model (the one in use is switch_.current())
    double attackMs_ = 8.0;
    double releaseMs_ = 120.0;
    double scHpfHz_ = 20.0;
    float thresholdDb_ = -24.0f;
    float slope_ = 1.0f - 1.0f / 4.0f; // 1 − 1/ratio
    float userKneeDb_ = 6.0f;
    float kneeDb_ = 6.0f;              // effective: max(user, model minimum)
    Detector detector_ = kRms;
    Detector activeDetector_ = kRms;
    ReleaseMode releaseMode_ = kManual;
    bool programDependent_ = false;
    bool scEnabled_ = false;
    float attackCoef_ = 0.0f;
    float releaseCoef_ = 0.0f;
    float chargeCoef_ = 0.0f;
    float slowReleaseCoef_ = 0.0f;
    float saturation_ = 0.0f;
    float holdFloorDb_ = -1000.0f;     // Sustainer: no release below this detected level
    float rmsCoef_ = 0.0f;
    float meanSquare_ = 0.0f;
    float fast_ = 0.0f;                // gain reduction, dB ≥ 0
    float slow_ = 0.0f;                // slow (program-dependent) stage, dB ≥ 0
    dsp::LinearSmoother makeup_;       // linear
    dsp::LinearSmoother mix_;          // 0..1
    dsp::Biquad scHpf_;
    dsp::ModelSwitch switch_;
};

} // namespace hep::nodes
