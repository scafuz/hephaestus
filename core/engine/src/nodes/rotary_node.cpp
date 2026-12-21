#include "hep/engine/nodes/rotary_node.hpp"
#include "hep/engine/node_registry.hpp"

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
constexpr double kMaxDistanceScale = 1.3; // AM and Doppler at 10 cm (1.0 at 40 cm, 0.4 at 100 cm)

// Mic distance (0..1 over 10..100 cm) → modulation depth scale and width scale.
double modulationScale(double d01) { return kMaxDistanceScale - 0.9 * d01; }
double widthScale(double d01) { return 0.7 + 0.9 * d01; }

NodeDescriptor makeDescriptor(std::uint32_t inputs) {
    NodeDescriptor d;
    d.typeId = RotaryNode::kTypeId;
    d.name = "Rotary";
    d.category = "modulation";
    d.version = 2; // + model, mic_distance
    d.description = "Rotating speaker: horn and drum, two speeds, open or closed cabinet";
    d.numInputs = inputs; // 2: stereo in, the dry path keeps the image
    d.numOutputs = 2;
    d.maxChannels = 2;
    if (inputs == 2) d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = {
        enumParam("model", "Model", {"Open", "Closed"}, RotaryNode::kOpen)
            .withDescription("Closed: louvres shut, darker and narrower, less room"),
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
        continuousParam("mic_distance", "Mic distance", "cm", 10.0, 100.0, 40.0, kSmoothingMs).withDecimals(0)
            .withDescription("Farther: less tremolo and Doppler, wider image"),
    };
    d.meters = {{"horn", "Horn", "Hz", MeterKind::Value, 0.0, 10.0}, {"drum", "Drum", "Hz", MeterKind::Value, 0.0, 10.0}};
    return d;
}

} // namespace

RotaryNode::RotaryNode(std::uint32_t inputs) : descriptor_(makeDescriptor(inputs)), inputs_(inputs) {}

std::unique_ptr<Node> RotaryNode::create(const NodeConfig& config) {
    return std::make_unique<RotaryNode>(configUint(config, "channels", 1, 1, 2));
}

void RotaryNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    lowpass_.setCoeffs(dsp::rbj::lowpass(sampleRate_, kCrossoverHz));
    highpass_.setCoeffs(dsp::rbj::highpass(sampleRate_, kCrossoverHz));
    hornLine_.prepare(
        static_cast<std::uint32_t>(std::ceil((kHornBaseMs + kHornSwingMs * kMaxDistanceScale) * 0.001 * sampleRate_)) + 4);
    room_.prepare(static_cast<std::uint32_t>(std::ceil(kRoomMs[1] * 0.001 * sampleRate_)) + 4);
    for (auto* s : {&hornLevel_, &drumLevel_, &mix_, &distance_}) s->prepare(sampleRate_, kSmoothingMs);
    for (auto& t : closedTone_) t.setCutoff(sampleRate_, kClosedToneHz);
    model_.prepare(sampleRate_);
    model_.snap(model_.target());
    updateInertia();
}

void RotaryNode::reset() noexcept {
    for (auto* s : {&hornLevel_, &drumLevel_, &mix_, &distance_}) s->snapTo(s->target());
    model_.snap(model_.target());
    clearModel();
    lowpass_.reset();
    highpass_.reset();
    hornLine_.reset();
    room_.reset();
    horn_.hz = target(true); // start at the selected speed, no spin-up on load
    drum_.hz = target(false);
    horn_.phase = 0.0;
    drum_.phase = 0.3;
}

void RotaryNode::clearModel() noexcept {
    for (auto& t : closedTone_) t.reset();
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
    case kModel: model_.request(static_cast<std::uint32_t>(std::lround(v))); break;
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
    case kMicDistance: distance_.setTarget((v - 10.0) / 90.0); break;
    default: break;
    }
}

// Horn and drum as heard by the two mics, `micOffset` cycles apart.
void RotaryNode::rotorWet(double micOffset, double swingMs, float amScale, float low, float hl, float dl,
                          float wet[2]) const noexcept {
    const double msToSamples = sampleRate_ * 0.001;
    for (int c = 0; c < 2; ++c) {
        const double mic = c == 0 ? 0.0 : micOffset;
        const double ha = kTwoPi * (horn_.phase + mic);
        const double da = kTwoPi * (drum_.phase + mic);
        const float hornSig = hornLine_.readFractional((kHornBaseMs + swingMs * std::sin(ha)) * msToSamples - 1.0);
        const float hornAm = 1.0f - amScale * kHornAm * static_cast<float>(0.5 - 0.5 * std::cos(ha));
        const float drumAm = 1.0f - amScale * kDrumAm * static_cast<float>(0.5 - 0.5 * std::cos(da));
        wet[c] = hl * hornSig * hornAm + dl * low * drumAm;
    }
}

void RotaryNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* xs[2] = {in.channels[0], in.channels[inputs_ == 2 ? 1 : 0]};
    const double hornTarget = target(true);
    const double drumTarget = target(false);
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        bool swapped = false;
        const float fade = model_.next(swapped);
        if (swapped) clearModel();
        const bool closed = model_.current() == kClosed;
        horn_.hz += horn_.coef * (hornTarget - horn_.hz);
        drum_.hz += drum_.coef * (drumTarget - drum_.hz);
        horn_.phase += horn_.hz / sampleRate_;
        drum_.phase += drum_.hz / sampleRate_;
        horn_.phase -= std::floor(horn_.phase);
        drum_.phase -= std::floor(drum_.phase);

        const float mono = 0.5f * (xs[0][i] + xs[1][i]);
        const float driven = driveGain_ > 1.0f ? std::tanh(mono * driveGain_) * driveNorm_ : mono;
        const float low = lowpass_.process(driven);
        hornLine_.write(-highpass_.process(driven)); // Butterworth LP + inverted HP sums flat in magnitude
        const auto hl = static_cast<float>(hornLevel_.next());
        const auto dl = static_cast<float>(drumLevel_.next());
        const auto mix = static_cast<float>(mix_.next());
        const double dist = distance_.next();
        const double micOffset = std::min(0.5, width_ * widthScale(dist) * (closed ? kClosedWidth : 1.0));
        const double modScale = modulationScale(dist);
        float wet[2];
        rotorWet(micOffset, kHornSwingMs * modScale, static_cast<float>(modScale), low, hl, dl, wet);
        const float room = kRoomLevel * static_cast<float>(dist) * (closed ? kClosedRoom : 1.0f);
        const float roomIn = 0.5f * (wet[0] + wet[1]);
        for (int c = 0; c < 2; ++c) wet[c] += room * room_.readFractional(kRoomMs[c] * sampleRate_ * 0.001 - 1.0);
        room_.write(roomIn);
        if (closed) {
            const float l = wet[0], r = wet[1];
            wet[0] = closedTone_[0].process(l + kClosedBleed * (r - l));
            wet[1] = closedTone_[1].process(r + kClosedBleed * (l - r));
        }
        for (int c = 0; c < 2; ++c) {
            const float x = xs[c][i];
            const float y = x + mix * (wet[c] - x);
            out.channels[c][i] = fade < 1.0f ? x + fade * (y - x) : y;
        }
    }
    setMeter(0, static_cast<float>(horn_.hz));
    setMeter(1, static_cast<float>(drum_.hz));
}

} // namespace hep::nodes
