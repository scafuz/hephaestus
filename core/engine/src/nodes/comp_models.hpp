#pragma once

// Character of each hep.comp model: how it scales the user's attack/release,
// which detector it listens with, whether its release is program dependent
// (two-stage), and whether its gain element colours the signal. The node
// applies these traits to one shared gain computer, so every model keeps the
// threshold/ratio/knee/makeup meaning of the panel.

#include "hep/engine/nodes/comp_node.hpp"

#include <array>
#include <cstdint>

namespace hep::nodes::comp {

inline constexpr std::uint32_t kModelCount = CompNode::kModelCount;
enum DetectorChoice : std::int32_t { kUserDetector = -1, kForcePeak = 0, kForceRms = 1 };

struct ModelTraits {
    double attackScale;      // × user attack
    double minAttackMs;
    double releaseScale;     // × user (or auto) release: the fast release stage
    double minReleaseMs;
    float minKneeDb;         // knee never narrower than this
    DetectorChoice detector;
    bool programDependent;   // second, slow release stage that charges with sustained GR
    double chargeMs;         // how fast the slow stage follows the GR
    double slowReleaseScale; // slow stage release = fast release × this
    float saturation;        // > 0: tanh colour on the gain element (FET)
    bool holdInSilence;      // freeze the release when the input drops into the noise floor
};

// clang-format off
inline constexpr std::array<ModelTraits, kModelCount> kModels = {{
    // atk×  minAtk rel×  minRel knee detector       PD     charge slow× sat   hold
    {1.0,  0.1,  1.0, 10.0,  0.0f, kUserDetector, false,   0.0,  1.0, 0.0f, false}, // Studio VCA
    {3.0, 10.0,  1.0, 60.0,  8.0f, kForceRms,     true,  800.0, 10.0, 0.0f, false}, // Opto
    {0.2, 0.02,  0.6, 10.0,  0.0f, kForcePeak,    false,   0.0,  1.0, 1.6f, false}, // FET
    {1.0,  3.0,  1.0, 30.0, 10.0f, kUserDetector, true,  250.0,  5.0, 0.0f, false}, // Bus
    {1.5,  5.0,  3.0, 300.0, 12.0f, kForceRms,    false,   0.0,  1.0, 0.0f, true},  // Sustainer
}};
// clang-format on

// Release "Auto": program dependent whatever the model, ignoring the knob.
inline constexpr double kAutoReleaseMs = 80.0;
inline constexpr double kAutoChargeMs = 400.0;
inline constexpr double kAutoSlowScale = 12.0;
// Sustainer: below threshold − this the release holds (tails do not pump noise up).
inline constexpr float kSustainHoldBelowDb = 30.0f;

inline const ModelTraits& traits(std::uint32_t model) noexcept {
    return kModels[model < kModelCount ? model : CompNode::kStudioVca];
}

} // namespace hep::nodes::comp
