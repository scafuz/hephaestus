#pragma once

// Sidechain: a parameter follows the output level of a node in the graph.
//
// The level of the source (its output peak, followed with the route's attack
// and release) is read on a 0..127 scale: 0 = kSidechainFloorDb or less,
// 127 = 0 dBFS. The range [inMin, inMax] of that scale is stretched onto
// [outMin, outMax], also 0..127, which spans the parameter's travel as a knob
// shows it (log taper for Hz and ms, steps and enum choices respected).
// outMin > outMax inverts: louder source, lower value. Each route follows
// the source with its own attack and release: short for a parameter that
// jumps with every note, long for a smooth swell.
//
// Graph document: on a node, "sidechain": { "<param>": { "source": "<node id>",
// "in": [inMin, inMax], "out": [outMin, outMax], "attack": ms, "release": ms } }.

#include "hep/engine/node_descriptor.hpp"

#include <cstdint>
#include <string>

namespace hep {

inline constexpr double kSidechainScale = 127.0;     // top of the 0..127 scale
inline constexpr double kSidechainFloorDb = -60.0;   // level 0 on the scale
inline constexpr double kSidechainAttackMs = 5.0;    // default envelope of the source
inline constexpr double kSidechainReleaseMs = 120.0;
inline constexpr double kSidechainMinMs = 1.0;       // attack and release limits
inline constexpr double kSidechainMaxMs = 5000.0;
inline constexpr std::uint32_t kMaxSidechains = 64;  // per graph

struct SidechainMap {
    double inMin = 0.0;
    double inMax = kSidechainScale;
    double outMin = 0.0;
    double outMax = kSidechainScale;
    double attackMs = kSidechainAttackMs;   // time constant while the level rises
    double releaseMs = kSidechainReleaseMs; // and while it falls
};

struct SidechainSpec {
    std::string source; // node id whose output level drives the parameter
    SidechainMap map;
};

// Linear amplitude → 0..127.
double sidechainLevel(double amplitude) noexcept;

// One step of the follower: `env` moves towards the block `peak` with the
// map's attack (rising) or release (falling) time constant.
double sidechainFollow(const SidechainMap& map, double env, double peak, std::uint32_t frames,
                       double sampleRate) noexcept;

// Level 0..127 → output 0..127 through the map (clamped to [inMin, inMax]).
double sidechainOutput(const SidechainMap& map, double level) noexcept;

// Knob travel 0..1 → plain value: taper, step, bool and enum rounding.
double paramFromNormalized(const ParamDescriptor& p, double travel) noexcept;

// What the parameter becomes for a source amplitude.
double sidechainValue(const ParamDescriptor& p, const SidechainMap& map, double amplitude) noexcept;

// Every parameter but a trigger can follow a sidechain.
bool canSidechain(const ParamDescriptor& p) noexcept;

// Empty when the map is usable, else why not (English).
std::string checkSidechainMap(const SidechainMap& map);

} // namespace hep
