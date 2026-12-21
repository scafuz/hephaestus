#include "hep/engine/nodes/gate_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kDetectorReleaseMs = 1.0; // peak follower decay: fast, hold does the rest
constexpr float kDbToNeper = 0.115129255f;  // ln(10) / 20: gain = exp(dB · this)

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = GateNode::kTypeId;
    d.name = "Noise Gate";
    d.category = "dynamics";
    d.description = "Noise gate with hold and hysteresis";
    d.numInputs = 1;
    d.numOutputs = 1;
    d.params = {
        continuousParam("threshold", "Thresh", "dB", -90.0, 0.0, -58.0, 0.0).withStep(0.5)
            .withDescription("Level that opens the gate"),
        continuousParam("range", "Range", "dB", -90.0, 0.0, -40.0, 0.0).withStep(0.5)
            .withDescription("How much the closed gate lowers the signal"),
        continuousParam("attack", "Attack", "ms", 0.05, 50.0, 0.5, 0.0)
            .withTaper(ParamTaper::Logarithmic).withDecimals(2).withDescription("Opening time"),
        continuousParam("hold", "Hold", "ms", 0.0, 500.0, 20.0, 0.0).withDecimals(0)
            .withDescription("Minimum time open after the level falls"),
        continuousParam("release", "Release", "ms", 5.0, 2000.0, 90.0, 0.0)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withDescription("Closing time"),
        continuousParam("hysteresis", "Hyst", "dB", 0.0, 20.0, 6.0, 0.0).withStep(0.5).withGroup("Advanced")
            .withDescription("Closes only this far below the threshold: stops chattering"),
    };
    d.meters = {{"gr", "GR", "dB", MeterKind::GainReduction, -90.0, 0.0}};
    return d;
}

float timeCoef(double sampleRate, double ms) noexcept {
    return ms <= 0.0 ? 0.0f : static_cast<float>(std::exp(-1.0 / (sampleRate * ms * 0.001)));
}

} // namespace

GateNode::GateNode() : descriptor_(makeDescriptor()) {
    setParam(kThreshold, thresholdDb_); // derive the linear open/close levels
}

std::unique_ptr<Node> GateNode::create(const NodeConfig&) { return std::make_unique<GateNode>(); }

void GateNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    detectorCoef_ = timeCoef(sampleRate_, kDetectorReleaseMs);
    updateTimes();
}

void GateNode::reset() noexcept {
    envelope_ = 0.0f;
    holdLeft_ = 0;
    open_ = false;
    gainDb_ = rangeDb_; // start closed: no burst of noise at power-up
    setMeter(0, gainDb_);
}

void GateNode::updateTimes() noexcept {
    attackCoef_ = timeCoef(sampleRate_, attackMs_);
    releaseCoef_ = timeCoef(sampleRate_, releaseMs_);
    holdSamples_ = static_cast<std::uint32_t>(std::lround(sampleRate_ * holdMs_ * 0.001));
}

void GateNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kThreshold: thresholdDb_ = std::clamp(value, -90.0, 0.0); break;
    case kRange: rangeDb_ = static_cast<float>(std::clamp(value, -90.0, 0.0)); return;
    case kAttack: attackMs_ = std::clamp(value, 0.05, 50.0); updateTimes(); return;
    case kHold: holdMs_ = std::clamp(value, 0.0, 500.0); updateTimes(); return;
    case kRelease: releaseMs_ = std::clamp(value, 5.0, 2000.0); updateTimes(); return;
    case kHysteresis: hysteresisDb_ = std::clamp(value, 0.0, 20.0); break;
    default: return;
    }
    thresholdLin_ = static_cast<float>(dsp::dbToGain(thresholdDb_));
    closeLin_ = static_cast<float>(dsp::dbToGain(thresholdDb_ - hysteresisDb_));
}

bool GateNode::updateState(float x) noexcept {
    envelope_ = std::max(std::fabs(x), envelope_ * detectorCoef_);
    if (envelope_ >= thresholdLin_) {
        open_ = true;
        holdLeft_ = holdSamples_;
    } else if (open_) {
        if (holdLeft_ > 0) {
            --holdLeft_;
        } else if (envelope_ < closeLin_) {
            open_ = false;
        }
    }
    return open_;
}

void GateNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    float deepest = 0.0f;
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const float target = updateState(x[i]) ? 0.0f : rangeDb_;
        const float coef = target > gainDb_ ? attackCoef_ : releaseCoef_;
        gainDb_ = target + coef * (gainDb_ - target);
        deepest = std::min(deepest, gainDb_);
        y[i] = x[i] * std::exp(gainDb_ * kDbToNeper);
    }
    setMeter(0, deepest);
}

} // namespace hep::nodes
