#include "hep/engine/nodes/amp_node.hpp"

#include "amp_models.hpp"
#include "amp_tube.hpp"
#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kLevelMinDb = -30.0;
constexpr double kLevelMaxDb = 12.0;
constexpr double kKnobMax = 10.0;
constexpr double kFeedbackDbPerStep = 1.6;   // presence/depth: ±8 dB around noon
constexpr double kBrightHz = 1500.0;
constexpr double kBrightMaxDb = 9.0;         // at gain 0; the cap matters less as the pot opens
constexpr double kDepthQ = 0.8;
constexpr float kSagMeterFloorDb = -24.0f;
constexpr double kModelFadeMs = 15.0;     // long enough to hide the restart of the coupling filters

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = AmpNode::kTypeId;
    d.name = "Amp";
    d.category = "amp";
    d.description = "Tube amp simulation: triode preamp, passive tone stack, push-pull power amp with sag, 2x oversampled";
    d.version = 1;
    d.numInputs = 1;
    d.numOutputs = 1;
    auto knob = [](const char* id, const char* name, const char* description) {
        return continuousParam(id, name, "", 0.0, kKnobMax, 5.0, kSmoothingMs).withStep(0.1).withDescription(description);
    };
    d.params = {
        enumParam("model", "Model", {"Clean", "Chime", "Crunch", "Lead", "High Gain", "Bass"}, AmpNode::kCrunch)
            .withDescription("Clean: American-style, lots of headroom. Chime: class-A, bright, early breakup. Crunch: "
                             "vintage British-style. Lead: hot-rodded British. High Gain: modern, tight lows. Bass: full lows"),
        knob("gain", "Gain", "Preamp gain: how hard the triode stages are driven"),
        knob("bass", "Bass", "Tone stack bass pot (passive, interacts with mid and treble)").withGroup("Tone"),
        knob("mid", "Mid", "Tone stack mid pot").withGroup("Tone"),
        knob("treble", "Treble", "Tone stack treble pot").withGroup("Tone"),
        knob("presence", "Presence", "Power amp feedback: lifts the upper highs; 5 is flat").withGroup("Power amp"),
        knob("depth", "Depth", "Power amp feedback: lifts the low resonance; 5 is flat").withGroup("Power amp"),
        knob("master", "Master", "How hard the power amp is driven").withGroup("Power amp"),
        continuousParam("sag", "Sag", "%", 0.0, 100.0, 30.0, kSmoothingMs).withStep(1.0).withGroup("Power amp")
            .withDescription("Supply droop: hard hits compress and bloom, then recover"),
        boolParam("bright", "Bright", false, kSmoothingMs)
            .withDescription("Bright cap on the gain pot: more highs, strongest at low gain"),
        continuousParam("level", "Level", "dB", kLevelMinDb, kLevelMaxDb, 0.0, kSmoothingMs).withStep(0.1)
            .withDescription("Output level; 0 dB is about as loud as the bypassed guitar"),
    };
    d.meters = {{"sag", "Sag", "dB", MeterKind::GainReduction, static_cast<double>(kSagMeterFloorDb), 0.0}};
    return d;
}

double feedbackDb(double knob) { return (std::clamp(knob, 0.0, kKnobMax) - 5.0) * kFeedbackDbPerStep; }

} // namespace

AmpNode::AmpNode()
    : descriptor_(makeDescriptor()),
      stages_(std::make_unique<std::array<amp::TriodeStage, kStageCount>>()),
      power_(std::make_unique<amp::PowerStage>()) {}
AmpNode::~AmpNode() = default;

std::unique_ptr<Node> AmpNode::create(const NodeConfig&) { return std::make_unique<AmpNode>(); }

void AmpNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    osRate_ = 2.0 * spec.sampleRate;
    for (auto* s : {&gainPot_, &drive_, &sag_, &level_, &bass_, &mid_, &treble_, &presenceDb_, &depthDb_, &brightDb_}) {
        s->prepare(spec.sampleRate, kSmoothingMs);
    }
    power_->prepare(osRate_);
    dc_.prepare(spec.sampleRate);
    switch_.prepare(spec.sampleRate, kModelFadeMs);
    switch_.snap(model_);
    applyModel();
    updateControls();
}

void AmpNode::reset() noexcept {
    switch_.snap(model_);
    applyModel();
    for (auto* s : {&gainPot_, &drive_, &sag_, &level_, &bass_, &mid_, &treble_, &presenceDb_, &depthDb_, &brightDb_}) {
        s->snapTo(s->target());
    }
    updateControls();
    clearModelState();
    os_.reset();
    dc_.reset();
    control_.reset();
    setMeter(0, 0.0f);
}

// Filters and gain staging of the model in use (switch_.current()).
void AmpNode::applyModel() noexcept {
    const amp::ModelTraits& m = amp::traits(switch_.current());
    inputHpf_.setCoeffs(dsp::rbj::highpass(osRate_, m.inputHz, 0.5));
    for (std::uint32_t i = 0; i < kStageCount; ++i) {
        const double stageDb = i < m.stages ? m.stageDb[i] : 0.0;
        (*stages_)[i].configure(osRate_, m.couplingHz, m.cathodeHz, m.cathodeDb, m.millerHz,
                                static_cast<float>(dsp::dbToGain(stageDb)));
    }
    makeup_ = static_cast<float>(dsp::dbToGain(m.stackMakeupDb));
    trim_ = static_cast<float>(dsp::dbToGain(m.trimDb));
    gainPot_.setTarget(gainPotFor(gain_));
    drive_.setTarget(powerDriveFor(master_));
}

