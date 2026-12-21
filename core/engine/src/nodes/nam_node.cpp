#include "hep/engine/nodes/nam_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <stdexcept>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 30.0;

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = NamNode::kTypeId;
    d.name = "NAM";
    d.category = "amp";
    d.description = "Neural Amp Modeler capture (amp, pedal or full rig)";
    d.numInputs = 1;
    d.numOutputs = 1;
    d.assets = {{"model", "Model", AssetKind::NamModel, ".nam file, A1 or A2 WaveNet; other sample rates are resampled"}};
    d.params = {
        continuousParam("input", "Input", "dB", -24.0, 24.0, 0.0, kSmoothingMs).withStep(0.1)
            .withDescription("Drive into the model, as the input knob of the captured gear"),
        continuousParam("output", "Output", "dB", -30.0, 12.0, 0.0, kSmoothingMs).withStep(0.1),
        boolParam("normalize", "Normalise", true, 0.0)
            .withDescription("Bring the model to a common loudness (-18 dB), when the file measures it"),
    };
    return d;
}

} // namespace

NamNode::NamNode(AssetRef model) : model_(std::move(model)), descriptor_(makeDescriptor()) {
    for (std::uint32_t i = 0; i < kCount; ++i) targets_[i] = descriptor_.params[i].defaultValue;
}

NamNode::~NamNode() = default;

std::unique_ptr<Node> NamNode::create(const NodeConfig&, const NodeAssets& assets) {
    const auto it = assets.find("model");
    return std::make_unique<NamNode>(it == assets.end() ? nullptr : it->second);
}

void NamNode::prepare(const PrepareSpec& spec) {
    inGain_.prepare(spec.sampleRate, kSmoothingMs);
    outGain_.prepare(spec.sampleRate, kSmoothingMs);
    processor_.reset();
    normalisationDb_ = 0.0;
    if (!model_) return;
    auto created = dsp::NamProcessor::create(model_->nam.json, spec.sampleRate, spec.maxBlockFrames);
    if (!created.processor) throw std::runtime_error("NAM model '" + model_->name + "': " + created.error);
    processor_ = std::move(created.processor);
    if (const auto loudness = processor_->metadata().loudnessDb) normalisationDb_ = kLoudnessTargetDb - *loudness;
}

void NamNode::reset() noexcept {
    if (processor_) processor_->reset();
    const double norm = targets_[kNormalize] >= 0.5 ? normalisationDb_ : 0.0;
    inGain_.snapTo(dsp::dbToGain(targets_[kInput]));
    outGain_.snapTo(dsp::dbToGain(targets_[kOutput] + norm));
}

void NamNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    if (paramIndex >= kCount) return;
    const ParamDescriptor& p = descriptor_.params[paramIndex];
    targets_[paramIndex] = std::clamp(value, p.minValue, p.maxValue);
    const double norm = targets_[kNormalize] >= 0.5 ? normalisationDb_ : 0.0;
    inGain_.setTarget(dsp::dbToGain(targets_[kInput]));
    outGain_.setTarget(dsp::dbToGain(targets_[kOutput] + norm));
}

std::uint32_t NamNode::latencySamples() const noexcept { return processor_ ? processor_->latencySamples() : 0; }

void NamNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    if (!processor_) {
        std::copy_n(x, ctx.frames, y);
        return;
    }
    for (std::uint32_t i = 0; i < ctx.frames; ++i) y[i] = x[i] * static_cast<float>(inGain_.next());
    processor_->process(y, y, ctx.frames); // in place
    for (std::uint32_t i = 0; i < ctx.frames; ++i) y[i] *= static_cast<float>(outGain_.next());
}

} // namespace hep::nodes
