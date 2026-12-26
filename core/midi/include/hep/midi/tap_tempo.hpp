#pragma once

// Tap tempo from presses: the average of the last intervals, restarted after
// a pause longer than the slowest tempo allows.

#include <array>
#include <cstddef>
#include <optional>

namespace hep::midi {

class TapTempo {
public:
    // A tap at `seconds` (monotonic); the tempo once there are two taps close enough.
    std::optional<double> tap(double seconds);
    void reset() noexcept { count_ = 0; }

private:
    static constexpr std::size_t kIntervals = 4;
    std::array<double, kIntervals> intervals_{};
    std::size_t count_ = 0; // intervals stored
    double last_ = -1.0;
};

} // namespace hep::midi
