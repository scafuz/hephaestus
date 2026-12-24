#include "hep/audio/capture_fifo.hpp"

#include <algorithm>

namespace hep::audio {

void CaptureFifo::prepare(std::uint32_t channels, std::uint32_t capacityFrames) {
    rings_.assign(channels, std::vector<float>(capacityFrames, 0.0f));
    capacity_ = capacityFrames;
    reset();
}

void CaptureFifo::reset() noexcept {
    read_ = 0;
    size_ = 0;
}

std::uint32_t CaptureFifo::makeRoom(std::uint32_t frames) noexcept {
    const std::uint32_t free = capacity_ - size_;
    if (frames <= free) return 0;
    const std::uint32_t dropped = std::min(frames - free, size_);
    read_ = (read_ + dropped) % capacity_;
    size_ -= dropped;
    return dropped;
}

std::uint32_t CaptureFifo::push(SampleFormat format, const void* interleaved, std::uint32_t frames) noexcept {
    if (capacity_ == 0 || rings_.empty()) return frames;
    const auto* bytes = static_cast<const std::uint8_t*>(interleaved);
    const auto channels = static_cast<std::uint32_t>(rings_.size());
    const std::size_t frameBytes = std::size_t{bytesPerSample(format)} * channels;
    std::uint32_t lost = 0;
    if (frames > capacity_) { // only the newest capacity_ frames can be kept
        lost = frames - capacity_;
        bytes += frameBytes * lost;
        frames = capacity_;
    }
    lost += makeRoom(frames);
    std::uint32_t write = (read_ + size_) % capacity_;
    std::uint32_t left = frames;
    while (left > 0) {
        const std::uint32_t run = std::min(left, capacity_ - write);
        for (std::uint32_t c = 0; c < channels; ++c) {
            toFloat(format, bytes + std::size_t{bytesPerSample(format)} * c, channels, rings_[c].data() + write, run);
        }
        bytes += frameBytes * run;
        write = (write + run) % capacity_;
        left -= run;
    }
    size_ += frames;
    return lost;
}

std::uint32_t CaptureFifo::pushSilence(std::uint32_t frames) noexcept {
    if (capacity_ == 0) return frames;
    std::uint32_t lost = 0;
    if (frames > capacity_) {
        lost = frames - capacity_;
        frames = capacity_;
    }
    lost += makeRoom(frames);
    std::uint32_t write = (read_ + size_) % capacity_;
    for (std::uint32_t i = 0; i < frames; ++i, write = (write + 1) % capacity_) {
        for (auto& ring : rings_) ring[write] = 0.0f;
    }
    size_ += frames;
    return lost;
}

std::uint32_t CaptureFifo::pop(float* const* out, std::uint32_t frames) noexcept {
    const std::uint32_t available = std::min(frames, size_);
    for (std::size_t c = 0; c < rings_.size(); ++c) {
        std::uint32_t read = read_;
        for (std::uint32_t i = 0; i < available; ++i, read = (read + 1) % capacity_) out[c][i] = rings_[c][read];
        std::fill(out[c] + available, out[c] + frames, 0.0f);
    }
    if (capacity_ > 0) read_ = (read_ + available) % capacity_;
    size_ -= available;
    return frames - available;
}

std::uint32_t CaptureFifo::trimTo(std::uint32_t frames) noexcept {
    if (size_ <= frames) return 0;
    const std::uint32_t dropped = size_ - frames;
    read_ = (read_ + dropped) % capacity_;
    size_ = frames;
    return dropped;
}

} // namespace hep::audio
