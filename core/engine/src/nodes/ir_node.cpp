#include "hep/engine/nodes/ir_node.hpp"

#include "hep/dsp/gain.hpp"
#include "hep/dsp/impulse.hpp"

#include <algorithm>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 30.0;
constexpr double kLowCutOffHz = 20.0;    // at the minimum the low cut is bypassed
constexpr double kHighCutOffHz = 20000.0; // at the maximum the high cut is bypassed
constexpr double kButterQ = 0.70710678;

NodeDescriptor makeDescriptor(std::uint32_t channels) {
    NodeDescriptor d;
    d.typeId = IrNode::kTypeId;
    d.name = "IR Loader";
    d.category = "cab";
    d.description = "Cabinet or room impulse response, zero latency";
    d.numInputs = channels;
    d.numOutputs = channels;
    d.maxChannels = IrNode::kMaxChannels;
    if (channels == 2) {
        d.inputNames = {"L", "R"};
        d.outputNames = {"L", "R"};
    }
    d.assets = {{"ir", "Impulse response", AssetKind::ImpulseResponse,
                 "WAV file, mono or stereo, up to 10 s; resampled to the engine rate"}};
    d.params = {
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 100.0, kSmoothingMs).withDecimals(0),
        continuousParam("level", "Level", "dB", -30.0, 12.0, 0.0, kSmoothingMs).withStep(0.1),
        continuousParam("low_cut", "Low cut", "Hz", kLowCutOffHz, 500.0, kLowCutOffHz, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withGroup("Tone")
            .withDescription("12 dB/oct on the IR signal; off at the minimum"),
        continuousParam("high_cut", "High cut", "Hz", 2000.0, kHighCutOffHz, kHighCutOffHz, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withGroup("Tone")
            .withDescription("12 dB/oct on the IR signal; off at the maximum"),
    };
    return d;
}

// The IR channel each line channel uses: a stereo IR on a mono line is summed.
std::vector<std::vector<float>> irForLine(const ImpulseResponseData& ir, std::uint32_t channels) {
    if (channels == 1 && ir.channels.size() == 2) {
        std::vector<float> sum(ir.channels[0].size());
        for (std::size_t i = 0; i < sum.size(); ++i) sum[i] = 0.5f * (ir.channels[0][i] + ir.channels[1][i]);
        return {std::move(sum)};
    }
    std::vector<std::vector<float>> out;
    for (std::uint32_t c = 0; c < channels; ++c) out.push_back(ir.channels[std::min<std::size_t>(c, ir.channels.size() - 1)]);
    return out;
}

} // namespace

IrNode::IrNode(AssetRef ir, std::uint32_t channels)
    : ir_(std::move(ir)), channels_(channels), descriptor_(makeDescriptor(channels)) {
    for (std::uint32_t i = 0; i < kCount; ++i) values_[i].snapTo(descriptor_.params[i].defaultValue);
}

std::unique_ptr<Node> IrNode::create(const NodeConfig& config, const NodeAssets& assets) {
    const std::uint32_t channels = configUint(config, "channels", 1, 1, kMaxChannels);
    const auto it = assets.find("ir");
    return std::make_unique<IrNode>(it == assets.end() ? nullptr : it->second, channels);
}

void IrNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (auto& v : values_) v.prepare(spec.sampleRate, kSmoothingMs);
    loaded_ = false;
    tail_ = 0;
    for (std::uint32_t c = 0; c < channels_; ++c) ch_[c].wet.assign(spec.maxBlockFrames, 0.0f);
    if (!ir_ || ir_->impulse.channels.empty()) return;
    const auto prepared = dsp::prepareImpulse(irForLine(ir_->impulse, channels_), ir_->impulse.sampleRate, spec.sampleRate);
    for (std::uint32_t c = 0; c < channels_; ++c) {
        const auto& h = prepared.channels[c];
        ch_[c].conv.prepare(h.data(), h.size(), spec.maxBlockFrames);
        tail_ = std::max(tail_, static_cast<std::uint32_t>(h.size()));
    }
    irGain_ = prepared.normalisationGain;
    loaded_ = true;
}

void IrNode::reset() noexcept {
    for (auto& v : values_) v.snapTo(v.target());
    for (auto& c : ch_) {
        c.conv.reset();
        c.lowCut.reset();
        c.highCut.reset();
    }
    control_.reset();
    updateFilters();
}

void IrNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    if (paramIndex >= kCount) return;
    const ParamDescriptor& p = descriptor_.params[paramIndex];
    values_[paramIndex].setTarget(std::clamp(value, p.minValue, p.maxValue));
    dirty_ = true;
}

bool IrNode::smoothing() const noexcept {
    return std::any_of(values_.begin(), values_.end(), [](const auto& v) { return v.isSmoothing(); });
}

void IrNode::updateFilters() noexcept {
    const double lo = values_[kLowCut].current();
    const double hi = std::min(values_[kHighCut].current(), 0.45 * sampleRate_);
    for (auto& c : ch_) {
        c.lowCut.setCoeffs(lo <= kLowCutOffHz ? dsp::BiquadCoeffs{} : dsp::rbj::highpass(sampleRate_, lo, kButterQ));
        c.highCut.setCoeffs(values_[kHighCut].current() >= kHighCutOffHz ? dsp::BiquadCoeffs{}
                                                                          : dsp::rbj::lowpass(sampleRate_, hi, kButterQ));
    }
    dirty_ = false;
}

void IrNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    if (!loaded_) {
        for (std::uint32_t c = 0; c < channels_; ++c) std::copy_n(in.channels[c], ctx.frames, out.channels[c]);
        return;
    }
    for (std::uint32_t c = 0; c < channels_; ++c) ch_[c].conv.process(in.channels[c], ch_[c].wet.data(), ctx.frames);
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        if (control_.tick() && (dirty_ || smoothing())) updateFilters();
        for (auto& v : values_) v.next();
        const float mix = static_cast<float>(values_[kMix].current() / 100.0);
        const float level = static_cast<float>(dsp::dbToGain(values_[kLevel].current()));
        for (std::uint32_t c = 0; c < channels_; ++c) {
            const float wet = ch_[c].highCut.process(ch_[c].lowCut.process(ch_[c].wet[i] * irGain_));
            out.channels[c][i] = level * (mix * wet + (1.0f - mix) * in.channels[c][i]);
        }
    }
}

} // namespace hep::nodes
