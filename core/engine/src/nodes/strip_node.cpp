#include "hep/engine/nodes/strip_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace hep::nodes {
namespace {

using console::kOffDb;
using console::kMaxLevelDb;

constexpr double kSmoothingMs = 20.0;
constexpr double kSwitchMs = 10.0;
constexpr double kHpfOffHz = 20.0;
constexpr double kMeterReleaseMs = 300.0;
constexpr double kCentre = 0.70710678118654752;

// Parameter layout: the sections sit at fixed offsets.
enum : std::uint32_t {
    kTrim = 0, kPhase, kHpf,
    kGate0,
    kComp0 = kGate0 + console::GateSection::kParams,
    kEq0 = kComp0 + console::CompSection::kParams,
    kPan = kEq0 + console::EqSection<1>::kParams,
    kFader, kMute, kCut, kMain,
    kSub0,
    kSend0 = kSub0 + StripNode::kMaxSubs,
    kPre0 = kSend0 + StripNode::kMaxSends,
    kParamCount = kPre0 + StripNode::kMaxSends,
};

ParamDescriptor level(std::string id, std::string name, double def, const char* group) {
    return continuousParam(std::move(id), std::move(name), "dB", kOffDb, kMaxLevelDb, def, kSmoothingMs).withStep(0.1)
        .withGroup(group);
}

NodeDescriptor makeDescriptor(std::uint32_t subs, std::uint32_t sends, bool stereo) {
    NodeDescriptor d;
    d.typeId = StripNode::kTypeId;
    d.name = "Channel Strip";
    d.category = "console";
    d.description = "Console input channel: trim, high-pass, gate, compressor, EQ, sends, pan, fader";
    d.numInputs = stereo ? 3 : 2;
    d.numOutputs = 2 + 2 * (subs + sends) + 1;
    d.params = {
        continuousParam("trim", "Trim", "dB", -24.0, 24.0, 0.0, kSmoothingMs).withStep(0.5),
        boolParam("phase", "Phase", false, kSwitchMs).withDescription("Invert the polarity"),
        continuousParam("hpf", "HPF", "Hz", kHpfOffHz, 400.0, kHpfOffHz, kSmoothingMs).withTaper(ParamTaper::Logarithmic)
            .withDecimals(0).withDescription("12 dB/oct high-pass; 20 Hz is off"),
    };
    console::GateSection::describe(d.params);
    console::CompSection::describe(d.params);
    console::EqSection<1>::describe(d.params);
    d.params.push_back(continuousParam("pan", "Pan", "", -100.0, 100.0, 0.0, kSmoothingMs).withDecimals(0).withGroup("Output"));
    d.params.push_back(level("fader", "Fader", 0.0, "Output").withDescription("−90 dB is off"));
    d.params.push_back(boolParam("mute", "Mute", false, kSwitchMs).withGroup("Output"));
    d.params.push_back(boolParam("cut", "Solo cut", false, kSwitchMs).withGroup("Output")
                           .withDescription("Set by solo in place: silences the channel without touching its mute"));
    d.params.push_back(boolParam("main", "Main", true, kSwitchMs).withGroup("Routing"));
    for (std::uint32_t k = 1; k <= StripNode::kMaxSubs; ++k)
        d.params.push_back(boolParam("sub" + std::to_string(k), "Sub " + std::to_string(k), false, kSwitchMs).withGroup("Routing"));
    for (std::uint32_t k = 1; k <= StripNode::kMaxSends; ++k)
        d.params.push_back(level("send" + std::to_string(k), "Send " + std::to_string(k), kOffDb, "Sends"));
    for (std::uint32_t k = 1; k <= StripNode::kMaxSends; ++k)
        d.params.push_back(boolParam("send" + std::to_string(k) + "_pre", "Send " + std::to_string(k) + " pre", false, 0.0)
                               .withGroup("Sends").withDescription("Before the fader: for monitor mixes"));
    d.meters = {
        {"post", "Post", "dBFS", MeterKind::Level, -60.0, 0.0},
        {"gr", "GR", "dB", MeterKind::GainReduction, -24.0, 0.0},
        {"gate", "Gate", "dB", MeterKind::GainReduction, -80.0, 0.0},
    };
    return d;
}

} // namespace

