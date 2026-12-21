#include "hep/engine/nodes/mix_node.hpp"
#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <string>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kMinBranchDb = -60.0; // silence
constexpr double kMaxBranchDb = 12.0;
constexpr double kMinLevelDb = -30.0;
constexpr double kMaxLevelDb = 12.0;
constexpr std::uint32_t kMinBranches = 2;
constexpr std::uint32_t kMaxChannels = 2;

NodeDescriptor makeDescriptor(std::uint32_t branches, std::uint32_t channels) {
    NodeDescriptor d;
    d.typeId = MixNode::kTypeId;
    d.name = "Mix";
    d.category = "routing";
    d.description = "Sums parallel branches, each with its own level";
    d.numInputs = channels * branches; // branch b, channel c → b * channels + c
    d.numOutputs = channels;
    d.maxChannels = kMaxChannels;
    for (std::uint32_t b = 1; b <= MixNode::kMaxBranches; ++b) {
        const std::string n = std::to_string(b);
        d.params.push_back(continuousParam("level_" + n, "Branch " + n + " level", "dB", kMinBranchDb, kMaxBranchDb, 0.0,
                                           kSmoothingMs)
                               .withStep(0.1)
                               .withDescription("Level of branch " + n + " in the mix; -60 dB mutes it"));
    }
    d.params.push_back(continuousParam("level", "Output level", "dB", kMinLevelDb, kMaxLevelDb, 0.0, kSmoothingMs)
                           .withStep(0.1)
                           .withDescription("Level of the summed branches"));
    return d;
}

} // namespace

MixNode::MixNode(std::uint32_t branches, std::uint32_t channels)
    : descriptor_(makeDescriptor(branches, channels)), branches_(branches), channels_(channels) {
    for (auto& g : branchGain_) g.snapTo(1.0);
    level_.snapTo(1.0);
}

std::unique_ptr<Node> MixNode::create(const NodeConfig& config) {
    checkConfigKeys(config, {"branches", "channels"});
    return std::make_unique<MixNode>(configUintValue(config, "branches", kMinBranches, kMinBranches, kMaxBranches),
                                     configUintValue(config, "channels", 1, 1, kMaxChannels));
}

void MixNode::prepare(const PrepareSpec& spec) {
    for (auto& g : branchGain_) g.prepare(spec.sampleRate, kSmoothingMs);
    level_.prepare(spec.sampleRate, kSmoothingMs);
}

void MixNode::reset() noexcept {
    for (auto& g : branchGain_) g.snapTo(g.target());
    level_.snapTo(level_.target());
}

void MixNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    if (paramIndex < kMaxBranches) {
        const double db = std::clamp(value, kMinBranchDb, kMaxBranchDb);
        branchGain_[paramIndex].setTarget(db <= kMinBranchDb ? 0.0 : dsp::dbToGain(db));
    } else if (paramIndex == kLevel) {
        level_.setTarget(dsp::dbToGain(std::clamp(value, kMinLevelDb, kMaxLevelDb)));
    }
}

void MixNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const std::uint32_t channels = std::min(channels_, out.numChannels);
    for (std::uint32_t c = 0; c < channels; ++c) std::fill_n(out.channels[c], ctx.frames, 0.0F);
    const std::uint32_t branches = std::min(branches_, in.numChannels / std::max(channels_, 1U));
    for (std::uint32_t b = 0; b < branches; ++b) addBranch(b, ctx.frames, in, out);
    applyLevel(ctx.frames, out);
}

// Each smoother advances once per frame whatever the block size, so the
// output does not depend on how the host splits blocks.
void MixNode::addBranch(std::uint32_t branch, std::uint32_t frames, ConstAudioBus in, AudioBus out) noexcept {
    auto& gain = branchGain_[branch];
    const std::uint32_t channels = std::min(channels_, out.numChannels);
    if (!gain.isSmoothing()) {
        const auto g = static_cast<float>(gain.current());
        if (g == 0.0F) return;
        for (std::uint32_t c = 0; c < channels; ++c) {
            const float* src = in.channels[branch * channels_ + c];
            for (std::uint32_t i = 0; i < frames; ++i) out.channels[c][i] += src[i] * g;
        }
        return;
    }
    for (std::uint32_t i = 0; i < frames; ++i) {
        const auto g = static_cast<float>(gain.next());
        for (std::uint32_t c = 0; c < channels; ++c) out.channels[c][i] += in.channels[branch * channels_ + c][i] * g;
    }
}

void MixNode::applyLevel(std::uint32_t frames, AudioBus out) noexcept {
    const std::uint32_t channels = std::min(channels_, out.numChannels);
    if (!level_.isSmoothing()) {
        const auto g = static_cast<float>(level_.current());
        if (g == 1.0F) return;
        for (std::uint32_t c = 0; c < channels; ++c) {
            for (std::uint32_t i = 0; i < frames; ++i) out.channels[c][i] *= g;
        }
        return;
    }
    for (std::uint32_t i = 0; i < frames; ++i) {
        const auto g = static_cast<float>(level_.next());
        for (std::uint32_t c = 0; c < channels; ++c) out.channels[c][i] *= g;
    }
}

} // namespace hep::nodes
