#include "hep/engine/nodes/drive_node.hpp"

#include "drive_gate.hpp"
#include "drive_models.hpp"
#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kBassHz = 120.0;
constexpr double kTrebleHz = 3200.0;
constexpr double kShelfMaxDb = 12.0;
constexpr double kLevelMinDb = -30.0;
constexpr double kLevelMaxDb = 12.0; // above unity: push the next block

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = DriveNode::kTypeId;
    d.name = "Drive";
    d.category = "drive";
    d.description = "Boost, overdrive, distortion, fuzz and bass overdrive, 2x oversampled";
    d.version = 3;
    d.numInputs = 1;
    d.numOutputs = 1;
    d.params = {
        enumParam("model", "Model", {"Boost", "Overdrive", "Distortion", "Fuzz", "Bass OD"}, DriveNode::kOverdrive)
            .withDescription("Boost: clean gain. Overdrive: soft clipping with a mid hump. Distortion: hard "
                             "clipping. Fuzz: extreme, bias-starved. Bass OD: lows stay clean below 150 Hz"),
        continuousParam("drive", "Drive", "", 0.0, 10.0, 5.0, kSmoothingMs).withStep(0.1)
            .withDescription("Gain into the clipping stage (range depends on the model)"),
        continuousParam("tone", "Tone", "Hz", 800.0, 12000.0, 4500.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withDescription("Low-pass after clipping"),
        continuousParam("level", "Level", "dB", kLevelMinDb, kLevelMaxDb, 0.0, kSmoothingMs).withStep(0.1)
            .withDescription("Output level; 0 dB is about as loud as the bypassed guitar, above it pushes the next block"),
        continuousParam("bass", "Bass", "dB", -kShelfMaxDb, kShelfMaxDb, 0.0, kSmoothingMs).withStep(0.1)
            .withDescription("Low shelf at 120 Hz after clipping"),
        continuousParam("treble", "Treble", "dB", -kShelfMaxDb, kShelfMaxDb, 0.0, kSmoothingMs).withStep(0.1)
            .withDescription("High shelf at 3.2 kHz after clipping"),
        continuousParam("blend", "Blend", "%", 0.0, 100.0, 0.0, kSmoothingMs).withStep(1.0)
            .withDescription("Clean signal mixed with the distorted one; 100 % is all clean"),
        continuousParam("bias", "Bias", "%", -100.0, 100.0, 0.0, kSmoothingMs).withStep(1.0).withGroup("Advanced")
            .withDescription("Clipping asymmetry (even harmonics); Fuzz below 0 starves: low notes sputter and gate"),
        continuousParam("gate", "Gate", "dB", drive::InputGate::kOffDb, -30.0, drive::InputGate::kOffDb, 0.0)
            .withStep(0.5).withGroup("Advanced")
            .withDescription("Internal noise gate threshold on the input; -90 = off"),
    };
    return d;
}

} // namespace

DriveNode::DriveNode() : descriptor_(makeDescriptor()), gate_(std::make_unique<drive::InputGate>()) {}
DriveNode::~DriveNode() = default;

std::unique_ptr<Node> DriveNode::create(const NodeConfig&) { return std::make_unique<DriveNode>(); }

void DriveNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    preGain_.prepare(spec.sampleRate, kSmoothingMs);
    level_.prepare(spec.sampleRate, kSmoothingMs);
    blend_.prepare(spec.sampleRate, kSmoothingMs);
    toneHz_.prepare(spec.sampleRate, kSmoothingMs);
    bassDb_.prepare(spec.sampleRate, kSmoothingMs);
    trebleDb_.prepare(spec.sampleRate, kSmoothingMs);
    dc_.prepare(spec.sampleRate);
    gate_->prepare(spec.sampleRate);
    switch_.prepare(spec.sampleRate);
    switch_.snap(model_);
    for (auto& f : xoLow_) f.setCoeffs(dsp::rbj::lowpass(sampleRate_, drive::kCrossoverHz));
    for (auto& f : xoHigh_) f.setCoeffs(dsp::rbj::highpass(sampleRate_, drive::kCrossoverHz));
    applyModel();
    updateControls();
}

void DriveNode::reset() noexcept {
    switch_.snap(model_);
    applyModel();
    preGain_.snapTo(preGain_.target());
    level_.snapTo(level_.target());
    blend_.snapTo(blend_.target());
    toneHz_.snapTo(toneHz_.target());
    bassDb_.snapTo(bassDb_.target());
    trebleDb_.snapTo(trebleDb_.target());
    updateControls();
    clearModelState();
    dry_.clear();
    gate_->reset();
    control_.reset();
}

