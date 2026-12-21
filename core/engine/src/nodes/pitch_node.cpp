#include "hep/engine/nodes/pitch_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kTwoPi = 6.283185307179586;

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = PitchNode::kTypeId;
    d.name = "Pitch";
    d.category = "pitch";
    d.description = "Pitch shifter / octaver";
    d.numInputs = 1;
    d.numOutputs = 1;
    d.params = {
        continuousParam("interval", "Interval", "st", -24.0, 24.0, -12.0, 0.0).withStep(1.0).withDecimals(0)
            .withDescription("Semitones: −12 is one octave down"),
        continuousParam("detune", "Detune", "ct", -50.0, 50.0, 0.0, 0.0).withDecimals(0)
            .withDescription("Fine offset: a few cents makes a doubler"),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 50.0, kSmoothingMs).withDecimals(0),
        continuousParam("level", "Level", "dB", -24.0, 6.0, 0.0, kSmoothingMs).withStep(0.1),
        continuousParam("window", "Window", "ms", 20.0, PitchNode::kMaxWindowMs, 50.0, 0.0).withDecimals(0)
            .withGroup("Advanced").withDescription("Short tracks tighter, long sounds smoother"),
    };
    return d;
}

} // namespace

PitchNode::PitchNode() : descriptor_(makeDescriptor()) {}

std::unique_ptr<Node> PitchNode::create(const NodeConfig&) { return std::make_unique<PitchNode>(); }

void PitchNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    line_.prepare(static_cast<std::uint32_t>(std::ceil(kMaxWindowMs * 0.001 * sampleRate_)) + 4);
    mix_.prepare(sampleRate_, kSmoothingMs);
    level_.prepare(sampleRate_, kSmoothingMs);
    updateRatio();
}

void PitchNode::reset() noexcept {
    mix_.snapTo(mix_.target());
    level_.snapTo(level_.target());
    line_.reset();
    phase_ = 0.0;
}

void PitchNode::updateRatio() noexcept {
    windowSamples_ = windowMs_ * 0.001 * sampleRate_;
    const double ratio = std::exp2((semitones_ + cents_ * 0.01) / 12.0);
    step_ = (1.0 - ratio) / windowSamples_; // delay grows (ratio < 1) or shrinks (ratio > 1)
}

void PitchNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kInterval: semitones_ = std::round(std::clamp(value, -24.0, 24.0)); updateRatio(); break;
    case kDetune: cents_ = std::clamp(value, -50.0, 50.0); updateRatio(); break;
    case kMix: mix_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kLevel: level_.setTarget(dsp::dbToGain(std::clamp(value, -24.0, 6.0))); break;
    case kWindow: windowMs_ = std::clamp(value, 20.0, kMaxWindowMs); updateRatio(); break;
    default: break;
    }
}

void PitchNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        line_.write(x[i]);
        phase_ += step_;
        phase_ -= std::floor(phase_);
        const double other = phase_ + 0.5 - (phase_ >= 0.5 ? 1.0 : 0.0);
        // Each head is silent where it wraps (phase 0), loudest mid-window.
        const auto gainA = static_cast<float>(0.5 - 0.5 * std::cos(kTwoPi * phase_));
        const float a = line_.readFractional(phase_ * windowSamples_);
        const float b = line_.readFractional(other * windowSamples_);
        const float shifted = gainA * a + (1.0f - gainA) * b;
        const auto mix = static_cast<float>(mix_.next());
        y[i] = (x[i] + mix * (shifted - x[i])) * static_cast<float>(level_.next());
    }
}

} // namespace hep::nodes
