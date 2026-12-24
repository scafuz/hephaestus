#pragma once

// The audio systems this build has for its platform, in order of preference:
// CoreAudio on macOS; ASIO then WASAPI on Windows; ALSA on Linux (to come).

#include "hep/audio/audio_system.hpp"

#include <memory>
#include <string>
#include <vector>

namespace hep::audio_systems {

using Systems = std::vector<std::unique_ptr<audio::AudioSystem>>;

Systems create();

// The system with that driver id; empty = the first one. nullptr when absent.
audio::AudioSystem* find(const Systems& systems, const std::string& driver) noexcept;

} // namespace hep::audio_systems
