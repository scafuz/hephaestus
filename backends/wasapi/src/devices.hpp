#pragma once

#include "hep/audio/device.hpp"

#include <string>
#include <vector>

namespace hep::wasapi::detail {

// Active endpoints, capture and render. Throws std::runtime_error.
std::vector<audio::DeviceInfo> enumerateDevices();
// One endpoint by id. Throws std::runtime_error when it is gone.
audio::DeviceInfo findDevice(const std::string& uid);

} // namespace hep::wasapi::detail
