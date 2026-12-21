#include "hep/engine/nodes/flanger_node.hpp"

#include "hep/dsp/tempo.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 30.0;
constexpr double kMinDelayMs = 0.05;
constexpr double kMaxDelayMs = 2.0 * FlangerNode::kTzReferenceMs + 0.5;
constexpr double kTzFeedbackScale = 0.6; // the through-zero loop runs at the full wet delay: keep it tamer

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = FlangerNode::kTypeId;
    d.name = "Flanger";
    d.category = "modulation";
    d.version = 2; // + model, wet_hpf, sync, division
    d.description = "Stereo flanger, classic or through-zero, positive or negative feedback";
    d.numInputs = 2;
    d.numOutputs = 2;
    d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = {
        enumParam("model", "Model", {"Classic", "Through-zero"}, FlangerNode::kClassic)
            .withDescription("Through-zero: the sweep crosses a delayed dry reference, the deep tape jet"),
        continuousParam("rate", "Rate", "Hz", 0.02, 5.0, 0.3, 0.0).withTaper(ParamTaper::Logarithmic).withDecimals(2),
        continuousParam("depth", "Depth", "%", 0.0, 100.0, 70.0, kSmoothingMs).withDecimals(0),
        continuousParam("manual", "Manual", "ms", 0.2, 5.0, 1.8, kSmoothingMs).withTaper(ParamTaper::Logarithmic)
            .withDecimals(2).withDescription("Delay at the centre of the sweep"),
        continuousParam("feedback", "Feedback", "%", -95.0, 95.0, 55.0, kSmoothingMs).withDecimals(0)
            .withDescription("Negative values give the hollow, inverted comb"),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 50.0, kSmoothingMs).withDecimals(0),
        continuousParam("stereo", "Stereo", "°", 0.0, 180.0, 90.0, 0.0).withDecimals(0).withGroup("Advanced")
            .withDescription("LFO phase offset of the right channel"),
        continuousParam("wet_hpf", "Wet HPF", "Hz", FlangerNode::kHpfOffHz, 1000.0, FlangerNode::kHpfOffHz, 0.0)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withGroup("Advanced")
            .withDescription("Bass-safe: high-pass on the wet voice (20 Hz = off)"),
        boolParam("sync", "Sync", false, 0.0).withGroup("Tempo").withDescription("Rate follows the tempo"),
        enumParam("division", "Division", dsp::divisionLabels(), dsp::kDivisionQuarter).withGroup("Tempo")
            .withDescription("One LFO cycle per division"),
    };
    return d;
}

} // namespace

FlangerNode::FlangerNode() : descriptor_(makeDescriptor()) { rate_.setRate(0.3); }

std::unique_ptr<Node> FlangerNode::create(const NodeConfig&) { return std::make_unique<FlangerNode>(); }

void FlangerNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (auto& l : line_) l.prepare(static_cast<std::uint32_t>(std::ceil(kMaxDelayMs * 0.001 * sampleRate_)) + 4);
    for (auto* s : {&manualMs_, &depth_, &feedback_, &mix_}) s->prepare(sampleRate_, kSmoothingMs);
    for (auto& h : wetHpf_) h.setCoeffs(dsp::rbj::highpass(sampleRate_, hpfHz_));
    model_.prepare(sampleRate_);
    model_.snap(model_.target());
    polarityCoef_ = static_cast<float>(1.0 - std::exp(-1.0 / (kPolarityMs * 0.001 * sampleRate_)));
}

void FlangerNode::reset() noexcept {
    for (auto* s : {&manualMs_, &depth_, &feedback_, &mix_}) s->snapTo(s->target());
    model_.snap(model_.target());
    for (auto& l : line_) l.reset();
    clearModel();
    lfo_.reset();
    polarity_ = feedback_.target() < 0.0 ? -1.0f : 1.0f;
}

