#pragma once

// Zero-latency, non-uniformly partitioned FIR convolution (cabinet IRs, up to
// 2 s at 192 kHz). prepare() allocates (control thread); process() and reset()
// neither allocate nor lock (audio thread).
//
// Scheme (B = kHeadSize = 64, all times in samples):
//   taps [0, B)            direct-form FIR (the "head"), per sample;
//   taps [B, 2048)         FFT stage, partitions of 64,   FFT 128;
//   taps [2048, 16384)     FFT stage, partitions of 1024, FFT 2048;
//   taps [16384, end)      FFT stage, partitions of 8192, FFT 16384.
// Only the stages the IR reaches are built. Every stage is uniformly
// partitioned, overlap-save, with a frequency-domain delay line (one input
// spectrum per partition, the output spectrum is sum_q X[b - q] * H_q).
//
// Timing: input goes into a history ring; every B samples a "tick" runs the
// stages. A stage of size N = k * B starts at tap N when k = 1 (all its work at
// the tick, used immediately) and at tap 2N when k > 1: that extra N of
// offset lets the work for one output block be spread over the k ticks of the
// previous block (forward FFT, multiply-adds and inverse FFT on different
// ticks, the large stages' FFTs staggered so they never share a tick). Output
// sample n therefore depends on input up to n: latency is zero.
//
// Determinism: the ticks depend on the absolute sample count only, never on how
// the host slices its blocks, so the output is bit-identical for any sequence
// of block sizes. Worst case per tick: the head FIR for 64 samples, the 64
// stage in full (FFT 128, up to 31 complex multiply-adds of 65 bins, IFFT 128),
// plus ONE large FFT (2048 or 16384 points; the 16384 one dominates) and a
// slice of the large stages' multiply-adds. A call of F frames runs
// ceil(F / 64) ticks at most. Measured (Apple arm64, release, 64-frame calls):
// about 2 us mean and 17 us worst for a 2 s IR, at 48 and at 192 kHz.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace hep::dsp {

namespace detail {
class InputHistory;
class FftStage;
} // namespace detail

class PartitionedConvolver {
public:
    static constexpr std::size_t kHeadSize = 64;
    static constexpr std::size_t kMaxLength = 2 * 192000; // 2 s at 192 kHz

    PartitionedConvolver();
    ~PartitionedConvolver();
    PartitionedConvolver(PartitionedConvolver&&) noexcept;
    PartitionedConvolver& operator=(PartitionedConvolver&&) noexcept;
    PartitionedConvolver(const PartitionedConvolver&) = delete;
    PartitionedConvolver& operator=(const PartitionedConvolver&) = delete;

    // Control thread. Copies the IR; length 0 is allowed (silence out).
    // Throws std::invalid_argument for ir == nullptr with length > 0, for
    // length > kMaxLength or maxBlockFrames == 0. Leaves the state reset.
    void prepare(const float* ir, std::size_t length, std::uint32_t maxBlockFrames);

    // Audio thread. Any frames (including odd sizes); in and out may alias.
    // Frames above maxBlockFrames are also handled: the cost is just higher.
    // Before prepare() the output is silence.
    void process(const float* in, float* out, std::uint32_t frames) noexcept;
    void reset() noexcept;

    std::size_t length() const noexcept { return length_; }
    std::uint32_t maxBlockFrames() const noexcept { return maxBlockFrames_; }
    static constexpr std::uint32_t latency() noexcept { return 0; }

private:
    void processChunk(const float* in, float* out, std::size_t frames) noexcept;
    float headSample(std::size_t back) const noexcept;

    std::unique_ptr<detail::InputHistory> history_;
    std::vector<std::unique_ptr<detail::FftStage>> stages_;
    std::vector<float> headReversed_; // taps 0..kHeadSize-1 reversed, zero-padded to a multiple of 4
    std::size_t length_ = 0;
    std::uint32_t maxBlockFrames_ = 0;
    std::uint64_t samples_ = 0; // since reset
    std::uint64_t ticks_ = 0;
    std::size_t tickFill_ = 0; // samples since the last tick
};

} // namespace hep::dsp
