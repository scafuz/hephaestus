#include "alloc_guard.hpp"

#include "hep/dsp/partitioned_convolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

using hep::dsp::PartitionedConvolver;

namespace {

std::vector<float> noise(std::size_t n, std::uint32_t seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    std::vector<float> v(n);
    for (auto& x : v) x = dist(rng);
    return v;
}

// Direct time-domain convolution at one output index, in double.
double directAt(const std::vector<float>& ir, const std::vector<float>& x, std::size_t n) {
    double acc = 0.0;
    const std::size_t taps = std::min(ir.size(), n + 1);
    for (std::size_t j = 0; j < taps; ++j) acc += static_cast<double>(ir[j]) * static_cast<double>(x[n - j]);
    return acc;
}

// Runs `input` through a prepared convolver, block sizes from `nextBlock`.
template <typename NextBlock>
std::vector<float> run(PartitionedConvolver& conv, const std::vector<float>& input, NextBlock nextBlock) {
    std::vector<float> out(input.size());
    std::size_t pos = 0;
    while (pos < input.size()) {
        const auto frames = static_cast<std::uint32_t>(std::min<std::size_t>(nextBlock(), input.size() - pos));
        conv.process(input.data() + pos, out.data() + pos, frames);
        pos += frames;
    }
    return out;
}

std::vector<float> runFixed(const std::vector<float>& ir, const std::vector<float>& input, std::uint32_t block) {
    PartitionedConvolver conv;
    conv.prepare(ir.data(), ir.size(), block);
    return run(conv, input, [block] { return block; });
}

class ConvolverEquivalence : public ::testing::TestWithParam<std::size_t> {};

} // namespace

// Max abs error relative to the signal's peak <= 1e-5, for lengths around
// every stage boundary up to 2 s at 48 kHz. Long IRs are checked on a
// subset of output indices (every 29th plus the first 4096) to keep the
// double-precision reference affordable.
TEST_P(ConvolverEquivalence, MatchesDirectConvolution) {
    const std::size_t length = GetParam();
    const std::vector<float> ir = noise(length, 11);
    const std::vector<float> input = noise(length + 20000, 12);
    const std::vector<float> out = runFixed(ir, input, 256);
    const bool dense = length <= 4096;
    double maxErr = 0.0, peak = 0.0;
    for (std::size_t n = 0; n < input.size(); ++n) {
        if (!dense && n >= 4096 && n % 29 != 0) continue;
        const double ref = directAt(ir, input, n);
        peak = std::max(peak, std::fabs(ref));
        maxErr = std::max(maxErr, std::fabs(ref - static_cast<double>(out[n])));
    }
    ASSERT_GT(peak, 0.0);
    EXPECT_LE(maxErr / peak, 1e-5) << "length " << length << " maxErr " << maxErr << " peak " << peak;
}

INSTANTIATE_TEST_SUITE_P(Lengths, ConvolverEquivalence,
                         ::testing::Values(1, 63, 64, 65, 1000, 2047, 2048, 2049, 4096, 16385, 48000, 96000));

TEST(PartitionedConvolver, OutputIsBitIdenticalForAnyBlockSizes) {
    const std::vector<float> ir = noise(96000, 21);
    const std::vector<float> input = noise(48000 * 3, 22);
    const std::vector<float> fixed = runFixed(ir, input, 64);
    constexpr std::uint32_t kMaxBlock = 1024;
    PartitionedConvolver conv;
    conv.prepare(ir.data(), ir.size(), kMaxBlock);
    std::mt19937 rng(23);
    std::uniform_int_distribution<std::uint32_t> sizes(1, kMaxBlock);
    const std::vector<float> random = run(conv, input, [&] { return sizes(rng); });
    ASSERT_EQ(fixed.size(), random.size());
    for (std::size_t n = 0; n < fixed.size(); ++n) ASSERT_EQ(fixed[n], random[n]) << "sample " << n;
}

