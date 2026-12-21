#include "hep/engine/nodes/rotary_node.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kCrossoverHz = 800.0;
constexpr double kHornBaseMs = 2.0;   // mean horn path delay
constexpr double kHornSwingMs = 0.35; // Doppler: ± path difference
constexpr float kHornAm = 0.45f;      // horn louder facing the mic
constexpr float kDrumAm = 0.25f;
constexpr double kDrumInertia = 3.0;  // the drum is heavier
constexpr double kTwoPi = 6.283185307179586;

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = RotaryNode::kTypeId;
    d.name = "Rotary";
    d.category = "modulation";
    d.description = "Rotating speaker: horn and drum, two speeds";
    d.numInputs = 1;
    d.numOutputs = 2;
    d.outputNames = {"L", "R"};
    d.params = {
        enumParam("speed", "Speed", {"Slow", "Fast", "Brake"}, RotaryNode::kSlow)
            .withDescription("Map to a footswitch (CC toggle)"),
        continuousParam("horn_slow", "Horn slow", "Hz", 0.3, 2.0, 0.8, 0.0).withDecimals(2).withGroup("Rotors"),
        continuousParam("horn_fast", "Horn fast", "Hz", 3.0, 9.0, 6.6, 0.0).withDecimals(2).withGroup("Rotors"),
        continuousParam("drum_slow", "Drum slow", "Hz", 0.2, 2.0, 0.7, 0.0).withDecimals(2).withGroup("Rotors"),
        continuousParam("drum_fast", "Drum fast", "Hz", 3.0, 8.0, 5.8, 0.0).withDecimals(2).withGroup("Rotors"),
        continuousParam("accel", "Accel", "s", 0.2, 5.0, 1.2, 0.0).withTaper(ParamTaper::Logarithmic).withDecimals(2)
            .withDescription("Horn speed-change time; the drum takes 3× longer"),
        continuousParam("drive", "Drive", "%", 0.0, 100.0, 20.0, 0.0).withDecimals(0),
        continuousParam("balance", "Balance", "%", -100.0, 100.0, 0.0, kSmoothingMs).withDecimals(0)
            .withDescription("−100 drum only, +100 horn only"),
        continuousParam("width", "Width", "°", 0.0, 180.0, 90.0, 0.0).withDecimals(0).withGroup("Advanced")
            .withDescription("Angle between the two mics"),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 100.0, kSmoothingMs).withDecimals(0).withGroup("Advanced"),
    };
    d.meters = {{"horn", "Horn", "Hz", MeterKind::Value, 0.0, 10.0}, {"drum", "Drum", "Hz", MeterKind::Value, 0.0, 10.0}};
    return d;
}

} // namespace

RotaryNode::RotaryNode() : descriptor_(makeDescriptor()) {}

std::unique_ptr<Node> RotaryNode::create(const NodeConfig&) { return std::make_unique<RotaryNode>(); }

void RotaryNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    lowpass_.setCoeffs(dsp::rbj::lowpass(sampleRate_, kCrossoverHz));
    highpass_.setCoeffs(dsp::rbj::highpass(sampleRate_, kCrossoverHz));
    hornLine_.prepare(static_cast<std::uint32_t>(std::ceil((kHornBaseMs + kHornSwingMs) * 0.001 * sampleRate_)) + 4);
    for (auto* s : {&hornLevel_, &drumLevel_, &mix_}) s->prepare(sampleRate_, kSmoothingMs);
    updateInertia();
}

void RotaryNode::reset() noexcept {
    for (auto* s : {&hornLevel_, &drumLevel_, &mix_}) s->snapTo(s->target());
    lowpass_.reset();
    highpass_.reset();
    hornLine_.reset();
    horn_.hz = target(true); // start at the selected speed, no spin-up on load
    drum_.hz = target(false);
    horn_.phase = 0.0;
    drum_.phase = 0.3;
}

double RotaryNode::target(bool horn) const noexcept {
    if (speed_ == kBrake) return 0.0;
    if (horn) return speed_ == kFast ? hornFast_ : hornSlow_;
    return speed_ == kFast ? drumFast_ : drumSlow_;
}

void RotaryNode::updateInertia() noexcept {
    horn_.coef = 1.0 - std::exp(-1.0 / (sampleRate_ * accelS_));
    drum_.coef = 1.0 - std::exp(-1.0 / (sampleRate_ * accelS_ * kDrumInertia));
}

void RotaryNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    const ParamDescriptor& p = descriptor_.params[std::min<std::size_t>(paramIndex, descriptor_.params.size() - 1)];
    const double v = std::clamp(value, p.minValue, p.maxValue);
    switch (paramIndex) {
    case kSpeed: speed_ = static_cast<Speed>(std::lround(v)); break;
    case kHornSlow: hornSlow_ = v; break;
    case kHornFast: hornFast_ = v; break;
    case kDrumSlow: drumSlow_ = v; break;
    case kDrumFast: drumFast_ = v; break;
    case kAccel: accelS_ = v; updateInertia(); break;
    case kDrive:
        driveGain_ = static_cast<float>(1.0 + v * 0.05); // up to ×6
        driveNorm_ = 1.0f / std::tanh(driveGain_);
        break;
    case kBalance: {
        const double b = v * 0.01; // equal at 0, each side fades the other
        hornLevel_.setTarget(std::min(1.0, 1.0 + b));
        drumLevel_.setTarget(std::min(1.0, 1.0 - b));
        break;
    }
    case kWidth: width_ = v / 360.0; break;
    case kMix: mix_.setTarget(v * 0.01); break;
    default: break;
    }
}

void RotaryNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    const double msToSamples = sampleRate_ * 0.001;
    const double hornTarget = target(true);
    const double drumTarget = target(false);
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        horn_.hz += horn_.coef * (hornTarget - horn_.hz);
        drum_.hz += drum_.coef * (drumTarget - drum_.hz);
        horn_.phase += horn_.hz / sampleRate_;
        drum_.phase += drum_.hz / sampleRate_;
        horn_.phase -= std::floor(horn_.phase);
        drum_.phase -= std::floor(drum_.phase);

        const float driven = driveGain_ > 1.0f ? std::tanh(x[i] * driveGain_) * driveNorm_ : x[i];
        const float low = lowpass_.process(driven);
        hornLine_.write(-highpass_.process(driven)); // Butterworth LP + inverted HP sums flat in magnitude
        const auto hl = static_cast<float>(hornLevel_.next());
        const auto dl = static_cast<float>(drumLevel_.next());
        const auto mix = static_cast<float>(mix_.next());
        for (int c = 0; c < 2; ++c) {
            const double mic = c == 0 ? 0.0 : width_;
            const double ha = kTwoPi * (horn_.phase + mic);
            const double da = kTwoPi * (drum_.phase + mic);
            const float hornSig = hornLine_.readFractional((kHornBaseMs + kHornSwingMs * std::sin(ha)) * msToSamples - 1.0);
            const float hornAm = 1.0f - kHornAm * static_cast<float>(0.5 - 0.5 * std::cos(ha));
            const float drumAm = 1.0f - kDrumAm * static_cast<float>(0.5 - 0.5 * std::cos(da));
            const float wet = hl * hornSig * hornAm + dl * low * drumAm;
            out.channels[c][i] = x[i] + mix * (wet - x[i]);
        }
    }
    setMeter(0, static_cast<float>(horn_.hz));
    setMeter(1, static_cast<float>(drum_.hz));
}

} // namespace hep::nodes
