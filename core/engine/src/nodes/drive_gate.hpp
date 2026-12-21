#pragma once

// Internal noise gate of hep.drive: a peak follower on the (clean) input opens
// and closes the gate with 6 dB of hysteresis; the gain follows with a fast
// open and a slower close, so it never clicks. Threshold at the minimum = off.

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>

namespace hep::nodes::drive {

class InputGate {
public:
    static constexpr double kOffDb = -90.0;
    static constexpr double kHysteresisDb = 6.0;

    void prepare(double sampleRate) noexcept {
        envRelease_ = coef(sampleRate, 50.0);
        openCoef_ = coef(sampleRate, 0.5);
        closeCoef_ = coef(sampleRate, 30.0);
    }
    void setThresholdDb(double db) noexcept {
        enabled_ = db > kOffDb + 0.05;
        open_ = static_cast<float>(dsp::dbToGain(db));
        close_ = static_cast<float>(dsp::dbToGain(db - kHysteresisDb));
    }
    void reset() noexcept {
        env_ = 0.0f;
        isOpen_ = !enabled_;
        gain_ = isOpen_ ? 1.0f : 0.0f;
    }
    // Gain for this sample of input x.
    float process(float x) noexcept {
        env_ = std::max(std::fabs(x), env_ * envRelease_);
        if (!enabled_) {
            isOpen_ = true;
        } else if (env_ > open_) {
            isOpen_ = true;
        } else if (env_ < close_) {
            isOpen_ = false;
        }
        const float target = isOpen_ ? 1.0f : 0.0f;
        gain_ = target + (target > gain_ ? openCoef_ : closeCoef_) * (gain_ - target);
        return gain_;
    }

private:
    static float coef(double sampleRate, double ms) noexcept {
        return static_cast<float>(std::exp(-1.0 / (sampleRate * ms * 0.001)));
    }

    bool enabled_ = false;
    bool isOpen_ = true;
    float open_ = 0.0f;
    float close_ = 0.0f;
    float env_ = 0.0f;
    float gain_ = 1.0f;
    float envRelease_ = 0.0f;
    float openCoef_ = 0.0f;
    float closeCoef_ = 0.0f;
};

} // namespace hep::nodes::drive
