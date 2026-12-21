#pragma once

// Float ↔ integer PCM conversion at the device/file boundary (spec §3.2):
// 0 dBFS = 1.0, saturating (never wrap-around), no dither. With 24-bit data,
// int → float → int is bit-exact because float has a 24-bit mantissa.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hep::offline {

inline constexpr double kPcm24Scale = 8388608.0; // 2^23
inline constexpr double kPcm16Scale = 32768.0;   // 2^15

inline std::int32_t floatToPcm24(float x) noexcept {
    if (std::isnan(x)) {
        return 0;
    }
    const double scaled = std::nearbyint(static_cast<double>(x) * kPcm24Scale);
    return static_cast<std::int32_t>(std::clamp(scaled, -kPcm24Scale, kPcm24Scale - 1.0));
}

inline std::int16_t floatToPcm16(float x) noexcept {
    if (std::isnan(x)) {
        return 0;
    }
    const double scaled = std::nearbyint(static_cast<double>(x) * kPcm16Scale);
    return static_cast<std::int16_t>(std::clamp(scaled, -kPcm16Scale, kPcm16Scale - 1.0));
}

inline float pcm24ToFloat(std::int32_t v) noexcept { return static_cast<float>(v / kPcm24Scale); }

} // namespace hep::offline
