#include "hep/engine/nodes/drive_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kDriveDbPerStep = 4.0; // drive 0..10 → 0..40 dB of pre-gain
constexpr double kTightHz = 70.0;
constexpr float kAsymBias = 0.25f;

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = DriveNode::kTypeId;
    d.name = "Drive";
    d.category = "drive";
    d.description = "Overdrive / distortion, 2x oversampled";
    d.numInputs = 1;
    d.numOutputs = 1;
    d.params = {
        continuousParam("drive", "Drive", "", 0.0, 10.0, 5.0, kSmoothingMs).withStep(0.1)
            .withDescription("Gain into the clipping stage: 0..40 dB"),
        continuousParam("tone", "Tone", "Hz", 800.0, 12000.0, 4500.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withDescription("Low-pass after clipping"),
        continuousParam("level", "Level", "dB", -36.0, 6.0, -12.0, kSmoothingMs).withStep(0.1),
        enumParam("shape", "Shape", {"Soft", "Hard", "Asymmetric"}, 0),
    };
    return d;
}

} // namespace

DriveNode::DriveNode() : descriptor_(makeDescriptor()) {}

std::unique_ptr<Node> DriveNode::create(const NodeConfig&) { return std::make_unique<DriveNode>(); }

void DriveNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    preGain_.prepare(spec.sampleRate, kSmoothingMs);
    level_.prepare(spec.sampleRate, kSmoothingMs);
    toneHz_.prepare(spec.sampleRate, kSmoothingMs);
    tight_.setCoeffs(dsp::rbj::highpass(spec.sampleRate, kTightHz));
    dc_.prepare(spec.sampleRate);
}

void DriveNode::reset() noexcept {
    preGain_.snapTo(preGain_.target());
    level_.snapTo(level_.target());
    toneHz_.snapTo(toneHz_.target());
    tone_.setCoeffs(dsp::rbj::lowpass(sampleRate_, toneHz_.current()));
    tight_.reset();
    tone_.reset();
    dc_.reset();
    os_.reset();
    control_.reset();
}

void DriveNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kDrive: preGain_.setTarget(dsp::dbToGain(std::clamp(value, 0.0, 10.0) * kDriveDbPerStep)); break;
    case kTone: toneHz_.setTarget(std::clamp(value, 800.0, 12000.0)); break;
    case kLevel: level_.setTarget(dsp::dbToGain(std::clamp(value, -36.0, 6.0))); break;
    case kShape: shape_ = static_cast<Shape>(std::clamp(static_cast<int>(std::lround(value)), 0, 2)); break;
    default: break;
    }
}

float DriveNode::shape(float x) const noexcept {
    switch (shape_) {
    case kHard: return std::clamp(x, -1.0f, 1.0f);
    case kAsymmetric: return std::tanh(x + kAsymBias) - std::tanh(kAsymBias); // even harmonics; DC removed after
    case kSoft: break;
    }
    return std::tanh(x);
}

void DriveNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        if (control_.tick() && toneHz_.isSmoothing()) {
            tone_.setCoeffs(dsp::rbj::lowpass(sampleRate_, toneHz_.current()));
        }
        toneHz_.next();
        const auto g = static_cast<float>(preGain_.next());
        float a = 0.0f;
        float b = 0.0f;
        os_.up(tight_.process(x[i]) * g, a, b);
        const float s = os_.down(shape(a), shape(b));
        y[i] = tone_.process(dc_.process(s)) * static_cast<float>(level_.next());
    }
}

} // namespace hep::nodes
