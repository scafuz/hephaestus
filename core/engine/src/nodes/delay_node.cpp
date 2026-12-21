#include "hep/engine/nodes/delay_node.hpp"
#include "hep/dsp/gain.hpp"
#include "hep/dsp/tempo.hpp"
#include "hep/engine/node_registry.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kTimeGlideMs = 120.0;
constexpr double kMinTimeMs = 20.0;
constexpr double kMaxSyncSeconds = 4.0;
constexpr double kMaxFeedback = 0.95;
constexpr double kTailFloorDb = -60.0;
constexpr double kMinToneHz = 800.0;
constexpr double kMaxToneHz = 12000.0;
constexpr double kMinHpfHz = 20.0;
constexpr double kMaxHpfHz = 1000.0;

// Tape transport: wow (slow) and flutter (fast) as delay modulation, in ms of
// peak deviation at 100 %. Analog uses a fraction of them plus a fixed drift.
constexpr double kWowHz = 0.55;
constexpr double kFlutterHz = 6.8;
constexpr double kWowDepthMs = 2.0;
constexpr double kFlutterDepthMs = 0.12;
constexpr double kAnalogModScale = 0.3;
constexpr double kAnalogDriftMs = 0.15;

constexpr double kTapeHeadHz = 5500.0;       // extra head loss on every pass
constexpr double kAnalogCutoffRatio = 2500.0 / 3500.0; // BBD ≈ 2.5 kHz at the default tone
constexpr float kAnalogBias = 0.08f;         // asymmetric clip: even harmonics ("grit")
constexpr float kMaxDriveBoost = 3.0f;       // saturation 100 % → drive ×4

// Multitap: fractions of the time, levels, side (0 = L, 1 = R).
constexpr double kTapFraction[4] = {0.25, 0.75, 1.0, 1.5};
constexpr float kTapLevel[4] = {1.0f, 0.75f, 0.55f, 0.4f};

constexpr double kReverseFadeMs = 10.0;

// Ducking: envelope from −40 dBFS (no ducking) to −20 dBFS (full depth).
constexpr double kDuckAttackMs = 2.0;
constexpr double kDuckReleaseMs = 250.0;
constexpr float kDuckFloor = 0.01f;
constexpr float kDuckFull = 0.1f;

float modelDriveBase(std::uint32_t model) noexcept {
    switch (model) {
    case DelayNode::kTape: return 0.25f;
    case DelayNode::kAnalog: return 0.15f;
    default: return 0.0f;
    }
}

std::vector<std::string> modelLabels() { return {"Digital", "Tape", "Analog", "Multitap", "Reverse", "Dual"}; }

