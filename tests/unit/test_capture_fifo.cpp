#include "hep/audio/capture_fifo.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <vector>

using namespace hep::audio;

namespace {

// Interleaved stereo float frames: L = n, R = -n.
std::vector<float> frames(int first, int count) {
    std::vector<float> out;
    for (int n = first; n < first + count; ++n) {
        out.push_back(static_cast<float>(n));
        out.push_back(static_cast<float>(-n));
    }
    return out;
}

struct Planar {
    std::array<std::vector<float>, 2> ch;
    std::array<float*, 2> ptrs{};
    explicit Planar(std::uint32_t n) {
        for (std::size_t c = 0; c < 2; ++c) {
            ch[c].assign(n, 99.0f);
            ptrs[c] = ch[c].data();
        }
    }
};

} // namespace

TEST(CaptureFifo, FramesComeOutInOrderAndDeinterleaved) {
    CaptureFifo fifo;
    fifo.prepare(2, 64);
    const auto in = frames(1, 10);
    EXPECT_EQ(fifo.push(SampleFormat::Float32, in.data(), 10), 0u);
    EXPECT_EQ(fifo.size(), 10u);
    Planar out(4);
    EXPECT_EQ(fifo.pop(out.ptrs.data(), 4), 0u);
    EXPECT_EQ(out.ch[0], (std::vector<float>{1, 2, 3, 4}));
    EXPECT_EQ(out.ch[1], (std::vector<float>{-1, -2, -3, -4}));
    EXPECT_EQ(fifo.size(), 6u);
}

TEST(CaptureFifo, WrapsAroundTheRing) {
    CaptureFifo fifo;
    fifo.prepare(2, 8);
    Planar out(6);
    for (int round = 0; round < 5; ++round) {
        const auto in = frames(round * 6, 6);
        ASSERT_EQ(fifo.push(SampleFormat::Float32, in.data(), 6), 0u);
        ASSERT_EQ(fifo.pop(out.ptrs.data(), 6), 0u);
        EXPECT_FLOAT_EQ(out.ch[0][0], static_cast<float>(round * 6));
        EXPECT_FLOAT_EQ(out.ch[0][5], static_cast<float>(round * 6 + 5));
        EXPECT_FLOAT_EQ(out.ch[1][5], -static_cast<float>(round * 6 + 5));
    }
}

TEST(CaptureFifo, MissingFramesAreSilenceAndCounted) {
    CaptureFifo fifo;
    fifo.prepare(2, 16);
    const auto in = frames(1, 3);
    fifo.push(SampleFormat::Float32, in.data(), 3);
    Planar out(5);
    EXPECT_EQ(fifo.pop(out.ptrs.data(), 5), 2u);
    EXPECT_EQ(out.ch[0], (std::vector<float>{1, 2, 3, 0, 0}));
    EXPECT_EQ(fifo.size(), 0u);
}

TEST(CaptureFifo, OverflowDropsTheOldestFrames) {
    CaptureFifo fifo;
    fifo.prepare(2, 4);
    const auto in = frames(1, 6);
    EXPECT_EQ(fifo.push(SampleFormat::Float32, in.data(), 6), 2u);
    Planar out(4);
    fifo.pop(out.ptrs.data(), 4);
    EXPECT_EQ(out.ch[0], (std::vector<float>{3, 4, 5, 6})) << "the newest frames are kept";
}

TEST(CaptureFifo, TrimKeepsTheNewestFrames) {
    CaptureFifo fifo;
    fifo.prepare(2, 32);
    const auto in = frames(1, 10);
    fifo.push(SampleFormat::Float32, in.data(), 10);
    EXPECT_EQ(fifo.trimTo(3), 7u);
    EXPECT_EQ(fifo.trimTo(5), 0u);
    Planar out(3);
    fifo.pop(out.ptrs.data(), 3);
    EXPECT_EQ(out.ch[0], (std::vector<float>{8, 9, 10}));
}

TEST(CaptureFifo, SilencePacketsAndIntegerFormats) {
    CaptureFifo fifo;
    fifo.prepare(2, 16);
    fifo.pushSilence(2);
    const std::array<std::int16_t, 4> s16{16384, -16384, 8192, -8192}; // two stereo frames
    fifo.push(SampleFormat::Int16, s16.data(), 2);
    Planar out(4);
    fifo.pop(out.ptrs.data(), 4);
    EXPECT_EQ(out.ch[0], (std::vector<float>{0, 0, 0.5f, 0.25f}));
    EXPECT_EQ(out.ch[1], (std::vector<float>{0, 0, -0.5f, -0.25f}));
}

TEST(CaptureFifo, ResetEmptiesIt) {
    CaptureFifo fifo;
    fifo.prepare(1, 8);
    const std::array<float, 3> mono{1, 2, 3};
    fifo.push(SampleFormat::Float32, mono.data(), 3);
    fifo.reset();
    EXPECT_EQ(fifo.size(), 0u);
}
