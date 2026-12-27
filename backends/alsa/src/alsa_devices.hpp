#pragma once

#include "hep/audio/device.hpp"

#include <vector>

namespace hep::alsa {

// Every card's PCM devices as hw:CARD=<id>,DEV=<n>, probed without opening them
// for long: channels, rates and period range of capture and playback. A device
// busy in another program is listed with what could be read.
std::vector<audio::DeviceInfo> enumerateDevices();

} // namespace hep::alsa
