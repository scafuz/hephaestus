#include "hep/engine/nodes/autotune_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kHoldMs = 80.0;          // keep the correction through short consonants and breaths
constexpr float kMinConfidence = 0.6f;
constexpr double kHysteresisSemitones = 0.15;
constexpr double kMaxSpeedMs = 500.0;
constexpr double kCentreMs = 150.0;       // averaging that finds the centre of the vibrato
constexpr double kNewNoteSemitones = 0.75; // farther from the centre than this: a new note

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = AutotuneNode::kTypeId;
    d.name = "Autotune";
    d.category = "pitch";
    d.description = "Pitch correction to a key and scale, from natural to robotic";
    d.numInputs = 1;
    d.numOutputs = 1;
    d.params = {
        enumParam("key", "Key", {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}, 0)
            .withDescription("Root of the scale"),
        enumParam("scale", "Scale", {"Chromatic", "Major", "Minor", "Harmonic minor", "Major pentatonic", "Minor pentatonic", "Blues"}, 0)
            .withDescription("Notes the voice is pulled to; chromatic = every semitone"),
        continuousParam("speed", "Speed", "ms", 0.0, kMaxSpeedMs, 20.0, 0.0).withDecimals(0)
            .withDescription("Time to reach the note: 0 is the hard, robotic effect; 50–200 ms sounds natural"),
        continuousParam("amount", "Amount", "%", 0.0, 100.0, 100.0, 0.0).withDecimals(0)
            .withDescription("Share of the error corrected"),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 100.0, kSmoothingMs).withDecimals(0)
            .withDescription("Below 100 % the dry voice joins a few ms earlier: a doubler"),
        continuousParam("level", "Level", "dB", -24.0, 6.0, 0.0, kSmoothingMs).withStep(0.1),
        continuousParam("reference", "A4", "Hz", 430.0, 450.0, 440.0, 0.0).withStep(0.5).withGroup("Advanced"),
    };
    d.meters = {
        {"midi", "Note", "", MeterKind::Value, -1.0, 127.0},
        {"correction", "Correction", "ct", MeterKind::Value, -100.0, 100.0},
    };
    return d;
}

} // namespace

AutotuneNode::AutotuneNode() : descriptor_(makeDescriptor()) {}

std::unique_ptr<Node> AutotuneNode::create(const NodeConfig&) { return std::make_unique<AutotuneNode>(); }

void AutotuneNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    tracker_.prepare(sampleRate_);
    shifter_.prepare(sampleRate_);
    mix_.prepare(sampleRate_, kSmoothingMs);
    level_.prepare(sampleRate_, kSmoothingMs);
    updateSpeed();
}

void AutotuneNode::reset() noexcept {
    tracker_.reset();
    shifter_.reset();
    mix_.snapTo(mix_.target());
    level_.snapTo(level_.target());
    target_ = -1;
    centre_ = -1.0;
    lastEstimate_ = 0;
    wantedCents_ = 0.0;
    cents_ = 0.0;
    periodSamples_ = 0.0;
    holdLeft_ = 0;
    setMeter(kMeterNote, -1.0f);
    setMeter(kMeterCorrection, 0.0f);
}

void AutotuneNode::updateSpeed() noexcept {
    const double samples = speedMs_ * 0.001 * sampleRate_;
    glide_ = samples < 1.0 ? 1.0 : 1.0 - std::exp(-1.0 / samples);
}

void AutotuneNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kKey: key_ = static_cast<int>(std::lround(std::clamp(value, 0.0, 11.0))); target_ = -1; break;
    case kScale:
        scale_ = static_cast<dsp::Scale>(std::lround(std::clamp(value, 0.0, static_cast<double>(dsp::kScaleCount - 1))));
        target_ = -1;
        break;
    case kSpeed: speedMs_ = std::clamp(value, 0.0, kMaxSpeedMs); updateSpeed(); break;
    case kAmount: amount_ = std::clamp(value, 0.0, 100.0) * 0.01; break;
    case kMix: mix_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kLevel: level_.setTarget(dsp::dbToGain(std::clamp(value, -24.0, 6.0))); break;
    case kReference: referenceHz_ = std::clamp(value, 430.0, 450.0); break;
    default: break;
    }
}

// A new pitch estimate: choose the target note and the correction it needs.
void AutotuneNode::onEstimate() noexcept {
    const float hz = tracker_.hz();
    if (hz <= 0.0f || tracker_.confidence() < kMinConfidence) return; // keep the last correction (hold)
    const double midi = 69.0 + 12.0 * std::log2(static_cast<double>(hz) / referenceHz_);
    const std::uint64_t now = tracker_.samples();
    if (centre_ < 0.0 || std::fabs(midi - centre_) > kNewNoteSemitones) {
        centre_ = midi; // first pitch, or a new note: no lag
    } else {
        const double elapsed = static_cast<double>(now - lastEstimate_);
        centre_ += (1.0 - std::exp(-elapsed / (kCentreMs * 0.001 * sampleRate_))) * (midi - centre_);
    }
    lastEstimate_ = now;
    target_ = dsp::snapNote(centre_, target_, key_, scale_, kHysteresisSemitones);
    wantedCents_ = (target_ - midi) * 100.0 * amount_;
    periodSamples_ = sampleRate_ / static_cast<double>(hz);
    holdLeft_ = static_cast<std::uint64_t>(kHoldMs * 0.001 * sampleRate_);
}

void AutotuneNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        if (tracker_.push(x[i])) onEstimate();
        if (holdLeft_ > 0 && --holdLeft_ == 0) { // the pitch is gone: let go of the note
            target_ = -1;
            centre_ = -1.0;
            wantedCents_ = 0.0;
        }
        cents_ += glide_ * (wantedCents_ - cents_);
        const float wet = shifter_.process(x[i], std::exp2(cents_ / 1200.0), periodSamples_);
        const auto mix = static_cast<float>(mix_.next());
        y[i] = (x[i] + mix * (wet - x[i])) * static_cast<float>(level_.next());
    }
    setMeter(kMeterNote, static_cast<float>(target_));
    setMeter(kMeterCorrection, static_cast<float>(cents_));
}

} // namespace hep::nodes
