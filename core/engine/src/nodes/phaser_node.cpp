#include "hep/engine/nodes/phaser_node.hpp"

#include "hep/dsp/tempo.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 30.0;
constexpr double kSweepOctaves = 3.0; // depth 100 % = ±1.5 octaves around the centre
constexpr std::uint32_t kStageChoices[] = {4, 6, 8, 12};
constexpr double kCellCurve = 1.6; // photocell response: dwells low, snaps up
constexpr dsp::LfoShape kShapes[] = {dsp::LfoShape::Sine, dsp::LfoShape::Triangle, dsp::LfoShape::Log};

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = PhaserNode::kTypeId;
    d.name = "Phaser";
    d.category = "modulation";
    d.version = 2; // + model, shape, sync, division
    d.description = "Stereo phaser, 4 to 12 stages, or a photocell vibe";
    d.numInputs = 2;
    d.numOutputs = 2;
    d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = {
        enumParam("model", "Model", {"Classic", "Vibe"}, PhaserNode::kClassic)
            .withDescription("Vibe: four staggered stages and a photocell LFO, no feedback"),
        enumParam("stages", "Stages", {"4", "6", "8", "12"}, 1),
        continuousParam("rate", "Rate", "Hz", 0.02, 8.0, 0.5, 0.0).withTaper(ParamTaper::Logarithmic).withDecimals(2),
        continuousParam("depth", "Depth", "%", 0.0, 100.0, 80.0, 0.0).withDecimals(0),
        continuousParam("centre", "Centre", "Hz", 100.0, 4000.0, 700.0, 0.0).withTaper(ParamTaper::Logarithmic)
            .withDecimals(0),
        continuousParam("feedback", "Feedback", "%", 0.0, 90.0, 40.0, kSmoothingMs).withDecimals(0),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 50.0, kSmoothingMs).withDecimals(0),
        continuousParam("stereo", "Stereo", "°", 0.0, 180.0, 90.0, 0.0).withDecimals(0).withGroup("Advanced"),
        enumParam("shape", "Shape", {"Sine", "Triangle", "Log"}, 0).withGroup("Advanced")
            .withDescription("Log: rises fast, dwells high"),
        boolParam("sync", "Sync", false, 0.0).withGroup("Tempo").withDescription("Rate follows the tempo"),
        enumParam("division", "Division", dsp::divisionLabels(), dsp::kDivisionQuarter).withGroup("Tempo")
            .withDescription("One LFO cycle per division"),
    };
    return d;
}

} // namespace

PhaserNode::PhaserNode() : descriptor_(makeDescriptor()) { rate_.setRate(0.5); }

std::unique_ptr<Node> PhaserNode::create(const NodeConfig&) { return std::make_unique<PhaserNode>(); }

void PhaserNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    feedback_.prepare(sampleRate_, kSmoothingMs);
    mix_.prepare(sampleRate_, kSmoothingMs);
    const double controlStep = static_cast<double>(dsp::kControlInterval) / (0.001 * sampleRate_);
    cellAttack_ = 1.0 - std::exp(-controlStep / kCellAttackMs);
    cellRelease_ = 1.0 - std::exp(-controlStep / kCellReleaseMs);
    model_.prepare(sampleRate_);
    model_.snap(model_.target());
}

void PhaserNode::reset() noexcept {
    feedback_.snapTo(feedback_.target());
    mix_.snapTo(mix_.target());
    model_.snap(model_.target());
    clearModel();
    lfo_.reset();
    control_.reset();
}

void PhaserNode::clearModel() noexcept {
    for (auto& ch : allpass_) {
        for (auto& ap : ch) ap.reset();
    }
    last_[0] = last_[1] = 0.0f;
    cell_[0] = cell_[1] = 0.0;
}

void PhaserNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kStages: {
        const std::uint32_t next = kStageChoices[std::clamp<long>(std::lround(value), 0, 3)];
        // Stages coming back into use must not replay the state they had when dropped.
        for (auto& ch : allpass_)
            for (std::uint32_t k = stages_; k < next; ++k) ch[k].reset();
        stages_ = next;
        break;
    }
    case kModel: model_.request(static_cast<std::uint32_t>(std::clamp<long>(std::lround(value), 0, 1))); break;
    case kRate: rate_.setRate(std::clamp(value, 0.02, 8.0)); break;
    case kDepth: depth_ = std::clamp(value, 0.0, 100.0) * 0.01; break;
    case kCentre: centreHz_ = std::clamp(value, 100.0, 4000.0); break;
    case kFeedback: feedback_.setTarget(std::clamp(value, 0.0, 90.0) * 0.01); break;
    case kMix: mix_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kStereo: stereo_ = std::clamp(value, 0.0, 180.0) / 360.0; break;
    case kShape: shape_ = kShapes[std::clamp<long>(std::lround(value), 0, 2)]; break;
    case kSync: rate_.setSync(value); break;
    case kDivision: rate_.setDivision(value); break;
    default: break;
    }
}

// Control rate: all-pass coefficients of both sides for the current model.
void PhaserNode::updateCoefficients() noexcept {
    const bool vibe = model_.current() == kVibe;
    for (int c = 0; c < 2; ++c) {
        const auto mod = static_cast<double>(dsp::Lfo::at(shape_, lfo_.cycles() + (c == 0 ? 0.0 : stereo_)));
        if (!vibe) {
            coef_[c] = dsp::Allpass1::coeff(sampleRate_, centreHz_ * std::exp2(0.5 * kSweepOctaves * depth_ * mod));
            continue;
        }
        const double lamp = 0.5 + 0.5 * mod;
        cell_[c] += (lamp > cell_[c] ? cellAttack_ : cellRelease_) * (lamp - cell_[c]);
        const double sweep = std::exp2(kSweepOctaves * depth_ * (std::pow(cell_[c], kCellCurve) - 0.5));
        for (std::uint32_t k = 0; k < kVibeStages; ++k)
            vibeCoef_[c][k] = dsp::Allpass1::coeff(sampleRate_, std::min(centreHz_ * kVibeRatios[k] * sweep, 0.45 * sampleRate_));
    }
}

float PhaserNode::processClassic(int c, float x, float fb) noexcept {
    float s = x + fb * last_[c];
    for (std::uint32_t k = 0; k < stages_; ++k) s = allpass_[c][k].process(s, coef_[c]);
    last_[c] = s;
    return s;
}

float PhaserNode::processVibe(int c, float x) noexcept {
    float s = x;
    for (std::uint32_t k = 0; k < kVibeStages; ++k) s = allpass_[c][k].process(s, vibeCoef_[c][k]);
    return s;
}

void PhaserNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    rate_.apply(lfo_, sampleRate_, ctx.tempoBpm);
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        bool swapped = false;
        const float fade = model_.next(swapped);
        if (swapped) clearModel();
        if (control_.tick() || swapped) updateCoefficients();
        lfo_.advance();
        const auto fb = static_cast<float>(feedback_.next());
        const auto mix = static_cast<float>(mix_.next());
        const bool vibe = model_.current() == kVibe;
        for (int c = 0; c < 2; ++c) {
            const float x = in.channels[c][i];
            const float s = vibe ? processVibe(c, x) : processClassic(c, x, fb);
            const float y = x + mix * (s - x);
            out.channels[c][i] = fade < 1.0f ? x + fade * (y - x) : y;
        }
    }
}

} // namespace hep::nodes
