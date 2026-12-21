#pragma once

// LFO rate of a modulation effect: the free `rate` param, or with `sync` on
// one LFO cycle per note `division` at the global tempo. The LFO keeps its
// phase when the rate changes (only the increment moves), so switching sync,
// division or tempo never jumps.

#include "hep/dsp/lfo.hpp"
#include "hep/dsp/tempo.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hep::dsp {

class ModRate {
public:
    void setRate(double hz) noexcept { rateHz_ = hz; }
    void setSync(double on) noexcept { sync_ = on >= 0.5; }
    void setDivision(double index) noexcept {
        division_ = static_cast<std::uint32_t>(std::clamp<long>(std::lround(index), 0, static_cast<long>(kDivisionCount) - 1));
    }

    bool sync() const noexcept { return sync_; }
    double hz(double bpm) const noexcept { return sync_ ? divisionHz(division_, bpm) : rateHz_; }

    // Call at the top of process(): sets `lfo` to this block's rate.
    void apply(Lfo& lfo, double sampleRate, double bpm) const noexcept { lfo.setRate(sampleRate, hz(bpm)); }

private:
    double rateHz_ = 1.0;
    bool sync_ = false;
    std::uint32_t division_ = kDivisionQuarter;
};

} // namespace hep::dsp
