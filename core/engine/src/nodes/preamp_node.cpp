#include "hep/engine/nodes/preamp_node.hpp"

#include "hep/dsp/gain.hpp"
#include "preamp_models.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kBassHz = 100.0;
constexpr double kMidHz = 750.0;
constexpr double kMidQ = 0.8;
constexpr double kTrebleHz = 3000.0;
constexpr double kShelfMaxDb = 12.0;
constexpr double kLevelMinDb = -30.0;
constexpr double kLevelMaxDb = 12.0;
constexpr double kBrightHz = 2500.0;
constexpr double kBrightDb = 6.0;      // at drive 0; fades out as the drive rises, like a bright cap
constexpr double kReferencePeak = 0.2; // a typical DI note: the level normalisation aims at it

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = PreampNode::kTypeId;
    d.name = "Preamp";
    d.category = "amp";
    d.description = "Valve, FET, silicon, germanium and op-amp gain stages with clipping diodes, 2x oversampled";
    d.version = 1;
    d.numInputs = 1;
    d.numOutputs = 1;
    d.params = {
        enumParam("model", "Device", {"12AX7", "12AT7", "EF86", "JFET", "Silicon", "Germanium", "Op-amp"},
                  PreampNode::k12AX7)
            .withDescription("12AX7: high-gain triode. 12AT7: cleaner triode. EF86: hot pentode. JFET: soft, "
                             "valve-like. Silicon: tight transistor. Germanium: soft, warm, asymmetric. Op-amp: hard, "
                             "symmetric"),
        enumParam("stages", "Stages", {"1", "2", "3"}, 1)
            .withDescription("Gain stages in cascade: each one adds gain, compression and harmonics"),
        continuousParam("drive", "Drive", "", 0.0, 10.0, 5.0, kSmoothingMs).withStep(0.1)
            .withDescription("Gain into the first stage"),
        enumParam("clip", "Clip", {"Off", "Silicon", "Germanium", "LED", "Asymmetric"}, PreampNode::kClipOff)
            .withDescription("Clipping diodes after the stages. Silicon: firm. Germanium: soft and low. LED: open, "
                             "loud. Asymmetric: even harmonics"),
        continuousParam("bass", "Bass", "dB", -kShelfMaxDb, kShelfMaxDb, 0.0, kSmoothingMs).withStep(0.1)
            .withDescription("Low shelf at 100 Hz"),
        continuousParam("mid", "Mid", "dB", -kShelfMaxDb, kShelfMaxDb, 0.0, kSmoothingMs).withStep(0.1)
            .withDescription("Peak at 750 Hz"),
        continuousParam("treble", "Treble", "dB", -kShelfMaxDb, kShelfMaxDb, 0.0, kSmoothingMs).withStep(0.1)
            .withDescription("High shelf at 3 kHz"),
        continuousParam("level", "Level", "dB", kLevelMinDb, kLevelMaxDb, 0.0, kSmoothingMs).withStep(0.1)
            .withDescription("Output level; 0 dB is about as loud as the bypassed guitar"),
        boolParam("bright", "Bright", false, 0.0)
            .withDescription("Treble lift before the first stage, strongest at low drive"),
        continuousParam("bias", "Bias", "%", -100.0, 100.0, 0.0, kSmoothingMs).withStep(1.0).withGroup("Advanced")
            .withDescription("Operating point of the stages: off centre clips one side first (even harmonics)"),
        continuousParam("blend", "Blend", "%", 0.0, 100.0, 0.0, kSmoothingMs).withStep(1.0).withGroup("Advanced")
            .withDescription("Clean signal mixed with the preamp; 100 % is all clean"),
    };
    return d;
}

} // namespace

PreampNode::PreampNode() : descriptor_(makeDescriptor()) {
    for (auto& s : stage_) s = std::make_unique<preamp::GainStage>();
}
PreampNode::~PreampNode() = default;

std::unique_ptr<Node> PreampNode::create(const NodeConfig&) { return std::make_unique<PreampNode>(); }

void PreampNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (auto* s : {&inGain_, &trim_, &level_, &blend_, &bassDb_, &midDb_, &trebleDb_}) s->prepare(spec.sampleRate, kSmoothingMs);
    dc_.prepare(spec.sampleRate);
    switch_.prepare(spec.sampleRate);
    switch_.snap(voicing());
    applyVoicing();
    updateTone();
}

void PreampNode::reset() noexcept {
    switch_.snap(voicing());
    applyVoicing();
    for (auto* s : {&inGain_, &trim_, &level_, &blend_, &bassDb_, &midDb_, &trebleDb_}) s->snapTo(s->target());
    updateTone();
    clearVoicingState();
    dry_.clear();
    control_.reset();
}

std::uint32_t PreampNode::voicing() const noexcept { return (device_ * kMaxStages + (stages_ - 1)) * kClipCount + clip_; }

