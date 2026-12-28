// The plugin's virtual inputs and outputs (ADR-0006 §5): four stereo buses
// each way. Bus b carries the graph's ports 2b and 2b+1, so the DAW can feed
// the rig's inputs from several tracks and record each of its outputs on its
// own track (the four-cable method's OUT 3-4, a dry DI on OUT 5-6...). Bus 0
// is the main bus, the one a plain insert uses.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

namespace hep::plugin {

inline constexpr std::uint32_t kMaxPluginChannels = 8;
inline constexpr std::uint32_t kBusChannels = 2;
inline constexpr std::uint32_t kBusCount = kMaxPluginChannels / kBusChannels;

// "In 1-2", "Out 3-4": the same numbers as the editor's port pickers.
inline std::string busName(bool input, std::uint32_t index) {
    const std::uint32_t first = index * kBusChannels + 1;
    return std::string(input ? "In " : "Out ") + std::to_string(first) + "-" + std::to_string(first + kBusChannels - 1);
}

// One host bus: its channel buffers (null when the host gives none) and how many.
template <typename T>
struct BusRef {
    T* const* data = nullptr;
    std::uint32_t channels = 0;
};

// The buses' channels as graph ports, each advanced by `offset` frames; ports
// without a buffer (a missing bus, the right side of a mono bus) are null.
// Returns how many ports the buses span (at most kMaxPluginChannels).
template <typename T>
std::uint32_t flattenBuses(const BusRef<T>* buses, std::uint32_t count, std::uint32_t offset,
                           std::array<T*, kMaxPluginChannels>& out) noexcept {
    out.fill(nullptr);
    const std::uint32_t used = std::min(count, kBusCount);
    for (std::uint32_t b = 0; b < used; ++b) {
        const BusRef<T>& bus = buses[b];
        if (bus.data == nullptr) continue;
        for (std::uint32_t c = 0; c < std::min(bus.channels, kBusChannels); ++c) {
            if (bus.data[c] != nullptr) out[b * kBusChannels + c] = bus.data[c] + offset;
        }
    }
    return used * kBusChannels;
}

} // namespace hep::plugin
