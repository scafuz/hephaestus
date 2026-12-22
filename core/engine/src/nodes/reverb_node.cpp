#include "hep/engine/nodes/reverb_node.hpp"
#include "hep/engine/node_registry.hpp"

#include "hep/dsp/gain.hpp"
#include "hep/dsp/tempo.hpp"
#include "hep/dsp/wet_mix.hpp"
#include "reverb_models.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

using namespace reverb;

constexpr double kSmoothingMs = 30.0;
constexpr double kModelFadeMs = 15.0;
constexpr double kMinDecay = 0.2;
constexpr double kMaxDecay = 20.0;
constexpr float kRandomModShare = 0.5f; // tank modulation: half sine, half smooth random (never repeats)
// Ducking, as on the delay at its default threshold: from −40 dBFS (none) to −20 dBFS (full depth).
constexpr double kDuckAttackMs = 2.0;
constexpr double kDuckReleaseMs = 250.0;
constexpr float kDuckFloor = 0.01f;
constexpr float kDuckFull = 0.1f;
constexpr double kHfRatioAtFullDamping = 0.08; // highs decay 12.5× faster at damping 100 %
constexpr double kSpringToneHz = 6500.0;
constexpr double kSpringToneAtFullDamping = 0.3;
constexpr float kMaxSpringModMs = 0.3f;
constexpr double kMaxFdnMs =
    static_cast<double>(kFdnLengthsMs.back() * kMaxLengthScale * kMaxSizeScale + kMaxModDepthMs) + 4.0;
constexpr double kMaxSpringMs = static_cast<double>(kSpringLengthsMs.back() * kMaxSizeScale + kMaxSpringModMs) + 4.0;
constexpr double kMaxEarlyMs = static_cast<double>(kEarlyRight.back().ms * kMaxErScale * kMaxSizeScale) + 4.0;
constexpr double kMaxDiffuserMs = static_cast<double>(kDiffuserMs[2] * kMaxDiffuserScale) + 2.0;

std::vector<std::string> modelLabels() { return {kModelLabels.begin(), kModelLabels.end()}; }

