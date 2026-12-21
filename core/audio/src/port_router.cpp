#include "hep/audio/port_router.hpp"

#include <algorithm>
#include <cstring>

namespace hep::audio {

void PortRouter::prepare(const ChannelMap& map, std::uint32_t deviceInputs, std::uint32_t deviceOutputs,
                         std::uint32_t maxFrames) {
    maxFrames_ = maxFrames;
    inMap_ = map.inputs;
    outMap_ = map.outputs;
    // Defensive: a channel beyond the device is treated as unbound.
    for (auto& ch : inMap_) {
        if (ch >= static_cast<std::int32_t>(deviceInputs)) ch = ChannelMap::kUnbound;
    }
    deviceOutUsed_.assign(deviceOutputs, false);
    for (auto& ch : outMap_) {
        if (ch >= static_cast<std::int32_t>(deviceOutputs)) ch = ChannelMap::kUnbound;
        if (ch != ChannelMap::kUnbound) deviceOutUsed_[static_cast<std::size_t>(ch)] = true;
    }
    silence_.assign(maxFrames, 0.0f);
    discard_.assign(maxFrames, 0.0f);
    portIn_.assign(inMap_.size(), silence_.data());
    portOut_.assign(outMap_.size(), discard_.data());
}

void PortRouter::route(const float* const* deviceIn, float* const* deviceOut, std::uint32_t frames) noexcept {
    for (std::size_t p = 0; p < inMap_.size(); ++p) {
        const std::int32_t ch = inMap_[p];
        portIn_[p] = ch == ChannelMap::kUnbound ? silence_.data() : deviceIn[ch];
    }
    for (std::size_t p = 0; p < outMap_.size(); ++p) {
        const std::int32_t ch = outMap_[p];
        portOut_[p] = ch == ChannelMap::kUnbound ? discard_.data() : deviceOut[ch];
    }
    const std::size_t bytes = sizeof(float) * std::min(frames, maxFrames_);
    for (std::size_t ch = 0; ch < deviceOutUsed_.size(); ++ch) {
        if (!deviceOutUsed_[ch]) std::memset(deviceOut[ch], 0, bytes);
    }
}

} // namespace hep::audio
