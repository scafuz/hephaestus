#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace hep {

// What a node may publish for a display, beside its meters: a spectrum in
// log-spaced bands and marks on it (the anti-feedback's notches). The audio
// thread stores, any thread reads; bands may tear between each other, which a
// display does not mind.
struct Analysis {
    static constexpr std::uint32_t kBands = 64;
    static constexpr std::uint32_t kMarks = 8;
    double loHz = 40.0;    // centre of band 0
    double hiHz = 16000.0; // centre of the last band
    std::array<std::atomic<float>, kBands> bandsDb{}; // 0 dB = a full-scale sine
    std::array<std::atomic<float>, kMarks> markHz{};  // 0 = unused
    std::array<std::atomic<float>, kMarks> markDb{};  // the cut, dB <= 0

    double bandHz(std::uint32_t k) const noexcept {
        return loHz * std::pow(hiHz / loHz, static_cast<double>(k) / (kBands - 1));
    }
};

} // namespace hep
