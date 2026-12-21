#include "hep/engine/nodes/comp_node.hpp"

#include "comp_models.hpp"
#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kRmsWindowMs = 10.0;
constexpr double kScOffHz = 20.5;      // sidechain high-pass at its minimum = bypassed
constexpr float kFloorDb = -120.0f;
constexpr float kMinMeanSquare = 1e-12f; // −120 dB: keeps log10 finite
constexpr float kDbToNeper = 0.115129255f; // ln(10) / 20: gain = exp(dB · this)

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = CompNode::kTypeId;
    d.name = "Compressor";
    d.category = "dynamics";
    d.description = "Feed-forward compressor: VCA, opto, FET, bus and sustainer models, parallel mix";
    d.version = 2;
    d.numInputs = 1;
    d.numOutputs = 1;
    d.params = {
        enumParam("model", "Model", {"Studio VCA", "Opto", "FET", "Bus", "Sustainer"}, CompNode::kStudioVca)
            .withDescription("Studio VCA: clean and precise. Opto: soft attack, release slows after long, deep "
                             "compression. FET: very fast attack, colours transients. Bus: gentle glue, two-stage "
                             "release. Sustainer: smooth and long, holds in the noise floor"),
        continuousParam("threshold", "Thresh", "dB", -60.0, 0.0, -24.0, 0.0).withStep(0.1)
            .withDescription("Level where compression starts"),
        continuousParam("ratio", "Ratio", ":1", 1.0, 20.0, 4.0, 0.0)
            .withTaper(ParamTaper::Logarithmic).withStep(0.1)
            .withDescription("Input dB above threshold per output dB; 20 is close to a limiter"),
        continuousParam("attack", "Attack", "ms", 0.1, 100.0, 8.0, 0.0)
            .withTaper(ParamTaper::Logarithmic).withDecimals(1)
            .withDescription("Time to clamp down (scaled by the model: FET faster, Opto slower)"),
        continuousParam("release", "Release", "ms", 10.0, 2000.0, 120.0, 0.0)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0)
            .withDescription("Time to let go (ignored when Release is Auto)"),
        continuousParam("knee", "Knee", "dB", 0.0, 24.0, 6.0, 0.0).withStep(0.5)
            .withDescription("Width of the gradual transition around the threshold"),
        continuousParam("makeup", "Makeup", "dB", 0.0, 24.0, 0.0, kSmoothingMs).withStep(0.1)
            .withDescription("Gain after compression"),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 100.0, kSmoothingMs).withStep(1.0)
            .withDescription("Compressed signal against the dry one: below 100 % is parallel compression"),
        continuousParam("sc_hpf", "SC HPF", "Hz", 20.0, 500.0, 20.0, 0.0)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withGroup("Advanced")
            .withDescription("High-pass on the detector: lows stop pumping the gain. 20 Hz = off"),
        enumParam("release_mode", "Release", {"Manual", "Auto"}, CompNode::kManual)
            .withDescription("Auto: program-dependent release, fast after transients, slow after sustained "
                             "compression"),
        enumParam("detector", "Detector", {"Peak", "RMS"}, CompNode::kRms).withGroup("Advanced")
            .withDescription("Peak reacts to transients, RMS to average loudness (Studio VCA and Bus; Opto and "
                             "Sustainer use RMS, FET peak)"),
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
    mix_.prepare(spec.sampleRate, kSmoothingMs);
    switch_.prepare(spec.sampleRate);
    switch_.snap(model_);
    updateSidechain();
    updateBallistics();
}

void CompNode::reset() noexcept {
    makeup_.snapTo(makeup_.target());
    mix_.snapTo(mix_.target());
    switch_.snap(model_);
    updateBallistics();
    scHpf_.reset();
    clearModelState();
    setMeter(0, 0.0f);
}

void CompNode::clearModelState() noexcept {
    meanSquare_ = 0.0f;
    fast_ = 0.0f;
    slow_ = 0.0f;
}

