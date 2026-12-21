#pragma once

// Offline sample-rate conversion (control thread only: allocates). Windowed
// sinc, Kaiser window, cutoff at the lower Nyquist: clean enough to audition a
// file on a device that does not run at its rate. Not for the audio path.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace hep::dsp {

inline std::vector<float> resampleOffline(const std::vector<float>& in, double fromRate, double toRate) {
    if (in.empty() || !(fromRate > 0.0) || !(toRate > 0.0) || std::fabs(fromRate - toRate) < 0.5) return in;
    constexpr int kHalfTaps = 32;
    constexpr double kBeta = 8.0;
    constexpr double kPi = 3.14159265358979323846;
    const auto besselI0 = [](double x) {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k) {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    };
    const double ratio = toRate / fromRate;
    const double cutoff = std::min(1.0, ratio) * 0.95; // fraction of the input Nyquist
    const double i0Beta = besselI0(kBeta);
    const auto outLength = static_cast<std::size_t>(std::floor(static_cast<double>(in.size()) * ratio));
    std::vector<float> out(outLength);
    const auto last = static_cast<long>(in.size()) - 1;
    for (std::size_t n = 0; n < outLength; ++n) {
        const double centre = static_cast<double>(n) / ratio;
        const auto base = static_cast<long>(std::floor(centre));
        double acc = 0.0;
        for (long k = base - kHalfTaps + 1; k <= base + kHalfTaps; ++k) {
            if (k < 0 || k > last) continue;
            const double t = centre - static_cast<double>(k);
            const double r = t / kHalfTaps;
            if (std::fabs(r) >= 1.0) continue;
            const double x = kPi * cutoff * t;
            const double sinc = t == 0.0 ? 1.0 : std::sin(x) / x;
            acc += static_cast<double>(in[static_cast<std::size_t>(k)]) * cutoff * sinc *
                   besselI0(kBeta * std::sqrt(1.0 - r * r)) / i0Beta;
        }
        out[n] = static_cast<float>(acc);
    }
    return out;
}

} // namespace hep::dsp
