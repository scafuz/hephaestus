#include "convolver_stage.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace hep::dsp::detail {

void InputHistory::prepare(std::size_t minCapacity) {
    std::size_t capacity = 1;
    while (capacity < minCapacity) capacity <<= 1;
    data_.assign(2 * capacity, 0.0f);
    capacity_ = capacity;
    mask_ = capacity - 1;
    write_ = 0;
}

void InputHistory::reset() noexcept {
    std::fill(data_.begin(), data_.end(), 0.0f);
    write_ = 0;
}

FftStage::FftStage(const float* ir, std::size_t irLength, const Layout& layout)
    : layout_(layout), ticksPerBlock_(layout.blockSize / layout.tickFrames), ifftPhase_(0),
      scale_(1.0f / static_cast<float>(2 * layout.blockSize)), fft_(2 * layout.blockSize) {
    const std::size_t n = layout_.blockSize;
    if (layout_.partitions == 0 || layout_.tickFrames == 0 || n % layout_.tickFrames != 0)
        throw std::invalid_argument("FftStage: invalid layout");
    if (ticksPerBlock_ > 1 && 2 * layout_.fftPhase >= ticksPerBlock_)
        throw std::invalid_argument("FftStage: FFT phase out of range");
    ifftPhase_ = ticksPerBlock_ - 1 - layout_.fftPhase;

    filters_.resize(layout_.partitions);
    spectra_.resize(layout_.partitions);
    for (std::size_t q = 0; q < layout_.partitions; ++q) {
        filters_[q].allocate(2 * n);
        spectra_[q].allocate(2 * n);
        const std::size_t begin = std::min(irLength, layout_.offset + q * n);
        const std::size_t end = std::min(irLength, begin + n);
        std::copy(ir + begin, ir + end, filters_[q].data()); // second half stays zero
        fft_.forward(filters_[q].data(), filters_[q].data());
    }
    accumulator_.allocate(2 * n);
    scratch_.allocate(2 * n);
    outputs_[0].allocate(n);
    outputs_[1].allocate(n);
}

void FftStage::reset() noexcept {
    for (auto& s : spectra_) s.zero();
    accumulator_.zero();
    scratch_.zero();
    outputs_[0].zero();
    outputs_[1].zero();
    current_ = 0;
}

void FftStage::tick(std::uint64_t tick, const InputHistory& history) noexcept {
    const std::uint64_t cycle = tick / ticksPerBlock_;
    const auto phase = static_cast<std::size_t>(tick % ticksPerBlock_);
    if (ticksPerBlock_ > 1 && phase == 0) current_ ^= 1; // publish the block computed last cycle
    if (phase < layout_.fftPhase || phase > ifftPhase_) return;
    if (phase == layout_.fftPhase) forward(history, phase, cycle);
    accumulate(phase, cycle);
    if (phase == ifftPhase_) {
        inverse();
        if (ticksPerBlock_ == 1) current_ ^= 1; // no slack: publish at once
    }
}

// Spectrum of the 2N input samples that end at the start of this cycle
// (block cycle - 1 and the one before it), into its delay-line slot.
void FftStage::forward(const InputHistory& history, std::size_t phase, std::uint64_t cycle) noexcept {
    const std::size_t n = layout_.blockSize;
    const float* window = history.window(2 * n, phase * layout_.tickFrames);
    std::copy(window, window + 2 * n, scratch_.data());
    const std::size_t slot = static_cast<std::size_t>((cycle + layout_.partitions - 1) % layout_.partitions);
    fft_.forward(scratch_.data(), spectra_[slot].data());
    accumulator_.zero();
}

// This phase's share of sum_q X[block - q] * H_q.
void FftStage::accumulate(std::size_t phase, std::uint64_t cycle) noexcept {
    const std::size_t parts = layout_.partitions;
    const std::size_t phases = ifftPhase_ - layout_.fftPhase + 1;
    const std::size_t slice = phase - layout_.fftPhase;
    const std::size_t first = slice * parts / phases;
    const std::size_t last = (slice + 1) * parts / phases;
    for (std::size_t q = first; q < last; ++q) {
        const std::size_t slot = static_cast<std::size_t>((cycle + parts - 1 - q) % parts);
        fft_.multiplyAccumulate(spectra_[slot].data(), filters_[q].data(), accumulator_.data(), scale_);
    }
}

// Overlap-save: the second half of the circular result is the linear one.
void FftStage::inverse() noexcept {
    const std::size_t n = layout_.blockSize;
    fft_.inverse(accumulator_.data(), scratch_.data());
    float* next = outputs_[current_ ^ 1].data();
    std::copy(scratch_.data() + n, scratch_.data() + 2 * n, next);
}

} // namespace hep::dsp::detail
