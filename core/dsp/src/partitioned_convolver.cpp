#include "hep/dsp/partitioned_convolver.hpp"

#include "convolver_stage.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>

namespace hep::dsp {

namespace {

struct StageSpec {
    std::size_t blockSize;
    std::size_t begin; // first tap
    std::size_t end;   // one past the last tap this stage may cover
};

constexpr std::size_t kB = PartitionedConvolver::kHeadSize;
// begin == blockSize for the tick-sized stage (no slack), 2 * blockSize above.
constexpr std::array<StageSpec, 3> kStages{{
    {kB, kB, 2048},
    {1024, 2048, 16384},
    {8192, 16384, std::numeric_limits<std::size_t>::max()},
}};

std::size_t roundUp(std::size_t value, std::size_t multiple) { return (value + multiple - 1) / multiple * multiple; }

} // namespace

PartitionedConvolver::PartitionedConvolver() : history_(std::make_unique<detail::InputHistory>()) {}
PartitionedConvolver::~PartitionedConvolver() = default;
PartitionedConvolver::PartitionedConvolver(PartitionedConvolver&&) noexcept = default;
PartitionedConvolver& PartitionedConvolver::operator=(PartitionedConvolver&&) noexcept = default;

void PartitionedConvolver::prepare(const float* ir, std::size_t length, std::uint32_t maxBlockFrames) {
    if (length > 0 && ir == nullptr) throw std::invalid_argument("PartitionedConvolver: null impulse response");
    if (length > kMaxLength) throw std::invalid_argument("PartitionedConvolver: impulse response too long");
    if (maxBlockFrames == 0) throw std::invalid_argument("PartitionedConvolver: maxBlockFrames must be > 0");

    auto history = std::make_unique<detail::InputHistory>();
    std::vector<std::unique_ptr<detail::FftStage>> stages;
    const std::size_t headTaps = roundUp(std::max<std::size_t>(std::min(length, kB), 1), 4);
    std::vector<float> head(headTaps, 0.0f);
    for (std::size_t j = 0; j < std::min(length, kB); ++j) head[headTaps - 1 - j] = ir[j];

    std::size_t historyNeeded = headTaps + kB;
    for (std::size_t s = 0; s < kStages.size(); ++s) {
        const StageSpec& spec = kStages[s];
        if (length <= spec.begin) break;
        const std::size_t covered = std::min(length, spec.end) - spec.begin;
        const std::size_t ticksPerBlock = spec.blockSize / kB;
        const detail::FftStage::Layout layout{spec.blockSize, spec.begin,
                                              roundUp(covered, spec.blockSize) / spec.blockSize, kB,
                                              ticksPerBlock > 1 ? s - 1 : 0};
        stages.push_back(std::make_unique<detail::FftStage>(ir, length, layout));
        historyNeeded = std::max(historyNeeded, stages.back()->historyNeeded());
    }
    history->prepare(historyNeeded);

    history_ = std::move(history);
    stages_ = std::move(stages);
    headReversed_ = std::move(head);
    length_ = length;
    maxBlockFrames_ = maxBlockFrames;
    reset();
}

void PartitionedConvolver::reset() noexcept {
    if (!history_) return; // moved-from
    history_->reset();
    for (auto& stage : stages_) stage->reset();
    samples_ = 0;
    ticks_ = 0;
    tickFill_ = 0;
}

void PartitionedConvolver::process(const float* in, float* out, std::uint32_t frames) noexcept {
    if (!history_ || !history_->ready()) {
        std::fill(out, out + frames, 0.0f);
        return;
    }
    std::size_t done = 0;
    while (done < frames) {
        const std::size_t chunk = std::min<std::size_t>(frames - done, kB - tickFill_);
        processChunk(in + done, out + done, chunk);
        done += chunk;
    }
}

// Frames never cross a tick: push them all (so in and out may alias), then
// produce each output from the history as it stood at that sample.
void PartitionedConvolver::processChunk(const float* in, float* out, std::size_t frames) noexcept {
    for (std::size_t i = 0; i < frames; ++i) history_->push(in[i]);
    for (std::size_t i = 0; i < frames; ++i) {
        float y = headSample(frames - 1 - i);
        const std::uint64_t n = samples_ + i;
        for (const auto& stage : stages_) y += stage->output()[n % stage->blockSize()];
        out[i] = y;
    }
    samples_ += frames;
    tickFill_ += frames;
    if (tickFill_ == kB) {
        tickFill_ = 0;
        ++ticks_;
        for (auto& stage : stages_) stage->tick(ticks_, *history_);
    }
}

// Direct FIR over the head taps, four fixed partial sums (same order on every
// platform and for every block size).
float PartitionedConvolver::headSample(std::size_t back) const noexcept {
    const std::size_t taps = headReversed_.size();
    const float* x = history_->window(taps, back);
    const float* h = headReversed_.data();
    float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
    for (std::size_t j = 0; j < taps; j += 4) {
        a0 += h[j] * x[j];
        a1 += h[j + 1] * x[j + 1];
        a2 += h[j + 2] * x[j + 2];
        a3 += h[j + 3] * x[j + 3];
    }
    return (a0 + a1) + (a2 + a3);
}

} // namespace hep::dsp
