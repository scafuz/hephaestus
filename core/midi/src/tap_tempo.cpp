#include "hep/midi/tap_tempo.hpp"

#include "hep/engine/types.hpp"

#include <algorithm>

namespace hep::midi {

std::optional<double> TapTempo::tap(double seconds) {
    const double longest = 60.0 / kMinTempoBpm; // a slower tap starts over
    const double gap = seconds - last_;
    last_ = seconds;
    if (gap <= 0.0 || gap > longest) {
        count_ = 0;
        return std::nullopt;
    }
    std::rotate(intervals_.rbegin(), intervals_.rbegin() + 1, intervals_.rend()); // newest first
    intervals_[0] = gap;
    count_ = std::min(count_ + 1, kIntervals);
    double sum = 0.0;
    for (std::size_t i = 0; i < count_; ++i) sum += intervals_[i];
    return std::clamp(60.0 * static_cast<double>(count_) / sum, kMinTempoBpm, kMaxTempoBpm);
}

} // namespace hep::midi
