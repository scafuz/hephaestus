#pragma once

// The loaded ASIO driver and the device list (host thread only, see host_thread.hpp).

#include "hep/audio/device.hpp"

#include <string>
#include <vector>

namespace hep::asio::detail {

inline constexpr double kCommonRates[] = {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0};

// Installed drivers; each probed (loaded, asked, unloaded) unless a stream holds
// the driver slot, in which case the last description is returned.
std::vector<audio::DeviceInfo> enumerateDevices();

// Loads and initialises `name` (unloading any other first). Throws std::runtime_error.
void loadDriver(const std::string& name);
// ASIOExit: unloads the current driver, if any.
void unloadDriver() noexcept;

// While true, enumerateDevices() does not load drivers.
void setStreamActive(bool active) noexcept;

// What the loaded driver reports (after loadDriver).
audio::DeviceInfo describeLoaded(const std::string& name);

} // namespace hep::asio::detail
