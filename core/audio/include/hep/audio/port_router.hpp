#pragma once

// Real-time adapter between device channels and logical graph ports, driven by
// a ChannelMap. Unbound input ports read a silent buffer, unbound output ports
// write into a scratch buffer, and device outputs no port drives are cleared.

#include "hep/audio/io_profile.hpp"

#include <cstdint>
#include <vector>

namespace hep::audio {

class PortRouter {
public:
    // Control thread: preallocates everything.
    void prepare(const ChannelMap& map, std::uint32_t deviceInputs, std::uint32_t deviceOutputs,
                 std::uint32_t maxFrames);

    // Audio thread: builds the port pointer arrays for this block. frames must
    // be <= maxFrames. Device pointer arrays have deviceInputs/deviceOutputs entries.
    void route(const float* const* deviceIn, float* const* deviceOut, std::uint32_t frames) noexcept;

    const float* const* portInputs() const noexcept { return portIn_.data(); }
    float* const* portOutputs() noexcept { return portOut_.data(); }
    std::uint32_t numPortInputs() const noexcept { return static_cast<std::uint32_t>(portIn_.size()); }
    std::uint32_t numPortOutputs() const noexcept { return static_cast<std::uint32_t>(portOut_.size()); }

private:
    std::vector<std::int32_t> inMap_;
    std::vector<std::int32_t> outMap_;
    std::vector<bool> deviceOutUsed_;
    std::vector<float> silence_;
    std::vector<float> discard_;
    std::vector<const float*> portIn_;
    std::vector<float*> portOut_;
    std::uint32_t maxFrames_ = 0;
};

} // namespace hep::audio
