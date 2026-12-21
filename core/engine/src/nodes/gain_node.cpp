#include "hep/engine/nodes/gain_node.hpp"
#include "hep/dsp/gain.hpp"

#include <algorithm>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kMinGainDb = -120.0;
constexpr double kMaxGainDb = 24.0;
constexpr std::uint32_t kMaxChannels = 16;

NodeDescriptor makeDescriptor(std::uint32_t channels) {
    NodeDescriptor d;
    d.typeId = GainNode::kTypeId;
    d.name = "Gain";
    d.category = "utility";
    d.description = "Level, mute and polarity, smoothed";
    d.numInputs = channels;
    d.numOutputs = channels;
    d.maxChannels = kMaxChannels;
    d.params = {
        continuousParam("gain_db", "Gain", "dB", kMinGainDb, kMaxGainDb, 0.0, kSmoothingMs)
            .withStep(0.1)
            .withDescription("Output level; -120 dB is silence"),
        boolParam("mute", "Mute", false, kSmoothingMs),
        boolParam("invert", "Polarity invert", false, kSmoothingMs).withGroup("Advanced"),
    };
    return d;
}

} // namespace

GainNode::GainNode(std::uint32_t channels) : descriptor_(makeDescriptor(channels)) {}

std::unique_ptr<Node> GainNode::create(const NodeConfig& config) {
    return std::make_unique<GainNode>(configUint(config, "channels", 1, 1, kMaxChannels));
}

void GainNode::prepare(const PrepareSpec& spec) { gain_.prepare(spec.sampleRate, kSmoothingMs); }

void GainNode::reset() noexcept { gain_.snapTo(gain_.target()); }

void GainNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kGainDb: gainDb_ = std::clamp(value, kMinGainDb, kMaxGainDb); break;
    case kMute: mute_ = value >= 0.5; break;
    case kInvert: invert_ = value >= 0.5; break;
    default: return;
    }
    updateTarget();
}

void GainNode::updateTarget() noexcept {
    const double magnitude = mute_ || gainDb_ <= kMinGainDb ? 0.0 : dsp::dbToGain(gainDb_);
    gain_.setTarget(invert_ ? -magnitude : magnitude);
}

void GainNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const std::uint32_t channels = std::min(in.numChannels, out.numChannels);
    if (!gain_.isSmoothing()) {
        const auto g = static_cast<float>(gain_.current());
        for (std::uint32_t ch = 0; ch < channels; ++ch) {
            for (std::uint32_t i = 0; i < ctx.frames; ++i) {
                out.channels[ch][i] = in.channels[ch][i] * g;
            }
        }
        return;
    }
    // Ramp: one smoother shared by all channels, advanced once per frame.
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const auto g = static_cast<float>(gain_.next());
        for (std::uint32_t ch = 0; ch < channels; ++ch) {
            out.channels[ch][i] = in.channels[ch][i] * g;
        }
    }
}

} // namespace hep::nodes
