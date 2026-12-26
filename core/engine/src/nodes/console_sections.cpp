#include "hep/engine/nodes/console_sections.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hep::nodes::console {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kHysteresisDb = 3.0;
constexpr double kGateEnvelopeMs = 20.0;
constexpr double kKneeDb = 6.0;
constexpr double kEqMaxDb = 15.0;

double coefficient(double ms, double sampleRate) {
    return std::exp(-1.0 / std::max(1.0, ms * 0.001 * sampleRate));
}

} // namespace

double levelGain(double db) noexcept { return db <= kOffDb ? 0.0 : dsp::dbToGain(std::min(db, kMaxLevelDb)); }

PanGains panGains(double pan) noexcept {
    const double t = (std::clamp(pan, -100.0, 100.0) + 100.0) / 200.0 * (std::numbers::pi / 2.0);
    return {std::cos(t), std::sin(t)};
}

// --- gate --------------------------------------------------------------------

void GateSection::describe(std::vector<ParamDescriptor>& params) {
    params.push_back(boolParam("gate", "Gate", false, 0.0).withGroup("Gate"));
    params.push_back(continuousParam("gate_thr", "Threshold", "dB", -80.0, 0.0, -50.0, 0.0).withStep(0.5).withGroup("Gate"));
    params.push_back(continuousParam("gate_range", "Range", "dB", 0.0, 80.0, 40.0, 0.0).withStep(1.0).withGroup("Gate")
                         .withDescription("How far the gate closes"));
    params.push_back(continuousParam("gate_att", "Attack", "ms", 0.1, 50.0, 1.0, 0.0).withTaper(ParamTaper::Logarithmic)
                         .withDecimals(1).withGroup("Gate"));
    params.push_back(continuousParam("gate_rel", "Release", "ms", 10.0, 2000.0, 100.0, 0.0).withTaper(ParamTaper::Logarithmic)
                         .withDecimals(0).withGroup("Gate"));
}

void GateSection::prepare(double sampleRate) noexcept {
    sampleRate_ = sampleRate;
    envRelease_ = coefficient(kGateEnvelopeMs, sampleRate_);
    updateRates();
}

void GateSection::reset() noexcept {
    envelope_ = 0.0;
    open_ = true;
    currentDb_ = 0.0;
}

void GateSection::updateRates() noexcept {
    const double span = std::max(rangeDb_, 1.0);
    openStep_ = span / std::max(1.0, attackMs_ * 0.001 * sampleRate_);
    closeStep_ = span / std::max(1.0, releaseMs_ * 0.001 * sampleRate_);
}

void GateSection::set(std::uint32_t local, double value) noexcept {
    switch (local) {
    case 0: on_ = value >= 0.5; break;
    case 1: thresholdDb_ = value; break;
    case 2: rangeDb_ = value; break;
    case 3: attackMs_ = value; break;
    case 4: releaseMs_ = value; break;
    default: return;
    }
    updateRates();
}

float GateSection::gain(float detector) noexcept {
    envelope_ = std::max(static_cast<double>(std::fabs(detector)), envelope_ * envRelease_);
    if (!on_ && currentDb_ == 0.0) return 1.0f;
    const double levelDb = dsp::gainToDb(envelope_);
    open_ = open_ ? levelDb > thresholdDb_ - kHysteresisDb : levelDb > thresholdDb_;
    const double target = on_ && !open_ ? -rangeDb_ : 0.0;
    currentDb_ = target > currentDb_ ? std::min(target, currentDb_ + openStep_) : std::max(target, currentDb_ - closeStep_);
    return currentDb_ == 0.0 ? 1.0f : static_cast<float>(dsp::dbToGain(currentDb_));
}

// --- compressor --------------------------------------------------------------

