#include "hep/engine/nodes/synth_node.hpp"
#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kSilentDb = -60.0;        // level and dry at their minimum are off
constexpr double kFastAttackMs = 1.0, kFastReleaseMs = 30.0;
constexpr double kSlowAttackMs = 40.0, kSlowReleaseMs = 400.0;
constexpr float kOnsetRatio = 1.8f;        // fast envelope over slow: a new pick
constexpr double kRefractoryMs = 60.0;     // no second onset right after one
constexpr double kVelocityWindowMs = 12.0; // pick strength is the peak in this window
constexpr double kCloseRatio = 0.4;        // gate closes 8 dB under the threshold...
constexpr double kCloseHoldMs = 15.0;      // ...held this long
constexpr double kAfterPickShare = 0.8;    // a note's first pitch: most of its window after the pick
constexpr double kPendingMs = 150.0;       // no pitch by then: play the last one
constexpr float kMinConfidence = 0.75f;
constexpr double kBendCents = 100.0;       // closer moves are followed at once (bends, vibrato)
constexpr std::uint32_t kJumpConfirmations = 2; // farther moves need two agreeing estimates
constexpr double kAgreeCents = 30.0;
constexpr double kMinFollowMs = 5.0;       // pitch smoothing even with glide 0 (no zipper)
constexpr double kEnvOctaves = 5.0;        // filter envelope 100 % = +5 octaves
constexpr double kMiddleC = 261.63;
constexpr float kVoiceGain = 0.35f;        // oscillators sum to ≈ 0 dBFS peaks
constexpr double kMinVelocityDb = -40.0;   // pick peaks from −40 dBFS (soft) to 0 dBFS (hard)

std::vector<std::string> waveLabels() { return {"Saw", "Square", "Triangle", "Sine"}; }

std::vector<ParamDescriptor> makeParams() {
    using enum ParamTaper;
    return {
        continuousParam("cutoff", "Cutoff", "Hz", 40.0, 12000.0, 1500.0, kSmoothingMs).withTaper(Logarithmic).withDecimals(0),
        continuousParam("resonance", "Resonance", "%", 0.0, 100.0, 20.0, kSmoothingMs).withDecimals(0),
        continuousParam("filter_env", "Filter Env", "%", -100.0, 100.0, 50.0, kSmoothingMs).withDecimals(0)
            .withDescription("How far each note opens the filter (negative closes it)"),
        continuousParam("glide", "Glide", "ms", 0.0, 1000.0, 40.0, 0.0).withDecimals(0)
            .withDescription("Slide time between legato notes"),
        continuousParam("level", "Synth", "dB", kSilentDb, 12.0, 0.0, kSmoothingMs).withDecimals(1)
            .withDescription("Synth level; minimum = off"),
        continuousParam("dry", "Dry", "dB", kSilentDb, 0.0, kSilentDb, kSmoothingMs).withDecimals(1)
            .withDescription("Guitar level mixed in; minimum = off"),
        enumParam("wave1", "Wave 1", waveLabels(), 0).withGroup("Oscillators"),
        enumParam("wave2", "Wave 2", waveLabels(), 0).withGroup("Oscillators"),
        continuousParam("interval", "Interval", "st", -24.0, 24.0, 0.0, 0.0).withStep(1.0).withDecimals(0)
            .withGroup("Oscillators").withDescription("Oscillator 2 pitch, in semitones"),
        continuousParam("detune", "Detune", "ct", 0.0, 50.0, 8.0, 0.0).withDecimals(0).withGroup("Oscillators"),
        continuousParam("osc_mix", "Osc Mix", "%", 0.0, 100.0, 50.0, 0.0).withDecimals(0).withGroup("Oscillators")
            .withDescription("Balance between oscillator 1 and 2"),
        continuousParam("sub", "Sub", "%", 0.0, 100.0, 0.0, 0.0).withDecimals(0).withGroup("Oscillators")
            .withDescription("Square one octave down"),
        continuousParam("noise", "Noise", "%", 0.0, 100.0, 0.0, 0.0).withDecimals(0).withGroup("Oscillators"),
        continuousParam("octave", "Octave", "", -2.0, 2.0, 0.0, 0.0).withStep(1.0).withDecimals(0).withGroup("Oscillators"),
        enumParam("filter", "Filter", {"LP 24", "LP 12", "BP", "HP"}, SynthNode::kLowpass24).withGroup("Filter"),
        continuousParam("filter_decay", "Filter Decay", "ms", 10.0, 5000.0, 400.0, 0.0).withTaper(Logarithmic)
            .withDecimals(0).withGroup("Filter"),
        continuousParam("keytrack", "Key Track", "%", 0.0, 100.0, 50.0, 0.0).withDecimals(0).withGroup("Filter")
            .withDescription("Cutoff follows the note"),
        continuousParam("attack", "Attack", "ms", 1.0, 5000.0, 5.0, 0.0).withTaper(Logarithmic).withDecimals(0).withGroup("Envelope"),
        continuousParam("decay", "Decay", "ms", 10.0, 5000.0, 300.0, 0.0).withTaper(Logarithmic).withDecimals(0).withGroup("Envelope"),
        continuousParam("sustain", "Sustain", "%", 0.0, 100.0, 80.0, 0.0).withDecimals(0).withGroup("Envelope"),
        continuousParam("release", "Release", "ms", 10.0, 8000.0, 300.0, 0.0).withTaper(Logarithmic).withDecimals(0).withGroup("Envelope"),
        continuousParam("velocity", "Velocity", "%", 0.0, 100.0, 50.0, 0.0).withDecimals(0).withGroup("Envelope")
            .withDescription("How much picking strength sets the level and the filter"),
        continuousParam("sensitivity", "Threshold", "dB", -70.0, -20.0, -50.0, 0.0).withDecimals(0).withGroup("Tracking")
            .withDescription("Input level that starts a note: lower for soft playing, higher to ignore noise"),
    };
}

