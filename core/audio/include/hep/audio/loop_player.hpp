#pragma once

// Plays preloaded audio in a loop as the graph's input ports, in place of the
// device inputs ("play" mode: hear and tweak a chain without an instrument).
// Audio thread: no allocation, no locks. Channel c of the file feeds port c.

#include <algorithm>
#include <cstdint>
#include <vector>

namespace hep::audio {

class LoopPlayer {
public:
    // Control thread. channels: equal-length, non-empty sample vectors.
    void load(std::vector<std::vector<float>> channels, std::uint32_t maxFrames) {
        channels_ = std::move(channels);
        length_ = channels_.empty() ? 0 : static_cast<std::uint32_t>(channels_.front().size());
        out_.assign(channels_.size(), std::vector<float>(maxFrames, 0.0f));
        position_ = 0;
    }

    std::uint32_t numChannels() const noexcept { return static_cast<std::uint32_t>(channels_.size()); }

    // Audio thread: next `frames` samples (wrapping), into internal buffers.
    // frames must be <= maxFrames given to load().
    void render(std::uint32_t frames) noexcept {
        if (length_ == 0) return;
        for (std::uint32_t done = 0; done < frames;) {
            const std::uint32_t n = std::min(frames - done, length_ - position_);
            for (std::size_t c = 0; c < channels_.size(); ++c) {
                std::copy_n(channels_[c].data() + position_, n, out_[c].data() + done);
            }
            done += n;
            position_ = position_ + n == length_ ? 0 : position_ + n;
        }
    }

    const float* channel(std::uint32_t c) const noexcept { return out_[c].data(); }

private:
    std::vector<std::vector<float>> channels_;
    std::vector<std::vector<float>> out_;
    std::uint32_t length_ = 0;
    std::uint32_t position_ = 0;
};

} // namespace hep::audio