NodeDescriptor makeDescriptor(std::uint32_t inputs) {
    NodeDescriptor d;
    d.typeId = ReverbNode::kTypeId;
    d.name = "Reverb";
    d.category = "reverb";
    d.version = 3; // v2: models, decay as RT60 in seconds; v3: mix law (dry at unity to 50 %), kill dry, bass, ducking
    d.description = "Stereo reverb: room, hall, plate, spring, ambient, shimmer";
    d.numInputs = inputs; // 2: stereo in, the dry path keeps the image
    d.numOutputs = 2;
    d.maxChannels = 2;
    if (inputs == 2) d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = {
        enumParam("model", "Model", modelLabels(), kHall)
            .withDescription("Room, Hall, Plate, Spring, Ambient or Shimmer (octave-up tail)"),
        continuousParam("decay", "Decay", "s", kMinDecay, kMaxDecay, 2.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(1)
            .withDescription("Time for the tail to fall by 60 dB (RT60)"),
        continuousParam("size", "Size", "%", 0.0, 100.0, 50.0, kSmoothingMs).withDecimals(0)
            .withDescription("Space dimensions: reflection spacing and echo density"),
        continuousParam("predelay_ms", "Pre-delay", "ms", 0.0, ReverbNode::kMaxPreDelayMs, 15.0, kSmoothingMs)
            .withDecimals(0).withDescription("Gap before the reverb starts"),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 25.0, kSmoothingMs).withDecimals(0),
        continuousParam("shimmer", "Shimmer", "%", 0.0, 100.0, 50.0, kSmoothingMs).withDecimals(0)
            .withDescription("Shimmer model: how much of the tail climbs an octave"),
        continuousParam("damping", "Damping", "%", 0.0, 100.0, 45.0, kSmoothingMs).withDecimals(0)
            .withGroup("Tone").withDescription("High-frequency decay: at 100 % highs die 12× faster than lows"),
        continuousParam("low_cut", "Low Cut", "Hz", 20.0, 1000.0, 150.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withGroup("Tone")
            .withDescription("High-pass on the reverb only"),
        continuousParam("high_cut", "High Cut", "Hz", 1000.0, 20000.0, 9000.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withGroup("Tone")
            .withDescription("Low-pass on the reverb only"),
        continuousParam("diffusion", "Diffusion", "%", 0.0, 100.0, 70.0, kSmoothingMs).withDecimals(0)
            .withGroup("Advanced").withDescription("Echo density of the attack (Spring: chirp amount)"),
        continuousParam("modulation", "Modulation", "%", 0.0, 100.0, 30.0, kSmoothingMs).withDecimals(0)
            .withGroup("Advanced").withDescription("Slow movement in the tail: smooths ringing, adds lushness"),
        continuousParam("width", "Width", "%", 0.0, 100.0, 100.0, kSmoothingMs).withDecimals(0).withGroup("Stereo"),
        boolParam("sync", "Sync", false, 0.0).withGroup("Tempo").withDescription("Pre-delay follows the tempo"),
        enumParam("division", "Division", dsp::divisionLabels(), dsp::kDivisionQuarter).withGroup("Tempo"),
        boolParam("kill_dry", "Kill Dry", false, 0.0).withDescription("Reverb only, no dry: for parallel loops and wet sends"),
        continuousParam("bass", "Bass Decay", "×", 0.5, 2.5, 1.0, kSmoothingMs).withDecimals(2).withGroup("Tone")
            .withDescription("Low frequencies decay this many times as long (Spring: no effect)"),
        continuousParam("crossover", "Crossover", "Hz", 100.0, 1000.0, 300.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withGroup("Tone")
            .withDescription("Where Bass Decay takes over"),
        continuousParam("ducking", "Ducking", "dB", -24.0, 0.0, 0.0, kSmoothingMs).withDecimals(1)
            .withDescription("Reverb attenuation while you play; 0 = off"),
    };
    return d;
}

float msToSamples(double ms, double sampleRate) { return static_cast<float>(ms * 0.001 * sampleRate); }

std::uint32_t samplesFor(double ms, double sampleRate) {
    return static_cast<std::uint32_t>(std::ceil(ms * 0.001 * sampleRate));
}

} // namespace

ReverbNode::ReverbNode(std::uint32_t inputs) : descriptor_(makeDescriptor(inputs)), inputs_(inputs) {}

std::unique_ptr<Node> ReverbNode::create(const NodeConfig& config) {
    return std::make_unique<ReverbNode>(configUint(config, "channels", 1, 1, 2));
}

void ReverbNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    preLine_.prepare(samplesFor(kMaxPreDelayMs + kMaxEarlyMs, sampleRate_) + 4);
    for (auto& d : diffusers_) d.prepare(samplesFor(kMaxDiffuserMs, sampleRate_));
    for (std::size_t k = 0; k < 2; ++k) {
        onsetLeftDelay_[k] = samplesFor(static_cast<double>(kOnsetLeftMs[k]), sampleRate_);
        onsetRightDelay_[k] = samplesFor(static_cast<double>(kOnsetRightMs[k]), sampleRate_);
        onsetLeft_[k].prepare(onsetLeftDelay_[k]);
        onsetRight_[k].prepare(onsetRightDelay_[k]);
    }
    fdn_.prepare(sampleRate_, samplesFor(kMaxFdnMs, sampleRate_));
    spring_.prepare(sampleRate_, samplesFor(kMaxSpringMs, sampleRate_));
    switch_.prepare(sampleRate_, kModelFadeMs);
    switch_.snap(model_);
    for (auto* s : {&preDelaySamples_, &mix_, &width_}) s->prepare(sampleRate_, kSmoothingMs);
    const double controlRate = sampleRate_ / static_cast<double>(dsp::kControlInterval);
    for (auto* s : {&decay_, &size_, &damping_, &diffusion_, &modulation_, &shimmer_, &lowCutHz_, &highCutHz_, &bass_,
                    &crossoverHz_}) {
        s->prepare(controlRate, kSmoothingMs);
    }
    ducker_.prepare(sampleRate_, kDuckAttackMs, kDuckReleaseMs);
    updatePreDelayTarget(tempoBpm_);
}

void ReverbNode::reset() noexcept {
    for (auto* s : {&preDelaySamples_, &mix_, &width_, &decay_, &size_, &damping_, &diffusion_, &modulation_,
                    &shimmer_, &lowCutHz_, &highCutHz_, &bass_, &crossoverHz_}) {
        s->snapTo(s->target());
    }
    preLine_.reset();
    ducker_.reset();
    switch_.snap(model_);
    clearTanks();
    control_.reset();
    updateControls(true);
}

void ReverbNode::clearTanks() noexcept {
    for (auto& d : diffusers_) d.reset();
    for (auto& d : onsetLeft_) d.reset();
    for (auto& d : onsetRight_) d.reset();
    fdn_.reset();
    spring_.reset();
    for (auto& f : lowCut_) f.reset();
    for (auto& f : highCut_) f.reset();
}

void ReverbNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    const double pct = std::clamp(value, 0.0, 100.0);
    switch (paramIndex) {
    case kModel:
        model_ = std::min<std::uint32_t>(static_cast<std::uint32_t>(std::lround(std::max(value, 0.0))),
                                         kModelCount - 1);
        switch_.request(model_);
        break;
    case kDecay: decay_.setTarget(std::clamp(value, kMinDecay, kMaxDecay)); break;
    case kSize: size_.setTarget(pct); break;
    case kPreDelayMs: preDelayMs_ = std::clamp(value, 0.0, kMaxPreDelayMs); updatePreDelayTarget(tempoBpm_); break;
    case kMix: mix_.setTarget(pct * 0.01); break;
    case kShimmer: shimmer_.setTarget(pct * 0.01); break;
    case kDamping: damping_.setTarget(pct * 0.01); break;
    case kLowCut: lowCutHz_.setTarget(std::clamp(value, 20.0, 1000.0)); break;
    case kHighCut: highCutHz_.setTarget(std::clamp(value, 1000.0, 20000.0)); break;
    case kDiffusion: diffusion_.setTarget(pct * 0.01); break;
    case kModulation: modulation_.setTarget(pct * 0.01); break;
    case kWidth: width_.setTarget(pct * 0.01); break;
    case kSync: sync_ = value >= 0.5; updatePreDelayTarget(tempoBpm_); break;
    case kDivision:
        division_ = std::min<std::uint32_t>(static_cast<std::uint32_t>(std::lround(std::max(value, 0.0))),
                                            static_cast<std::uint32_t>(dsp::kDivisionCount - 1));
        updatePreDelayTarget(tempoBpm_);
        break;
    case kKillDry: killDry_ = value >= 0.5; break;
    case kBass: bass_.setTarget(std::clamp(value, 0.5, 2.5)); break;
    case kCrossover: crossoverHz_.setTarget(std::clamp(value, 100.0, 1000.0)); break;
    case kDucking: duckDepth_ = static_cast<float>(hep::dsp::dbToGain(std::clamp(value, -24.0, 0.0))); break;
    default: break;
    }
}

