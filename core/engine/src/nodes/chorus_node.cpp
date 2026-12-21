#include "hep/engine/nodes/chorus_node.hpp"
#include "hep/engine/node_registry.hpp"

#include "hep/dsp/tempo.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 30.0;
constexpr double kMaxDepthMs = 5.0; // depth 100 % = ±5 ms

NodeDescriptor makeDescriptor(std::uint32_t inputs) {
    NodeDescriptor d;
    d.typeId = ChorusNode::kTypeId;
    d.name = "Chorus";
    d.category = "modulation";
    d.version = 2; // + model, sync, division
    d.description = "Stereo chorus: classic, tri-voice, dimension and vibrato";
    d.numInputs = inputs; // 2: stereo in, the dry path keeps the image
    d.numOutputs = 2;
    d.maxChannels = 2;
    if (inputs == 2) d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = {
        enumParam("model", "Model", {"Classic", "Tri", "Dimension", "Vibrato"}, ChorusNode::kClassic)
            .withDescription("Classic: 2 voices; Tri: 3 voices; Dimension: subtle and wide; Vibrato: wet only"),
        continuousParam("rate", "Rate", "Hz", 0.05, 8.0, 0.8, 0.0).withTaper(ParamTaper::Logarithmic).withDecimals(2),
        continuousParam("depth", "Depth", "%", 0.0, 100.0, 45.0, kSmoothingMs).withDecimals(0),
        continuousParam("delay", "Delay", "ms", 1.0, 20.0, 7.0, kSmoothingMs).withDecimals(1)
            .withDescription("Centre of the modulated delay"),
        continuousParam("spread", "Spread", "%", 0.0, 100.0, 80.0, 0.0).withDecimals(0)
            .withDescription("Stereo width: phase offset between the voices"),
        continuousParam("feedback", "Feedback", "%", 0.0, 90.0, 0.0, kSmoothingMs).withDecimals(0).withGroup("Advanced"),
        continuousParam("tone", "Tone", "Hz", 1000.0, 16000.0, 6000.0, 0.0).withTaper(ParamTaper::Logarithmic)
            .withDecimals(0).withGroup("Advanced").withDescription("Low-pass on the wet voices"),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 35.0, kSmoothingMs).withDecimals(0)
            .withDescription("100 % = vibrato"),
        enumParam("shape", "Shape", {"Sine", "Triangle"}, 0).withGroup("Advanced"),
        boolParam("sync", "Sync", false, 0.0).withGroup("Tempo").withDescription("Rate follows the tempo"),
        enumParam("division", "Division", dsp::divisionLabels(), dsp::kDivisionQuarter).withGroup("Tempo")
            .withDescription("One LFO cycle per division"),
    };
    return d;
}

} // namespace

ChorusNode::ChorusNode(std::uint32_t inputs) : descriptor_(makeDescriptor(inputs)), inputs_(inputs) { rate_.setRate(0.8); }

std::unique_ptr<Node> ChorusNode::create(const NodeConfig& config) {
    return std::make_unique<ChorusNode>(configUint(config, "channels", 1, 1, 2));
}

void ChorusNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    const auto maxSamples = static_cast<std::uint32_t>(std::ceil((kMaxDelayMs + kMaxDepthMs) * 0.001 * sampleRate_)) + 4;
    for (int c = 0; c < 2; ++c) {
        line_[c].prepare(maxSamples);
        tone_[c].setCutoff(sampleRate_, toneHz_);
    }
    for (auto* s : {&delayMs_, &depthMs_, &feedback_, &mix_}) s->prepare(sampleRate_, kSmoothingMs);
    model_.prepare(sampleRate_);
    model_.snap(model_.target());
}

void ChorusNode::reset() noexcept {
    for (auto* s : {&delayMs_, &depthMs_, &feedback_, &mix_}) s->snapTo(s->target());
    model_.snap(model_.target());
    for (auto& l : line_) l.reset();
    clearModel();
    lfo_.reset();
}

// The delay lines hold the input history every model reads: they stay, so
// the new model fades in on a full line (clearing it would gap the voices).
void ChorusNode::clearModel() noexcept {
    for (int c = 0; c < 2; ++c) {
        tone_[c].reset();
        fb_[c] = 0.0f;
    }
}

void ChorusNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kModel: model_.request(static_cast<std::uint32_t>(std::clamp<long>(std::lround(value), 0, 3))); break;
    case kRate: rate_.setRate(std::clamp(value, 0.05, 8.0)); break;
    case kDepth: depthMs_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01 * kMaxDepthMs); break;
    case kDelay: delayMs_.setTarget(std::clamp(value, 1.0, 20.0)); break;
    case kSpread: spread_ = std::clamp(value, 0.0, 100.0) * 0.005; break;
    case kFeedback: feedback_.setTarget(std::clamp(value, 0.0, 90.0) * 0.01); break;
    case kTone:
        toneHz_ = std::clamp(value, 1000.0, 16000.0);
        for (auto& t : tone_) t.setCutoff(sampleRate_, toneHz_);
        break;
    case kMix: mix_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kShape: shape_ = std::lround(value) == 1 ? dsp::LfoShape::Triangle : dsp::LfoShape::Sine; break;
    case kSync: rate_.setSync(value); break;
    case kDivision: rate_.setDivision(value); break;
    default: break;
    }
}

// Raw (unfiltered) read of side c's line at LFO position `cyclesAt`.
float ChorusNode::voice(int c, double cyclesAt, const Frame& f) const noexcept {
    const auto mod = static_cast<double>(dsp::Lfo::at(shape_, cyclesAt));
    return line_[c].readFractional((f.centre + f.depth * mod) * sampleRate_ * 0.001 - 1.0);
}

// The wet signal of each side for the current model; fb_ gets what feeds back.
void ChorusNode::wetPair(const Frame& f, float wet[2]) noexcept {
    constexpr double kThird = 1.0 / 3.0;
    const std::uint32_t model = model_.current();
    if (model == kDimension) {
        const Frame d{f.centre, f.depth * kDimensionDepth, f.fb, f.mix, f.cycles};
        float v[2];
        for (int c = 0; c < 2; ++c) v[c] = tone_[c].process(voice(c, f.cycles + (c == 0 ? 0.0 : 0.5), d));
        for (int c = 0; c < 2; ++c) {
            wet[c] = (v[c] - kDimensionCross * v[1 - c]) / (1.0f - kDimensionCross);
            fb_[c] = v[c];
        }
        return;
    }
    for (int c = 0; c < 2; ++c) {
        const double at = f.cycles + (c == 0 ? 0.0 : spread_);
        float raw = voice(c, at, f);
        if (model == kTri) raw = (raw + voice(c, at + kThird, f) + voice(c, at + 2.0 * kThird, f)) * static_cast<float>(kThird);
        wet[c] = tone_[c].process(raw);
        fb_[c] = wet[c];
    }
}

void ChorusNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* xs[2] = {in.channels[0], in.channels[inputs_ == 2 ? 1 : 0]};
    rate_.apply(lfo_, sampleRate_, ctx.tempoBpm);
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        bool swapped = false;
        const float fade = model_.next(swapped);
        if (swapped) clearModel();
        const bool vibrato = model_.current() == kVibrato;
        Frame f{};
        f.centre = delayMs_.next();
        f.depth = std::min(depthMs_.next(), f.centre - 0.5); // never reads ahead of the write head
        const auto fb = static_cast<float>(feedback_.next());
        const auto mix = static_cast<float>(mix_.next());
        f.fb = vibrato ? 0.0f : fb; // vibrato: the wet voice alone
        f.mix = vibrato ? 1.0f : mix;
        f.cycles = lfo_.cycles();
        lfo_.advance();
        float wet[2];
        wetPair(f, wet);
        for (int c = 0; c < 2; ++c) {
            const float x = xs[c][i];
            line_[c].write(x + fade * f.fb * fb_[c]); // no old-model feedback left in the line after a switch
            const float y = x + f.mix * (wet[c] - x);
            out.channels[c][i] = fade < 1.0f ? x + fade * (y - x) : y;
        }
    }
}

std::uint32_t ChorusNode::tailSamples() const noexcept {
    // Feedback loop of `delay` decays by |fb| per pass: −60 dB after ln(1000)/−ln|fb| passes.
    const double fb = std::clamp(std::abs(feedback_.target()), 0.0, 0.99);
    const double passes = fb < 0.001 ? 1.0 : std::log(1000.0) / -std::log(fb);
    const double seconds = (passes + 1.0) * delayMs_.target() * 0.001 + kTailMarginS;
    return static_cast<std::uint32_t>(sampleRate_ * seconds);
}

} // namespace hep::nodes
