#include "hep/engine/nodes/tremolo_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kSoftenHz = 80.0; // ~2 ms edges on the square shape

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = TremoloNode::kTypeId;
    d.name = "Tremolo";
    d.category = "modulation";
    d.description = "Stereo tremolo and auto-pan";
    d.numInputs = 2;
    d.numOutputs = 2;
    d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = {
        continuousParam("rate", "Rate", "Hz", 0.1, 20.0, 5.2, 0.0).withTaper(ParamTaper::Logarithmic).withDecimals(2),
        continuousParam("depth", "Depth", "%", 0.0, 100.0, 65.0, kSmoothingMs).withDecimals(0),
        enumParam("shape", "Shape", {"Sine", "Triangle", "Square"}, 0),
        continuousParam("stereo", "Stereo", "°", 0.0, 180.0, 0.0, 0.0).withDecimals(0)
            .withDescription("Right channel phase: 180° is auto-pan"),
        continuousParam("level", "Level", "dB", -12.0, 12.0, 0.0, kSmoothingMs).withStep(0.1),
    };
    return d;
}

} // namespace

TremoloNode::TremoloNode() : descriptor_(makeDescriptor()) {}

std::unique_ptr<Node> TremoloNode::create(const NodeConfig&) { return std::make_unique<TremoloNode>(); }

void TremoloNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    depth_.prepare(sampleRate_, kSmoothingMs);
    level_.prepare(sampleRate_, kSmoothingMs);
    for (auto& s : soften_) s.setCutoff(sampleRate_, kSoftenHz);
    lfo_.setRate(sampleRate_, rateHz_);
}

void TremoloNode::reset() noexcept {
    depth_.snapTo(depth_.target());
    level_.snapTo(level_.target());
    for (auto& s : soften_) s.reset();
    lfo_.reset();
}

void TremoloNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kRate: rateHz_ = std::clamp(value, 0.1, 20.0); lfo_.setRate(sampleRate_, rateHz_); break;
    case kDepth: depth_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kShape: shape_ = static_cast<dsp::LfoShape>(std::clamp<long>(std::lround(value), 0, 2)); break;
    case kStereo: stereo_ = std::clamp(value, 0.0, 180.0) / 360.0; break;
    case kLevel: level_.setTarget(dsp::dbToGain(std::clamp(value, -12.0, 12.0))); break;
    default: break;
    }
}

void TremoloNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const auto depth = static_cast<float>(depth_.next());
        const auto level = static_cast<float>(level_.next());
        const double phase = lfo_.phase();
        lfo_.advance();
        for (int c = 0; c < 2; ++c) {
            const float lfo = 0.5f + 0.5f * dsp::Lfo::at(shape_, phase + (c == 0 ? 0.0 : stereo_)); // 0..1
            const float gain = soften_[c].process(1.0f - depth * (1.0f - lfo));
            out.channels[c][i] = in.channels[c][i] * gain * level;
        }
    }
}

} // namespace hep::nodes
