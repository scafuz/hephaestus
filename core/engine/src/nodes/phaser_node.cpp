#include "hep/engine/nodes/phaser_node.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 30.0;
constexpr double kSweepOctaves = 3.0; // depth 100 % = ±1.5 octaves around the centre
constexpr std::uint32_t kStageChoices[] = {4, 6, 8, 12};

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = PhaserNode::kTypeId;
    d.name = "Phaser";
    d.category = "modulation";
    d.description = "Stereo phaser, 4 to 12 stages";
    d.numInputs = 2;
    d.numOutputs = 2;
    d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = {
        enumParam("stages", "Stages", {"4", "6", "8", "12"}, 1),
        continuousParam("rate", "Rate", "Hz", 0.02, 8.0, 0.5, 0.0).withTaper(ParamTaper::Logarithmic).withDecimals(2),
        continuousParam("depth", "Depth", "%", 0.0, 100.0, 80.0, 0.0).withDecimals(0),
        continuousParam("centre", "Centre", "Hz", 100.0, 4000.0, 700.0, 0.0).withTaper(ParamTaper::Logarithmic)
            .withDecimals(0),
        continuousParam("feedback", "Feedback", "%", 0.0, 90.0, 40.0, kSmoothingMs).withDecimals(0),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 50.0, kSmoothingMs).withDecimals(0),
        continuousParam("stereo", "Stereo", "°", 0.0, 180.0, 90.0, 0.0).withDecimals(0).withGroup("Advanced"),
    };
    return d;
}

} // namespace

PhaserNode::PhaserNode() : descriptor_(makeDescriptor()) {}

std::unique_ptr<Node> PhaserNode::create(const NodeConfig&) { return std::make_unique<PhaserNode>(); }

void PhaserNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    feedback_.prepare(sampleRate_, kSmoothingMs);
    mix_.prepare(sampleRate_, kSmoothingMs);
    lfo_.setRate(sampleRate_, rateHz_);
}

void PhaserNode::reset() noexcept {
    feedback_.snapTo(feedback_.target());
    mix_.snapTo(mix_.target());
    for (auto& ch : allpass_) {
        for (auto& ap : ch) ap.reset();
    }
    last_[0] = last_[1] = 0.0f;
    lfo_.reset();
    control_.reset();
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
    case kRate: rateHz_ = std::clamp(value, 0.02, 8.0); lfo_.setRate(sampleRate_, rateHz_); break;
    case kDepth: depth_ = std::clamp(value, 0.0, 100.0) * 0.01; break;
    case kCentre: centreHz_ = std::clamp(value, 100.0, 4000.0); break;
    case kFeedback: feedback_.setTarget(std::clamp(value, 0.0, 90.0) * 0.01); break;
    case kMix: mix_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kStereo: stereo_ = std::clamp(value, 0.0, 180.0) / 360.0; break;
    default: break;
    }
}

void PhaserNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        if (control_.tick()) {
            for (int c = 0; c < 2; ++c) {
                const auto mod = static_cast<double>(dsp::Lfo::at(dsp::LfoShape::Sine, lfo_.phase() + (c == 0 ? 0.0 : stereo_)));
                const double hz = centreHz_ * std::exp2(0.5 * kSweepOctaves * depth_ * mod);
                coef_[c] = dsp::Allpass1::coeff(sampleRate_, hz);
            }
        }
        lfo_.advance();
        const auto fb = static_cast<float>(feedback_.next());
        const auto mix = static_cast<float>(mix_.next());
        for (int c = 0; c < 2; ++c) {
            const float x = in.channels[c][i];
            float s = x + fb * last_[c];
            for (std::uint32_t k = 0; k < stages_; ++k) s = allpass_[c][k].process(s, coef_[c]);
            last_[c] = s;
            out.channels[c][i] = x + mix * (s - x);
        }
    }
}

} // namespace hep::nodes