NodeDescriptor makeDescriptor(std::uint32_t inputs) {
    NodeDescriptor d;
    d.typeId = SynthNode::kTypeId;
    d.name = "Synth";
    d.category = "synth";
    d.description = "Monophonic guitar synth: tracks the note you play, oscillators through a resonant filter";
    d.numInputs = inputs;
    d.numOutputs = inputs;
    d.maxChannels = 2;
    if (inputs == 2) {
        d.inputNames = {"L", "R"};
        d.outputNames = {"L", "R"};
    }
    d.params = makeParams();
    d.meters = {
        {"midi", "Note", "", MeterKind::Value, -1.0, 127.0},
        {"env", "Env", "", MeterKind::Value, 0.0, 1.0},
    };
    return d;
}

double levelGain(double db) { return db <= kSilentDb ? 0.0 : dsp::dbToGain(db); }
std::uint32_t samplesFor(double ms, double sampleRate) { return static_cast<std::uint32_t>(ms * 0.001 * sampleRate); }

} // namespace

SynthNode::SynthNode(std::uint32_t inputs) : descriptor_(makeDescriptor(inputs)), inputs_(inputs) {}

std::unique_ptr<Node> SynthNode::create(const NodeConfig& config) {
    return std::make_unique<SynthNode>(configUint(config, "channels", 1, 1, 2));
}

void SynthNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    level_.prepare(sampleRate_, kSmoothingMs);
    dry_.prepare(sampleRate_, kSmoothingMs);
    tracker_.prepare(sampleRate_);
    fastEnv_.prepare(sampleRate_, kFastAttackMs, kFastReleaseMs);
    slowEnv_.prepare(sampleRate_, kSlowAttackMs, kSlowReleaseMs);
    ampEnv_.prepare(sampleRate_);
    filterEnvelope_.prepare(sampleRate_);
    reset();
}

void SynthNode::reset() noexcept {
    level_.snapTo(level_.target());
    dry_.snapTo(dry_.target());
    tracker_.reset();
    fastEnv_.reset();
    slowEnv_.reset();
    fast_ = slow_ = velocityPeak_ = 0.0f;
    refractory_ = belowFor_ = velocityWindow_ = candidates_ = 0;
    pending_ = noteOn_ = hasPitch_ = false;
    now_ = onsetAt_ = 0;
    target_ = pitch_ = candidate_ = 0.0;
    velocityGain_ = 1.0f;
    osc1_.reset();
    osc2_.reset(0.37f);
    subOsc_.reset();
    white_.reset();
    ampEnv_.reset();
    filterEnvelope_.reset();
    stage1_.reset();
    stage2_.reset();
    control_.reset();
    updateControls();
    setMeter(kMeterMidi, -1.0f);
    setMeter(kMeterEnv, 0.0f);
}

void SynthNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    const double unit = std::clamp(value, 0.0, 100.0) * 0.01;
    const auto wave = [&] { return static_cast<dsp::Wave>(std::clamp<long>(std::lround(value), 0, 3)); };
    switch (paramIndex) {
    case kCutoff: cutoffHz_ = std::clamp(value, 40.0, 12000.0); break;
    case kResonance: resonance_ = unit; break;
    case kFilterEnv: filterEnv_ = std::clamp(value, -100.0, 100.0) * 0.01; break;
    case kGlide: glideMs_ = std::clamp(value, 0.0, 1000.0); break;
    case kLevel: level_.setTarget(levelGain(value)); break;
    case kDry: dry_.setTarget(levelGain(value)); break;
    case kWave1: wave1_ = wave(); break;
    case kWave2: wave2_ = wave(); break;
    case kInterval: interval_ = std::round(std::clamp(value, -24.0, 24.0)); break;
    case kDetune: detuneCents_ = std::clamp(value, 0.0, 50.0); break;
    case kOscMix: oscMix_ = unit; break;
    case kSub: sub_ = unit; break;
    case kNoise: noise_ = unit; break;
    case kOctave: octave_ = std::round(std::clamp(value, -2.0, 2.0)); break;
    case kFilterType: filterType_ = static_cast<std::uint32_t>(std::clamp<long>(std::lround(value), 0, 3)); break;
    case kFilterDecay: filterDecayMs_ = std::clamp(value, 10.0, 5000.0); break;
    case kKeytrack: keytrack_ = unit; break;
    case kAttack: attackMs_ = std::clamp(value, 1.0, 5000.0); break;
    case kDecay: decayMs_ = std::clamp(value, 10.0, 5000.0); break;
    case kSustain: sustain_ = unit; break;
    case kRelease: releaseMs_ = std::clamp(value, 10.0, 8000.0); break;
    case kVelocity: velocityAmount_ = unit; break;
    case kSensitivity: thresholdGain_ = dsp::dbToGain(std::clamp(value, -70.0, -20.0)); break;
    default: break;
    }
}

// Input envelopes: a pick is the fast envelope jumping over the slow one;
// the gate closes when the level stays well under the threshold.
void SynthNode::follow(float x) noexcept {
    fast_ = fastEnv_.process(x);
    slow_ = slowEnv_.process(x);
    const auto threshold = static_cast<float>(thresholdGain_);
    if (refractory_ > 0) --refractory_;
    if (velocityWindow_ > 0) {
        --velocityWindow_;
        velocityPeak_ = std::max(velocityPeak_, fast_);
    }
    if (refractory_ == 0 && fast_ > threshold && fast_ > kOnsetRatio * slow_) {
        pending_ = true;
        onsetAt_ = now_;
        velocityPeak_ = fast_;
        velocityWindow_ = samplesFor(kVelocityWindowMs, sampleRate_);
        refractory_ = samplesFor(kRefractoryMs, sampleRate_);
    }
    belowFor_ = fast_ < threshold * static_cast<float>(kCloseRatio) ? belowFor_ + 1 : 0;
    if (belowFor_ > samplesFor(kCloseHoldMs, sampleRate_)) {
        if (noteOn_) {
            ampEnv_.gate(false);
            filterEnvelope_.gate(false);
            noteOn_ = false;
        }
        pending_ = false;
    }
}

// Pitch decisions on each new estimate: a pending pick starts a note; while a
// note sounds, small moves are followed (bends) and large ones once confirmed.
void SynthNode::track(bool fresh) noexcept {
    const bool usable = fresh && tracker_.hz() > 0.0f && tracker_.confidence() >= kMinConfidence;
    if (pending_) {
        const auto span = static_cast<double>(tracker_.spanSamples(tracker_.hz()));
        const bool afterPick = tracker_.estimateEnd() >= onsetAt_ + static_cast<std::uint64_t>(kAfterPickShare * span);
        if (usable && afterPick) return startNote(std::log2(static_cast<double>(tracker_.hz())));
        if (hasPitch_ && now_ - onsetAt_ > samplesFor(kPendingMs, sampleRate_)) startNote(target_);
        return;
    }
    if (!usable || !noteOn_) return;
    const double heard = std::log2(static_cast<double>(tracker_.hz()));
    if (std::fabs(heard - target_) * 1200.0 <= kBendCents) {
        target_ = heard;
        candidates_ = 0;
        return;
    }
    candidates_ = std::fabs(heard - candidate_) * 1200.0 <= kAgreeCents ? candidates_ + 1 : 1;
    candidate_ = heard;
    if (candidates_ >= kJumpConfirmations) {
        target_ = heard;
        candidates_ = 0;
    }
}

