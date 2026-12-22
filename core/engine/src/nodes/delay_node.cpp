#include "hep/engine/nodes/delay_node.hpp"
#include "hep/dsp/gain.hpp"
#include "hep/dsp/tempo.hpp"
#include "hep/dsp/wet_mix.hpp"
#include "hep/engine/node_registry.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kTimeGlideMs = 120.0;
constexpr double kMinTimeMs = 20.0;
constexpr double kMaxSyncSeconds = 4.0;
constexpr double kMaxFeedback = 1.1;        // over unity: self-oscillation...
constexpr float kLoopLimitDrive = 0.35f;      // ...held by a soft limiter in the loop (transparent below ≈ 0.5)
constexpr double kMaxRepeats = 200.0;         // tail cap (and the tail at feedback ≥ 100 %)
constexpr double kCrossfadeMs = 60.0;         // digital time changes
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
// Sine and smooth random motion: a real transport (or BBD clock) never repeats exactly.
constexpr double kWowSineShare = 0.6;
constexpr double kFlutterSineShare = 0.7;
constexpr double kWowRandomHz = 0.9;
constexpr double kFlutterRandomHz = 9.0;
// Modulation (every model): chorus-like, quadrature sines on L/R plus random.
constexpr double kModHz = 0.8;
constexpr double kModRandomHz = 1.1;
constexpr double kModDepthMs = 1.5;

constexpr double kTapeHeadHz = 5500.0;       // extra head loss on every pass
constexpr double kAnalogCutoffRatio = 2500.0 / 3500.0; // BBD ≈ 2.5 kHz at the default tone...
constexpr double kBbdHzMs = 2500.0 * 380.0;  // ...and at the default time; a longer time is a slower clock: darker
constexpr double kMinBbdHz = 500.0;
constexpr float kAnalogBias = 0.08f;         // asymmetric clip: even harmonics ("grit")
constexpr float kMaxDriveBoost = 3.0f;       // saturation 100 % → drive ×4

// Multitap: fractions of the time, levels, side (0 = L, 1 = R).
constexpr double kTapFraction[4] = {0.25, 0.75, 1.0, 1.5};
constexpr float kTapLevel[4] = {1.0f, 0.75f, 0.55f, 0.4f};

constexpr double kReverseFadeMs = 10.0;

// Ducking: from the threshold (no ducking) to 20 dB above it (full depth).
constexpr double kDuckAttackMs = 2.0;
constexpr float kDuckRange = 10.0f;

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
        continuousParam("feedback", "Feedback", "%", 0.0, 110.0, 35.0, kSmoothingMs).withDecimals(0)
            .withDescription("Over 100 % the repeats grow into self-oscillation, held by a limiter"),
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
        boolParam("kill_dry", "Kill Dry", false, 0.0).withDescription("Repeats only, no dry: for parallel loops and wet sends"),
        continuousParam("modulation", "Modulation", "%", 0.0, 100.0, 0.0, kSmoothingMs).withDecimals(0)
            .withGroup("Character").withDescription("Chorus-like movement of the repeats, on every model"),
        continuousParam("duck_threshold", "Threshold", "dB", -60.0, 0.0, -40.0, 0.0).withDecimals(0)
            .withGroup("Ducking").withDescription("Input level where ducking starts (full 20 dB above)"),
        continuousParam("duck_release", "Release", "ms", 20.0, 2000.0, 250.0, 0.0).withTaper(ParamTaper::Logarithmic)
            .withDecimals(0).withGroup("Ducking").withDescription("How fast the repeats come back when you stop"),
    };
}

