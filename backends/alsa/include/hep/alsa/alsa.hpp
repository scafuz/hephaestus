#pragma once

// ALSA backend (Linux: Raspberry Pi 5 with an I2S HAT, Radxa, USB interfaces;
// ADR-0006 P1). Direct hw: devices, no PulseAudio, PipeWire, JACK or plug
// conversion (spec §2.2): the engine runs at the card's own rate and format.
// One device = one card's PCM device, capture and playback on the same clock.

#include "hep/audio/audio_system.hpp"

#include <memory>

namespace hep::alsa {

inline constexpr const char* kDriver = "alsa";

std::unique_ptr<audio::AudioSystem> createSystem();

} // namespace hep::alsa
