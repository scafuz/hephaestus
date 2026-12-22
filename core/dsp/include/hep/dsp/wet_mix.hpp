#pragma once

// Wet/dry law shared by the time effects (delay, reverb), as on most pedals:
// the dry stays at unity up to mix 50 % while the wet rises to unity, then the
// dry falls. 50 % = both at unity; 100 % = wet only. Kill Dry drops the dry
// entirely (parallel loops, wet-only sends).

#include <algorithm>

namespace hep::dsp {

struct MixGains {
    float dry;
    float wet;
};

inline MixGains mixGains(float mix, bool killDry) noexcept {
    const float m = std::clamp(mix, 0.0f, 1.0f);
    return {killDry ? 0.0f : std::min(1.0f, 2.0f * (1.0f - m)), std::min(1.0f, 2.0f * m)};
}

} // namespace hep::dsp
