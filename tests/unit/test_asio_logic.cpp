#include "asio_logic.hpp"

#include <gtest/gtest.h>

using namespace hep::asio;
using hep::audio::SampleFormat;

TEST(AsioLogic, TheRequestedSizeWhenTheDriverTakesIt) {
    const BufferSizes linear{32, 2048, 256, 32};
    EXPECT_EQ(chooseBufferSize(linear, 128), 128u);
    EXPECT_EQ(chooseBufferSize(linear, 32), 32u);
}

TEST(AsioLogic, LinearGranularityRoundsToTheNearestStep) {
    const BufferSizes linear{64, 1024, 256, 64};
    EXPECT_EQ(chooseBufferSize(linear, 100), 128u);
    EXPECT_EQ(chooseBufferSize(linear, 90), 64u);
    EXPECT_EQ(chooseBufferSize(linear, 16), 64u) << "clamped to the minimum";
    EXPECT_EQ(chooseBufferSize(linear, 5000), 1024u) << "clamped to the maximum";
}

TEST(AsioLogic, PowerOfTwoGranularity) {
    const BufferSizes pow2{32, 1024, 256, -1};
    EXPECT_EQ(chooseBufferSize(pow2, 100), 128u);
    EXPECT_EQ(chooseBufferSize(pow2, 64), 64u);
    EXPECT_EQ(chooseBufferSize(pow2, 2), 32u);
    EXPECT_EQ(chooseBufferSize(pow2, 4096), 1024u);
}

TEST(AsioLogic, FixedSizeDrivers) {
    EXPECT_EQ(chooseBufferSize({256, 256, 256, 0}, 64), 256u);
    EXPECT_EQ(chooseBufferSize({128, 2048, 512, 0}, 64), 512u) << "granularity 0: only the preferred size";
}

TEST(AsioLogic, ZeroMeansThePreferredSize) { EXPECT_EQ(chooseBufferSize({32, 2048, 192, 32}, 0), 192u); }

TEST(AsioLogic, SampleTypesOnWindows) {
    EXPECT_EQ(sampleFormat(16), SampleFormat::Int16);
    EXPECT_EQ(sampleFormat(17), SampleFormat::Int24);
    EXPECT_EQ(sampleFormat(18), SampleFormat::Int32);
    EXPECT_EQ(sampleFormat(19), SampleFormat::Float32);
    EXPECT_EQ(sampleFormat(27), SampleFormat::Int24In32);
    EXPECT_FALSE(sampleFormat(20).has_value()) << "64-bit float";
    EXPECT_FALSE(sampleFormat(2).has_value()) << "big-endian";
}

TEST(AsioLogic, DeviceIdsCarryTheDriverName) {
    EXPECT_EQ(deviceUid("Focusrite USB ASIO"), "asio:Focusrite USB ASIO");
    EXPECT_EQ(driverNameOf("asio:Focusrite USB ASIO"), "Focusrite USB ASIO");
    EXPECT_FALSE(driverNameOf("{0.0.0.00000000}.{guid}").has_value());
    EXPECT_FALSE(driverNameOf("asio:").has_value());
}