std::vector<ParamDescriptor> makeParams() {
    return {
        enumParam("model", "Model", modelLabels(), DelayNode::kDigital),
        continuousParam("time_ms", "Time", "ms", kMinTimeMs, DelayNode::kMaxTimeMs, 380.0, kTimeGlideMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0),
        continuousParam("feedback", "Feedback", "%", 0.0, 95.0, 35.0, kSmoothingMs).withDecimals(0),
        continuousParam("tone", "LPF", "Hz", kMinToneHz, kMaxToneHz, 3500.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withDescription("Low-pass in the feedback loop: each repeat is darker"),
        continuousParam("hpf", "HPF", "Hz", kMinHpfHz, kMaxHpfHz, kMinHpfHz, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withDescription("High-pass in the feedback loop: each repeat is thinner"),
        continuousParam("mix", "Mix", "%", 0.0, 100.0, 30.0, kSmoothingMs).withDecimals(0),
        continuousParam("saturation", "Saturation", "%", 0.0, 100.0, 0.0, kSmoothingMs).withDecimals(0)
            .withGroup("Character").withDescription("Soft clipping of what enters the line"),
        continuousParam("wow", "Wow", "%", 0.0, 100.0, 30.0, kSmoothingMs).withDecimals(0)
            .withGroup("Character").withDescription("Slow pitch drift (Tape; subtle on Analog)"),
        continuousParam("flutter", "Flutter", "%", 0.0, 100.0, 20.0, kSmoothingMs).withDecimals(0)
            .withGroup("Character").withDescription("Fast pitch wobble (Tape; subtle on Analog)"),
        continuousParam("ducking", "Ducking", "dB", -24.0, 0.0, 0.0, kSmoothingMs).withDecimals(1)
            .withDescription("Wet attenuation while you play; 0 = off"),
        continuousParam("width", "Width", "%", 0.0, 100.0, 100.0, kSmoothingMs).withDecimals(0)
            .withGroup("Stereo").withDescription("Stereo width of the repeats; 0 = mono"),
        boolParam("ping_pong", "Ping-pong", false, 0.0).withGroup("Stereo")
            .withDescription("Repeats bounce L/R (Digital, Tape, Analog)"),
        continuousParam("ratio", "Ratio", "%", 25.0, 200.0, 75.0, kSmoothingMs).withDecimals(0)
            .withGroup("Dual").withDescription("Right line time as a fraction of the left"),
        boolParam("sync", "Sync", false, 0.0).withGroup("Tempo"),
        enumParam("division", "Division", dsp::divisionLabels(), dsp::kDivisionQuarter).withGroup("Tempo"),
    };
}

NodeDescriptor makeDescriptor(std::uint32_t inputs) {
    NodeDescriptor d;
    d.typeId = DelayNode::kTypeId;
    d.name = "Delay";
    d.category = "delay";
    d.version = 2;
    d.description = "Stereo delay: digital, tape, analog, multitap, reverse and dual models";
    d.numInputs = inputs; // 2: stereo in, the dry path keeps the image
    d.numOutputs = 2;
    d.maxChannels = 2;
    if (inputs == 2) d.inputNames = {"L", "R"};
    d.outputNames = {"L", "R"};
    d.params = makeParams();
    return d;
}

} // namespace

DelayNode::DelayNode(std::uint32_t inputs) : descriptor_(makeDescriptor(inputs)), inputs_(inputs) {}

std::unique_ptr<Node> DelayNode::create(const NodeConfig& config) {
    return std::make_unique<DelayNode>(configUint(config, "channels", 1, 1, 2));
}

void DelayNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    const auto maxSamples = static_cast<std::uint32_t>(std::ceil(kMaxBufferSeconds * spec.sampleRate)) + 4;
    left_.prepare(maxSamples);
    right_.prepare(maxSamples);
    timeSamples_.prepare(spec.sampleRate, kTimeGlideMs);
    for (auto* s : {&feedback_, &mix_, &ratio_, &width_, &wow_, &flutter_}) s->prepare(spec.sampleRate, kSmoothingMs);
    ducker_.prepare(spec.sampleRate, kDuckAttackMs, kDuckReleaseMs);
    wowLfo_.setRate(spec.sampleRate, kWowHz);
    flutterLfo_.setRate(spec.sampleRate, kFlutterHz);
    switch_.prepare(spec.sampleRate);
    updateTimeTarget();
    updateFilters();
}

void DelayNode::reset() noexcept {
    left_.reset();
    right_.reset();
    loopL_.reset();
    loopR_.reset();
    darkL_.reset();
    darkR_.reset();
    reverse_.reset();
    ducker_.reset();
    wowLfo_.reset();
    flutterLfo_.reset(0.37);
    switch_.snap(switch_.target());
    updateFilters();
    for (auto* s : {&timeSamples_, &feedback_, &mix_, &ratio_, &width_, &wow_, &flutter_}) s->snapTo(s->target());
}

void DelayNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    switch (paramIndex) {
    case kModel: switch_.request(static_cast<std::uint32_t>(std::clamp(value, 0.0, 5.0) + 0.5)); break;
    case kTimeMs:
        timeMs_ = std::clamp(value, kMinTimeMs, kMaxTimeMs);
        updateTimeTarget();
        break;
    case kFeedback: feedback_.setTarget(std::clamp(value * 0.01, 0.0, kMaxFeedback)); break;
    case kTone:
        toneHz_ = std::clamp(value, kMinToneHz, kMaxToneHz);
        updateFilters();
        break;
    case kHpf:
        hpfHz_ = std::clamp(value, kMinHpfHz, kMaxHpfHz);
        updateFilters();
        break;
    case kMix: mix_.setTarget(std::clamp(value * 0.01, 0.0, 1.0)); break;
    case kSaturation: saturation_ = static_cast<float>(std::clamp(value * 0.01, 0.0, 1.0)); break;
    case kWow: wow_.setTarget(std::clamp(value * 0.01, 0.0, 1.0)); break;
    case kFlutter: flutter_.setTarget(std::clamp(value * 0.01, 0.0, 1.0)); break;
    case kDucking: duckDepth_ = static_cast<float>(dsp::dbToGain(std::clamp(value, -24.0, 0.0))); break;
    case kWidth: width_.setTarget(std::clamp(value * 0.01, 0.0, 1.0)); break;
    case kPingPong: pingPong_ = value >= 0.5; break;
    case kRatio: ratio_.setTarget(std::clamp(value * 0.01, 0.25, 2.0)); break;
    case kSync:
        sync_ = value >= 0.5;
        updateTimeTarget();
        break;
    case kDivision:
        division_ = static_cast<std::uint32_t>(std::clamp(value, 0.0, static_cast<double>(dsp::kDivisionCount - 1)) + 0.5);
        updateTimeTarget();
        break;
    default: break;
    }
}

void DelayNode::updateTimeTarget() noexcept {
    const double seconds = sync_ ? std::min(dsp::divisionSeconds(division_, tempoBpm_), kMaxSyncSeconds) : timeMs_ * 0.001;
    timeSamples_.setTarget(std::max(seconds, kMinTimeMs * 0.001) * sampleRate_);
}

void DelayNode::updateFilters() noexcept {
    for (auto* f : {&loopL_, &loopR_}) {
        f->lowpass.setCutoff(sampleRate_, toneHz_);
        f->highpass.setCutoff(sampleRate_, hpfHz_);
    }
    const double darkHz = switch_.current() == kAnalog ? toneHz_ * kAnalogCutoffRatio : kTapeHeadHz;
    darkL_.setCutoff(sampleRate_, darkHz);
    darkR_.setCutoff(sampleRate_, darkHz);
}

void DelayNode::clearModelState() noexcept {
    left_.clear();
    right_.clear();
    loopL_.reset();
    loopR_.reset();
    darkL_.reset();
    darkR_.reset();
    reverse_.reset();
    updateFilters();
}

// Delay offset in samples from wow/flutter (Tape full, Analog subtle).
double DelayNode::modulation() noexcept {
    const double wow = static_cast<double>(wowLfo_.next(dsp::LfoShape::Sine));
    const double flutter = static_cast<double>(flutterLfo_.next(dsp::LfoShape::Sine));
    const double w = wow_.next();
    const double fl = flutter_.next();
    const double msToSamples = 0.001 * sampleRate_;
    const double tape = (w * kWowDepthMs * wow + fl * kFlutterDepthMs * flutter) * msToSamples;
    switch (switch_.current()) {
    case kTape: return tape;
    case kAnalog: return kAnalogModScale * tape + kAnalogDriftMs * msToSamples * wow;
    default: return 0.0;
    }
}

// What enters the line: Tape and Analog always saturate a little, the
// saturation knob adds drive to every model (off at 0 % on the clean ones).
float DelayNode::writeSample(std::uint32_t model, float x) const noexcept {
    const float amount = modelDriveBase(model) + saturation_;
    if (amount <= 0.0f) return x;
    const float drive = 1.0f + kMaxDriveBoost * amount;
    if (model == kAnalog) return dsp::saturate(x + kAnalogBias, drive) - dsp::saturate(kAnalogBias, drive);
    return dsp::saturate(x, drive);
}

DelayNode::Wet DelayNode::processLine(std::uint32_t model, const Frame& f) noexcept {
    const double t = f.t + modulation();
    float l = left_.read(t);
    float r = right_.read(t);
    if (model != kDigital) {
        l = darkL_.process(l);
        r = darkR_.process(r);
    }
    const float fbL = loopL_.process(l) * f.fb;
    const float fbR = loopR_.process(r) * f.fb;
    if (pingPong_) {
        left_.write(writeSample(model, 0.5f * (f.xl + f.xr) + fbR)); // input enters left, repeats bounce L→R→L
        right_.write(writeSample(model, fbL));
    } else {
        left_.write(writeSample(model, f.xl + fbL));
        right_.write(writeSample(model, f.xr + fbR));
    }
    return {l, r};
}

