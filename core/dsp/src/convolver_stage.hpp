#pragma once

// Internal to PartitionedConvolver: the input history and one uniformly
// partitioned FFT stage. See partitioned_convolver.hpp for the scheme.

#include "hep/dsp/fft.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace hep::dsp::detail {

// Mirrored ring: every sample is written twice (at w and w + capacity), so any
// window of up to `capacity` samples is contiguous in memory.
class InputHistory {
public:
    void prepare(std::size_t minCapacity);
    void reset() noexcept;
    bool ready() const noexcept { return capacity_ > 0; }

    void push(float x) noexcept {
        data_[write_] = x;
        data_[write_ + capacity_] = x;
        write_ = (write_ + 1) & mask_;
    }
    // `length` samples whose last one was pushed `back` pushes ago (back = 0:
    // the newest). Requires length + back <= capacity.
    const float* window(std::size_t length, std::size_t back) const noexcept {
        return data_.data() + write_ + capacity_ - back - length;
    }

private:
    std::vector<float> data_;
    std::size_t capacity_ = 0;
    std::size_t mask_ = 0;
    std::size_t write_ = 0;
};

// Uniform partitions of `blockSize` taps (FFT size 2 * blockSize, overlap-save)
// covering the IR taps [offset, offset + partitions * blockSize). The stage
// runs on the convolver's tick (every `tickFrames` input samples). A stage of
// k = blockSize / tickFrames ticks computes one output block per k ticks:
//   - k == 1 (offset == blockSize): all the work at the tick, published at once;
//   - k > 1 (offset == 2 * blockSize): the work of one block is spread over the
//     k ticks of the next block (forward FFT at `fftPhase`, inverse FFT at
//     k - 1 - fftPhase, multiply-adds sliced in between) and published at the
//     first tick of the following cycle. The extra blockSize of offset is the
//     slack that keeps the latency at zero.
class FftStage {
public:
    struct Layout {
        std::size_t blockSize;
        std::size_t offset;
        std::size_t partitions;
        std::size_t tickFrames;
        std::size_t fftPhase;
    };

    FftStage(const float* ir, std::size_t irLength, const Layout& layout);

    // Input samples this stage may read back from the history.
    std::size_t historyNeeded() const noexcept { return 2 * layout_.blockSize + layout_.fftPhase * layout_.tickFrames; }
    std::size_t blockSize() const noexcept { return layout_.blockSize; }
    // The current output block; sample n of the stream is output()[n % blockSize()].
    const float* output() const noexcept { return outputs_[current_].data(); }

    // `tick` counts completed ticks since reset (tick * tickFrames samples pushed).
    void tick(std::uint64_t tick, const InputHistory& history) noexcept;
    void reset() noexcept;

private:
    void forward(const InputHistory& history, std::size_t phase, std::uint64_t cycle) noexcept;
    void accumulate(std::size_t phase, std::uint64_t cycle) noexcept;
    void inverse() noexcept;

    Layout layout_;
    std::size_t ticksPerBlock_;
    std::size_t ifftPhase_;
    float scale_;
    RealFft fft_;
    std::vector<AlignedFloats> filters_; // H_q, one per partition
    std::vector<AlignedFloats> spectra_; // frequency-domain delay line, slot = block % partitions
    AlignedFloats accumulator_;
    AlignedFloats scratch_;
    std::array<AlignedFloats, 2> outputs_;
    std::size_t current_ = 0;
};

} // namespace hep::dsp::detail
