#include "hep/engine/nodes/tremolo_node.hpp"

#include "hep/dsp/gain.hpp"
#include "hep/dsp/tempo.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kSoftenHz = 80.0; // ~2 ms edges on the square and S&H shapes

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = TremoloNode::kTypeId;
    d.name = "Tremolo";
    d.category = "modulation";
    d.version = 2; // + model, S&H shape, sync, division
    d.description = "Stereo tremolo and auto-pan: bias, optical and harmonic";
    d.numInputs = 2;
    d.numOutputs = 2;
    d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = {
        enumParam("model", "Model", {"Bias", "Optical", "Harmonic"}, TremoloNode::kBias)
            .withDescription("Bias: smooth valve; Optical: photocell lag; Harmonic: lows and highs in antiphase"),
        continuousParam("rate", "Rate", "Hz", 0.1, 20.0, 5.2, 0.0).withTaper(ParamTaper::Logarithmic).withDecimals(2),
        continuousParam("depth", "Depth", "%", 0.0, 100.0, 65.0, kSmoothingMs).withDecimals(0),
        enumParam("shape", "Shape", {"Sine", "Triangle", "Square", "S&H"}, 0),
        continuousParam("stereo", "Stereo", "°", 0.0, 180.0, 0.0, 0.0).withDecimals(0)
            .withDescription("Right channel phase: 180° is auto-pan"),
        continuousParam("level", "Level", "dB", -12.0, 12.0, 0.0, kSmoothingMs).withStep(0.1),
        boolParam("sync", "Sync", false, 0.0).withGroup("Tempo").withDescription("Rate follows the tempo"),
        enumParam("division", "Division", dsp::divisionLabels(), dsp::kDivisionQuarter).withGroup("Tempo")
            .withDescription("One LFO cycle per division"),
    };
    return d;
}

float onePoleCoef(double sampleRate, double ms) { return static_cast<float>(1.0 - std::exp(-1.0 / (ms * 0.001 * sampleRate))); }

} // namespace

TremoloNode::TremoloNode() : descriptor_(makeDescriptor()) { rate_.setRate(5.2); }

std::unique_ptr<Node> TremoloNode::create(const NodeConfig&) { return std::make_unique<TremoloNode>(); }

void TremoloNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    depth_.prepare(sampleRate_, kSmoothingMs);
    level_.prepare(sampleRate_, kSmoothingMs);
    for (auto& s : soften_) s.setCutoff(sampleRate_, kSoftenHz);
    for (auto& s : softenHigh_) s.setCutoff(sampleRate_, kSoftenHz);
    for (auto& x : crossover_) x.setCoeffs(dsp::rbj::lowpass(sampleRate_, kCrossoverHz));
    cellAttack_ = onePoleCoef(sampleRate_, kCellAttackMs);
    cellRelease_ = onePoleCoef(sampleRate_, kCellReleaseMs);
    model_.prepare(sampleRate_);
    model_.snap(model_.target());
}

void TremoloNode::reset() noexcept {
    depth_.snapTo(depth_.target());
    level_.snapTo(level_.target());
    model_.snap(model_.target());
    clearModel();
    lfo_.reset();
}

void TremoloNode::clearModel() noexcept {
    for (int c = 0; c < 2; ++c) {
        soften_[c].reset();
        softenHigh_[c].reset();
        crossover_[c].reset();
        cell_[c] = 0.0f;
    }
}

void TremoloNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kModel: model_.request(static_cast<std::uint32_t>(std::clamp<long>(std::lround(value), 0, 2))); break;
    case kRate: rate_.setRate(std::clamp(value, 0.1, 20.0)); break;
    case kDepth: depth_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kShape: shape_ = static_cast<dsp::LfoShape>(std::clamp<long>(std::lround(value), 0, 3)); break;
    case kStereo: stereo_ = std::clamp(value, 0.0, 180.0) / 360.0; break;
    case kLevel: level_.setTarget(dsp::dbToGain(std::clamp(value, -12.0, 12.0))); break;
    case kSync: rate_.setSync(value); break;
    case kDivision: rate_.setDivision(value); break;
    default: break;
    }
}

// One channel of the current model; lfo01 is 0..1 (1 = full level).
float TremoloNode::modelOut(int c, float x, float lfo01, float depth) noexcept {
    switch (model_.current()) {
    case kOptical: {
        const float lamp = 1.0f - lfo01; // a bright lamp lowers the cell resistance: the signal dips
        cell_[c] += (lamp > cell_[c] ? cellAttack_ : cellRelease_) * (lamp - cell_[c]);
        return x * (1.0f - depth * cell_[c]);
    }
    case kHarmonic: {
        const float low = crossover_[c].process(x);
        const float high = x - low; // complementary: the bands sum back to x
        const float gLow = soften_[c].process(1.0f - depth * (1.0f - lfo01));
        const float gHigh = softenHigh_[c].process(1.0f - depth * lfo01);
        return low * gLow + high * gHigh;
    }
    default: return x * soften_[c].process(1.0f - depth * (1.0f - lfo01));
    }
}

void TremoloNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    rate_.apply(lfo_, sampleRate_, ctx.tempoBpm);
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        bool swapped = false;
        const float fade = model_.next(swapped);
        if (swapped) clearModel();
        const auto depth = static_cast<float>(depth_.next());
        const auto level = static_cast<float>(level_.next());
        const double cycles = lfo_.cycles();
        lfo_.advance();
        for (int c = 0; c < 2; ++c) {
            const float lfo = 0.5f + 0.5f * dsp::Lfo::at(shape_, cycles + (c == 0 ? 0.0 : stereo_)); // 0..1
            const float x = in.channels[c][i];
            const float y = modelOut(c, x, lfo, depth);
            out.channels[c][i] = (fade < 1.0f ? x + fade * (y - x) : y) * level;
        }
    }
}

} // namespace hep::nodes