void CompSection::describe(std::vector<ParamDescriptor>& params) {
    params.push_back(boolParam("comp", "Compressor", false, 0.0).withGroup("Compressor"));
    params.push_back(continuousParam("comp_thr", "Threshold", "dB", -60.0, 0.0, -18.0, 0.0).withStep(0.5).withGroup("Compressor"));
    params.push_back(continuousParam("comp_ratio", "Ratio", ":1", 1.0, 20.0, 4.0, 0.0).withTaper(ParamTaper::Logarithmic)
                         .withDecimals(1).withGroup("Compressor"));
    params.push_back(continuousParam("comp_att", "Attack", "ms", 0.1, 100.0, 10.0, 0.0).withTaper(ParamTaper::Logarithmic)
                         .withDecimals(1).withGroup("Compressor"));
    params.push_back(continuousParam("comp_rel", "Release", "ms", 10.0, 2000.0, 120.0, 0.0).withTaper(ParamTaper::Logarithmic)
                         .withDecimals(0).withGroup("Compressor"));
    params.push_back(continuousParam("comp_makeup", "Makeup", "dB", 0.0, 24.0, 0.0, kSmoothingMs).withStep(0.5).withGroup("Compressor"));
    params.push_back(boolParam("comp_key", "External key", false, 0.0).withGroup("Compressor")
                         .withDescription("The compressor listens to the key input instead of the channel"));
}

void CompSection::prepare(double sampleRate) noexcept {
    sampleRate_ = sampleRate;
    makeup_.prepare(sampleRate_, kSmoothingMs);
    updateCoefficients();
}

void CompSection::reset() noexcept {
    envelope_ = 0.0;
    reductionDb_ = 0.0;
    makeup_.snapTo(makeup_.target());
}

void CompSection::updateCoefficients() noexcept {
    attackCoef_ = coefficient(attackMs_, sampleRate_);
    releaseCoef_ = coefficient(releaseMs_, sampleRate_);
}

void CompSection::set(std::uint32_t local, double value) noexcept {
    switch (local) {
    case 0: on_ = value >= 0.5; break;
    case 1: thresholdDb_ = value; break;
    case 2: slope_ = 1.0 - 1.0 / std::max(1.0, value); break;
    case 3: attackMs_ = value; break;
    case 4: releaseMs_ = value; break;
    case 5: makeupDb_ = value; break;
    case 6: key_ = value >= 0.5; break;
    default: return;
    }
    makeup_.setTarget(on_ ? makeupDb_ : 0.0);
    updateCoefficients();
}

double CompSection::staticReduction(double levelDb) const noexcept {
    const double over = levelDb - thresholdDb_;
    if (over <= -kKneeDb / 2.0) return 0.0;
    if (over >= kKneeDb / 2.0) return over * slope_;
    const double x = over + kKneeDb / 2.0;
    return slope_ * x * x / (2.0 * kKneeDb);
}

float CompSection::gain(float detector) noexcept {
    // The peak detector holds the release; the reduction in dB adds only the attack,
    // so each time is applied once.
    envelope_ = std::max(static_cast<double>(std::fabs(detector)), envelope_ * releaseCoef_);
    const double makeup = makeup_.next();
    if (!on_ && reductionDb_ < 1e-4 && makeup == 0.0 && !makeup_.isSmoothing()) {
        reductionDb_ = 0.0;
        return 1.0f;
    }
    const double target = on_ ? staticReduction(dsp::gainToDb(envelope_)) : 0.0;
    reductionDb_ = target > reductionDb_ ? target + (reductionDb_ - target) * attackCoef_ : target;
    return static_cast<float>(dsp::dbToGain(makeup - reductionDb_));
}

// --- EQ ----------------------------------------------------------------------

template <std::uint32_t Channels> void EqSection<Channels>::describe(std::vector<ParamDescriptor>& params) {
    const auto gain = [](const char* id, const char* name) {
        return continuousParam(id, name, "dB", -kEqMaxDb, kEqMaxDb, 0.0, kSmoothingMs).withStep(0.5).withGroup("EQ");
    };
    const auto freq = [](const char* id, double lo, double hi, double def) {
        return continuousParam(id, "Freq", "Hz", lo, hi, def, kSmoothingMs).withTaper(ParamTaper::Logarithmic)
            .withDecimals(0).withGroup("EQ");
    };
    const auto q = [](const char* id) {
        return continuousParam(id, "Q", "", 0.3, 10.0, 1.0, kSmoothingMs).withTaper(ParamTaper::Logarithmic)
            .withDecimals(2).withGroup("EQ");
    };
    params.push_back(boolParam("eq", "EQ", true, 0.0).withGroup("EQ"));
    params.push_back(gain("eq_low_gain", "Low"));
    params.push_back(freq("eq_low_freq", 30.0, 1000.0, 100.0));
    params.push_back(gain("eq_lmid_gain", "Low mid"));
    params.push_back(freq("eq_lmid_freq", 100.0, 4000.0, 400.0));
    params.push_back(q("eq_lmid_q"));
    params.push_back(gain("eq_hmid_gain", "High mid"));
    params.push_back(freq("eq_hmid_freq", 500.0, 16000.0, 2500.0));
    params.push_back(q("eq_hmid_q"));
    params.push_back(gain("eq_high_gain", "High"));
    params.push_back(freq("eq_high_freq", 1000.0, 16000.0, 8000.0));
}

