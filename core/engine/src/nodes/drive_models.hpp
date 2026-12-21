#pragma once

// Models of hep.drive: the gain staging, pre-emphasis and clipping curve that
// give each one its character, plus the waveshapers they run at 2×.

#include "hep/engine/nodes/drive_node.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hep::nodes::drive {

inline constexpr std::uint32_t kModelCount = DriveNode::kModelCount;
enum Clip : std::uint32_t { kGentle, kSoft, kHard, kFuzzClip };

struct ModelTraits {
    double baseGainDb;    // pre-gain at drive 0
    double gainPerStepDb; // added per drive step (drive 0..10)
    double hpfHz;         // pre-clip high-pass: tightness
    double midHz;         // pre-clip peak (pre-emphasis)
    double midDb;
    double midQ;
    Clip clip;
    float biasOffset;     // clipper offset at bias ±100 % (asymmetry, even harmonics)
    float starveDepth;    // Fuzz: dead zone (input units) at bias −100 %: gating / sputter
    bool splitBass;       // Bass OD: lows below the crossover bypass the clipper
    double trimDb;        // output normalisation: level 0 dB ≈ unity for a typical note
};

// clang-format off
inline constexpr std::array<ModelTraits, kModelCount> kModels = {{
    // Gains follow the pedals they stand for (drive 0..10): Overdrive 12–44 dB,
    // Distortion 22–66 dB, Fuzz 30–65 dB, so noon already saturates a normal note.
    // base  /step  hpf    midHz  midDb Q    clip       bias   starve split  trim
    {  0.0,  2.0,   30.0,  1000.0, 0.0, 0.7, kGentle,   0.30f, 0.0f,  false,   0.0}, // Boost
    { 12.0,  3.2,  120.0,   720.0, 9.0, 0.7, kSoft,     0.30f, 0.0f,  false, -20.0}, // Overdrive
    { 22.0,  4.4,   90.0,  1000.0, 4.0, 0.8, kHard,     0.30f, 0.0f,  false, -23.0}, // Distortion
    { 30.0,  3.5,   40.0,  1000.0, 0.0, 0.7, kFuzzClip, 0.50f, 0.02f, false, -23.5}, // Fuzz
    { 10.0,  4.0,   30.0,   800.0, 4.0, 0.7, kSoft,     0.30f, 0.0f,  true,  -20.0}, // Bass OD
}};
// clang-format on

inline constexpr double kCrossoverHz = 150.0;  // Bass OD split (Linkwitz-Riley 4th order)
inline constexpr float kBassOdLowGain = 4.0f;  // +12 dB: clean lows sit with the clipped highs

inline const ModelTraits& traits(std::uint32_t model) noexcept {
    return kModels[model < kModelCount ? model : DriveNode::kOverdrive];
}

// Smooth dead zone: ≈ v⁵/d⁴ well below d (starved transistor: small signals
// die out, sputter around the threshold), ≈ v well above it.
inline float starve(float v, float d) noexcept {
    if (d <= 0.0f) return v;
    const float v2 = v * v;
    const float v4 = v2 * v2;
    const float d2 = d * d;
    return v * v4 / (v4 + d2 * d2);
}

inline float clipCurve(Clip clip, float v) noexcept {
    switch (clip) {
    case kGentle: return 2.0f * std::tanh(0.5f * v); // clean until the peaks
    case kHard: return std::clamp(v, -1.0f, 1.0f);   // odd harmonics, square-ish
    case kSoft:
    case kFuzzClip: break;
    }
    return std::tanh(v);
}

// Offset clipper: the bias moves the operating point, f(v + a) − f(a) keeps
// silence at zero; asymmetric clipping adds even harmonics (DC blocked later).
// Like a real pedal, the effect is strongest short of full saturation: a
// square wave keeps little but odd harmonics.
inline float shape(Clip clip, float v, float offset, float deadZone) noexcept {
    const float s = clip == kFuzzClip ? starve(v, deadZone) : v;
    return clipCurve(clip, s + offset) - clipCurve(clip, offset);
}

} // namespace hep::nodes::drive