// Free-running pre-delay from `predelay_ms`; with sync, one note division at
// the global tempo (clamped to the maximum).
void ReverbNode::updatePreDelayTarget(double tempoBpm) noexcept {
    tempoBpm_ = tempoBpm;
    const double ms =
        sync_ ? std::min(dsp::divisionSeconds(division_, tempoBpm) * 1000.0, kMaxPreDelayMs) : preDelayMs_;
    preDelaySamples_.setTarget(ms * 0.001 * sampleRate_);
}

void ReverbNode::updateControls(bool snap) noexcept {
    const Controls c{decay_.next(),      size_.next(), damping_.next(), diffusion_.next(),
                     modulation_.next(), shimmer_.next(), bass_.next(),  crossoverHz_.next()};
    const std::uint32_t model = switch_.current();
    if (model == kSpring) {
        configureSpring(c, snap);
    } else {
        configureFdn(c, snap);
    }
    // Tail energy grows with RT60 / line length: give back the size part fully
    // and half of the decay part (level ∝ RT60^¼), so longer decays still bloom.
    wetGain_ = kTunings[model].trim *
               static_cast<float>(std::pow(c.decay, -0.25) * std::sqrt(static_cast<double>(sizeScale(c.size))));
    const double lowCut = lowCutHz_.next();
    const double highCut = highCutHz_.next();
    for (std::size_t ch = 0; ch < 2; ++ch) {
        lowCut_[ch].setCoeffs(sampleRate_, lowCut, 0.7071);
        highCut_[ch].setCoeffs(sampleRate_, highCut, 0.7071);
    }
}

