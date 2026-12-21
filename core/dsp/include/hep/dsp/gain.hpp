#pragma once

#include <cmath>

namespace hep::dsp {

// Values at or below this level are treated as silence (-inf dB).
inline constexpr double kSilenceDb = -120.0;

inline double dbToGain(double db) noexcept {
    return db <= kSilenceDb ? 0.0 : std::pow(10.0, db / 20.0);
}

inline double gainToDb(double gain) noexcept {
    const double mag = std::fabs(gain);
    return mag <= 0.0 ? kSilenceDb : std::fmax(kSilenceDb, 20.0 * std::log10(mag));
}

} // namespace hep::dsp