TEST(PartitionedConvolver, OddBlockSizesMatchToo) {
    const std::vector<float> ir = noise(5000, 31);
    const std::vector<float> input = noise(20000, 32);
    const std::vector<float> a = runFixed(ir, input, 1);
    const std::vector<float> b = runFixed(ir, input, 97);
    const std::vector<float> c = runFixed(ir, input, 1023);
    EXPECT_EQ(a, b);
    EXPECT_EQ(a, c);
}

TEST(PartitionedConvolver, UnitImpulseIsTransparentWithZeroLatency) {
    const std::vector<float> ir{1.0f};
    const std::vector<float> input = noise(5000, 41);
    EXPECT_EQ(runFixed(ir, input, 128), input);
    EXPECT_EQ(PartitionedConvolver::latency(), 0u);
}

TEST(PartitionedConvolver, DelayedImpulseDelaysTheInput) {
    const std::vector<float> input = noise(60000, 42);
    for (const std::size_t k : {std::size_t{1}, std::size_t{63}, std::size_t{64}, std::size_t{100}, std::size_t{2047},
                                std::size_t{2048}, std::size_t{5000}, std::size_t{16384}, std::size_t{30001}}) {
        std::vector<float> ir(k + 1, 0.0f);
        ir[k] = 1.0f;
        const std::vector<float> out = runFixed(ir, input, 100);
        float maxErr = 0.0f;
        for (std::size_t n = 0; n < input.size(); ++n) {
            const float expected = n >= k ? input[n - k] : 0.0f;
            maxErr = std::max(maxErr, std::fabs(out[n] - expected));
        }
        EXPECT_LE(maxErr, 1e-5f) << "delay " << k;
    }
}

TEST(PartitionedConvolver, ResetClearsTheTail) {
    const std::vector<float> ir = noise(30000, 51);
    PartitionedConvolver conv;
    conv.prepare(ir.data(), ir.size(), 512);
    const std::vector<float> input = noise(10000, 52);
    run(conv, input, [] { return 512u; });
    conv.reset();
    const std::vector<float> silence(40000, 0.0f);
    const std::vector<float> out = run(conv, silence, [] { return 512u; });
    for (std::size_t n = 0; n < out.size(); ++n) ASSERT_EQ(out[n], 0.0f) << "sample " << n;
}

TEST(PartitionedConvolver, SilenceAfterTheImpulseLength) {
    const std::size_t length = 20000;
    const std::size_t burst = 3000;
    const std::vector<float> ir = noise(length, 61);
    std::vector<float> input = noise(burst, 62);
    input.resize(burst + length + 4 * 8192, 0.0f);
    const std::vector<float> out = runFixed(ir, input, 64);
    float peak = 0.0f;
    for (std::size_t n = 0; n < burst; ++n) peak = std::max(peak, std::fabs(out[n]));
    for (std::size_t n = burst + length - 1; n < out.size(); ++n)
        ASSERT_LE(std::fabs(out[n]), 1e-6f * peak) << "sample " << n;
    // Once every partition's input window is silent the output is exactly zero.
    for (std::size_t n = burst + length + 3 * 8192; n < out.size(); ++n) ASSERT_EQ(out[n], 0.0f) << "sample " << n;
}

TEST(PartitionedConvolver, EmptyAndUnpreparedGiveSilence) {
    const std::vector<float> input = noise(300, 71);
    std::vector<float> out(input.size(), 1.0f);
    PartitionedConvolver conv;
    conv.process(input.data(), out.data(), static_cast<std::uint32_t>(input.size()));
    for (const float y : out) EXPECT_EQ(y, 0.0f);
    conv.prepare(nullptr, 0, 64);
    std::fill(out.begin(), out.end(), 1.0f);
    conv.process(input.data(), out.data(), static_cast<std::uint32_t>(input.size()));
    for (const float y : out) EXPECT_EQ(y, 0.0f);
    EXPECT_EQ(conv.length(), 0u);
}

