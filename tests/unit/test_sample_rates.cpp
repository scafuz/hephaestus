// The engine runs at whatever rate the interface offers (no resampling), so
// every built-in node must stay finite at every common device rate, with its
// parameters at their defaults and at both ends of their ranges, and no louder
// than it is at the 48 kHz reference (high gain settings are loud at any rate).

#include "hep/engine/node_registry.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace hep;

namespace {

constexpr double kReferenceRate = 48000.0;
constexpr double kMaxPeakRatio = 2.0; // +6 dB over the reference: filter shapes move a little, a blow-up does not
constexpr std::uint32_t kBlock = 64;

enum class Setting { Default, Minimum, Maximum };

double paramValue(const ParamDescriptor& p, Setting s) {
    if (p.type == ParamType::Trigger) return 0.0;
    switch (s) {
    case Setting::Minimum: return p.minValue;
    case Setting::Maximum: return p.maxValue;
    case Setting::Default: break;
    }
    return p.defaultValue;
}

// Peak of one second of loud sine, an impulse and silence; -1 if anything is not finite.
double renderPeak(const NodeRegistry& registry, const std::string& typeId, double sampleRate, Setting setting) {
    auto node = registry.create(typeId, {});
    const auto& d = node->descriptor();
    node->prepare({sampleRate, kBlock});
    for (std::uint32_t p = 0; p < d.params.size(); ++p) node->setParam(p, paramValue(d.params[p], setting));
    node->reset();
    const auto frames = static_cast<std::uint32_t>(sampleRate);
    std::vector<float> in(frames);
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / sampleRate;
        in[i] = i < frames / 2 ? static_cast<float>(0.9 * std::sin(2.0 * 3.14159265358979 * 220.0 * t)) : 0.0f;
    }
    in[frames / 4] = 1.0f;
    std::vector<std::vector<float>> out(std::max(d.numOutputs, 1u), std::vector<float>(kBlock));
    std::vector<float*> outs;
    for (auto& ch : out) outs.push_back(ch.data());
    double peak = 0.0;
    for (std::uint32_t pos = 0; pos < frames; pos += kBlock) {
        const std::uint32_t n = std::min(kBlock, frames - pos);
        const std::vector<const float*> ins(std::max(d.numInputs, 1u), in.data() + pos); // one per declared input
        node->process({n}, {ins.data(), d.numInputs}, {outs.data(), d.numOutputs});
        for (std::uint32_t c = 0; c < d.numOutputs; ++c) {
            for (std::uint32_t i = 0; i < n; ++i) {
                if (!std::isfinite(out[c][i])) return -1.0;
                peak = std::max(peak, static_cast<double>(std::fabs(out[c][i])));
            }
        }
    }
    return peak;
}

} // namespace

TEST(SampleRates, EveryNodeStaysFiniteAndBoundedAtEveryDeviceRate) {
    const NodeRegistry registry = NodeRegistry::withBuiltins();
    for (const std::string& type : registry.typeIds()) {
        for (double sr : {8000.0, 11025.0, 16000.0, 22050.0, 32000.0, 44100.0, 88200.0, 96000.0, 176400.0, 192000.0}) {
            for (Setting s : {Setting::Default, Setting::Minimum, Setting::Maximum}) {
                const double reference = renderPeak(registry, type, kReferenceRate, s);
                const double peak = renderPeak(registry, type, sr, s);
                const std::string what = type + " at " + std::to_string(sr) + " Hz, setting " + std::to_string(static_cast<int>(s));
                EXPECT_GE(peak, 0.0) << what << ": not finite";
                EXPECT_LE(peak, std::max(1.0, reference) * kMaxPeakRatio) << what << " (48 kHz: " << reference << ")";
            }
        }
    }
}
