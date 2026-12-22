#pragma once

// Devices of hep.preamp: the transfer curve and the filters around one gain
// stage, the clipping diodes, and a static estimate of the output level used
// to keep the block's loudness steady. Audio thread only, no allocation.

#include "amp_tube.hpp"
#include "hep/dsp/biquad.hpp"
#include "hep/engine/nodes/preamp_node.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hep::nodes::preamp {

enum class Curve : std::uint8_t { kTriode, kKnee };

struct DeviceTraits {
    Curve curve;
    float hardness;      // knee sharpness: 1.5 soft (germanium) … 8 almost a hard rail (op-amp)
    float headPos;       // output swing before the knee, positive side
    float headNeg;       // and negative side: lower = more asymmetric (even harmonics)
    double inputDb;      // gain into the first stage at drive 0, on top of the drive law
    float stageGain;     // linear gain into every following stage
    double couplingHz;   // coupling capacitor high-pass
    double bypassHz;     // cathode / emitter bypass: the lows get less gain
    double bypassDb;
    double bandwidthHz;  // Miller capacitance / device bandwidth low-pass
    float idleOffset;    // built-in operating point (germanium leakage)
    float biasRange;     // operating point shift at bias ±100 %
};

// clang-format off
inline constexpr std::array<DeviceTraits, PreampNode::kDeviceCount> kDevices = {{
    //  curve           hard  head+ head- inDb  stage coupl  bypHz  bypDb  bandw    idle   bias
    { Curve::kTriode,   0.0f, 1.0f, 1.6f,  4.0, 4.0f,  30.0, 400.0, -6.0,  9000.0, 0.00f, 0.4f }, // 12AX7
    { Curve::kTriode,   0.0f, 1.0f, 1.6f,  0.0, 2.0f,  30.0, 300.0, -4.0, 14000.0, 0.00f, 0.4f }, // 12AT7
    { Curve::kKnee,     2.5f, 1.0f, 0.8f,  6.0, 6.0f,  25.0, 250.0, -5.0,  8000.0, 0.00f, 0.4f }, // EF86 pentode
    { Curve::kKnee,     2.0f, 1.0f, 0.7f,  0.0, 3.0f,  40.0, 200.0, -4.0, 12000.0, 0.00f, 0.4f }, // JFET
    { Curve::kKnee,     3.5f, 1.0f, 0.85f, 4.0, 4.0f,  60.0, 300.0, -3.0, 10000.0, 0.00f, 0.4f }, // Silicon BJT
    { Curve::kKnee,     1.6f, 1.0f, 0.55f, 0.0, 2.5f,  30.0, 150.0, -2.0,  6500.0, -0.15f, 0.4f }, // Germanium BJT
    { Curve::kKnee,     8.0f, 1.0f, 1.0f,  6.0, 5.0f,  20.0, 100.0,  0.0, 16000.0, 0.00f, 0.5f }, // Op-amp
}};
// clang-format on

inline constexpr double kDriveBaseDb = -6.0;  // drive 0
inline constexpr double kDriveStepDb = 4.0;   // per drive step: 0..10 adds 40 dB
inline constexpr float kDiodeDrive = 2.0f;    // the stage before the diodes swings past them

struct DiodeTraits {
    float pos;      // forward voltage, normalised to the stage swing
    float neg;
    float hardness;
};

inline constexpr std::array<DiodeTraits, PreampNode::kClipCount> kDiodes = {{
    {0.0f, 0.0f, 1.0f},   // off
    {0.35f, 0.35f, 4.0f}, // silicon pair
    {0.2f, 0.2f, 1.8f},   // germanium pair: lower and softer
    {0.9f, 0.9f, 5.0f},   // LEDs: high threshold, open
    {0.35f, 0.7f, 4.0f},  // one silicon one way, two in series the other: even harmonics
}};

inline const DeviceTraits& device(std::uint32_t d) noexcept { return kDevices[std::min<std::uint32_t>(d, PreampNode::kDeviceCount - 1)]; }
inline const DiodeTraits& diodes(std::uint32_t c) noexcept { return kDiodes[std::min<std::uint32_t>(c, PreampNode::kClipCount - 1)]; }

// Unit knee: ≈ u for small u, → ±1 with a sharpness set by n.
inline float knee(float u, float n) noexcept { return u / std::pow(1.0f + std::pow(std::fabs(u), n), 1.0f / n); }

