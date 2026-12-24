#pragma once

// The parts of the ASIO backend that need no driver: buffer size choice,
// sample types, device ids. Built and tested on every platform.

#include "hep/audio/sample_format.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace hep::asio {

// What ASIOGetBufferSize reports. granularity: step between sizes, -1 = powers
// of two, 0 = only the preferred size.
struct BufferSizes {
    std::int32_t minimum = 0;
    std::int32_t maximum = 0;
    std::int32_t preferred = 0;
    std::int32_t granularity = 0;
};

// The size the driver accepts closest to `requested` (0 = preferred).
std::uint32_t chooseBufferSize(const BufferSizes& sizes, std::uint32_t requested);

// ASIOSampleType (little-endian ones) to our formats; nothing for the rest.
std::optional<audio::SampleFormat> sampleFormat(std::int32_t asioType);

// Device ids are "asio:<driver name>" (driver names are what the registry lists).
std::string deviceUid(const std::string& driverName);
std::optional<std::string> driverNameOf(const std::string& uid);

} // namespace hep::asio