NodeDescriptor makeDescriptor(std::uint32_t inputs) {
    NodeDescriptor d;
    d.typeId = DelayNode::kTypeId;
    d.name = "Delay";
    d.category = "delay";
    d.version = 3; // v3: mix law (dry at unity to 50 %), kill dry, modulation, ducking controls, feedback to 110 %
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
    for (auto* s : {&feedback_, &mix_, &ratio_, &width_, &wow_, &flutter_, &modulation_}) s->prepare(spec.sampleRate, kSmoothingMs);
    ducker_.prepare(spec.sampleRate, kDuckAttackMs, duckReleaseMs_);
    wowLfo_.setRate(spec.sampleRate, kWowHz);
    flutterLfo_.setRate(spec.sampleRate, kFlutterHz);
    modLfoL_.setRate(spec.sampleRate, kModHz);
    modLfoR_.setRate(spec.sampleRate, kModHz);
    wowRandomL_.prepare(spec.sampleRate, kWowRandomHz, 0x9E3779B9u);
    wowRandomR_.prepare(spec.sampleRate, kWowRandomHz * 1.13, 0x85EBCA6Bu);
    flutterRandomL_.prepare(spec.sampleRate, kFlutterRandomHz, 0xC2B2AE35u);
    flutterRandomR_.prepare(spec.sampleRate, kFlutterRandomHz * 1.07, 0x27D4EB2Fu);
    modRandomL_.prepare(spec.sampleRate, kModRandomHz, 0x165667B1u);
    modRandomR_.prepare(spec.sampleRate, kModRandomHz * 1.19, 0xD3A2646Cu);
    crossfade_.prepare(kCrossfadeMs * 0.001 * spec.sampleRate);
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
    modLfoL_.reset();
    modLfoR_.reset(0.25); // quadrature: the sides move apart
    for (auto* r : {&wowRandomL_, &wowRandomR_, &flutterRandomL_, &flutterRandomR_, &modRandomL_, &modRandomR_}) r->reset();
    switch_.snap(switch_.target());
    for (auto* s : {&timeSamples_, &feedback_, &mix_, &ratio_, &width_, &wow_, &flutter_, &modulation_}) s->snapTo(s->target());
    crossfade_.snap(timeSamples_.target());
    control_.reset();
    updateFilters();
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
    case kKillDry: killDry_ = value >= 0.5; break;
    case kModulation: modulation_.setTarget(std::clamp(value * 0.01, 0.0, 1.0)); break;
    case kDuckThreshold: duckFloor_ = static_cast<float>(dsp::dbToGain(std::clamp(value, -60.0, 0.0))); break;
    case kDuckRelease:
        duckReleaseMs_ = std::clamp(value, 20.0, 2000.0);
        ducker_.prepare(sampleRate_, kDuckAttackMs, duckReleaseMs_); // coefficients only: real-time safe
        break;
    default: break;
    }
}

void DelayNode::updateTimeTarget() noexcept {
    const double seconds = sync_ ? std::min(dsp::divisionSeconds(division_, tempoBpm_), kMaxSyncSeconds) : timeMs_ * 0.001;
    const double samples = std::max(seconds, kMinTimeMs * 0.001) * sampleRate_;
    timeSamples_.setTarget(samples);
    crossfade_.setTarget(samples);
}

void DelayNode::updateFilters() noexcept {
    for (auto* f : {&loopL_, &loopR_}) {
        f->lowpass.setCutoff(sampleRate_, toneHz_);
        f->highpass.setCutoff(sampleRate_, hpfHz_);
    }
    const double timeMs = std::max(timeSamples_.current() * 1000.0 / sampleRate_, kMinTimeMs);
    const double bbdHz = std::clamp(kBbdHzMs / timeMs, kMinBbdHz, toneHz_ * kAnalogCutoffRatio);
    const double darkHz = switch_.current() == kAnalog ? bbdHz : kTapeHeadHz;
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

// Delay offsets in samples, per side: wow/flutter (Tape full, Analog subtle)
// and Modulation (every model). Sines shared, random parts independent.
DelayNode::Mod DelayNode::modulation() noexcept {
    const auto wow = static_cast<double>(wowLfo_.next(dsp::LfoShape::Sine));
    const auto flutter = static_cast<double>(flutterLfo_.next(dsp::LfoShape::Sine));
    const auto chorusL = static_cast<double>(modLfoL_.next(dsp::LfoShape::Sine));
    const auto chorusR = static_cast<double>(modLfoR_.next(dsp::LfoShape::Sine));
    const double w = wow_.next() * kWowDepthMs;
    const double fl = flutter_.next() * kFlutterDepthMs;
    const double m = modulation_.next() * kModDepthMs;
    const double msToSamples = 0.001 * sampleRate_;
    const std::uint32_t model = switch_.current();
    const auto side = [&](dsp::SmoothRandom& wr, dsp::SmoothRandom& fr, dsp::SmoothRandom& mr, double chorus) {
        const double wowMs = w * (kWowSineShare * wow + (1.0 - kWowSineShare) * static_cast<double>(wr.next()));
        const double flutterMs = fl * (kFlutterSineShare * flutter + (1.0 - kFlutterSineShare) * static_cast<double>(fr.next()));
        const double chorusMs = m * 0.5 * (chorus + static_cast<double>(mr.next()));
        double transportMs = 0.0;
        if (model == kTape) transportMs = wowMs + flutterMs;
        if (model == kAnalog) transportMs = kAnalogModScale * (wowMs + flutterMs) + kAnalogDriftMs * wow;
        return (transportMs + chorusMs) * msToSamples;
    };
    const double l = side(wowRandomL_, flutterRandomL_, modRandomL_, chorusL);
    return {l, side(wowRandomR_, flutterRandomR_, modRandomR_, chorusR)};
}

// Time heads for this sample: crossfading (Digital, Multitap, Dual) or gliding.
DelayNode::Frame DelayNode::nextFrame(std::uint32_t model, float xl, float xr) noexcept {
    const double glide = timeSamples_.next();
    const auto heads = crossfade_.next();
    const Mod m = modulation();
    const auto fb = static_cast<float>(feedback_.next());
    if (model == kDigital || model == kMultitap || model == kDual) return {heads.from, heads.to, heads.mix, m.l, m.r, fb, xl, xr};
    return {glide, glide, 1.0f, m.l, m.r, fb, xl, xr};
}

// Read at `scale` × the time (+ modulation), blending the heads mid-crossfade.
float DelayNode::tap(const dsp::ClearableDelay& line, const Frame& f, double scale, double mod) noexcept {
    const float b = line.read(f.to * scale - 1.0 + mod);
    if (f.fade >= 1.0f) return b;
    const float a = line.read(f.from * scale - 1.0 + mod);
    return a + f.fade * (b - a);
}

// Wet gain from the ducker: 1 under the threshold, the depth 20 dB above it.
float DelayNode::duckGain(float xl, float xr) noexcept {
    const float env = ducker_.process(std::max(std::fabs(xl), std::fabs(xr)));
    const float amount = std::clamp((env - duckFloor_) / (duckFloor_ * (kDuckRange - 1.0f)), 0.0f, 1.0f);
    return 1.0f - amount * (1.0f - duckDepth_);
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
    float l = tap(left_, f, 1.0, f.modL);
    float r = tap(right_, f, 1.0, f.modR);
    if (model != kDigital) {
        l = darkL_.process(l);
        r = darkR_.process(r);
    }
    const float fbL = dsp::saturate(loopL_.process(l) * f.fb, kLoopLimitDrive);
    const float fbR = dsp::saturate(loopR_.process(r) * f.fb, kLoopLimitDrive);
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
        last = tap(left_, f, kTapFraction[k], k % 2 == 0 ? f.modL : f.modR);
        (k % 2 == 0 ? wet.l : wet.r) += kTapLevel[k] * last;
    }
    const float fb = dsp::saturate(loopL_.process(last) * f.fb, kLoopLimitDrive);
    left_.write(writeSample(kMultitap, 0.5f * (f.xl + f.xr) + fb));
    return wet;
}