inline float transfer(const DeviceTraits& t, float v) noexcept {
    if (t.curve == Curve::kTriode) return amp::triode(v);
    const float head = v >= 0.0f ? t.headPos : t.headNeg;
    return head * knee(v / head, t.hardness);
}

inline float clipDiodes(std::uint32_t clip, float x) noexcept {
    if (clip == PreampNode::kClipOff) return x;
    const DiodeTraits& d = diodes(clip);
    const float v = kDiodeDrive * x;
    const float t = v >= 0.0f ? d.pos : d.neg;
    return t * knee(v / t, d.hardness);
}

// One inverting gain stage: coupling high-pass → bypass shelf → bandwidth
// low-pass → gain → transfer curve around its operating point (silence stays
// at zero: f(v + a) − f(a)).
class GainStage {
public:
    void configure(double sampleRate, const DeviceTraits& t, float gain) noexcept {
        traits_ = &t;
        coupling_.setCoeffs(dsp::rbj::highpass(sampleRate, t.couplingHz, 0.5));
        bypass_.setCoeffs(dsp::rbj::lowShelf(sampleRate, t.bypassHz, t.bypassDb));
        bandwidth_.setCoeffs(dsp::rbj::lowpass(sampleRate, t.bandwidthHz, 0.5));
        gain_ = gain;
    }
    void setOffset(float a) noexcept {
        offset_ = a;
        rest_ = traits_ ? transfer(*traits_, a) : 0.0f;
    }
    void reset() noexcept {
        coupling_.reset();
        bypass_.reset();
        bandwidth_.reset();
    }
    float process(float x) noexcept {
        const float v = bandwidth_.process(bypass_.process(coupling_.process(x))) * gain_;
        return rest_ - transfer(*traits_, v + offset_);
    }

private:
    const DeviceTraits* traits_ = nullptr;
    dsp::Biquad coupling_;
    dsp::Biquad bypass_;
    dsp::Biquad bandwidth_;
    float gain_ = 1.0f;
    float offset_ = 0.0f;
    float rest_ = 0.0f;
};

inline constexpr double kReferenceHz = 150.0; // where a guitar note's energy sits, for the level estimate
inline constexpr double kSustainCrest = 1.25;  // a saturated note also sustains: louder than a square of its peak

// Small-signal gain of a stage's filters at `hz`: coupling high-pass (two
// real poles, Q 0.5) and the bypass shelf, approximated.
inline double filterGain(const DeviceTraits& t, double hz) noexcept {
    const double h = (hz / t.couplingHz) * (hz / t.couplingHz);
    const double shelfDb = t.bypassDb / (1.0 + (hz / t.bypassHz) * (hz / t.bypassHz));
    return h / (1.0 + h) * std::pow(10.0, shelfDb / 20.0);
}

inline double swing(float v, auto&& curve) noexcept {
    return 0.5 * static_cast<double>(std::fabs(curve(v)) + std::fabs(curve(-v)));
}

// Output RMS of a note of peak `peak` through the stages: a peak estimate
// stage by stage, then a crest factor that goes from a sine's (√2) towards
// kSustainCrest as the last stage saturates.
inline double estimateRms(const DeviceTraits& t, std::uint32_t stages, std::uint32_t clip, double inGain, double peak) noexcept {
    const double loss = filterGain(t, kReferenceHz);
    double v = peak * inGain * loss;
    double e = 0.0;
    for (std::uint32_t s = 0; s < stages; ++s) {
        if (s > 0) v = e * static_cast<double>(t.stageGain) * loss;
        e = swing(static_cast<float>(v), [&](float x) { return transfer(t, x); });
    }
    double linear = v;
    if (clip != PreampNode::kClipOff) {
        linear = e * static_cast<double>(kDiodeDrive);
        e = swing(static_cast<float>(e), [&](float x) { return clipDiodes(clip, x); });
    }
    const double squash = std::clamp(1.0 - e / std::max(linear, 1e-9), 0.0, 1.0);
    const double crest = 1.0 / std::sqrt(2.0) + (kSustainCrest - 1.0 / std::sqrt(2.0)) * squash;
    return std::max(e * crest, 1e-6);
}

} // namespace hep::nodes::preamp
