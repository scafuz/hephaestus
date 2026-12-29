#include "hep/engine/nodes/vocoder_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr std::uint32_t kBandChoices[] = {8, 16, 24, 32};
constexpr float kMakeup = 4.0f;       // a voiced band of a full-scale voice lands near the carrier's level
constexpr double kNoiseLevel = 0.25; // noise at 100 %
constexpr float kInvUint = 1.0f / 4294967296.0f;

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = VocoderNode::kTypeId;
    d.name = "Vocoder";
    d.category = "synth";
    d.version = 1;
    d.description = "Channel vocoder: the carrier (input 1) speaks with the voice on input 2";
    d.numInputs = 2;
    d.numOutputs = 2;
    d.inputNames = {"Carrier", "Voice"};
    d.inputRoles = {PortRole::Main, PortRole::Aux};
    d.outputNames = {"L", "R"};
    d.params = {
        enumParam("bands", "Bands", {"8", "16", "24", "32"}, 1)
            .withDescription("More bands: clearer words; fewer: a rougher, more robotic voice"),
        continuousParam("formant", "Formant", "st", -12.0, 12.0, 0.0, 0.0).withStep(0.5).withDecimals(1)
            .withDescription("Shifts the voice's formants: up sounds smaller, down bigger"),
        continuousParam("attack", "Attack", "ms", 1.0, 100.0, 5.0, 0.0).withTaper(ParamTaper::Logarithmic).withDecimals(0),
        continuousParam("release", "Release", "ms", 10.0, 500.0, 60.0, 0.0).withTaper(ParamTaper::Logarithmic).withDecimals(0),
        continuousParam("noise", "Noise", "%", 0.0, 100.0, 10.0, kSmoothingMs).withDecimals(0)
            .withDescription("Noise added to the carrier so that consonants come through"),
        continuousParam("sibilance", "Sibilance", "%", 0.0, 100.0, 30.0, kSmoothingMs).withDecimals(0)
            .withDescription("The voice's highs above 6 kHz, mixed straight in"),
        continuousParam("width", "Width", "%", 0.0, 100.0, 50.0, kSmoothingMs).withDecimals(0)
            .withDescription("Even bands to the left, odd bands to the right"),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 100.0, kSmoothingMs).withDecimals(0)
            .withDescription("0 % is the carrier alone"),
        continuousParam("level", "Level", "dB", -24.0, 12.0, 0.0, kSmoothingMs).withStep(0.1),
    };
    return d;
}

float onePoleCoef(double sampleRate, double ms) { return static_cast<float>(1.0 - std::exp(-1.0 / (ms * 0.001 * sampleRate))); }

} // namespace

VocoderNode::VocoderNode() : descriptor_(makeDescriptor()) {}

std::unique_ptr<Node> VocoderNode::create(const NodeConfig&) { return std::make_unique<VocoderNode>(); }

void VocoderNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (auto* s : {&noise_, &sibilanceLevel_, &width_, &mix_, &level_}) s->prepare(sampleRate_, kSmoothingMs);
    for (auto& f : sibilance_) f.setCoeffs(dsp::rbj::highpass(sampleRate_, kSibilanceHz));
    updateEnvelope();
    bandsDirty_ = true;
}

void VocoderNode::reset() noexcept {
    for (auto* s : {&noise_, &sibilanceLevel_, &width_, &mix_, &level_}) s->snapTo(s->target());
    for (auto& b : band_) {
        for (auto& f : b.analysis) f.reset();
        for (auto& f : b.synthesis) f.reset();
        b.envelope = 0.0f;
    }
    for (auto& f : sibilance_) f.reset();
}

void VocoderNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kBands: {
        const auto i = static_cast<std::size_t>(std::clamp<long>(std::lround(value), 0, 3));
        bandsDirty_ = bandsDirty_ || bands_ != kBandChoices[i];
        bands_ = kBandChoices[i];
        break;
    }
    case kFormant: {
        const double f = std::clamp(value, -12.0, 12.0);
        bandsDirty_ = bandsDirty_ || f != formant_;
        formant_ = f;
        break;
    }
    case kAttack: attackMs_ = std::clamp(value, 1.0, 100.0); updateEnvelope(); break;
    case kRelease: releaseMs_ = std::clamp(value, 10.0, 500.0); updateEnvelope(); break;
    case kNoise: noise_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01 * kNoiseLevel); break;
    case kSibilance: sibilanceLevel_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kWidth: width_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kMix: mix_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kLevel: level_.setTarget(dsp::dbToGain(std::clamp(value, -24.0, 12.0))); break;
    default: break;
    }
}

void VocoderNode::updateEnvelope() noexcept {
    attackCoef_ = onePoleCoef(sampleRate_, attackMs_);
    releaseCoef_ = onePoleCoef(sampleRate_, releaseMs_);
}

// Band centres and widths for the current count; called from process(), allocates nothing.
void VocoderNode::updateBands() noexcept {
    bandsDirty_ = false;
    const double ratio = std::pow(kHighHz / kLowHz, 1.0 / bands_);
    const double q = std::sqrt(ratio) / (ratio - 1.0);
    const double shift = std::pow(2.0, formant_ / 12.0);
    const double top = sampleRate_ * 0.45;
    for (std::uint32_t k = 0; k < bands_; ++k) {
        const double hz = kLowHz * std::pow(ratio, k + 0.5);
        const auto a = dsp::rbj::bandpass(sampleRate_, hz, q);
        const auto s = dsp::rbj::bandpass(sampleRate_, std::min(hz * shift, top), q);
        for (auto& f : band_[k].analysis) f.setCoeffs(a);
        for (auto& f : band_[k].synthesis) f.setCoeffs(s);
    }
    makeup_ = kMakeup;
}

float VocoderNode::noise() noexcept {
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return static_cast<float>(seed_) * kInvUint * 2.0f - 1.0f;
}

void VocoderNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    if (bandsDirty_) updateBands();
    const float* carrierIn = in.numChannels > 0 ? in.channels[0] : nullptr;
    const float* voiceIn = in.numChannels > 1 ? in.channels[1] : nullptr;
    float* left = out.channels[0];
    float* right = out.numChannels > 1 ? out.channels[1] : nullptr;
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const float dry = carrierIn ? carrierIn[i] : 0.0f;
        const float voice = voiceIn ? voiceIn[i] : 0.0f;
        const float carrier = dry + static_cast<float>(noise_.next()) * noise();
        const auto width = static_cast<float>(width_.next());
        float l = 0.0f, r = 0.0f;
        for (std::uint32_t k = 0; k < bands_; ++k) {
            Band& b = band_[k];
            const float level = std::fabs(b.analysis[1].process(b.analysis[0].process(voice)));
            b.envelope += (level > b.envelope ? attackCoef_ : releaseCoef_) * (level - b.envelope);
            const float y = b.synthesis[1].process(b.synthesis[0].process(carrier)) * b.envelope;
            const bool odd = (k & 1u) != 0;
            l += odd ? y * (1.0f - width) : y;
            r += odd ? y : y * (1.0f - width);
        }
        const float sib = sibilance_[1].process(sibilance_[0].process(voice)) * static_cast<float>(sibilanceLevel_.next());
        const auto mix = static_cast<float>(mix_.next());
        const auto gain = static_cast<float>(level_.next());
        const float wetL = l * makeup_ + sib;
        const float wetR = r * makeup_ + sib;
        left[i] = gain * (dry + mix * (wetL - dry));
        if (right) right[i] = gain * (dry + mix * (wetR - dry));
    }
}

} // namespace hep::nodes
