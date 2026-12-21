#pragma once

// Tuning of the hep.reverb models: tank scale, early reflections, input
// diffusion, modulation and tone per model. Times are in milliseconds at
// size 50 % (size scales them 0.5×–1.5×).

#include <array>
#include <cstdint>

namespace hep::nodes::reverb {

enum Model : std::uint32_t { kRoom = 0, kHall, kPlate, kSpring, kAmbient, kShimmer, kModelCount };

inline constexpr std::array<const char*, kModelCount> kModelLabels{"Room",   "Hall",    "Plate",
                                                                   "Spring", "Ambient", "Shimmer"};

struct ModelTuning {
    float lengthScale;    // × kFdnLengthsMs
    float erLevel;        // early reflections level (0 = none)
    float erScale;        // × kEarlyTaps times
    float diffuserScale;  // × kDiffuserMs (long = soft attack)
    float diffusionScale; // × diffuser coefficients
    float modDepthMs;     // delay wobble at modulation 100 %
    float modRate;        // × the LFO rates
    float hfBias;         // × the high-frequency RT60 ratio (> 1 brighter)
    float onset;          // diffused input sent straight out: immediate density (plate)
    float trim;           // wet level, calibrated so every model sits at the same loudness (decay 2 s, size 50 %)
};

inline constexpr std::array<ModelTuning, kModelCount> kTunings{{
    //  len   erLvl erScl diffS diffG  mod    rate  hf    onset trim
    {0.55f, 0.85f, 0.7f, 0.6f, 0.85f, 0.25f, 1.0f, 1.0f, 0.00f, 0.67f},  // Room: small, marked reflections
    {1.00f, 0.40f, 1.4f, 1.0f, 1.00f, 0.45f, 1.0f, 1.0f, 0.25f, 1.19f},  // Hall: long diffuse tail
    {0.60f, 0.00f, 1.0f, 0.8f, 1.15f, 0.30f, 1.3f, 1.8f, 0.70f, 0.97f},  // Plate: dense at once, bright
    {1.00f, 0.00f, 1.0f, 1.0f, 1.00f, 0.30f, 1.0f, 1.0f, 0.00f, 1.37f},  // Spring: own tank (SpringTank)
    {1.50f, 0.00f, 1.0f, 3.0f, 1.10f, 1.60f, 0.7f, 0.8f, 0.00f, 2.64f},  // Ambient: huge, swirling, soft attack
    {1.50f, 0.00f, 1.0f, 3.0f, 1.10f, 1.00f, 0.7f, 0.9f, 0.00f, 2.73f},  // Shimmer: Ambient tank + octave up
}};

// FDN line lengths, mutually incommensurate, spread ~1:4 (roughly geometric).
inline constexpr std::array<float, 16> kFdnLengthsMs{17.3f, 19.1f, 20.9f, 23.3f, 25.1f, 27.7f, 29.9f, 33.1f,
                                                     35.9f, 39.7f, 43.3f, 47.9f, 52.1f, 57.7f, 63.1f, 70.3f};

// Input diffusers (Dattorro's 142/107/379/277 samples at 29.761 kHz) and their coefficients.
inline constexpr std::array<float, 4> kDiffuserMs{4.77f, 3.59f, 12.73f, 9.31f};
inline constexpr std::array<float, 4> kDiffuserGain{0.75f, 0.75f, 0.625f, 0.625f};
inline constexpr float kMaxDiffuserGain = 0.85f;

// Springs: two round trips.
inline constexpr std::array<float, 2> kSpringLengthsMs{33.0f, 41.0f};

// Onset decorrelators: two short all-passes per side on the diffused input.
inline constexpr std::array<float, 2> kOnsetLeftMs{1.7f, 2.9f};
inline constexpr std::array<float, 2> kOnsetRightMs{2.3f, 3.7f};
inline constexpr float kOnsetGain = 0.6f;

struct EarlyTap {
    float ms;
    float gain;
};
inline constexpr std::size_t kEarlyTaps = 8;
inline constexpr std::array<EarlyTap, kEarlyTaps> kEarlyLeft{{
    {4.3f, 0.84f}, {11.9f, -0.71f}, {17.3f, 0.62f}, {23.9f, -0.55f},
    {31.1f, 0.47f}, {38.3f, -0.40f}, {47.9f, 0.33f}, {56.1f, -0.27f},
}};
inline constexpr std::array<EarlyTap, kEarlyTaps> kEarlyRight{{
    {5.9f, 0.82f}, {9.7f, -0.73f}, {19.1f, 0.60f}, {26.3f, -0.52f},
    {29.3f, 0.45f}, {41.9f, -0.38f}, {44.9f, 0.31f}, {59.3f, -0.25f},
}};

inline constexpr float kMaxSizeScale = 1.5f;
inline constexpr float kMaxLengthScale = 1.5f;
inline constexpr float kMaxErScale = 1.4f;
inline constexpr float kMaxDiffuserScale = 3.0f;
inline constexpr float kMaxModDepthMs = 1.6f;

inline constexpr float sizeScale(double sizePercent) noexcept { return 0.5f + static_cast<float>(sizePercent) * 0.01f; }

} // namespace hep::nodes::reverb
