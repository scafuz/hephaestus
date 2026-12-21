#include "hep/engine/nodes/cabsim_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 30.0;
constexpr double kMidHz = 500.0;
constexpr double kPresenceHz = 2600.0;
// 4th-order Butterworth as two biquads.
constexpr double kButterQ1 = 0.5411961;
constexpr double kButterQ2 = 1.3065630;

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = CabSimNode::kTypeId;
    d.name = "Cab Sim";
    d.category = "cab";
    d.description = "Speaker cabinet approximation (filters, no IR)";
    d.numInputs = 1;
    d.numOutputs = 1;
    d.params = {
        continuousParam("low_cut", "Low cut", "Hz", 40.0, 250.0, 90.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0),
        continuousParam("high_cut", "High cut", "Hz", 2000.0, 12000.0, 5500.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withDescription("24 dB/oct, the speaker roll-off"),
        continuousParam("resonance_hz", "Resonance", "Hz", 70.0, 300.0, 110.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withGroup("Cabinet"),
        continuousParam("resonance_db", "Resonance gain", "dB", 0.0, 12.0, 5.0, kSmoothingMs)
            .withStep(0.1).withGroup("Cabinet"),
        continuousParam("mid_db", "Mid (500 Hz)", "dB", -12.0, 6.0, -3.0, kSmoothingMs).withStep(0.1).withGroup("Tone"),
        continuousParam("presence_db", "Presence", "dB", -12.0, 12.0, 2.0, kSmoothingMs).withStep(0.1).withGroup("Tone"),
        continuousParam("level", "Level", "dB", -24.0, 12.0, 0.0, kSmoothingMs).withStep(0.1),
    };
    return d;
}

} // namespace

CabSimNode::CabSimNode() : descriptor_(makeDescriptor()) {
    for (std::uint32_t i = 0; i < kCount; ++i) values_[i].snapTo(descriptor_.params[i].defaultValue);
}

std::unique_ptr<Node> CabSimNode::create(const NodeConfig&) { return std::make_unique<CabSimNode>(); }

void CabSimNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (auto& v : values_) v.prepare(spec.sampleRate, kSmoothingMs);
}

void CabSimNode::reset() noexcept {
    for (auto& v : values_) v.snapTo(v.target());
    for (auto& f : filters_) f.reset();
    control_.reset();
    updateFilters();
}

void CabSimNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    if (paramIndex >= kCount) return;
    const ParamDescriptor& p = descriptor_.params[paramIndex];
    values_[paramIndex].setTarget(std::clamp(value, p.minValue, p.maxValue));
    dirty_ = true;
}

bool CabSimNode::smoothing() const noexcept {
    return std::any_of(values_.begin(), values_.end(), [](const auto& v) { return v.isSmoothing(); });
}

void CabSimNode::updateFilters() noexcept {
    const double sr = sampleRate_;
    filters_[0].setCoeffs(dsp::rbj::highpass(sr, values_[kLowCut].current()));
    filters_[1].setCoeffs(dsp::rbj::peak(sr, values_[kResonanceHz].current(), 1.4, values_[kResonanceDb].current()));
    filters_[2].setCoeffs(dsp::rbj::peak(sr, kMidHz, 0.8, values_[kMidDb].current()));
    filters_[3].setCoeffs(dsp::rbj::peak(sr, kPresenceHz, 1.0, values_[kPresenceDb].current()));
    filters_[4].setCoeffs(dsp::rbj::lowpass(sr, values_[kHighCut].current(), kButterQ1));
    filters_[5].setCoeffs(dsp::rbj::lowpass(sr, values_[kHighCut].current(), kButterQ2));
    dirty_ = false;
}

void CabSimNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        if (control_.tick() && (dirty_ || smoothing())) updateFilters();
        for (auto& v : values_) v.next();
        float s = x[i];
        for (auto& f : filters_) s = f.process(s);
        y[i] = s * static_cast<float>(dsp::dbToGain(values_[kLevel].current()));
    }
}

} // namespace hep::nodes
