#include "hep/engine/nodes/eq_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kMaxGainDb = 15.0;

ParamDescriptor gainParam(const char* id, const char* group) {
    return continuousParam(id, "Gain", "dB", -kMaxGainDb, kMaxGainDb, 0.0, kSmoothingMs).withStep(0.1).withGroup(group);
}
ParamDescriptor freqParam(const char* id, const char* group, double lo, double hi, double def) {
    return continuousParam(id, "Freq", "Hz", lo, hi, def, kSmoothingMs)
        .withTaper(ParamTaper::Logarithmic).withDecimals(0).withGroup(group);
}
ParamDescriptor qParam(const char* id, const char* group) {
    return continuousParam(id, "Q", "", 0.3, 10.0, 1.0, kSmoothingMs)
        .withTaper(ParamTaper::Logarithmic).withDecimals(2).withGroup(group);
}

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = EqNode::kTypeId;
    d.name = "Parametric EQ";
    d.category = "filter";
    d.description = "5-band parametric EQ with high-pass and low-pass";
    d.numInputs = 1;
    d.numOutputs = 1;
    d.params = {
        continuousParam("hpf", "HPF", "Hz", 20.0, 1000.0, 20.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withDescription("12 dB/oct high-pass; 20 Hz is off"),
        gainParam("low_gain", "Low"), freqParam("low_freq", "Low", 40.0, 1000.0, 100.0),
        gainParam("mid1_gain", "Mid 1"), freqParam("mid1_freq", "Mid 1", 80.0, 2000.0, 400.0), qParam("mid1_q", "Mid 1"),
        gainParam("mid2_gain", "Mid 2"), freqParam("mid2_freq", "Mid 2", 200.0, 6000.0, 1200.0), qParam("mid2_q", "Mid 2"),
        gainParam("mid3_gain", "Mid 3"), freqParam("mid3_freq", "Mid 3", 800.0, 12000.0, 3000.0), qParam("mid3_q", "Mid 3"),
        gainParam("high_gain", "High"), freqParam("high_freq", "High", 1500.0, 16000.0, 6000.0),
        continuousParam("lpf", "LPF", "Hz", 1000.0, 20000.0, 20000.0, kSmoothingMs)
            .withTaper(ParamTaper::Logarithmic).withDecimals(0).withDescription("12 dB/oct low-pass; 20 kHz is off"),
        continuousParam("output", "Output", "dB", -24.0, 12.0, 0.0, kSmoothingMs).withStep(0.1),
    };
    return d;
}

// Which band and which of its values each parameter drives.
struct Route {
    std::uint32_t band;
    enum { Freq, Gain, Q } what;
};
constexpr Route kRoutes[] = {
    {0, Route::Freq},                                   // hpf
    {1, Route::Gain}, {1, Route::Freq},                 // low shelf
    {2, Route::Gain}, {2, Route::Freq}, {2, Route::Q},  // mid 1
    {3, Route::Gain}, {3, Route::Freq}, {3, Route::Q},  // mid 2
    {4, Route::Gain}, {4, Route::Freq}, {4, Route::Q},  // mid 3
    {5, Route::Gain}, {5, Route::Freq},                 // high shelf
    {6, Route::Freq},                                   // lpf
};

} // namespace

EqNode::EqNode() : descriptor_(makeDescriptor()) {
    using T = BandType;
    const T types[kBands] = {T::HighPass, T::LowShelf, T::Peak, T::Peak, T::Peak, T::HighShelf, T::LowPass};
    for (std::uint32_t b = 0; b < kBands; ++b) {
        bands_[b].type = types[b];
        bands_[b].q.snapTo(dsp::rbj::kButterworthQ);
    }
    for (std::uint32_t p = 0; p < descriptor_.params.size(); ++p) setParam(p, descriptor_.params[p].defaultValue);
}

std::unique_ptr<Node> EqNode::create(const NodeConfig&) { return std::make_unique<EqNode>(); }

void EqNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (Band& b : bands_) {
        b.freq.prepare(spec.sampleRate, kSmoothingMs);
        b.gainDb.prepare(spec.sampleRate, kSmoothingMs);
        b.q.prepare(spec.sampleRate, kSmoothingMs);
    }
    output_.prepare(spec.sampleRate, kSmoothingMs);
}

void EqNode::reset() noexcept {
    for (Band& b : bands_) {
        b.freq.snapTo(b.freq.target());
        b.gainDb.snapTo(b.gainDb.target());
        b.q.snapTo(b.q.target());
        updateCoeffs(b);
        b.filter.reset();
    }
    output_.snapTo(output_.target());
    control_.reset();
}

void EqNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    if (paramIndex == kOutput) {
        output_.setTarget(dsp::dbToGain(std::clamp(value, -24.0, 12.0)));
        return;
    }
    if (paramIndex >= std::size(kRoutes)) return;
    const ParamDescriptor& p = descriptor_.params[paramIndex];
    const double v = std::clamp(value, p.minValue, p.maxValue);
    Band& b = bands_[kRoutes[paramIndex].band];
    switch (kRoutes[paramIndex].what) {
    case Route::Freq: b.freq.setTarget(v); break;
    case Route::Gain: b.gainDb.setTarget(v); break;
    case Route::Q: b.q.setTarget(v); break;
    }
}

void EqNode::updateCoeffs(Band& b) noexcept {
    namespace rbj = dsp::rbj;
    const double f = b.freq.current();
    switch (b.type) {
    case BandType::HighPass: b.filter.setCoeffs(rbj::highpass(sampleRate_, f)); break;
    case BandType::LowShelf: b.filter.setCoeffs(rbj::lowShelf(sampleRate_, f, b.gainDb.current())); break;
    case BandType::Peak: b.filter.setCoeffs(rbj::peak(sampleRate_, f, b.q.current(), b.gainDb.current())); break;
    case BandType::HighShelf: b.filter.setCoeffs(rbj::highShelf(sampleRate_, f, b.gainDb.current())); break;
    case BandType::LowPass: b.filter.setCoeffs(rbj::lowpass(sampleRate_, f)); break;
    }
}

void EqNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const bool tick = control_.tick();
        float s = x[i];
        for (Band& b : bands_) {
            if (b.freq.isSmoothing() || b.gainDb.isSmoothing() || b.q.isSmoothing()) b.dirty = true;
            b.freq.next();
            b.gainDb.next();
            b.q.next();
            if (tick && b.dirty) {
                updateCoeffs(b);
                // Stay dirty until a recompute has seen the settled values.
                b.dirty = b.freq.isSmoothing() || b.gainDb.isSmoothing() || b.q.isSmoothing();
            }
            s = b.filter.process(s);
        }
        y[i] = s * static_cast<float>(output_.next());
    }
}

} // namespace hep::nodes
