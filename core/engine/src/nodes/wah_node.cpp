#include "hep/engine/nodes/wah_node.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr float kWetGain = 2.0f; // +6 dB at resonance, normalised band-pass otherwise

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = WahNode::kTypeId;
    d.name = "Wah";
    d.category = "filter";
    d.description = "Wah: pedal, auto (envelope) or LFO sweep";
    d.numInputs = 1;
    d.numOutputs = 1;
    d.params = {
        enumParam("mode", "Mode", {"Pedal", "Auto", "LFO"}, WahNode::kPedal),
        continuousParam("position", "Position", "%", 0.0, 100.0, 50.0, kSmoothingMs).withDecimals(0)
            .withDescription("Pedal position: map it to an expression pedal"),
        continuousParam("freq_min", "Freq min", "Hz", 200.0, 1000.0, 350.0, 0.0)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withDescription("Heel down"),
        continuousParam("freq_max", "Freq max", "Hz", 1000.0, 5000.0, 2200.0, 0.0)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withDescription("Toe down"),
        continuousParam("q", "Q", "", 1.0, 12.0, 4.2, 0.0).withTaper(ParamTaper::Logarithmic).withDecimals(1)
            .withDescription("Resonance"),
        continuousParam("sensitivity", "Sens", "%", 0.0, 100.0, 60.0, 0.0).withDecimals(0).withGroup("Auto")
            .withDescription("How far the envelope opens the filter"),
        continuousParam("attack", "Attack", "ms", 1.0, 200.0, 12.0, 0.0).withTaper(ParamTaper::Logarithmic)
            .withDecimals(0).withGroup("Auto"),
        continuousParam("release", "Release", "ms", 20.0, 2000.0, 180.0, 0.0).withTaper(ParamTaper::Logarithmic)
            .withDecimals(0).withGroup("Auto"),
        continuousParam("rate", "Rate", "Hz", 0.05, 10.0, 1.0, 0.0).withTaper(ParamTaper::Logarithmic)
            .withDecimals(2).withGroup("LFO"),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 100.0, kSmoothingMs).withDecimals(0),
    };
    d.meters = {{"position", "Pos", "%", MeterKind::Value, 0.0, 100.0}};
    return d;
}

float timeCoef(double sampleRate, double ms) noexcept {
    return static_cast<float>(std::exp(-1.0 / (sampleRate * ms * 0.001)));
}

} // namespace

WahNode::WahNode() : descriptor_(makeDescriptor()) {}

std::unique_ptr<Node> WahNode::create(const NodeConfig&) { return std::make_unique<WahNode>(); }

void WahNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    position_.prepare(spec.sampleRate, kSmoothingMs);
    mix_.prepare(spec.sampleRate, kSmoothingMs);
    lfo_.setRate(sampleRate_, rateHz_);
    updateTimes();
}

void WahNode::reset() noexcept {
    position_.snapTo(position_.target());
    mix_.snapTo(mix_.target());
    envelope_ = 0.0f;
    lfo_.reset();
    filter_.reset();
    control_.reset();
    lastSweep_ = static_cast<float>(position_.current());
    filter_.setCoeffs(sampleRate_, freqMin_ * std::pow(freqMax_ / freqMin_, lastSweep_), q_);
}

void WahNode::updateTimes() noexcept {
    attackCoef_ = timeCoef(sampleRate_, attackMs_);
    releaseCoef_ = timeCoef(sampleRate_, releaseMs_);
}

void WahNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kMode: mode_ = static_cast<Mode>(std::clamp<long>(std::lround(value), 0, 2)); break;
    case kPosition: position_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kFreqMin: freqMin_ = std::clamp(value, 200.0, 1000.0); break;
    case kFreqMax: freqMax_ = std::clamp(value, 1000.0, 5000.0); break;
    case kQ: q_ = std::clamp(value, 1.0, 12.0); break;
    case kSensitivity: sensGain_ = static_cast<float>(std::pow(10.0, std::clamp(value, 0.0, 100.0) * 0.02)); break; // up to +40 dB
    case kAttack: attackMs_ = std::clamp(value, 1.0, 200.0); updateTimes(); break;
    case kRelease: releaseMs_ = std::clamp(value, 20.0, 2000.0); updateTimes(); break;
    case kRate: rateHz_ = std::clamp(value, 0.05, 10.0); lfo_.setRate(sampleRate_, rateHz_); break;
    case kMix: mix_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    default: break;
    }
}

float WahNode::sweep(float x) noexcept {
    const float mag = std::fabs(x);
    envelope_ = mag + (mag > envelope_ ? attackCoef_ : releaseCoef_) * (envelope_ - mag);
    const float pedal = static_cast<float>(position_.next());
    const float lfo = 0.5f + 0.5f * lfo_.next(dsp::LfoShape::Sine);
    switch (mode_) {
    case kAuto: return std::min(1.0f, envelope_ * sensGain_);
    case kLfo: return lfo;
    case kPedal: break;
    }
    return pedal;
}

void WahNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    const auto norm = static_cast<float>(static_cast<double>(kWetGain) / q_);
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const float s = sweep(x[i]);
        if (control_.tick()) {
            lastSweep_ = s;
            filter_.setCoeffs(sampleRate_, freqMin_ * std::pow(freqMax_ / freqMin_, static_cast<double>(s)), q_);
        }
        const float wet = filter_.process(x[i]).band * norm;
        const auto m = static_cast<float>(mix_.next());
        y[i] = x[i] + m * (wet - x[i]);
    }
    setMeter(0, lastSweep_ * 100.0f);
}

} // namespace hep::nodes