TEST(PartitionedConvolver, InPlaceProcessingMatches) {
    const std::vector<float> ir = noise(3000, 81);
    const std::vector<float> input = noise(8000, 82);
    const std::vector<float> expected = runFixed(ir, input, 200);
    PartitionedConvolver conv;
    conv.prepare(ir.data(), ir.size(), 200);
    std::vector<float> buffer = input;
    for (std::size_t pos = 0; pos < buffer.size(); pos += 200)
        conv.process(buffer.data() + pos, buffer.data() + pos, 200);
    EXPECT_EQ(buffer, expected);
}

TEST(PartitionedConvolver, RejectsInvalidPreparation) {
    PartitionedConvolver conv;
    EXPECT_THROW(conv.prepare(nullptr, 10, 64), std::invalid_argument);
    const std::vector<float> tooLong(PartitionedConvolver::kMaxLength + 1, 0.0f);
    EXPECT_THROW(conv.prepare(tooLong.data(), tooLong.size(), 64), std::invalid_argument);
    const std::vector<float> ir{1.0f};
    EXPECT_THROW(conv.prepare(ir.data(), ir.size(), 0), std::invalid_argument);
}

TEST(PartitionedConvolver, AcceptsTheMaximumLength) {
    const std::vector<float> ir = noise(PartitionedConvolver::kMaxLength, 91);
    PartitionedConvolver conv;
    conv.prepare(ir.data(), ir.size(), 64);
    EXPECT_EQ(conv.length(), PartitionedConvolver::kMaxLength);
    const std::vector<float> input = noise(4096, 92);
    std::vector<float> out(input.size());
    conv.process(input.data(), out.data(), static_cast<std::uint32_t>(input.size()));
    for (std::size_t n = 0; n < out.size(); n += 97)
        EXPECT_NEAR(out[n], directAt(ir, input, n), 1e-5 * 400.0) << "sample " << n;
}

TEST(PartitionedConvolver, ProcessDoesNotAllocate) {
    const std::vector<float> ir = noise(96000, 101);
    PartitionedConvolver conv;
    conv.prepare(ir.data(), ir.size(), 512);
    const std::vector<float> input = noise(48000, 102);
    std::vector<float> out(input.size());
    hep::test::AllocationGuard guard;
    for (std::size_t pos = 0; pos + 333 <= input.size(); pos += 333)
        conv.process(input.data() + pos, out.data() + pos, 333);
    conv.reset();
    EXPECT_EQ(guard.count(), 0u);
}

// Cost report (print only, never asserted): µs per 64-frame block, mean and
// worst call, for 200 ms / 500 ms / 2 s IRs at 48 kHz and the 2 s maximum at
// 192 kHz.
TEST(PartitionedConvolverBench, MicrosecondsPer64FrameBlock) {
    constexpr std::uint32_t kBlock = 64;
    struct Case {
        double seconds;
        double rate;
    };
    for (const Case c : {Case{0.2, 48000.0}, Case{0.5, 48000.0}, Case{2.0, 48000.0}, Case{2.0, 192000.0}}) {
        const std::vector<float> input = noise(static_cast<std::size_t>(c.rate * 3), 111);
        const std::vector<float> ir = noise(static_cast<std::size_t>(c.seconds * c.rate), 112);
        std::vector<float> out(kBlock);
        PartitionedConvolver conv;
        conv.prepare(ir.data(), ir.size(), kBlock);
        double total = 0.0, worst = 0.0;
        std::size_t calls = 0;
        for (std::size_t pos = 0; pos + kBlock <= input.size(); pos += kBlock, ++calls) {
            const auto t0 = std::chrono::steady_clock::now();
            conv.process(input.data() + pos, out.data(), kBlock);
            const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
            total += us;
            worst = std::max(worst, us);
        }
        std::printf("[ bench    ] IR %.1f s @ %.0f kHz: %.2f us mean, %.2f us worst per 64-frame block (budget %.0f us)\n",
                    c.seconds, c.rate / 1000.0, total / static_cast<double>(calls), worst, 1e6 * kBlock / c.rate);
    }
}
