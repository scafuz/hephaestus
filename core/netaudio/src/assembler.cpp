#include "hep/netaudio/assembler.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace hep::netaudio {

namespace {

constexpr std::uint32_t kMaxSlots = 1024;

std::uint32_t fragmentsOf(std::uint32_t channels, std::uint32_t blockFrames, std::uint32_t slots) {
    if (channels == 0 || channels > kMaxChannels || blockFrames == 0 || blockFrames > kMaxBlockFrames || slots == 0 ||
        slots > kMaxSlots) {
        throw std::invalid_argument("netaudio: invalid block shape");
    }
    const std::uint32_t per = framesPerDatagram(channels);
    const std::uint32_t fragments = (blockFrames + per - 1) / per;
    if (fragments > 64) throw std::invalid_argument("netaudio: block too large");
    return fragments;
}

} // namespace

Assembler::Assembler(std::uint32_t channels, std::uint32_t blockFrames, std::uint32_t slots) : channels_(channels), blockFrames_(blockFrames) {
    const std::uint32_t fragments = fragmentsOf(channels, blockFrames, slots); // before allocating
    perFragment_ = framesPerDatagram(channels);
    fullMask_ = fragments == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << fragments) - 1;
    slots_.resize(slots);
    samples_.assign(static_cast<std::size_t>(slots) * channels * blockFrames, 0.0f);
}

const float* Assembler::add(const Header& h, const float* block) noexcept {
    if (h.channels != channels_ || h.blockFrames != blockFrames_ || h.firstFrame % perFragment_ != 0) return nullptr;
    if (h.frames != std::min(perFragment_, blockFrames_ - h.firstFrame)) return nullptr; // cut as the sender must
    Slot& slot = slots_[h.sequence % slots_.size()];
    if (slot.used && slot.sequence != h.sequence) {
        if (static_cast<std::int32_t>(h.sequence - slot.sequence) < 0) return nullptr; // older than the slot: a replay
        slot = Slot{};
    }
    if (!slot.used) slot = Slot{h.sequence, true, 0, false};
    if (slot.done) return nullptr;
    const std::uint64_t bit = std::uint64_t{1} << (h.firstFrame / perFragment_);
    if ((slot.fragments & bit) != 0) return nullptr;
    slot.fragments |= bit;
    const std::size_t index = static_cast<std::size_t>(&slot - slots_.data());
    float* dst = samples_.data() + index * channels_ * blockFrames_;
    for (std::uint32_t c = 0; c < channels_; ++c) {
        const std::size_t at = static_cast<std::size_t>(c) * blockFrames_ + h.firstFrame;
        std::memcpy(dst + at, block + at, h.frames * sizeof(float));
    }
    if (slot.fragments != fullMask_) return nullptr;
    slot.done = true;
    return dst;
}

} // namespace hep::netaudio
