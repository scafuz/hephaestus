#pragma once

// ASIO backend (Windows): the vendor drivers of audio interfaces, one device
// per installed driver, inputs and outputs together, the lowest latency on
// Windows. Uses the Steinberg ASIO SDK (proprietary license; ASIO is a
// registered trademark of Steinberg Media Technologies GmbH).
//
// ASIO allows one driver at a time per process: while a stream runs, the
// device list shows the other drivers as they were last seen instead of
// loading them.

#include "hep/audio/audio_system.hpp"

#include <memory>

namespace hep::asio {

inline constexpr const char* kDriver = "asio";

std::unique_ptr<audio::AudioSystem> createSystem();

} // namespace hep::asio
