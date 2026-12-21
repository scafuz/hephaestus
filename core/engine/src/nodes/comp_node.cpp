#include "hep/engine/nodes/comp_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kRmsWindowMs = 10.0;
constexpr float kFloorDb = -120.0f;
constexpr float kMinMeanSquare = 1e-12f; // −120 dB: keeps log10 finite
constexpr float kDbToNeper = 0.115129255f; // ln(10) / 20: gain = exp(dB · this)

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = CompNode::kTypeId;
    d.name = "Compressor";
    d.category = "dynamics";
    d.description = "Feed-forward compressor, soft knee, peak or RMS detector";
    d.numInputs = 1;
    d.numOutputs = 1;
    d.params = {
        continuousParam("threshold", "Thresh", "dB", -60.0, 0.0, -24.0, 0.0).withStep(0.1)
            .withDescription("Level where compression starts"),
        continuousParam("ratio", "Ratio", ":1", 1.0, 20.0, 4.0, 0.0)
            .withTaper(ParamTaper::Logarithmic).withStep(0.1)
            .withDescription("Input dB above threshold per output dB; 20 is close to a limiter"),
        continuousParam("attack", "Attack", "ms", 0.1, 100.0, 8.0, 0.0)
            .withTaper(ParamTaper::Logarithmic).withDecimals(1).withDescription("Time to clamp down"),
        continuousParam("release", "Release", "ms", 10.0, 2000.0, 120.0, 0.0)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withDescription("Time to let go"),
        continuousParam("knee", "Knee", "dB", 0.0, 24.0, 6.0, 0.0).withStep(0.5)
            .withDescription("Width of the gradual transition around the threshold"),
        continuousParam("makeup", "Makeup", "dB", 0.0, 24.0, 0.0, kSmoothingMs).withStep(0.1)
            .withDescription("Gain after compression"),
        enumParam("detector", "Detector", {"Peak", "RMS"}, CompNode::kRms).withGroup("Advanced")
            .withDescription("Peak reacts to transients, RMS to average loudness"),
    };
    d.meters = {{"gr", "GR", "dB", MeterKind::GainReduction, -30.0, 0.0}};
    return d;
}

// One-pole coefficient reaching 1 − 1/e of a step in `ms`.
float timeCoef(double sampleRate, double ms) noexcept {
    return static_cast<float>(std::exp(-1.0 / (sampleRate * ms * 0.001)));
}

} // namespace

CompNode::CompNode() : descriptor_(makeDescriptor()) {}

std::unique_ptr<Node> CompNode::create(const NodeConfig&) { return std::make_unique<CompNode>(); }

void CompNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    rmsCoef_ = timeCoef(sampleRate_, kRmsWindowMs);
    makeup_.prepare(spec.sampleRate, kSmoothingMs);
    updateBallistics();
}

void CompNode::reset() noexcept {
    makeup_.snapTo(makeup_.target());
    meanSquare_ = 0.0f;
    gainDb_ = 0.0f;
    setMeter(0, 0.0f);
}

void CompNode::updateBallistics() noexcept {
    attackCoef_ = timeCoef(sampleRate_, attackMs_);
    releaseCoef_ = timeCoef(sampleRate_, releaseMs_);
}

void CompNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kThreshold: thresholdDb_ = static_cast<float>(std::clamp(value, -60.0, 0.0)); break;
    case kRatio: slope_ = static_cast<float>(1.0 - 1.0 / std::clamp(value, 1.0, 20.0)); break;
    case kAttack: attackMs_ = std::clamp(value, 0.1, 100.0); updateBallistics(); break;
    case kRelease: releaseMs_ = std::clamp(value, 10.0, 2000.0); updateBallistics(); break;
    case kKnee: kneeDb_ = static_cast<float>(std::clamp(value, 0.0, 24.0)); break;
    case kMakeup: makeup_.setTarget(dsp::dbToGain(std::clamp(value, 0.0, 24.0))); break;
    case kDetector: detector_ = std::lround(value) == 0 ? kPeak : kRms; break;
    default: break;
    }
}

float CompNode::detectDb(float x) noexcept {
    if (detector_ == kPeak) {
        const float mag = std::fabs(x);
        return mag > 1e-6f ? 20.0f * std::log10(mag) : kFloorDb;
    }
    meanSquare_ = x * x + rmsCoef_ * (meanSquare_ - x * x);
    return 10.0f * std::log10(std::max(meanSquare_, kMinMeanSquare));
}

// Gain change in dB (≤ 0) for a detected level: unity below the knee, slope
// 1/ratio above it, quadratic in between (Giannoulis, Massberg, Reiss 2012).
float CompNode::staticGainDb(float levelDb) const noexcept {
    const float over = levelDb - thresholdDb_;
    if (2.0f * over <= -kneeDb_) return 0.0f;
    if (2.0f * over < kneeDb_) {
        const float t = over + 0.5f * kneeDb_;
        return -slope_ * t * t / (2.0f * kneeDb_);
    }
    return -slope_ * over;
}

void CompNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    float deepest = 0.0f;
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const float target = staticGainDb(detectDb(x[i]));
        const float coef = target < gainDb_ ? attackCoef_ : releaseCoef_;
        gainDb_ = target + coef * (gainDb_ - target);
        deepest = std::min(deepest, gainDb_);
        const float g = std::exp(gainDb_ * kDbToNeper) * static_cast<float>(makeup_.next());
        y[i] = x[i] * g;
    }
    setMeter(0, deepest);
}

} // namespace hep::nodes
