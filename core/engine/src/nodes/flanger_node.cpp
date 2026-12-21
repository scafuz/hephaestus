#include "hep/engine/nodes/flanger_node.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 30.0;
constexpr double kMinDelayMs = 0.05;
constexpr double kMaxDelayMs = 10.0;

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = FlangerNode::kTypeId;
    d.name = "Flanger";
    d.category = "modulation";
    d.description = "Stereo flanger with positive or negative feedback";
    d.numInputs = 2;
    d.numOutputs = 2;
    d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = {
        continuousParam("rate", "Rate", "Hz", 0.02, 5.0, 0.3, 0.0).withTaper(ParamTaper::Logarithmic).withDecimals(2),
        continuousParam("depth", "Depth", "%", 0.0, 100.0, 70.0, kSmoothingMs).withDecimals(0),
        continuousParam("manual", "Manual", "ms", 0.2, 5.0, 1.8, kSmoothingMs).withTaper(ParamTaper::Logarithmic)
            .withDecimals(2).withDescription("Delay at the centre of the sweep"),
        continuousParam("feedback", "Feedback", "%", -95.0, 95.0, 55.0, kSmoothingMs).withDecimals(0)
            .withDescription("Negative values give the hollow, inverted comb"),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 50.0, kSmoothingMs).withDecimals(0),
        continuousParam("stereo", "Stereo", "°", 0.0, 180.0, 90.0, 0.0).withDecimals(0).withGroup("Advanced")
            .withDescription("LFO phase offset of the right channel"),
    };
    return d;
}

} // namespace

FlangerNode::FlangerNode() : descriptor_(makeDescriptor()) {}

std::unique_ptr<Node> FlangerNode::create(const NodeConfig&) { return std::make_unique<FlangerNode>(); }

void FlangerNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (auto& l : line_) l.prepare(static_cast<std::uint32_t>(std::ceil(kMaxDelayMs * 0.001 * sampleRate_)) + 4);
    for (auto* s : {&manualMs_, &depth_, &feedback_, &mix_}) s->prepare(sampleRate_, kSmoothingMs);
    lfo_.setRate(sampleRate_, rateHz_);
    polarityCoef_ = static_cast<float>(1.0 - std::exp(-1.0 / (kPolarityMs * 0.001 * sampleRate_)));
}

void FlangerNode::reset() noexcept {
    for (auto* s : {&manualMs_, &depth_, &feedback_, &mix_}) s->snapTo(s->target());
    for (int c = 0; c < 2; ++c) {
        line_[c].reset();
        fb_[c] = 0.0f;
    }
    lfo_.reset();
    polarity_ = feedback_.target() < 0.0 ? -1.0f : 1.0f;
}

void FlangerNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kRate: rateHz_ = std::clamp(value, 0.02, 5.0); lfo_.setRate(sampleRate_, rateHz_); break;
    case kDepth: depth_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kManual: manualMs_.setTarget(std::clamp(value, 0.2, 5.0)); break;
    case kFeedback: feedback_.setTarget(std::clamp(value, -95.0, 95.0) * 0.01); break;
    case kMix: mix_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kStereo: stereo_ = std::clamp(value, 0.0, 180.0) / 360.0; break;
    default: break;
    }
}

void FlangerNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const double msToSamples = sampleRate_ * 0.001;
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const double manual = manualMs_.next();
        const double depth = depth_.next();
        const auto fb = static_cast<float>(feedback_.next());
        const auto mix = static_cast<float>(mix_.next());
        const double phase = lfo_.phase();
        lfo_.advance();
        // The wet voice flips with the sign of the feedback; glide the flip so
        // sweeping feedback through zero does not click.
        polarity_ += polarityCoef_ * ((fb < 0.0f ? -1.0f : 1.0f) - polarity_);
        for (int c = 0; c < 2; ++c) {
            // Exponential sweep: from manual/(1+3·depth) up to manual·(1+3·depth).
            const auto mod = static_cast<double>(dsp::Lfo::at(dsp::LfoShape::Triangle, phase + (c == 0 ? 0.0 : stereo_)));
            const double ms = std::clamp(manual * std::pow(1.0 + 3.0 * depth, mod), kMinDelayMs, kMaxDelayMs);
            const float x = in.channels[c][i];
            const float wet = line_[c].readFractional(ms * msToSamples - 1.0); // read before write: read(0) is 1 sample old
            line_[c].write(x + fb * wet);
            // Negative feedback also inverts the wet voice: notches move to the
            // odd harmonics of the delay, the classic "negative" flange.
            const float voice = polarity_ * wet;
            out.channels[c][i] = x + mix * (voice - x);
        }
    }
}

} // namespace hep::nodes