// The delay lines keep the input history (the through-zero reference reads
// it too): only the filter and feedback state belong to a model.
void FlangerNode::clearModel() noexcept {
    for (int c = 0; c < 2; ++c) {
        wetHpf_[c].reset();
        fb_[c] = 0.0f;
    }
}

void FlangerNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kModel: model_.request(static_cast<std::uint32_t>(std::clamp<long>(std::lround(value), 0, 1))); break;
    case kRate: rate_.setRate(std::clamp(value, 0.02, 5.0)); break;
    case kDepth: depth_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kManual: manualMs_.setTarget(std::clamp(value, 0.2, 5.0)); break;
    case kFeedback: feedback_.setTarget(std::clamp(value, -95.0, 95.0) * 0.01); break;
    case kMix: mix_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kStereo: stereo_ = std::clamp(value, 0.0, 180.0) / 360.0; break;
    case kWetHpf:
        hpfHz_ = std::clamp(value, kHpfOffHz, 1000.0);
        for (auto& h : wetHpf_) h.setCoeffs(dsp::rbj::highpass(sampleRate_, hpfHz_));
        break;
    case kSync: rate_.setSync(value); break;
    case kDivision: rate_.setDivision(value); break;
    default: break;
    }
}

// Wet delay in ms for an LFO value `mod` (−1..+1).
double FlangerNode::wetDelayMs(double manual, double depth, double mod) const noexcept {
    if (model_.current() == kThroughZero) {
        // Difference from the reference: Manual at depth 0, ±Manual at depth 100 %.
        return kTzReferenceMs + manual * ((1.0 - depth) + depth * mod);
    }
    // Exponential sweep: from manual/(1+3·depth) up to manual·(1+3·depth).
    return std::clamp(manual * std::pow(1.0 + 3.0 * depth, mod), kMinDelayMs, kMaxDelayMs);
}

void FlangerNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const double msToSamples = sampleRate_ * 0.001;
    const bool hpfOn = hpfHz_ > kHpfOffHz;
    rate_.apply(lfo_, sampleRate_, ctx.tempoBpm);
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        bool swapped = false;
        const float fade = model_.next(swapped);
        if (swapped) clearModel();
        const bool tz = model_.current() == kThroughZero;
        const double manual = manualMs_.next();
        const double depth = depth_.next();
        const auto fbRaw = static_cast<float>(feedback_.next());
        // The loop also fades with a model switch: the line then holds no
        // feedback of the old model when the new one reads it.
        const float fb = fade * (tz ? fbRaw * static_cast<float>(kTzFeedbackScale) : fbRaw);
        const auto mix = static_cast<float>(mix_.next());
        const double cycles = lfo_.cycles();
        lfo_.advance();
        // The wet voice flips with the sign of the feedback; glide the flip so
        // sweeping feedback through zero does not click.
        polarity_ += polarityCoef_ * ((fbRaw < 0.0f ? -1.0f : 1.0f) - polarity_);
        for (int c = 0; c < 2; ++c) {
            const auto mod = static_cast<double>(dsp::Lfo::at(dsp::LfoShape::Triangle, cycles + (c == 0 ? 0.0 : stereo_)));
            const float x = in.channels[c][i];
            // Read before write: read(0) is 1 sample old, hence the − 1.
            const float wet = line_[c].readFractional(wetDelayMs(manual, depth, mod) * msToSamples - 1.0);
            const float dry = tz ? line_[c].readFractional(kTzReferenceMs * msToSamples - 1.0) : x;
            line_[c].write(x + fb * wet);
            const float filtered = wetHpf_[c].process(wet); // keep the filter warm even when bypassed
            // Negative feedback also inverts the wet voice: notches move to the
            // odd harmonics of the delay, the classic "negative" flange.
            const float voice = polarity_ * (hpfOn ? filtered : wet);
            const float y = dry + mix * (voice - dry);
            out.channels[c][i] = fade < 1.0f ? x + fade * (y - x) : y;
        }
    }
}

} // namespace hep::nodes
