#include "hep/engine/nodes/limiter_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = LimiterNode::kTypeId;
    d.name = "Limiter";
    d.category = "dynamics";
    d.description = "Stereo brickwall limiter, zero latency";
    d.numInputs = 2;
    d.numOutputs = 2;
    d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = {
        continuousParam("ceiling", "Ceiling", "dBFS", -24.0, 0.0, -1.0, 0.0).withStep(0.1)
            .withDescription("No sample goes above this level"),
        continuousParam("input", "Input", "dB", 0.0, 24.0, 0.0, kSmoothingMs).withStep(0.1)
            .withDescription("Gain into the limiter: more input, more limiting"),
        continuousParam("release", "Release", "ms", 10.0, 1000.0, 50.0, 0.0)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withDescription("Recovery time"),
        continuousParam("link", "Link", "%", 0.0, 100.0, 100.0, 0.0).withDecimals(0).withGroup("Advanced")
            .withDescription("100 % limits both channels together, keeping the image"),
    };
    d.meters = {{"gr", "GR", "dB", MeterKind::GainReduction, -30.0, 0.0}};
    return d;
}

} // namespace

LimiterNode::LimiterNode() : descriptor_(makeDescriptor()) {}

std::unique_ptr<Node> LimiterNode::create(const NodeConfig&) { return std::make_unique<LimiterNode>(); }

void LimiterNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    inputGain_.prepare(spec.sampleRate, kSmoothingMs);
    setParam(kRelease, releaseMs_);
}

void LimiterNode::reset() noexcept {
    inputGain_.snapTo(inputGain_.target());
    env_[0] = env_[1] = 1.0f;
    setMeter(0, 0.0f);
}

void LimiterNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kCeiling: ceiling_ = static_cast<float>(dsp::dbToGain(std::clamp(value, -24.0, 0.0))); break;
    case kInput: inputGain_.setTarget(dsp::dbToGain(std::clamp(value, 0.0, 24.0))); break;
    case kRelease:
        releaseMs_ = std::clamp(value, 10.0, 1000.0);
        releaseCoef_ = static_cast<float>(std::exp(-1.0 / (sampleRate_ * releaseMs_ * 0.001)));
        break;
    case kLink: link_ = static_cast<float>(std::clamp(value, 0.0, 100.0) * 0.01); break;
    default: break;
    }
}

void LimiterNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    float lowest = 1.0f;
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const auto g = static_cast<float>(inputGain_.next());
        const float x[2] = {in.channels[0][i] * g, in.channels[1][i] * g};
        const float both = std::max(std::fabs(x[0]), std::fabs(x[1]));
        for (int c = 0; c < 2; ++c) {
            const float level = link_ * both + (1.0f - link_) * std::fabs(x[c]); // ≥ |x[c]|
            const float needed = level > ceiling_ ? ceiling_ / level : 1.0f;
            env_[c] = needed < env_[c] ? needed : needed + releaseCoef_ * (env_[c] - needed);
            out.channels[c][i] = x[c] * env_[c];
            lowest = std::min(lowest, env_[c]);
        }
    }
    setMeter(0, static_cast<float>(dsp::gainToDb(static_cast<double>(lowest))));
}

} // namespace hep::nodes
