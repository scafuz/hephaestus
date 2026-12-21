#include "hep/engine/nodes/chorus_node.hpp"
#include "hep/engine/node_registry.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 30.0;
constexpr double kMaxDepthMs = 5.0; // depth 100 % = ±5 ms

NodeDescriptor makeDescriptor(std::uint32_t inputs) {
    NodeDescriptor d;
    d.typeId = ChorusNode::kTypeId;
    d.name = "Chorus";
    d.category = "modulation";
    d.description = "Stereo chorus, two modulated voices";
    d.numInputs = inputs; // 2: stereo in, the dry path keeps the image
    d.numOutputs = 2;
    d.maxChannels = 2;
    if (inputs == 2) d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = {
        continuousParam("rate", "Rate", "Hz", 0.05, 8.0, 0.8, 0.0).withTaper(ParamTaper::Logarithmic).withDecimals(2),
        continuousParam("depth", "Depth", "%", 0.0, 100.0, 45.0, kSmoothingMs).withDecimals(0),
        continuousParam("delay", "Delay", "ms", 1.0, 20.0, 7.0, kSmoothingMs).withDecimals(1)
            .withDescription("Centre of the modulated delay"),
        continuousParam("spread", "Spread", "%", 0.0, 100.0, 80.0, 0.0).withDecimals(0)
            .withDescription("Stereo width: phase offset between the voices"),
        continuousParam("feedback", "Feedback", "%", 0.0, 90.0, 0.0, kSmoothingMs).withDecimals(0).withGroup("Advanced"),
        continuousParam("tone", "Tone", "Hz", 1000.0, 16000.0, 6000.0, 0.0).withTaper(ParamTaper::Logarithmic)
            .withDecimals(0).withGroup("Advanced").withDescription("Low-pass on the wet voices"),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 35.0, kSmoothingMs).withDecimals(0)
            .withDescription("100 % = vibrato"),
        enumParam("shape", "Shape", {"Sine", "Triangle"}, 0).withGroup("Advanced"),
    };
    return d;
}

} // namespace

ChorusNode::ChorusNode(std::uint32_t inputs) : descriptor_(makeDescriptor(inputs)), inputs_(inputs) {}

std::unique_ptr<Node> ChorusNode::create(const NodeConfig& config) {
    return std::make_unique<ChorusNode>(configUint(config, "channels", 1, 1, 2));
}

void ChorusNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    const auto maxSamples = static_cast<std::uint32_t>(std::ceil((kMaxDelayMs + kMaxDepthMs) * 0.001 * sampleRate_)) + 4;
    for (int c = 0; c < 2; ++c) {
        line_[c].prepare(maxSamples);
        tone_[c].setCutoff(sampleRate_, toneHz_);
    }
    for (auto* s : {&delayMs_, &depthMs_, &feedback_, &mix_}) s->prepare(sampleRate_, kSmoothingMs);
    lfo_.setRate(sampleRate_, rateHz_);
}

void ChorusNode::reset() noexcept {
    for (auto* s : {&delayMs_, &depthMs_, &feedback_, &mix_}) s->snapTo(s->target());
    for (int c = 0; c < 2; ++c) {
        line_[c].reset();
        tone_[c].reset();
        fb_[c] = 0.0f;
    }
    lfo_.reset();
}

void ChorusNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kRate: rateHz_ = std::clamp(value, 0.05, 8.0); lfo_.setRate(sampleRate_, rateHz_); break;
    case kDepth: depthMs_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01 * kMaxDepthMs); break;
    case kDelay: delayMs_.setTarget(std::clamp(value, 1.0, 20.0)); break;
    case kSpread: spread_ = std::clamp(value, 0.0, 100.0) * 0.005; break;
    case kFeedback: feedback_.setTarget(std::clamp(value, 0.0, 90.0) * 0.01); break;
    case kTone:
        toneHz_ = std::clamp(value, 1000.0, 16000.0);
        for (auto& t : tone_) t.setCutoff(sampleRate_, toneHz_);
        break;
    case kMix: mix_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kShape: shape_ = std::lround(value) == 1 ? dsp::LfoShape::Triangle : dsp::LfoShape::Sine; break;
    default: break;
    }
}

void ChorusNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* xs[2] = {in.channels[0], in.channels[inputs_ == 2 ? 1 : 0]};
    const double msToSamples = sampleRate_ * 0.001;
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const double centre = delayMs_.next();
        const double depth = std::min(depthMs_.next(), centre - 0.5); // never reads ahead of the write head
        const auto fb = static_cast<float>(feedback_.next());
        const auto mix = static_cast<float>(mix_.next());
        const double phase = lfo_.phase();
        lfo_.advance();
        for (int c = 0; c < 2; ++c) {
            const auto mod = static_cast<double>(dsp::Lfo::at(shape_, phase + (c == 0 ? 0.0 : spread_)));
            const float wet = tone_[c].process(line_[c].readFractional((centre + depth * mod) * msToSamples - 1.0));
            const float x = xs[c][i];
            line_[c].write(x + fb * wet);
            out.channels[c][i] = x + mix * (wet - x);
        }
    }
}

std::uint32_t ChorusNode::tailSamples() const noexcept {
    // Feedback loop of `delay` decays by |fb| per pass: −60 dB after ln(1000)/−ln|fb| passes.
    const double fb = std::clamp(std::abs(feedback_.target()), 0.0, 0.99);
    const double passes = fb < 0.001 ? 1.0 : std::log(1000.0) / -std::log(fb);
    const double seconds = (passes + 1.0) * delayMs_.target() * 0.001 + kTailMarginS;
    return static_cast<std::uint32_t>(sampleRate_ * seconds);
}

} // namespace hep::nodes