void SynthNode::startNote(double log2Hz) noexcept {
    const bool legato = ampEnv_.level() > 0.05f && hasPitch_;
    target_ = log2Hz;
    if (!legato || glideMs_ <= 0.0) pitch_ = target_;
    hasPitch_ = true;
    pending_ = false;
    noteOn_ = true;
    candidates_ = 0;
    const double db = 20.0 * std::log10(static_cast<double>(std::max(1e-6f, std::max(velocityPeak_, fast_))));
    const double strength = std::clamp((db - kMinVelocityDb) / -kMinVelocityDb, 0.0, 1.0);
    velocityGain_ = static_cast<float>(1.0 - velocityAmount_ + velocityAmount_ * strength);
    ampEnv_.gate(true);
    filterEnvelope_.gate(true);
}

// Envelopes and the filter, every dsp::kControlInterval samples.
void SynthNode::updateControls() noexcept {
    followCoef_ = 1.0 - std::exp(-1.0 / (std::max(glideMs_, kMinFollowMs) * 0.001 * sampleRate_));
    ampEnv_.set(attackMs_, decayMs_, sustain_, releaseMs_);
    filterEnvelope_.set(attackMs_, filterDecayMs_, 0.0, releaseMs_);
    const double note = pitch_ + octave_;
    const double keyOctaves = hasPitch_ ? keytrack_ * (note - std::log2(kMiddleC)) : 0.0;
    const double envOctaves = filterEnv_ * kEnvOctaves * static_cast<double>(filterEnvelope_.level() * velocityGain_);
    const double hz = std::clamp(cutoffHz_ * std::exp2(keyOctaves + envOctaves), 20.0, sampleRate_ * 0.45);
    const double q = 0.707 + resonance_ * resonance_ * 11.0;
    if (filterType_ == kLowpass24) {
        stage1_.setCoeffs(sampleRate_, hz, 0.54);
        stage2_.setCoeffs(sampleRate_, hz, q);
    } else {
        stage1_.setCoeffs(sampleRate_, hz, q);
    }
}

float SynthNode::voice() noexcept {
    pitch_ += (target_ - pitch_) * followCoef_;
    const double hz = std::exp2(pitch_ + octave_);
    const auto dt = static_cast<float>(hz / sampleRate_);
    const auto ratio2 = static_cast<float>(std::exp2((interval_ + detuneCents_ * 0.01) / 12.0));
    const auto mix = static_cast<float>(oscMix_);
    float s = (1.0f - mix) * osc1_.next(wave1_, dt) + mix * osc2_.next(wave2_, dt * ratio2);
    s += static_cast<float>(sub_) * subOsc_.next(dsp::Wave::Square, 0.5f * dt);
    s += static_cast<float>(noise_) * white_.next();
    float y = 0.0f;
    switch (filterType_) {
    case kLowpass24: y = stage2_.process(stage1_.process(s).low).low; break;
    case kLowpass12: y = stage1_.process(s).low; break;
    case kBandpass: y = stage1_.process(s).band; break;
    default: y = stage1_.process(s).high; break;
    }
    const float amp = ampEnv_.next() * velocityGain_;
    filterEnvelope_.next();
    return dsp::softClip(kVoiceGain * y * amp);
}

void SynthNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* inL = in.channels[0];
    const float* inR = in.channels[inputs_ == 2 ? 1 : 0];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        ++now_;
        const float x = inputs_ == 2 ? 0.5f * (inL[i] + inR[i]) : inL[i];
        follow(x);
        track(tracker_.push(x));
        if (control_.tick()) updateControls();
        const bool sounding = ampEnv_.active();
        const float synth = sounding ? voice() : 0.0f;
        const auto wet = static_cast<float>(level_.next()) * synth;
        const auto dry = static_cast<float>(dry_.next());
        out.channels[0][i] = dry * inL[i] + wet;
        if (inputs_ == 2) out.channels[1][i] = dry * inR[i] + wet;
    }
    const bool playing = ampEnv_.active() && hasPitch_;
    setMeter(kMeterMidi, playing ? static_cast<float>(std::round(69.0 + 12.0 * (pitch_ + octave_ - std::log2(440.0)))) : -1.0f);
    setMeter(kMeterEnv, ampEnv_.level());
}

std::uint32_t SynthNode::tailSamples() const noexcept {
    return samplesFor(releaseMs_ + kCloseHoldMs + kFastReleaseMs * 4.0, sampleRate_);
}

} // namespace hep::nodes
