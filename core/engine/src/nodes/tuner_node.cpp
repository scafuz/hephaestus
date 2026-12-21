#include "hep/engine/nodes/tuner_node.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kMuteRampMs = 10.0;
constexpr float kYinThreshold = 0.15f;
constexpr float kGateMeanSquare = 1e-5f; // ≈ −50 dBFS RMS: below, no pitch

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = TunerNode::kTypeId;
    d.name = "Tuner";
    d.category = "utility";
    d.description = "Chromatic tuner with output mute";
    d.numInputs = 1;
    d.numOutputs = 1;
    d.params = {
        boolParam("mute", "Mute", false, kMuteRampMs).withDescription("Silence the output while tuning"),
        continuousParam("reference", "A4", "Hz", 430.0, 450.0, 440.0, 0.0).withStep(0.5),
    };
    d.meters = {
        {"midi", "Note", "", MeterKind::Value, -1.0, 127.0},
        {"cents", "Cents", "ct", MeterKind::Value, -50.0, 50.0},
        {"freq", "Freq", "Hz", MeterKind::Value, 0.0, 2000.0},
    };
    return d;
}

} // namespace

TunerNode::TunerNode() : descriptor_(makeDescriptor()) {}

std::unique_ptr<Node> TunerNode::create(const NodeConfig&) { return std::make_unique<TunerNode>(); }

void TunerNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    gain_.prepare(sampleRate_, kMuteRampMs);
}

void TunerNode::reset() noexcept {
    gain_.snapTo(gain_.target());
    accum_ = 0.0f;
    accumCount_ = 0;
    ring_.fill(0.0f);
    ringPos_ = 0;
    sinceHop_ = 0;
    nextLag_ = 0;
    setMeter(kMeterMidi, -1.0f);
    setMeter(kMeterCents, 0.0f);
    setMeter(kMeterFreq, 0.0f);
}

void TunerNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kMute: gain_.setTarget(value >= 0.5 ? 0.0 : 1.0); break;
    case kReference: referenceHz_ = std::clamp(value, 430.0, 450.0); break;
    default: break;
    }
}

void TunerNode::push(float decimated) noexcept {
    ring_[ringPos_] = decimated;
    ringPos_ = (ringPos_ + 1) % kFrame;
    if (++sinceHop_ < kHop || nextLag_ != 0) return; // still filling, or busy with the previous frame
    sinceHop_ = 0;
    for (std::uint32_t i = 0; i < kFrame; ++i) frame_[i] = ring_[(ringPos_ + i) % kFrame]; // oldest first
    nextLag_ = 1;
}

// YIN step 2: d(τ) = Σ (x[j] − x[j+τ])², a few lags per call.
void TunerNode::analyseSome() noexcept {
    const std::uint32_t end = std::min(kMaxLag + 1, nextLag_ + kLagsPerCall);
    for (std::uint32_t tau = nextLag_; tau < end; ++tau) {
        float sum = 0.0f;
        for (std::uint32_t j = 0; j < kWindow; ++j) {
            const float d = frame_[j] - frame_[j + tau];
            sum += d * d;
        }
        diff_[tau] = sum;
    }
    nextLag_ = end;
    if (nextLag_ > kMaxLag) {
        finish();
        nextLag_ = 0;
    }
}

// YIN steps 3–5: cumulative mean normalisation, absolute threshold, parabolic
// interpolation; then the nearest note against the reference.
void TunerNode::finish() noexcept {
    float energy = 0.0f;
    for (std::uint32_t j = 0; j < kWindow; ++j) energy += frame_[j] * frame_[j];
    if (energy / kWindow < kGateMeanSquare) {
        setMeter(kMeterMidi, -1.0f);
        setMeter(kMeterFreq, 0.0f);
        return;
    }
    std::array<float, kMaxLag + 1> cmnd{};
    cmnd[0] = 1.0f;
    float running = 0.0f;
    for (std::uint32_t tau = 1; tau <= kMaxLag; ++tau) {
        running += diff_[tau];
        cmnd[tau] = running > 0.0f ? diff_[tau] * static_cast<float>(tau) / running : 1.0f;
    }
    std::uint32_t best = 0;
    for (std::uint32_t tau = kMinLag; tau < kMaxLag; ++tau) {
        if (cmnd[tau] < kYinThreshold) {
            while (tau + 1 < kMaxLag && cmnd[tau + 1] < cmnd[tau]) ++tau; // walk down to the dip
            best = tau;
            break;
        }
    }
    if (best == 0) {
        setMeter(kMeterMidi, -1.0f);
        setMeter(kMeterFreq, 0.0f);
        return;
    }
    const float a = cmnd[best - 1], b = cmnd[best], c = cmnd[best + 1];
    const float den = a - 2.0f * b + c;
    const double lag = best + (std::fabs(den) > 1e-9f ? 0.5 * static_cast<double>(a - c) / static_cast<double>(den) : 0.0);
    const double hz = sampleRate_ / kDecimation / lag;
    const double midi = 69.0 + 12.0 * std::log2(hz / referenceHz_);
    const double note = std::round(midi);
    setMeter(kMeterMidi, static_cast<float>(note));
    setMeter(kMeterCents, static_cast<float>((midi - note) * 100.0));
    setMeter(kMeterFreq, static_cast<float>(hz));
}

void TunerNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        accum_ += x[i];
        if (++accumCount_ == kDecimation) {
            push(accum_ / kDecimation); // boxcar: crude but enough for the fundamental
            accum_ = 0.0f;
            accumCount_ = 0;
        }
        y[i] = x[i] * static_cast<float>(gain_.next());
    }
    if (nextLag_ != 0) analyseSome();
}

} // namespace hep::nodes
