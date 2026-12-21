#pragma once

// Note divisions for tempo-synced parameters. Nodes expose them as an enum
// parameter "division" (labels below, same order everywhere) next to a bool
// "sync"; with sync on, a rate or time follows ProcessContext::tempoBpm.

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace hep::dsp {

inline constexpr std::size_t kDivisionCount = 10;
inline constexpr std::array<const char*, kDivisionCount> kDivisionLabels = {
    "1/1", "1/2", "1/2.", "1/4", "1/4.", "1/4T", "1/8", "1/8.", "1/8T", "1/16"};
// Length of each division in quarter-note beats.
inline constexpr std::array<double, kDivisionCount> kDivisionBeats = {
    4.0, 2.0, 3.0, 1.0, 1.5, 2.0 / 3.0, 0.5, 0.75, 1.0 / 3.0, 0.25};
inline constexpr std::uint32_t kDivisionQuarter = 3; // default: "1/4"

inline std::vector<std::string> divisionLabels() { return {kDivisionLabels.begin(), kDivisionLabels.end()}; }

inline double divisionBeats(std::uint32_t index) noexcept {
    return kDivisionBeats[std::min<std::size_t>(index, kDivisionCount - 1)];
}

// Duration of a division at `bpm`, in seconds.
inline double divisionSeconds(std::uint32_t index, double bpm) noexcept {
    return divisionBeats(index) * 60.0 / std::max(bpm, 1.0);
}

// One LFO cycle per division, in Hz.
inline double divisionHz(std::uint32_t index, double bpm) noexcept { return 1.0 / divisionSeconds(index, bpm); }

} // namespace hep::dsp