// Stages of the voicing just switched in (device_, stages_, clip_ at request time).
void PreampNode::applyVoicing() noexcept {
    const std::uint32_t key = switch_.current();
    activeClip_ = key % kClipCount;
    activeStages_ = (key / kClipCount) % kMaxStages + 1;
    activeDevice_ = key / (kClipCount * kMaxStages);
    const preamp::DeviceTraits& t = preamp::device(activeDevice_);
    const double sr2 = 2.0 * sampleRate_;
    for (std::uint32_t s = 0; s < kMaxStages; ++s) {
        stage_[s]->configure(sr2, t, s == 0 ? 1.0f : t.stageGain);
        stage_[s]->setOffset(t.idleOffset + t.biasRange * bias_);
    }
    updateGain();
}

void PreampNode::clearVoicingState() noexcept {
    for (auto& s : stage_) s->reset();
    brightShelf_.reset();
    os_.reset();
    dc_.reset();
    inGain_.snapTo(inGain_.target());
    trim_.snapTo(trim_.target());
}

// Drive law, bright cap and the trim that keeps the output near the input level.
void PreampNode::updateGain() noexcept {
    const preamp::DeviceTraits& t = preamp::device(activeDevice_);
    const double g = dsp::dbToGain(preamp::kDriveBaseDb + t.inputDb + drive_ * preamp::kDriveStepDb);
    inGain_.setTarget(g);
    const double rms = preamp::estimateRms(t, activeStages_, activeClip_, g, kReferencePeak);
    trim_.setTarget(kReferencePeak / std::sqrt(2.0) / rms);
    const double brightDb = bright_ ? kBrightDb * (1.0 - drive_ / 12.0) : 0.0;
    brightShelf_.setCoeffs(dsp::rbj::highShelf(2.0 * sampleRate_, kBrightHz, brightDb));
}

void PreampNode::updateTone() noexcept {
    bass_.setCoeffs(dsp::rbj::lowShelf(sampleRate_, kBassHz, bassDb_.current()));
    mid_.setCoeffs(dsp::rbj::peak(sampleRate_, kMidHz, kMidQ, midDb_.current()));
    treble_.setCoeffs(dsp::rbj::highShelf(sampleRate_, kTrebleHz, trebleDb_.current()));
}

void PreampNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    const auto pick = [&](std::uint32_t count) {
        return static_cast<std::uint32_t>(std::clamp(std::lround(value), 0L, static_cast<long>(count) - 1));
    };
    switch (paramIndex) {
    case kDevice: device_ = pick(kDeviceCount); switch_.request(voicing()); break;
    case kStages: stages_ = pick(kMaxStages) + 1; switch_.request(voicing()); break;
    case kClip: clip_ = pick(kClipCount); switch_.request(voicing()); break;
    case kDrive: drive_ = std::clamp(value, 0.0, 10.0); updateGain(); break;
    case kBass: bassDb_.setTarget(std::clamp(value, -kShelfMaxDb, kShelfMaxDb)); break;
    case kMid: midDb_.setTarget(std::clamp(value, -kShelfMaxDb, kShelfMaxDb)); break;
    case kTreble: trebleDb_.setTarget(std::clamp(value, -kShelfMaxDb, kShelfMaxDb)); break;
    case kLevel: level_.setTarget(dsp::dbToGain(std::clamp(value, kLevelMinDb, kLevelMaxDb))); break;
    case kBright: bright_ = value >= 0.5; updateGain(); break;
    case kBias: {
        bias_ = static_cast<float>(std::clamp(value, -100.0, 100.0) * 0.01);
        const preamp::DeviceTraits& t = preamp::device(activeDevice_);
        for (auto& s : stage_) s->setOffset(t.idleOffset + t.biasRange * bias_);
        break;
    }
    case kBlend: blend_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    default: break;
    }
}

// Bright cap, input gain, the stages and the diodes, at 2×.
float PreampNode::amplify(float x) noexcept {
    const auto g = static_cast<float>(inGain_.next());
    float a = 0.0f;
    float b = 0.0f;
    os_.up(x * g, a, b);
    const auto run = [this](float v) {
        v = brightShelf_.process(v);
        for (std::uint32_t s = 0; s < activeStages_; ++s) v = stage_[s]->process(v);
        return preamp::clipDiodes(activeClip_, v);
    };
    const float ra = run(a);
    const float rb = run(b);
    return dc_.process(os_.down(ra, rb)) * static_cast<float>(trim_.next());
}

void PreampNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        if (control_.tick() && (bassDb_.isSmoothing() || midDb_.isSmoothing() || trebleDb_.isSmoothing())) updateTone();
        bassDb_.next();
        midDb_.next();
        trebleDb_.next();
        bool swapped = false;
        const float fade = switch_.next(swapped);
        if (swapped) {
            applyVoicing();
            clearVoicingState();
        }
        const float wet = treble_.process(mid_.process(bass_.process(amplify(x[i])))) * fade;
        const float dry = dry_.push(x[i]);
        const auto blend = static_cast<float>(blend_.next());
        y[i] = (wet + blend * (dry - wet)) * static_cast<float>(level_.next());
    }
}

} // namespace hep::nodes