StripNode::StripNode(std::uint32_t subs, std::uint32_t sends, bool stereo)
    : subs_(std::min(subs, kMaxSubs)), sends_(std::min(sends, kMaxSends)), stereo_(stereo),
      descriptor_(makeDescriptor(subs_, sends_, stereo_)) {
    polarity_.snapTo(1.0);
    hpf_.snapTo(kHpfOffHz);
    open_.snapTo(1.0);
    for (std::uint32_t p = 0; p < descriptor_.params.size(); ++p) setParam(p, descriptor_.params[p].defaultValue);
}

std::unique_ptr<Node> StripNode::create(const NodeConfig& config) {
    checkConfigKeys(config, {"subs", "sends", "stereo"});
    return std::make_unique<StripNode>(configUintValue(config, "subs", kDefaultSubs, 0, kMaxSubs),
                                       configUintValue(config, "sends", kDefaultSends, 0, kMaxSends),
                                       configUintValue(config, "stereo", 0, 0, 1) == 1);
}

void StripNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (auto* s : {&trim_, &hpf_, &fader_, &pan_}) s->prepare(sampleRate_, kSmoothingMs);
    for (auto* s : {&polarity_, &open_}) s->prepare(sampleRate_, kSwitchMs);
    for (auto& s : assign_) s.prepare(sampleRate_, kSwitchMs);
    for (auto& s : send_) s.prepare(sampleRate_, kSmoothingMs);
    for (auto& s : pre_) s.prepare(sampleRate_, kSwitchMs);
    gate_.prepare(sampleRate_);
    comp_.prepare(sampleRate_);
    eq_.prepare(sampleRate_);
    postRelease_ = std::exp(-1.0 / (kMeterReleaseMs * 0.001 * sampleRate_));
}

void StripNode::reset() noexcept {
    for (auto* s : {&trim_, &polarity_, &hpf_, &fader_, &open_, &pan_}) s->snapTo(s->target());
    for (auto& s : assign_) s.snapTo(s.target());
    for (auto& s : send_) s.snapTo(s.target());
    for (auto& s : pre_) s.snapTo(s.target());
    for (auto& f : hpfFilter_) f.reset();
    hpfRunning_ = false;
    hpfDirty_ = true;
    gate_.reset();
    comp_.reset();
    eq_.reset();
    control_.reset();
    updatePan();
    postEnvelope_ = 0.0;
    setMeter(kMeterPost, static_cast<float>(dsp::kSilenceDb));
    setMeter(kMeterGr, 0.0f);
    setMeter(kMeterGate, 0.0f);
}

void StripNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    if (paramIndex >= kParamCount) return;
    const ParamDescriptor& p = descriptor_.params[paramIndex];
    const double v = std::clamp(value, p.minValue, p.maxValue);
    const bool on = v >= 0.5;
    if (paramIndex >= kGate0 && paramIndex < kComp0) return gate_.set(paramIndex - kGate0, v);
    if (paramIndex >= kComp0 && paramIndex < kEq0) return comp_.set(paramIndex - kComp0, v);
    if (paramIndex >= kEq0 && paramIndex < kPan) return eq_.set(paramIndex - kEq0, v);
    if (paramIndex >= kSub0 && paramIndex < kSend0) return assign_[1 + paramIndex - kSub0].setTarget(on ? 1.0 : 0.0);
    if (paramIndex >= kSend0 && paramIndex < kPre0) return send_[paramIndex - kSend0].setTarget(console::levelGain(v));
    if (paramIndex >= kPre0) return pre_[paramIndex - kPre0].setTarget(on ? 1.0 : 0.0);
    switch (paramIndex) {
    case kTrim: trim_.setTarget(dsp::dbToGain(v)); break;
    case kPhase: polarity_.setTarget(on ? -1.0 : 1.0); break;
    case kHpf: hpf_.setTarget(v); break;
    case kPan: pan_.setTarget(v); break;
    case kFader: fader_.setTarget(console::levelGain(v)); break;
    case kMute: mute_ = on; break;
    case kCut: cut_ = on; break;
    case kMain: assign_[0].setTarget(on ? 1.0 : 0.0); break;
    default: break;
    }
    open_.setTarget(mute_ || cut_ ? 0.0 : 1.0);
}

