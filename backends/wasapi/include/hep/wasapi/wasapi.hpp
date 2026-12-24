#pragma once

// WASAPI backend (Windows). Every endpoint is a device: capture endpoints have
// inputs only, render endpoints outputs only, so a USB interface shows up as
// two devices that the host pairs (canPairDevices). Streams run in exclusive,
// event-driven mode at the device's own rate: no Windows mixer, no resampling
// (spec §2.2). The render endpoint is the clock; the capture endpoint is read
// on the same thread through a CaptureFifo.

#include "hep/audio/audio_system.hpp"

#include <memory>

namespace hep::wasapi {

inline constexpr const char* kDriver = "wasapi";

std::unique_ptr<audio::AudioSystem> createSystem();

} // namespace hep::wasapi
