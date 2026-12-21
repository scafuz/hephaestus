#pragma once

// Signal helpers for node tests: test signals, block-split rendering and
// simple measurements (RMS, single-bin DFT, largest sample-to-sample step).

#include "hep/engine/node.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <numbers>
#include <vector>

namespace hep::test {

inline std::vector<float> sine(double hz, float amplitude, std::uint32_t frames, double sr = 48000.0) {
    std::vector<float> v(frames);
    for (std::uint32_t i = 0; i < frames; ++i) {
        v[i] = amplitude * static_cast<float>(std::sin(2.0 * std::numbers::pi * hz * i / sr));
    }
    return v;
}

// Plucked-string-like test note: 110 Hz with decaying harmonics, peak ≈ amplitude.
inline std::vector<float> pluck(float amplitude, std::uint32_t frames, double sr = 48000.0) {
    std::vector<float> v(frames);
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double t = i / sr;
        double s = 0.0;
        for (int h = 1; h <= 6; ++h) s += std::sin(2.0 * std::numbers::pi * 110.0 * h * t) / h * std::exp(-t * h);
        v[i] = amplitude * static_cast<float>(0.6 * s);
    }
    return v;
}

// Runs a mono node over `in` in blocks of `block` frames; `between(pos)` runs
// before each block (to change params at a given position).
inline std::vector<float> render(Node& node, const std::vector<float>& in, std::uint32_t block,
                                 const std::function<void(std::uint32_t)>& between = {}) {
    std::vector<float> out(in.size());
    for (std::uint32_t pos = 0; pos < in.size(); pos += block) {
        if (between) between(pos);
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, in.size() - pos));
        const float* ip[1] = {in.data() + pos};
        float* op[1] = {out.data() + pos};
        node.process({n}, {ip, 1}, {op, 1});
    }
    return out;
}

inline double rms(const std::vector<float>& v, std::size_t from = 0, std::size_t to = 0) {
    if (to == 0 || to > v.size()) to = v.size();
    double sum = 0.0;
    for (std::size_t i = from; i < to; ++i) sum += static_cast<double>(v[i]) * static_cast<double>(v[i]);
    return to > from ? std::sqrt(sum / static_cast<double>(to - from)) : 0.0;
}

inline double rmsDb(const std::vector<float>& v, std::size_t from = 0, std::size_t to = 0) {
    return 20.0 * std::log10(std::max(rms(v, from, to), 1e-12));
}

// Magnitude of one frequency (single-bin DFT), normalised to a sine's amplitude.
inline double toneAmplitude(const std::vector<float>& v, double hz, std::size_t from, double sr = 48000.0) {
    double re = 0.0;
    double im = 0.0;
    for (std::size_t i = from; i < v.size(); ++i) {
        const double ph = 2.0 * std::numbers::pi * hz * static_cast<double>(i) / sr;
        re += static_cast<double>(v[i]) * std::cos(ph);
        im += static_cast<double>(v[i]) * std::sin(ph);
    }
    return 2.0 * std::hypot(re, im) / static_cast<double>(v.size() - from);
}

inline float maxStep(const std::vector<float>& v, std::size_t from, std::size_t to) {
    float m = 0.0f;
    for (std::size_t i = std::max<std::size_t>(from, 1); i < std::min(to, v.size()); ++i) {
        m = std::max(m, std::fabs(v[i] - v[i - 1]));
    }
    return m;
}

inline bool allFinite(const std::vector<float>& v) {
    return std::all_of(v.begin(), v.end(), [](float s) { return std::isfinite(s); });
}

} // namespace hep::test
