#pragma once

// Processing sections shared by the console nodes (ADR-0005): gate,
// compressor and 4-band EQ, each with its own parameters declared once and
// appended to a node's list. Gains are in dB; "off" values glide to unity so
// switching a section in or out never clicks.

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node_descriptor.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace hep::nodes::console {

// Faders and sends: at or below this the path is off (−∞).
inline constexpr double kOffDb = -90.0;
inline constexpr double kMaxLevelDb = 10.0;
double levelGain(double db) noexcept;

// Constant-power pan law: centre is −3 dB on each side. pan −100 … 100.
struct PanGains {
    double left = 0.0;
    double right = 0.0;
};
PanGains panGains(double pan) noexcept;

// Expander-style gate: closes to −range dB below the threshold (3 dB of
// hysteresis), opens in `attack` and closes in `release`.
// Params: gate, gate_thr, gate_range, gate_att, gate_rel.
class GateSection {
public:
    static constexpr std::uint32_t kParams = 5;
    static void describe(std::vector<ParamDescriptor>& params);
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void set(std::uint32_t local, double value) noexcept;
    float gain(float detector) noexcept; // linear gain for this sample
    float attenuationDb() const noexcept { return static_cast<float>(currentDb_); }

private:
    void updateRates() noexcept;
    double sampleRate_ = 48000.0;
    bool on_ = false, open_ = true;
    double thresholdDb_ = -50.0, rangeDb_ = 40.0, attackMs_ = 1.0, releaseMs_ = 100.0;
    double envelope_ = 0.0, envRelease_ = 0.0;
    double openStep_ = 1.0, closeStep_ = 1.0, currentDb_ = 0.0;
};

// Feed-forward compressor, soft knee (6 dB), peak detector. The detector is
// the signal itself or an external key. Params: comp, comp_thr, comp_ratio,
// comp_att, comp_rel, comp_makeup, comp_key.
class CompSection {
public:
    static constexpr std::uint32_t kParams = 7;
    static void describe(std::vector<ParamDescriptor>& params);
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void set(std::uint32_t local, double value) noexcept;
    bool externalKey() const noexcept { return key_; }
    float gain(float detector) noexcept; // linear, makeup included
    float reductionDb() const noexcept { return static_cast<float>(-reductionDb_); }

private:
    void updateCoefficients() noexcept;
    double staticReduction(double levelDb) const noexcept;
    double sampleRate_ = 48000.0;
    bool on_ = false, key_ = false;
    double thresholdDb_ = -18.0, slope_ = 0.75, attackMs_ = 10.0, releaseMs_ = 120.0, makeupDb_ = 0.0;
    double attackCoef_ = 0.0, releaseCoef_ = 0.0;
    double envelope_ = 0.0, reductionDb_ = 0.0;
    dsp::LinearSmoother makeup_;
};

// Low shelf, two peaks, high shelf. Params: eq, eq_low_gain, eq_low_freq,
// eq_lmid_gain, eq_lmid_freq, eq_lmid_q, eq_hmid_gain, eq_hmid_freq,
// eq_hmid_q, eq_high_gain, eq_high_freq. Call advance() once per sample,
// then process() for each channel.
template <std::uint32_t Channels> class EqSection {
public:
    static constexpr std::uint32_t kParams = 11;
    static constexpr std::uint32_t kBands = 4;
    static void describe(std::vector<ParamDescriptor>& params);
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void set(std::uint32_t local, double value) noexcept;
    void advance() noexcept;
    float process(std::uint32_t channel, float x) noexcept;

private:
    struct Band {
        dsp::LinearSmoother gainDb, freq, q;
        double userGainDb = 0.0;
        std::array<dsp::Biquad, Channels> filter{};
        bool dirty = true;
        bool running = false; // filtering; a band at 0 dB is skipped, its state cleared on the way back
        bool active() const noexcept { return gainDb.current() != 0.0 || gainDb.isSmoothing(); }
    };
    void update(std::uint32_t b) noexcept;
    double sampleRate_ = 48000.0;
    bool on_ = true;
    std::array<Band, kBands> bands_{};
    dsp::ControlRate control_;
    bool tick_ = false;
};

extern template class EqSection<1>;
extern template class EqSection<2>;

} // namespace hep::nodes::console