void ReverbNode::configureFdn(const Controls& c, bool snap) noexcept {
    const auto& t = kTunings[switch_.current()];
    const float scale = sizeScale(c.size);
    dsp::FdnTank::Settings s;
    for (std::size_t i = 0; i < s.lengths.size(); ++i) {
        s.lengths[i] = msToSamples(static_cast<double>(kFdnLengthsMs[i] * t.lengthScale * scale), sampleRate_);
    }
    s.rt60 = c.decay;
    const double hf = std::pow(kHfRatioAtFullDamping, c.damping) * static_cast<double>(t.hfBias);
    s.hfRatio = std::min(hf, 1.0);
    s.bassRatio = c.bass;
    s.crossoverHz = c.crossover;
    s.modDepth = msToSamples(c.modulation * static_cast<double>(t.modDepthMs), sampleRate_);
    s.shimmer = switch_.current() == kShimmer ? static_cast<float>(c.shimmer) : 0.0f;
    // Shimmer keeps a pure sine wobble: the octave shifter in its loop would
    // double random jitter on every pass and smear the octave.
    s.randomShare = switch_.current() == kShimmer ? 0.0f : kRandomModShare;
    fdn_.configure(s, dsp::kControlInterval, snap);

    const auto diffusion = static_cast<float>(c.diffusion);
    for (std::size_t k = 0; k < kDiffusers; ++k) {
        diffuserGain_[k] = std::min(diffusion * kDiffuserGain[k] * t.diffusionScale, kMaxDiffuserGain);
    }
    erLevel_ = t.erLevel;
    onsetLevel_ = t.onset;
    for (std::size_t k = 0; k < kEarlyTaps; ++k) {
        erLeft_[k] = msToSamples(static_cast<double>(kEarlyLeft[k].ms * t.erScale * scale), sampleRate_);
        erRight_[k] = msToSamples(static_cast<double>(kEarlyRight[k].ms * t.erScale * scale), sampleRate_);
    }
    if (snap) {
        configureDiffusers();
        fdn_.setModRate(static_cast<double>(t.modRate));
    }
}

void ReverbNode::configureDiffusers() noexcept {
    const auto& t = kTunings[switch_.current()];
    for (std::size_t k = 0; k < kDiffusers; ++k) {
        const double ms = static_cast<double>(kDiffuserMs[k] * t.diffuserScale);
        const auto n = static_cast<std::uint32_t>(std::lround(msToSamples(ms, sampleRate_)));
        diffuserDelay_[k] = std::max<std::uint32_t>(1, n);
    }
}

void ReverbNode::configureSpring(const Controls& c, bool snap) noexcept {
    const float scale = sizeScale(c.size);
    dsp::SpringTank::Settings s;
    for (std::size_t i = 0; i < s.lengths.size(); ++i) {
        s.lengths[i] = msToSamples(static_cast<double>(kSpringLengthsMs[i] * scale), sampleRate_);
    }
    s.rt60 = c.decay;
    s.toneHz = kSpringToneHz * std::pow(kSpringToneAtFullDamping, c.damping);
    s.dispersion = 0.5f + 0.3f * static_cast<float>(c.diffusion);
    s.modDepth = msToSamples(c.modulation * static_cast<double>(kMaxSpringModMs), sampleRate_);
    spring_.configure(s, dsp::kControlInterval, snap);
    erLevel_ = 0.0f;
    onsetLevel_ = 0.0f;
}

