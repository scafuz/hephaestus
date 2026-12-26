#include "hep/engine/nodes/bus_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kSwitchMs = 10.0;
constexpr double kMeterReleaseMs = 300.0;

enum : std::uint32_t {
    kComp0 = 0,
    kEq0 = kComp0 + console::CompSection::kParams,
    kBalance = kEq0 + console::EqSection<2>::kParams,
    kFader, kMute, kCut, kMain,
    kParamCount,
};

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = BusNode::kTypeId;
    d.name = "Console Bus";
    d.category = "console";
    d.description = "Console stereo bus: subgroup, FX return or main, with compressor, EQ and fader";
    d.numInputs = BusNode::kNumInputs;
    d.numOutputs = BusNode::kNumOutputs;
    console::CompSection::describe(d.params);
    console::EqSection<2>::describe(d.params);
    d.params.push_back(continuousParam("balance", "Balance", "", -100.0, 100.0, 0.0, kSmoothingMs).withDecimals(0).withGroup("Output"));
    d.params.push_back(continuousParam("fader", "Fader", "dB", console::kOffDb, console::kMaxLevelDb, 0.0, kSmoothingMs)
                           .withStep(0.1).withGroup("Output").withDescription("−90 dB is off"));
    d.params.push_back(boolParam("mute", "Mute", false, kSwitchMs).withGroup("Output"));
    d.params.push_back(boolParam("cut", "Solo cut", false, kSwitchMs).withGroup("Output")
                           .withDescription("Set by solo in place: silences the bus without touching its mute"));
    d.params.push_back(boolParam("main", "Main", true, kSwitchMs).withGroup("Routing"));
    d.meters = {
        {"post", "Post", "dBFS", MeterKind::Level, -60.0, 0.0},
        {"gr", "GR", "dB", MeterKind::GainReduction, -24.0, 0.0},
    };
    return d;
}

} // namespace

BusNode::BusNode() : descriptor_(makeDescriptor()) {
    open_.snapTo(1.0);
    for (std::uint32_t p = 0; p < descriptor_.params.size(); ++p) setParam(p, descriptor_.params[p].defaultValue);
}

std::unique_ptr<Node> BusNode::create(const NodeConfig& config) {
    checkConfigKeys(config, {});
    return std::make_unique<BusNode>();
}

void BusNode::prepare(const PrepareSpec& spec) {
    for (auto* s : {&fader_, &balance_}) s->prepare(spec.sampleRate, kSmoothingMs);
    for (auto* s : {&open_, &main_}) s->prepare(spec.sampleRate, kSwitchMs);
    comp_.prepare(spec.sampleRate);
    eq_.prepare(spec.sampleRate);
    postRelease_ = std::exp(-1.0 / (kMeterReleaseMs * 0.001 * spec.sampleRate));
}

void BusNode::reset() noexcept {
    for (auto* s : {&fader_, &open_, &balance_, &main_}) s->snapTo(s->target());
    comp_.reset();
    eq_.reset();
    postEnvelope_ = 0.0;
    setMeter(kMeterPost, static_cast<float>(dsp::kSilenceDb));
    setMeter(kMeterGr, 0.0f);
}

void BusNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    if (paramIndex >= kParamCount) return;
    const ParamDescriptor& p = descriptor_.params[paramIndex];
    const double v = std::clamp(value, p.minValue, p.maxValue);
    if (paramIndex < kEq0) return comp_.set(paramIndex - kComp0, v);
    if (paramIndex < kBalance) return eq_.set(paramIndex - kEq0, v);
    switch (paramIndex) {
    case kBalance: balance_.setTarget(v); break;
    case kFader: fader_.setTarget(console::levelGain(v)); break;
    case kMute: mute_ = v >= 0.5; break;
    case kCut: cut_ = v >= 0.5; break;
    case kMain: main_.setTarget(v >= 0.5 ? 1.0 : 0.0); break;
    default: break;
    }
    open_.setTarget(mute_ || cut_ ? 0.0 : 1.0);
}

void BusNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* l = in.channels[kInL];
    const float* r = in.channels[kInR];
    const float* key = in.channels[kInKey];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const float detector = comp_.externalKey() ? key[i] : std::max(std::fabs(l[i]), std::fabs(r[i]));
        const float g = comp_.gain(detector);
        eq_.advance();
        const double level = fader_.next() * open_.next();
        const double bal = balance_.next() / 100.0;
        const double outL = static_cast<double>(eq_.process(0, l[i] * g)) * level * std::min(1.0, 1.0 - bal);
        const double outR = static_cast<double>(eq_.process(1, r[i] * g)) * level * std::min(1.0, 1.0 + bal);
        postEnvelope_ = std::max({std::fabs(outL), std::fabs(outR), postEnvelope_ * postRelease_});
        const double toMain = main_.next();
        out.channels[kOutDirectL][i] = static_cast<float>(outL);
        out.channels[kOutDirectR][i] = static_cast<float>(outR);
        out.channels[kOutMainL][i] = static_cast<float>(outL * toMain);
        out.channels[kOutMainR][i] = static_cast<float>(outR * toMain);
    }
    setMeter(kMeterPost, static_cast<float>(dsp::gainToDb(postEnvelope_)));
    setMeter(kMeterGr, comp_.reductionDb());
}

} // namespace hep::nodes