DelayNode::Wet DelayNode::processMultitap(const Frame& f) noexcept {
    Wet wet{0.0f, 0.0f};
    float last = 0.0f;
    for (int k = 0; k < 4; ++k) {
        last = left_.read((f.t + 1.0) * kTapFraction[k] - 1.0);
        (k % 2 == 0 ? wet.l : wet.r) += kTapLevel[k] * last;
    }
    const float fb = loopL_.process(last) * f.fb;
    left_.write(writeSample(kMultitap, 0.5f * (f.xl + f.xr) + fb));
    return wet;
}

DelayNode::Wet DelayNode::processReverse(const Frame& f) noexcept {
    const float y = reverse_.process(left_, f.t, kReverseFadeMs * 0.001 * sampleRate_);
    const float fb = loopL_.process(y) * f.fb;
    left_.write(writeSample(kReverse, 0.5f * (f.xl + f.xr) + fb));
    return {y, y};
}

DelayNode::Wet DelayNode::processDual(const Frame& f) noexcept {
    const double tr = std::min((f.t + 1.0) * ratio_.next() - 1.0, right_.maxDelay() - 2.0);
    const float l = left_.read(f.t);
    const float r = right_.read(tr);
    left_.write(writeSample(kDual, f.xl + loopL_.process(l) * f.fb));
    right_.write(writeSample(kDual, f.xr + loopR_.process(r) * f.fb));
    return {l, r};
}

DelayNode::Wet DelayNode::processModel(std::uint32_t model, const Frame& f) noexcept {
    switch (model) {
    case kMultitap: return processMultitap(f);
    case kReverse: return processReverse(f);
    case kDual: return processDual(f);
    default: return processLine(model, f);
    }
}

void DelayNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    if (ctx.tempoBpm != tempoBpm_) {
        tempoBpm_ = ctx.tempoBpm;
        if (sync_) updateTimeTarget(); // glides like a time_ms change
    }
    const float* inL = in.channels[0];
    const float* inR = in.channels[inputs_ == 2 ? 1 : 0];
    float* outL = out.channels[0];
    float* outR = out.channels[1];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        bool swapped = false;
        const float modelGain = switch_.next(swapped);
        if (swapped) clearModelState();
        const Frame f{timeSamples_.next() - 1.0, static_cast<float>(feedback_.next()), inL[i], inR[i]};
        const auto mix = static_cast<float>(mix_.next());
        Wet w = processModel(switch_.current(), f);
        // Width: scale the side of the wet signal.
        const float mid = 0.5f * (w.l + w.r);
        const float side = 0.5f * (w.l - w.r) * static_cast<float>(width_.next());
        // Ducking: wet down while the input is loud.
        const float env = ducker_.process(std::max(std::fabs(f.xl), std::fabs(f.xr)));
        const float amount = std::clamp((env - kDuckFloor) / (kDuckFull - kDuckFloor), 0.0f, 1.0f);
        const float g = modelGain * mix * (1.0f - amount * (1.0f - duckDepth_));
        outL[i] = f.xl * (1.0f - mix) + (mid + side) * g;
        outR[i] = f.xr * (1.0f - mix) + (mid - side) * g;
    }
}

std::uint32_t DelayNode::tailSamples() const noexcept {
    const double fb = feedback_.target();
    const double repeats = fb > 0.0 ? kTailFloorDb / (20.0 * std::log10(fb)) : 1.0;
    double span = 1.0;
    switch (switch_.target()) {
    case kMultitap: span = 1.5; break;
    case kReverse: span = 2.0; break;
    case kDual: span = std::max(1.0, ratio_.target()); break;
    default: break;
    }
    return static_cast<std::uint32_t>(std::min(repeats + 1.0, 200.0) * span * timeSamples_.target());
}

} // namespace hep::nodes
