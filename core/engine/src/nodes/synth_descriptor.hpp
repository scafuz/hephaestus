#pragma once

// Descriptor of hep.synth (parameters, meters, ports), kept apart from its DSP.

#include "hep/engine/node_descriptor.hpp"

#include <cstdint>

namespace hep::nodes::synth {

inline constexpr double kSilentDb = -60.0; // level and dry at their minimum are off

NodeDescriptor makeDescriptor(std::uint32_t inputs);

} // namespace hep::nodes::synth
