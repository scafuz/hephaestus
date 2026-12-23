#include "hep/engine/sidechain.hpp"

#include <algorithm>
#include <cmath>

namespace hep {

double sidechainLevel(double amplitude) noexcept {
    if (!(amplitude > 0.0)) return 0.0;
    const double db = 20.0 * std::log10(amplitude);
    const double t = (db - kSidechainFloorDb) / -kSidechainFloorDb;
    return std::clamp(t, 0.0, 1.0) * kSidechainScale;
}

double sidechainFollow(const SidechainMap& map, double env, double peak, std::uint32_t frames,
                       double sampleRate) noexcept {
    const double ms = peak > env ? map.attackMs : map.releaseMs;
    const double coeff = 1.0 - std::exp(-static_cast<double>(frames) * 1000.0 / (ms * sampleRate));
    return env + coeff * (peak - env);
}

double sidechainOutput(const SidechainMap& map, double level) noexcept {
    const double span = map.inMax - map.inMin;
    const double t = span > 0.0 ? std::clamp((level - map.inMin) / span, 0.0, 1.0) : 0.0;
    return map.outMin + t * (map.outMax - map.outMin);
}

double paramFromNormalized(const ParamDescriptor& p, double travel) noexcept {
    const double t = std::clamp(std::isfinite(travel) ? travel : 0.0, 0.0, 1.0);
    double v = p.taper == ParamTaper::Logarithmic && p.minValue > 0.0
                   ? p.minValue * std::pow(p.maxValue / p.minValue, t)
                   : p.minValue + t * (p.maxValue - p.minValue);
    if (p.type == ParamType::Bool || p.type == ParamType::Enum) {
        v = std::round(v);
    } else if (p.step > 0.0) {
        v = p.minValue + std::round((v - p.minValue) / p.step) * p.step;
    }
    return std::clamp(v, p.minValue, p.maxValue);
}

double sidechainValue(const ParamDescriptor& p, const SidechainMap& map, double amplitude) noexcept {
    return paramFromNormalized(p, sidechainOutput(map, sidechainLevel(amplitude)) / kSidechainScale);
}

bool canSidechain(const ParamDescriptor& p) noexcept { return p.type != ParamType::Trigger; }

std::string checkSidechainMap(const SidechainMap& map) {
    for (const double v : {map.inMin, map.inMax, map.outMin, map.outMax}) {
        if (!std::isfinite(v) || v < 0.0 || v > kSidechainScale) return "sidechain ranges must be numbers between 0 and 127";
    }
    if (map.inMin >= map.inMax) return "sidechain input min must be below input max";
    for (const double ms : {map.attackMs, map.releaseMs}) {
        if (!std::isfinite(ms) || ms < kSidechainMinMs || ms > kSidechainMaxMs) {
            return "sidechain attack and release must be between 1 and 5000 ms";
        }
    }
    return {};
}

} // namespace hep