dsp::StereoSample ReverbNode::earlyReflections(float preDelaySamples) const noexcept {
    float l = 0.0f;
    float r = 0.0f;
    for (std::size_t k = 0; k < kEarlyTaps; ++k) {
        l += kEarlyLeft[k].gain * preLine_.readFractional(static_cast<double>(preDelaySamples + erLeft_[k]));
        r += kEarlyRight[k].gain * preLine_.readFractional(static_cast<double>(preDelaySamples + erRight_[k]));
    }
    return {l * erLevel_, r * erLevel_};
}

dsp::StereoSample ReverbNode::renderWet(float input, float preDelaySamples) noexcept {
    if (switch_.current() == kSpring) return spring_.process(input);
    float x = input;
    for (std::size_t k = 0; k < kDiffusers; ++k) x = diffusers_[k].process(x, diffuserDelay_[k], diffuserGain_[k]);
    dsp::StereoSample wet = fdn_.process(x);
    if (onsetLevel_ > 0.0f) {
        float l = x;
        float r = x;
        for (std::size_t k = 0; k < 2; ++k) {
            l = onsetLeft_[k].process(l, onsetLeftDelay_[k], kOnsetGain);
            r = onsetRight_[k].process(r, onsetRightDelay_[k], kOnsetGain);
        }
        wet.left += onsetLevel_ * l;
        wet.right += onsetLevel_ * r;
    }
    if (erLevel_ > 0.0f) {
        const auto er = earlyReflections(preDelaySamples);
        wet.left += er.left;
        wet.right += er.right;
    }
    return wet;
}

void ReverbNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    updatePreDelayTarget(ctx.tempoBpm); // no-op unless sync is on and the tempo moved
    const float* inL = in.channels[0];
    const float* inR = in.channels[inputs_ == 2 ? 1 : 0];
    float* outL = out.channels[0];
    float* outR = out.channels[1];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        bool swapped = false;
        const float fade = switch_.next(swapped);
        const bool due = control_.tick();
        if (swapped) {
            clearTanks(); // the new model starts from silence, at the fade's silent sample
            updateControls(true);
        } else if (due) {
            updateControls(false);
        }

        preLine_.write(0.5f * (inL[i] + inR[i]));
        const auto pre = static_cast<float>(preDelaySamples_.next());
        const float input = preLine_.readFractional(static_cast<double>(pre));
        // The tank input fades with the model switch too: the new model starts
        // from silence and must not see the input switched on abruptly.
        const dsp::StereoSample raw = renderWet(input * fade, pre);
        float l = highCut_[0].process(lowCut_[0].process(raw.left * wetGain_).high).low;
        float r = highCut_[1].process(lowCut_[1].process(raw.right * wetGain_).high).low;

        const auto w = static_cast<float>(width_.next());
        const float mid = 0.5f * (l + r);
        const float side = 0.5f * (l - r) * w;
        l = mid + side;
        r = mid - side;
        const auto gains = dsp::mixGains(static_cast<float>(mix_.next()), killDry_);
        const float env = ducker_.process(std::max(std::fabs(inL[i]), std::fabs(inR[i])));
        const float duck = std::clamp((env - kDuckFloor) / (kDuckFull - kDuckFloor), 0.0f, 1.0f);
        const float wet = gains.wet * fade * (1.0f - duck * (1.0f - duckDepth_));
        outL[i] = inL[i] * gains.dry + wet * l;
        outR[i] = inR[i] * gains.dry + wet * r;
    }
}

std::uint32_t ReverbNode::tailSamples() const noexcept {
    const double shimmerStretch = model_ == kShimmer ? 2.0 : 1.0; // octave regenerations linger
    const double seconds = decay_.target() * shimmerStretch + (kMaxPreDelayMs + kMaxEarlyMs) * 0.001;
    return static_cast<std::uint32_t>(std::ceil(seconds * sampleRate_));
}

} // namespace hep::nodes
