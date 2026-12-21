#include "hep/engine/nodes/reverb_node.hpp"
#include "hep/engine/node_registry.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 30.0;
constexpr double kReferenceRate = 44100.0;
constexpr std::array<std::uint32_t, ReverbNode::kCombs> kCombTuning{1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
constexpr std::array<std::uint32_t, ReverbNode::kAllpasses> kAllpassTuning{556, 441, 341, 225};
constexpr std::uint32_t kStereoSpread = 23;
constexpr float kAllpassGain = 0.5f;
constexpr float kInputGain = 0.015f; // 8 combs summed with high feedback: keep unity-ish loudness
constexpr double kMaxPreDelayMs = 200.0;

NodeDescriptor makeDescriptor(std::uint32_t inputs) {
    NodeDescriptor d;
    d.typeId = ReverbNode::kTypeId;
    d.name = "Reverb";
    d.category = "reverb";
    d.description = "Stereo room/hall reverb";
    d.numInputs = inputs; // 2: stereo in, the dry path keeps the image
    d.numOutputs = 2;
    d.maxChannels = 2;
    if (inputs == 2) d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = {
        continuousParam("decay", "Decay", "%", 0.0, 100.0, 60.0, kSmoothingMs).withDecimals(0)
            .withDescription("Room size: longer tail"),
        continuousParam("damping", "Damping", "%", 0.0, 100.0, 45.0, kSmoothingMs).withDecimals(0)
            .withDescription("High frequencies die faster"),
        continuousParam("predelay_ms", "Pre-delay", "ms", 0.0, kMaxPreDelayMs, 15.0, kSmoothingMs).withDecimals(0),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 25.0, kSmoothingMs).withDecimals(0),
        continuousParam("width", "Width", "%", 0.0, 100.0, 100.0, kSmoothingMs).withDecimals(0).withGroup("Stereo"),
    };
    return d;
}

std::uint32_t scaled(std::uint32_t samples44k, double sampleRate) {
    return std::max<std::uint32_t>(1, static_cast<std::uint32_t>(std::lround(samples44k * sampleRate / kReferenceRate)));
}

} // namespace

ReverbNode::ReverbNode(std::uint32_t inputs) : descriptor_(makeDescriptor(inputs)), inputs_(inputs) {}

std::unique_ptr<Node> ReverbNode::create(const NodeConfig& config) {
    return std::make_unique<ReverbNode>(configUint(config, "channels", 1, 1, 2));
}

void ReverbNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (std::size_t s = 0; s < sides_.size(); ++s) {
        const std::uint32_t spread = s == 0 ? 0 : kStereoSpread;
        for (std::size_t i = 0; i < kCombs; ++i) {
            auto& c = sides_[s].combs[i];
            c.length = scaled(kCombTuning[i] + spread, spec.sampleRate);
            c.line.prepare(c.length);
        }
        for (std::size_t i = 0; i < kAllpasses; ++i) {
            auto& a = sides_[s].allpasses[i];
            a.length = scaled(kAllpassTuning[i] + spread, spec.sampleRate);
            a.line.prepare(a.length);
        }
    }
    preDelay_.prepare(static_cast<std::uint32_t>(std::ceil(kMaxPreDelayMs * 0.001 * spec.sampleRate)) + 2);
    for (auto* s : {&preDelaySamples_, &feedback_, &damp_, &mix_, &width_}) s->prepare(spec.sampleRate, kSmoothingMs);
}

void ReverbNode::reset() noexcept {
    for (auto& side : sides_) {
        for (auto& c : side.combs) {
            c.line.reset();
            c.store = 0.0f;
        }
        for (auto& a : side.allpasses) a.line.reset();
    }
    preDelay_.reset();
    for (auto* s : {&preDelaySamples_, &feedback_, &damp_, &mix_, &width_}) s->snapTo(s->target());
}

void ReverbNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    const double unit = std::clamp(value * 0.01, 0.0, 1.0);
    switch (paramIndex) {
    case kDecay: feedback_.setTarget(0.7 + 0.28 * unit); break; // Freeverb room size range
    case kDamping: damp_.setTarget(0.4 * unit); break;
    case kPreDelayMs: preDelaySamples_.setTarget(std::clamp(value, 0.0, kMaxPreDelayMs) * 0.001 * sampleRate_); break;
    case kMix: mix_.setTarget(unit); break;
    case kWidth: width_.setTarget(unit); break;
    default: break;
    }
}

float ReverbNode::runSide(Side& side, float input, float feedback, float damp) noexcept {
    float acc = 0.0f;
    for (auto& c : side.combs) {
        const float y = c.line.read(c.length - 1);
        c.store = y * (1.0f - damp) + c.store * damp; // one-pole low-pass in the loop
        c.line.write(input + c.store * feedback);
        acc += y;
    }
    for (auto& a : side.allpasses) {
        const float buffered = a.line.read(a.length - 1);
        a.line.write(acc + buffered * kAllpassGain);
        acc = buffered - acc;
    }
    return acc;
}

void ReverbNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* inL = in.channels[0];
    const float* inR = in.channels[inputs_ == 2 ? 1 : 0];
    float* outL = out.channels[0];
    float* outR = out.channels[1];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        preDelay_.write(0.5f * (inL[i] + inR[i]));
        const float pre = preDelay_.readFractional(preDelaySamples_.next()) * kInputGain;
        const auto fb = static_cast<float>(feedback_.next());
        const auto damp = static_cast<float>(damp_.next());
        const float l = runSide(sides_[0], pre, fb, damp);
        const float r = runSide(sides_[1], pre, fb, damp);
        const auto w = static_cast<float>(width_.next());
        const float wet1 = 0.5f * (1.0f + w);
        const float wet2 = 0.5f * (1.0f - w);
        const auto wet = static_cast<float>(mix_.next());
        outL[i] = inL[i] * (1.0f - wet) + wet * (l * wet1 + r * wet2);
        outR[i] = inR[i] * (1.0f - wet) + wet * (r * wet1 + l * wet2);
    }
}

std::uint32_t ReverbNode::tailSamples() const noexcept {
    // Longest comb, decaying by `feedback` per pass, to −60 dB.
    const double fb = std::max(feedback_.target(), 0.5);
    const double passes = -3.0 / std::log10(fb);
    return static_cast<std::uint32_t>(passes * sides_[1].combs.back().length) +
           static_cast<std::uint32_t>(kMaxPreDelayMs * 0.001 * sampleRate_);
}

} // namespace hep::nodes