void StripNode::updatePan() noexcept {
    if (!stereo_) {
        panGains_ = console::panGains(pan_.current());
        return;
    }
    const double p = pan_.current() / 100.0; // balance: the far side stays at unity
    panGains_ = {std::min(1.0, 1.0 - p), std::min(1.0, 1.0 + p)};
}

// What the gate and compressor hear: a stereo strip follows its louder side.
float StripNode::detector(Frame x) const noexcept {
    return stereo_ ? std::max(std::fabs(x.l), std::fabs(x.r)) : x.l;
}

StripNode::Frame StripNode::front(Frame x, float key) noexcept {
    const bool tick = control_.tick();
    const bool hpfMoving = hpf_.isSmoothing();
    hpf_.next();
    if (tick && (hpfMoving || hpfDirty_)) {
        for (auto& f : hpfFilter_) f.setCoeffs(dsp::rbj::highpass(sampleRate_, hpf_.current()));
        hpfDirty_ = hpfMoving;
    }
    pan_.next();
    if (tick) updatePan();
    const float g = static_cast<float>(trim_.next() * polarity_.next());
    Frame s{x.l * g, x.r * g};
    const bool hpfOn = hpf_.current() > kHpfOffHz || hpfMoving;
    if (hpfOn && !hpfRunning_) {
        for (auto& f : hpfFilter_) { // engaged again: start from silence, with the current corner
            f.reset();
            f.setCoeffs(dsp::rbj::highpass(sampleRate_, std::max(hpf_.current(), kHpfOffHz)));
        }
    }
    hpfRunning_ = hpfOn;
    if (hpfOn) {
        s.l = hpfFilter_[0].process(s.l);
        if (stereo_) s.r = hpfFilter_[1].process(s.r);
    }
    const float gate = gate_.gain(detector(s));
    s = {s.l * gate, s.r * gate};
    const float comp = comp_.gain(comp_.externalKey() ? key : detector(s));
    s = {s.l * comp, s.r * comp};
    eq_.advance();
    return {eq_.process(0, s.l), stereo_ ? eq_.process(1, s.r) : 0.0f};
}

void StripNode::route(std::uint32_t i, Frame s, AudioBus out) noexcept {
    const double open = open_.next();
    const double gain = fader_.next() * open;
    const double postL = static_cast<double>(s.l) * gain;
    const double postR = stereo_ ? static_cast<double>(s.r) * gain : postL;
    postEnvelope_ = std::max(std::max(std::fabs(postL), std::fabs(postR)), postEnvelope_ * postRelease_);
    const double l = postL * panGains_.left, r = postR * panGains_.right;
    for (std::uint32_t k = 0; k <= subs_; ++k) {
        const double a = assign_[k].next();
        const std::uint32_t port = k == 0 ? kOutMainL : subLeft(k - 1);
        out.channels[port][i] = static_cast<float>(l * a);
        out.channels[port + 1][i] = static_cast<float>(r * a);
    }
    // Pre-fader sends: a mono channel centred, a stereo one as it is.
    const double preL = static_cast<double>(s.l) * open * (stereo_ ? 1.0 : kCentre);
    const double preR = stereo_ ? static_cast<double>(s.r) * open : preL;
    for (std::uint32_t k = 0; k < sends_; ++k) {
        const double g = send_[k].next();
        const double pre = pre_[k].next(); // crossfades pre ↔ post
        out.channels[sendLeft(k)][i] = static_cast<float>((preL * pre + l * (1.0 - pre)) * g);
        out.channels[sendLeft(k) + 1][i] = static_cast<float>((preR * pre + r * (1.0 - pre)) * g);
    }
    out.channels[directPort()][i] = stereo_ ? 0.5f * (s.l + s.r) : s.l;
}

void StripNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[kInAudio];
    const float* key = in.numChannels > kInKey ? in.channels[kInKey] : nullptr;
    const float* right = stereo_ && in.numChannels > kInRight ? in.channels[kInRight] : nullptr;
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const Frame frame{x[i], right != nullptr ? right[i] : 0.0f};
        route(i, front(frame, key != nullptr ? key[i] : 0.0f), out);
    }
    setMeter(kMeterPost, static_cast<float>(dsp::gainToDb(postEnvelope_)));
    setMeter(kMeterGr, comp_.reductionDb());
    setMeter(kMeterGate, gate_.attenuationDb());
}

} // namespace hep::nodes