// Filters and gain staging of the model in use (switch_.current()).
void DriveNode::applyModel() noexcept {
    const drive::ModelTraits& m = drive::traits(switch_.current());
    hpf_.setCoeffs(dsp::rbj::highpass(sampleRate_, m.hpfHz));
    mid_.setCoeffs(dsp::rbj::peak(sampleRate_, m.midHz, m.midQ, m.midDb));
    trim_ = static_cast<float>(dsp::dbToGain(m.trimDb));
    offset_ = m.biasOffset * bias_;
    deadZone_ = m.starveDepth * std::max(0.0f, -bias_);
    preGain_.setTarget(preGainFor(drive_));
}

void DriveNode::clearModelState() noexcept {
    hpf_.reset();
    mid_.reset();
    for (auto& f : xoLow_) f.reset();
    for (auto& f : xoHigh_) f.reset();
    os_.reset();
    dc_.reset();
    bass_.reset();
    treble_.reset();
    tone_.reset();
    lows_.clear();
    preGain_.snapTo(preGain_.target());
}

double DriveNode::preGainFor(double drive) const noexcept {
    const drive::ModelTraits& m = drive::traits(switch_.current());
    return dsp::dbToGain(m.baseGainDb + drive * m.gainPerStepDb);
}

void DriveNode::updateControls() noexcept {
    tone_.setCoeffs(dsp::rbj::lowpass(sampleRate_, toneHz_.current()));
    bass_.setCoeffs(dsp::rbj::lowShelf(sampleRate_, kBassHz, bassDb_.current()));
    treble_.setCoeffs(dsp::rbj::highShelf(sampleRate_, kTrebleHz, trebleDb_.current()));
}

void DriveNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kModel:
        model_ = static_cast<std::uint32_t>(std::clamp(std::lround(value), 0L, static_cast<long>(drive::kModelCount) - 1));
        switch_.request(model_);
        break;
    case kDrive: drive_ = std::clamp(value, 0.0, 10.0); preGain_.setTarget(preGainFor(drive_)); break;
    case kTone: toneHz_.setTarget(std::clamp(value, 800.0, 12000.0)); break;
    case kLevel: level_.setTarget(dsp::dbToGain(std::clamp(value, kLevelMinDb, kLevelMaxDb))); break;
    case kBass: bassDb_.setTarget(std::clamp(value, -kShelfMaxDb, kShelfMaxDb)); break;
    case kTreble: trebleDb_.setTarget(std::clamp(value, -kShelfMaxDb, kShelfMaxDb)); break;
    case kBlend: blend_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kBias: {
        bias_ = static_cast<float>(std::clamp(value, -100.0, 100.0) * 0.01);
        const drive::ModelTraits& m = drive::traits(switch_.current());
        offset_ = m.biasOffset * bias_;
        deadZone_ = m.starveDepth * std::max(0.0f, -bias_);
        break;
    }
    case kGate: gate_->setThresholdDb(std::clamp(value, drive::InputGate::kOffDb, -30.0)); break;
    default: break;
    }
}

// Pre-filter, gain, 2× waveshaper; Bass OD adds back its clean lows.
float DriveNode::distort(float x) noexcept {
    const drive::ModelTraits& m = drive::traits(switch_.current());
    float band = x;
    float low = 0.0f;
    if (m.splitBass) {
        low = xoLow_[1].process(xoLow_[0].process(x));
        band = xoHigh_[1].process(xoHigh_[0].process(x));
    }
    const auto g = static_cast<float>(preGain_.next());
    const float pre = mid_.process(hpf_.process(band)) * g;
    const float dz = deadZone_ * g;
    float a = 0.0f;
    float b = 0.0f;
    os_.up(pre, a, b);
    float s = os_.down(drive::shape(m.clip, a, offset_, dz), drive::shape(m.clip, b, offset_, dz));
    if (m.splitBass) s += std::tanh(drive::kBassOdLowGain * lows_.push(low));
    return s;
}

float DriveNode::postFilter(float s) noexcept {
    return tone_.process(treble_.process(bass_.process(dc_.process(s)))) * trim_;
}

void DriveNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        if (control_.tick() && (toneHz_.isSmoothing() || bassDb_.isSmoothing() || trebleDb_.isSmoothing())) {
            updateControls();
        }
        toneHz_.next();
        bassDb_.next();
        trebleDb_.next();
        bool swapped = false;
        const float fade = switch_.next(swapped);
        if (swapped) {
            applyModel();
            clearModelState();
        }
        const float wet = postFilter(distort(x[i])) * fade;
        const float dry = dry_.push(x[i]);
        const auto blend = static_cast<float>(blend_.next());
        const float mixed = wet + blend * (dry - wet);
        y[i] = mixed * static_cast<float>(level_.next()) * gate_->process(x[i]);
    }
}

} // namespace hep::nodes
