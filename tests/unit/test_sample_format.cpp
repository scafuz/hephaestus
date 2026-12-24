#include "hep/audio/sample_format.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

using namespace hep::audio;

namespace {

template <typename T> std::vector<std::uint8_t> bytesOf(std::initializer_list<T> values) {
    std::vector<std::uint8_t> out(values.size() * sizeof(T));
    std::size_t i = 0;
    for (T v : values) std::memcpy(out.data() + (i++ * sizeof(T)), &v, sizeof(T));
    return out;
}

std::vector<std::uint8_t> int24(std::initializer_list<std::int32_t> values) {
    std::vector<std::uint8_t> out;
    for (std::int32_t v : values) {
        const auto u = static_cast<std::uint32_t>(v);
        out.push_back(static_cast<std::uint8_t>(u & 0xFF));
        out.push_back(static_cast<std::uint8_t>((u >> 8) & 0xFF));
        out.push_back(static_cast<std::uint8_t>((u >> 16) & 0xFF));
    }
    return out;
}

} // namespace

TEST(SampleFormat, BytesPerSample) {
    EXPECT_EQ(bytesPerSample(SampleFormat::Int16), 2u);
    EXPECT_EQ(bytesPerSample(SampleFormat::Int24), 3u);
    EXPECT_EQ(bytesPerSample(SampleFormat::Int32), 4u);
    EXPECT_EQ(bytesPerSample(SampleFormat::Int24In32), 4u);
    EXPECT_EQ(bytesPerSample(SampleFormat::Float32), 4u);
}

TEST(SampleFormat, IntegersBecomeFloatsInMinusOneToOne) {
    std::array<float, 3> out{};
    const auto i16 = bytesOf<std::int16_t>({0, 16384, -32768});
    toFloat(SampleFormat::Int16, i16.data(), 1, out.data(), 3);
    EXPECT_FLOAT_EQ(out[0], 0.0f);
    EXPECT_FLOAT_EQ(out[1], 0.5f);
    EXPECT_FLOAT_EQ(out[2], -1.0f);

    const auto i24 = int24({4194304, -8388608, 8388607});
    toFloat(SampleFormat::Int24, i24.data(), 1, out.data(), 3);
    EXPECT_FLOAT_EQ(out[0], 0.5f);
    EXPECT_FLOAT_EQ(out[1], -1.0f);
    EXPECT_NEAR(out[2], 1.0f, 1e-6f);

    const auto i32 = bytesOf<std::int32_t>({1073741824, INT32_MIN, 0});
    toFloat(SampleFormat::Int32, i32.data(), 1, out.data(), 3);
    EXPECT_FLOAT_EQ(out[0], 0.5f);
    EXPECT_FLOAT_EQ(out[1], -1.0f);
    EXPECT_FLOAT_EQ(out[2], 0.0f);

    // 24 significant bits in the low part of a 32-bit word (ASIOSTInt32LSB24).
    const auto low24 = bytesOf<std::int32_t>({4194304, -8388608, 0});
    toFloat(SampleFormat::Int24In32, low24.data(), 1, out.data(), 3);
    EXPECT_FLOAT_EQ(out[0], 0.5f);
    EXPECT_FLOAT_EQ(out[1], -1.0f);
}

TEST(SampleFormat, InterleavedChannelIsPickedByStride) {
    // Two interleaved channels: L = 0.25, R = -0.5 as floats.
    const auto lr = bytesOf<float>({0.25f, -0.5f, 0.25f, -0.5f});
    std::array<float, 2> right{};
    toFloat(SampleFormat::Float32, lr.data() + sizeof(float), 2, right.data(), 2);
    EXPECT_FLOAT_EQ(right[0], -0.5f);
    EXPECT_FLOAT_EQ(right[1], -0.5f);
}

TEST(SampleFormat, FloatsBecomeIntegersRoundedAndClamped) {
    const std::array<float, 4> in{0.5f, -1.0f, 1.5f, -2.0f};
    std::vector<std::uint8_t> out(4 * 4);

    fromFloat(in.data(), 4, SampleFormat::Int16, out.data(), 1);
    std::array<std::int16_t, 4> s16{};
    std::memcpy(s16.data(), out.data(), 8);
    EXPECT_EQ(s16[0], 16384);
    EXPECT_EQ(s16[1], -32768);
    EXPECT_EQ(s16[2], 32767) << "clipped, never wrapped";
    EXPECT_EQ(s16[3], -32768);

    fromFloat(in.data(), 4, SampleFormat::Int24, out.data(), 1);
    const auto i24 = int24({4194304, -8388608, 8388607, -8388608});
    EXPECT_TRUE(std::equal(i24.begin(), i24.end(), out.begin()));

    fromFloat(in.data(), 4, SampleFormat::Int32, out.data(), 1);
    std::array<std::int32_t, 4> s32{};
    std::memcpy(s32.data(), out.data(), 16);
    EXPECT_EQ(s32[0], 1073741824);
    EXPECT_EQ(s32[1], INT32_MIN);
    EXPECT_EQ(s32[2], INT32_MAX);
    EXPECT_EQ(s32[3], INT32_MIN);

    fromFloat(in.data(), 4, SampleFormat::Int24In32, out.data(), 1);
    std::memcpy(s32.data(), out.data(), 16);
    EXPECT_EQ(s32[0], 4194304);
    EXPECT_EQ(s32[2], 8388607);
    EXPECT_EQ(s32[3], -8388608);
}

TEST(SampleFormat, FloatOutputIsClampedToo) {
    const std::array<float, 2> in{1.5f, -0.25f};
    std::array<float, 2> out{};
    fromFloat(in.data(), 2, SampleFormat::Float32, out.data(), 1);
    EXPECT_FLOAT_EQ(out[0], 1.0f);
    EXPECT_FLOAT_EQ(out[1], -0.25f);
}

TEST(SampleFormat, InterleavedOutputLeavesTheOtherChannelAlone) {
    const std::array<float, 2> left{0.5f, 0.5f};
    std::vector<std::uint8_t> frames(2 * 2 * sizeof(std::int16_t), 0xAB);
    fromFloat(left.data(), 2, SampleFormat::Int16, frames.data(), 2);
    std::array<std::int16_t, 4> s{};
    std::memcpy(s.data(), frames.data(), frames.size());
    EXPECT_EQ(s[0], 16384);
    EXPECT_EQ(s[2], 16384);
    EXPECT_EQ(static_cast<std::uint16_t>(s[1]), 0xABAB);
}

TEST(SampleFormat, RoundTripIsExactForEveryInt16Value) {
    std::vector<std::int16_t> all;
    for (int v = -32768; v <= 32767; ++v) all.push_back(static_cast<std::int16_t>(v));
    std::vector<float> f(all.size());
    toFloat(SampleFormat::Int16, all.data(), 1, f.data(), static_cast<std::uint32_t>(all.size()));
    std::vector<std::int16_t> back(all.size());
    fromFloat(f.data(), static_cast<std::uint32_t>(f.size()), SampleFormat::Int16, back.data(), 1);
    EXPECT_EQ(all, back);
}