void AmpNode::clearModelState() noexcept {
    inputHpf_.reset();
    brightShelf_.reset();
    for (auto& s : *stages_) s.reset();
    stack_.reset();
    presence_.reset();
    depth_.reset();
    power_->reset(); // the oversampler and DC blocker are the same for every model: kept running
    gainPot_.snapTo(gainPot_.target());
    drive_.snapTo(drive_.target());
}

double AmpNode::gainPotFor(double gain) const noexcept {
    const amp::ModelTraits& m = amp::traits(switch_.current());
    return dsp::dbToGain(m.gainBaseDb + gain * m.gainStepDb);
}

double AmpNode::powerDriveFor(double master) const noexcept {
    const amp::ModelTraits& m = amp::traits(switch_.current());
    return dsp::dbToGain(m.powerBaseDb + master * m.powerStepDb);
}

void AmpNode::updateControls() noexcept {
    const amp::ModelTraits& m = amp::traits(switch_.current());
    stack_.setCoeffs(dsp::toneStackCoeffs(m.stack, osRate_, bass_.current(), mid_.current(), treble_.current()));
    presence_.setCoeffs(dsp::rbj::highShelf(osRate_, m.presenceHz, presenceDb_.current()));
    depth_.setCoeffs(dsp::rbj::peak(osRate_, m.depthHz, kDepthQ, depthDb_.current()));
    brightShelf_.setCoeffs(dsp::rbj::highShelf(osRate_, kBrightHz, brightDb_.current()));
}

bool AmpNode::controlsSmoothing() const noexcept {
    return bass_.isSmoothing() || mid_.isSmoothing() || treble_.isSmoothing() || presenceDb_.isSmoothing() ||
           depthDb_.isSmoothing() || brightDb_.isSmoothing();
}

void AmpNode::advanceControls() noexcept {
    for (auto* s : {&bass_, &mid_, &treble_, &presenceDb_, &depthDb_, &brightDb_}) s->next();
}

void AmpNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    const auto knob = [&] { return std::clamp(value, 0.0, kKnobMax); };
    const auto brightTarget = [this] { return bright_ ? kBrightMaxDb * (1.0 - 0.08 * gain_) : 0.0; };
    switch (paramIndex) {
    case kModel:
        model_ = static_cast<std::uint32_t>(std::clamp(std::lround(value), 0L, static_cast<long>(kModelCount) - 1));
        switch_.request(model_);
        break;
    case kGain:
        gain_ = knob();
        gainPot_.setTarget(gainPotFor(gain_));
        brightDb_.setTarget(brightTarget());
        break;
    case kBass: bass_.setTarget(knob() / kKnobMax); break;
    case kMid: mid_.setTarget(knob() / kKnobMax); break;
    case kTreble: treble_.setTarget(knob() / kKnobMax); break;
    case kPresence: presenceDb_.setTarget(feedbackDb(value)); break;
    case kDepth: depthDb_.setTarget(feedbackDb(value)); break;
    case kMaster: master_ = knob(); drive_.setTarget(powerDriveFor(master_)); break;
    case kSag: sag_.setTarget(std::clamp(value, 0.0, 100.0) * 0.01); break;
    case kBright: bright_ = value >= 0.5; brightDb_.setTarget(brightTarget()); break;
    case kLevel: level_.setTarget(dsp::dbToGain(std::clamp(value, kLevelMinDb, kLevelMaxDb))); break;
    default: break;
    }
}

// The 2× part: preamp → tone stack → presence/depth → power stage.
float AmpNode::amplify(float x, float pot, float drive, float sag) noexcept {
    const amp::ModelTraits& m = amp::traits(switch_.current());
    float v = (*stages_)[0].process(inputHpf_.process(x));
    v = brightShelf_.process(v * pot);
    for (std::uint32_t i = 1; i < m.stages; ++i) v = (*stages_)[i].process(v);
    v = stack_.process(v) * makeup_;
    v = depth_.process(presence_.process(v));
    return power_->process(v * drive, sag);
}

void AmpNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    float supplyMin = 1.0f;
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        if (control_.tick() && controlsSmoothing()) updateControls();
        advanceControls();
        bool swapped = false;
        const float fade = switch_.next(swapped);
        if (swapped) {
            applyModel();
            updateControls();
            clearModelState();
        }
        const auto pot = static_cast<float>(gainPot_.next());
        const auto drive = static_cast<float>(drive_.next());
        const auto sag = static_cast<float>(sag_.next());
        float a = 0.0f;
        float b = 0.0f;
        os_.up(x[i], a, b);
        const float first = amplify(a, pot, drive, sag);
        const float second = amplify(b, pot, drive, sag);
        const float s = dc_.process(os_.down(first, second));
        supplyMin = std::min(supplyMin, power_->supply());
        y[i] = s * trim_ * fade * static_cast<float>(level_.next());
    }
    setMeter(0, std::max(kSagMeterFloorDb, 20.0f * std::log10(supplyMin)));
}

} // namespace hep::nodes
