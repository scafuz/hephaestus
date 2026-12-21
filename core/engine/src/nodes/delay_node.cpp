#include "hep/engine/nodes/delay_node.hpp"
#include "hep/engine/node_registry.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kTimeGlideMs = 120.0;
constexpr double kMaxFeedback = 0.95;
constexpr double kTailFloorDb = -60.0;

NodeDescriptor makeDescriptor(std::uint32_t inputs) {
    NodeDescriptor d;
    d.typeId = DelayNode::kTypeId;
    d.name = "Delay";
    d.category = "delay";
    d.description = "Stereo delay with damped repeats";
    d.numInputs = inputs; // 2: stereo in, the dry path keeps the image
    d.numOutputs = 2;
    d.maxChannels = 2;
    if (inputs == 2) d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = {
        continuousParam("time_ms", "Time", "ms", 20.0, DelayNode::kMaxTimeMs, 380.0, kTimeGlideMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0),
        continuousParam("feedback", "Feedback", "%", 0.0, 95.0, 35.0, kSmoothingMs).withDecimals(0),
        continuousParam("tone", "Tone", "Hz", 800.0, 12000.0, 3500.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withDescription("Each repeat is darker"),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 30.0, kSmoothingMs).withDecimals(0),
        boolParam("ping_pong", "Ping-pong", false, 0.0).withGroup("Stereo"),
    };
    return d;
}

} // namespace

DelayNode::DelayNode(std::uint32_t inputs) : descriptor_(makeDescriptor(inputs)), inputs_(inputs) {}

std::unique_ptr<Node> DelayNode::create(const NodeConfig& config) {
    return std::make_unique<DelayNode>(configUint(config, "channels", 1, 1, 2));
}

void DelayNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    const auto maxSamples = static_cast<std::uint32_t>(std::ceil(kMaxTimeMs * 0.001 * spec.sampleRate)) + 4;
    left_.prepare(maxSamples);
    right_.prepare(maxSamples);
    timeSamples_.prepare(spec.sampleRate, kTimeGlideMs);
    feedback_.prepare(spec.sampleRate, kSmoothingMs);
    mix_.prepare(spec.sampleRate, kSmoothingMs);
    dampL_.setCutoff(spec.sampleRate, toneHz_);
    dampR_.setCutoff(spec.sampleRate, toneHz_);
}

void DelayNode::reset() noexcept {
    left_.reset();
    right_.reset();
    dampL_.reset();
    dampR_.reset();
    timeSamples_.snapTo(timeSamples_.target());
    feedback_.snapTo(feedback_.target());
    mix_.snapTo(mix_.target());
}

void DelayNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kTimeMs: timeSamples_.setTarget(std::clamp(value, 20.0, kMaxTimeMs) * 0.001 * sampleRate_); break;
    case kFeedback: feedback_.setTarget(std::clamp(value * 0.01, 0.0, kMaxFeedback)); break;
    case kTone:
        toneHz_ = std::clamp(value, 800.0, 12000.0);
        dampL_.setCutoff(sampleRate_, toneHz_);
        dampR_.setCutoff(sampleRate_, toneHz_);
        break;
    case kMix: mix_.setTarget(std::clamp(value * 0.01, 0.0, 1.0)); break;
    case kPingPong: pingPong_ = value >= 0.5; break;
    default: break;
    }
}

void DelayNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* inL = in.channels[0];
    const float* inR = in.channels[inputs_ == 2 ? 1 : 0];
    float* outL = out.channels[0];
    float* outR = out.channels[1];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const double t = timeSamples_.next() - 1.0; // read(0) is already one sample old
        const auto fb = static_cast<float>(feedback_.next());
        const auto wet = static_cast<float>(mix_.next());
        const float l = left_.readFractional(t);
        const float r = right_.readFractional(t);
        const float fbL = dampL_.process(l) * fb;
        const float fbR = dampR_.process(r) * fb;
        const float xl = inL[i];
        const float xr = inR[i];
        if (pingPong_) {
            left_.write(0.5f * (xl + xr) + fbR); // input enters left, repeats bounce L→R→L
            right_.write(fbL);
        } else {
            left_.write(xl + fbL);
            right_.write(xr + fbR);
        }
        outL[i] = xl * (1.0f - wet) + l * wet;
        outR[i] = xr * (1.0f - wet) + r * wet;
    }
}

std::uint32_t DelayNode::tailSamples() const noexcept {
    const double fb = feedback_.target();
    const double repeats = fb > 0.0 ? kTailFloorDb / (20.0 * std::log10(fb)) : 1.0;
    return static_cast<std::uint32_t>(std::min(repeats + 1.0, 200.0) * timeSamples_.target());
}

} // namespace hep::nodes