// Everything derived from the model in use and the time/curve params.
void CompNode::updateBallistics() noexcept {
    const comp::ModelTraits& m = comp::traits(switch_.current());
    const bool autoRelease = releaseMode_ == kAuto;
    const double fastMs = std::max(m.minReleaseMs, (autoRelease ? comp::kAutoReleaseMs : releaseMs_) * m.releaseScale);
    attackCoef_ = timeCoef(sampleRate_, std::max(m.minAttackMs, attackMs_ * m.attackScale));
    releaseCoef_ = timeCoef(sampleRate_, fastMs);
    programDependent_ = m.programDependent || autoRelease;
    const double chargeMs = m.programDependent ? m.chargeMs : comp::kAutoChargeMs;
    const double slowScale = m.programDependent ? m.slowReleaseScale : comp::kAutoSlowScale;
    chargeCoef_ = timeCoef(sampleRate_, chargeMs);
    slowReleaseCoef_ = timeCoef(sampleRate_, fastMs * slowScale);
    kneeDb_ = std::max(userKneeDb_, m.minKneeDb);
    activeDetector_ = m.detector == comp::kUserDetector ? detector_ : static_cast<Detector>(m.detector);
    saturation_ = m.saturation;
    holdFloorDb_ = m.holdInSilence ? thresholdDb_ - comp::kSustainHoldBelowDb : -1000.0f;
}

void CompNode::updateSidechain() noexcept {
    scEnabled_ = scHpfHz_ > kScOffHz;
    scHpf_.setCoeffs(dsp::rbj::highpass(sampleRate_, scHpfHz_));
}

void CompNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kModel:
        model_ = static_cast<std::uint32_t>(std::clamp(std::lround(value), 0L, static_cast<long>(comp::kModelCount) - 1));
        switch_.request(model_);
        return;
    case kThreshold: thresholdDb_ = static_cast<float>(std::clamp(value, -60.0, 0.0)); break;
    case kRatio: slope_ = static_cast<float>(1.0 - 1.0 / std::clamp(value, 1.0, 20.0)); return;
    case kAttack: attackMs_ = std::clamp(value, 0.1, 100.0); break;
    case kRelease: releaseMs_ = std::clamp(value, 10.0, 2000.0); break;
    case kKnee: userKneeDb_ = static_cast<float>(std::clamp(value, 0.0, 24.0)); break;
    case kMakeup: makeup_.setTarget(dsp::dbToGain(std::clamp(value, 0.0, 24.0))); return;
    case kMix: mix_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); return;
    case kScHpf: scHpfHz_ = std::clamp(value, 20.0, 500.0); updateSidechain(); return;
    case kReleaseMode: releaseMode_ = std::lround(value) == 0 ? kManual : kAuto; break;
    case kDetector: detector_ = std::lround(value) == 0 ? kPeak : kRms; break;
    default: return;
    }
    updateBallistics();
}

float CompNode::detectDb(float x) noexcept {
    const float filtered = scHpf_.process(x); // always run: no state jump when switched on
    const float s = scEnabled_ ? filtered : x;
    if (activeDetector_ == kPeak) {
        const float mag = std::fabs(s);
        return mag > 1e-6f ? 20.0f * std::log10(mag) : kFloorDb;
    }
    meanSquare_ = s * s + rmsCoef_ * (meanSquare_ - s * s);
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

// Fast stage: attack/release toward the static curve. Program-dependent
// release adds a slow stage that charges only under sustained reduction and
// lets go slowly; the deeper of the two wins, so a short transient recovers
// fast and a long, deep compression recovers slowly.
float CompNode::reductionDb(float levelDb) noexcept {
    const float target = -staticGainDb(levelDb);
    const bool attacking = target > fast_;
    const bool hold = !attacking && levelDb < holdFloorDb_;
    if (!hold) fast_ = target + (attacking ? attackCoef_ : releaseCoef_) * (fast_ - target);
    if (!programDependent_) return fast_;
    slow_ = fast_ + (fast_ > slow_ ? chargeCoef_ : slowReleaseCoef_) * (slow_ - fast_);
    return std::max(fast_, slow_);
}

float CompNode::wetSample(float x, float reduction) noexcept {
    float y = x * std::exp(-reduction * kDbToNeper);
    if (saturation_ > 0.0f) y = std::tanh(saturation_ * y) / saturation_;
    return y * static_cast<float>(makeup_.next());
}

void CompNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    float deepest = 0.0f;
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        bool swapped = false;
        const float fade = switch_.next(swapped);
        if (swapped) {
            // The gain reduction carries over (no surge while the new model
            // attacks); only the slow stage restarts, it means something else.
            slow_ = 0.0f;
            updateBallistics();
        }
        const float reduction = reductionDb(detectDb(x[i]));
        deepest = std::min(deepest, -reduction);
        const float wet = wetSample(x[i], reduction);
        const float mixed = x[i] + static_cast<float>(mix_.next()) * (wet - x[i]);
        y[i] = x[i] + fade * (mixed - x[i]); // a model change crossfades through the dry signal
    }
    setMeter(0, deepest);
}

} // namespace hep::nodes
