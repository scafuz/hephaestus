#pragma once

// Click-free switch between the algorithms ("models") of a node: when a new
// model is requested the output fades out over a few milliseconds, the model
// changes on the silent sample (the caller clears that model's state there),
// then the output fades back in. Audio thread: no allocation, no locks.

#include <algorithm>
#include <cstdint>

namespace hep::dsp {

class ModelSwitch {
public:
    static constexpr double kDefaultFadeMs = 5.0;

    void prepare(double sampleRate, double fadeMs = kDefaultFadeMs) noexcept {
        step_ = static_cast<float>(1.0 / std::max(1.0, fadeMs * 0.001 * sampleRate));
    }
    // Jump straight to `model` at full gain (reset, first preparation).
    void snap(std::uint32_t model) noexcept {
        current_ = target_ = model;
        gain_ = 1.0f;
    }
    void request(std::uint32_t model) noexcept { target_ = model; }

    std::uint32_t current() const noexcept { return current_; }
    std::uint32_t target() const noexcept { return target_; }
    bool switching() const noexcept { return current_ != target_ || gain_ < 1.0f; }

    // Gain for this sample. `swapped` turns true on the sample where current()
    // changes: clear the new model's state before processing that sample.
    float next(bool& swapped) noexcept {
        swapped = false;
        if (current_ != target_) {
            gain_ -= step_;
            if (gain_ <= 0.0f) {
                gain_ = 0.0f;
                current_ = target_;
                swapped = true;
            }
        } else if (gain_ < 1.0f) {
            gain_ = std::min(1.0f, gain_ + step_);
        }
        return gain_;
    }

private:
    std::uint32_t current_ = 0;
    std::uint32_t target_ = 0;
    float gain_ = 1.0f;
    float step_ = 1.0f / 240.0f;
};

} // namespace hep::dsp