template <std::uint32_t Channels> void EqSection<Channels>::prepare(double sampleRate) noexcept {
    sampleRate_ = sampleRate;
    for (Band& b : bands_) {
        b.gainDb.prepare(sampleRate_, kSmoothingMs);
        b.freq.prepare(sampleRate_, kSmoothingMs);
        b.q.prepare(sampleRate_, kSmoothingMs);
    }
}

template <std::uint32_t Channels> void EqSection<Channels>::reset() noexcept {
    for (std::uint32_t i = 0; i < kBands; ++i) {
        Band& b = bands_[i];
        b.gainDb.snapTo(b.gainDb.target());
        b.freq.snapTo(b.freq.target());
        b.q.snapTo(b.q.target());
        for (auto& f : b.filter) f.reset();
        update(i);
    }
    control_.reset();
}

// Local index → band: 0 = on, then (gain, freq) low, (gain, freq, q) ×2, (gain, freq) high.
template <std::uint32_t Channels> void EqSection<Channels>::set(std::uint32_t local, double value) noexcept {
    static constexpr std::uint32_t kBand[] = {0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3};
    static constexpr std::uint32_t kWhat[] = {0, 0, 1, 0, 1, 2, 0, 1, 2, 0, 1}; // gain, freq, q
    if (local == 0) {
        on_ = value >= 0.5;
        for (Band& b : bands_) b.gainDb.setTarget(on_ ? b.userGainDb : 0.0);
        return;
    }
    if (local >= kParams) return;
    Band& b = bands_[kBand[local]];
    switch (kWhat[local]) {
    case 0:
        b.userGainDb = value;
        b.gainDb.setTarget(on_ ? value : 0.0);
        break;
    case 1: b.freq.setTarget(value); break;
    default: b.q.setTarget(value); break;
    }
    b.dirty = true;
}

template <std::uint32_t Channels> void EqSection<Channels>::update(std::uint32_t i) noexcept {
    namespace rbj = dsp::rbj;
    Band& b = bands_[i];
    const double g = b.gainDb.current(), f = b.freq.current();
    dsp::BiquadCoeffs c;
    if (i == 0) c = rbj::lowShelf(sampleRate_, f, g);
    else if (i == kBands - 1) c = rbj::highShelf(sampleRate_, f, g);
    else c = rbj::peak(sampleRate_, f, b.q.current(), g);
    for (auto& filter : b.filter) filter.setCoeffs(c);
}

template <std::uint32_t Channels> void EqSection<Channels>::advance() noexcept {
    tick_ = control_.tick();
    for (std::uint32_t i = 0; i < kBands; ++i) {
        Band& b = bands_[i];
        if (b.gainDb.isSmoothing() || b.freq.isSmoothing() || b.q.isSmoothing()) b.dirty = true;
        b.gainDb.next();
        b.freq.next();
        b.q.next();
        if (tick_ && b.dirty) {
            update(i);
            b.dirty = b.gainDb.isSmoothing() || b.freq.isSmoothing() || b.q.isSmoothing();
        }
        const bool active = b.active();
        if (active && !b.running) {
            for (auto& f : b.filter) f.reset();
        }
        b.running = active;
    }
}

template <std::uint32_t Channels> float EqSection<Channels>::process(std::uint32_t channel, float x) noexcept {
    for (Band& b : bands_) {
        if (b.running) x = b.filter[channel].process(x);
    }
    return x;
}

template class EqSection<1>;
template class EqSection<2>;

} // namespace hep::nodes::console