DelayNode::Wet DelayNode::processReverse(const Frame& f) noexcept {
    const float y = reverse_.process(left_, f.to - 1.0, kReverseFadeMs * 0.001 * sampleRate_);
    const float fb = dsp::saturate(loopL_.process(y) * f.fb, kLoopLimitDrive);
    left_.write(writeSample(kReverse, 0.5f * (f.xl + f.xr) + fb));
    return {y, y};
}

DelayNode::Wet DelayNode::processDual(const Frame& f) noexcept {
    const float l = tap(left_, f, 1.0, f.modL);
    const float r = tap(right_, f, ratio_.next(), f.modR);
    left_.write(writeSample(kDual, f.xl + dsp::saturate(loopL_.process(l) * f.fb, kLoopLimitDrive)));
    right_.write(writeSample(kDual, f.xr + dsp::saturate(loopR_.process(r) * f.fb, kLoopLimitDrive)));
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
        if (control_.tick() && switch_.current() == kAnalog) updateFilters(); // BBD bandwidth follows the time
        const Frame f = nextFrame(switch_.current(), inL[i], inR[i]);
        const auto gains = dsp::mixGains(static_cast<float>(mix_.next()), killDry_);
        Wet w = processModel(switch_.current(), f);
        // Width: scale the side of the wet signal.
        const float mid = 0.5f * (w.l + w.r);
        const float side = 0.5f * (w.l - w.r) * static_cast<float>(width_.next());
        const float g = modelGain * gains.wet * duckGain(f.xl, f.xr); // ducking: wet down while you play
        outL[i] = f.xl * gains.dry + (mid + side) * g;
        outR[i] = f.xr * gains.dry + (mid - side) * g;
    }
}

std::uint32_t DelayNode::tailSamples() const noexcept {
    const double fb = feedback_.target();
    double repeats = 1.0;
    if (fb >= 0.999) repeats = kMaxRepeats; // self-oscillating: as long as allowed
    else if (fb > 0.0) repeats = kTailFloorDb / (20.0 * std::log10(fb));
    double span = 1.0;
    switch (switch_.target()) {
    case kMultitap: span = 1.5; break;
    case kReverse: span = 2.0; break;
    case kDual: span = std::max(1.0, ratio_.target()); break;
    default: break;
    }
    return static_cast<std::uint32_t>(std::min(repeats + 1.0, kMaxRepeats) * span * timeSamples_.target());
}

} // namespace hep::nodes
