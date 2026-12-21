#pragma once

// Models of hep.amp: preamp gain staging and voicing, tone-stack family and
// power-stage drive of each generic amp type. Values are tuned so that, at
// noon, a typical DI note (rms ≈ −24 dBFS) comes out at about unity level.

#include "hep/dsp/tone_stack.hpp"
#include "hep/engine/nodes/amp_node.hpp"

#include <array>
#include <cstdint>

namespace hep::nodes::amp {

inline constexpr std::uint32_t kModelCount = AmpNode::kModelCount;
inline constexpr std::uint32_t kMaxStages = 4;

struct ModelTraits {
    std::uint32_t stages;                     // cascaded triode stages (2..4)
    std::array<double, kMaxStages> stageDb;   // small-signal gain of each stage
    double inputHz;                           // input coupling high-pass
    double couplingHz;                        // interstage coupling high-pass
    double cathodeHz;                         // cathode-bypass shelf corner
    double cathodeDb;                         // lows below it get this much less gain
    double millerHz;                          // Miller low-pass of each stage
    double gainBaseDb;                        // gain pot (after stage 1) at 0
    double gainStepDb;                        // added per gain step (0..10)
    dsp::ToneStackParts stack;                // tone-stack family
    double stackMakeupDb;                     // recovery gain after the passive stack
    double powerBaseDb;                       // drive into the power stage at master 0
    double powerStepDb;                       // added per master step (0..10)
    double presenceHz;                        // presence shelf corner
    double depthHz;                           // depth resonance
    double trimDb;                            // output normalisation (level 0 dB ≈ unity)
};

// clang-format off
inline constexpr std::array<ModelTraits, kModelCount> kModels = {{
    // Clean: American-style, two stages, lots of headroom, scooped stack.
    {2, {6.0, 14.0, 0.0, 0.0},    60.0, 20.0, 250.0, -3.0, 14000.0, -20.0, 3.2,
     dsp::tonestack::kAmerican, 16.0, -22.0, 4.0, 4000.0, 100.0, -6.3},
    // Chime: class-A British-style, bright top-boost stack, early breakup.
    {3, {8.0, 14.0, 6.0, 0.0},    80.0, 25.0, 300.0, -4.0, 12000.0, -16.0, 3.2,
     dsp::tonestack::kTopBoost, 16.0, -19.0, 4.0, 3500.0, 110.0, -16.9},
    // Crunch: vintage British-style, three stages, mid-forward stack.
    {3, {8.0, 16.0, 8.0, 0.0},    80.0, 30.0, 350.0, -5.0, 10000.0, -14.0, 3.4,
     dsp::tonestack::kBritish, 8.0, -19.0, 4.0, 3500.0, 110.0, -17.6},
    // Lead: hot-rodded British-style, four stages.
    {4, {8.0, 16.0, 14.0, 6.0},   100.0, 40.0, 400.0, -6.0, 9000.0, -14.0, 3.6,
     dsp::tonestack::kBritish, 8.0, -19.0, 4.0, 3500.0, 100.0, -18.1},
    // High Gain: modern, four stages, tight lows (high input and coupling corners).
    {4, {10.0, 16.0, 14.0, 8.0},  140.0, 60.0, 500.0, -6.0, 8000.0, 0.0, 3.6,
     dsp::tonestack::kModern, 12.0, -19.0, 4.0, 3500.0, 90.0, -19.9},
    // Bass: full lows, clean-ish, grinds when pushed.
    {2, {6.0, 12.0, 0.0, 0.0},    25.0, 12.0, 150.0, 0.0, 9000.0, -18.0, 2.8,
     dsp::tonestack::kBass, 8.0, -22.0, 4.0, 3000.0, 70.0, -13.6},
}};
// clang-format on

inline const ModelTraits& traits(std::uint32_t model) noexcept {
    return kModels[model < kModelCount ? model : AmpNode::kCrunch];
}

} // namespace hep::nodes::amp
