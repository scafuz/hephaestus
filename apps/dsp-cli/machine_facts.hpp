#pragma once

// What `dsp-cli serve` reports about the machine to pick its unit profile
// (hep/control/unit_profile.hpp): platform, board model, host name, and the
// full-duplex sound cards.

#include "hep/audio/device.hpp"
#include "hep/control/unit_profile.hpp"

#include <vector>

namespace hep::cli {

// canPair: the audio system joins an input device and an output device (CoreAudio,
// WASAPI): such a pair counts as an interface ("paired"), as the apps can run it.
control::MachineFacts machineFacts(const std::vector<audio::DeviceInfo>& devices, bool canPair);

// The ALSA card id of "hw:CARD=<id>,DEV=<n>", else the device's name.
std::string cardIdOf(const audio::DeviceInfo& device);

} // namespace hep::cli
