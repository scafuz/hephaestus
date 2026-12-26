#include "hep/control/audio_memory.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

using namespace hep::control;
namespace fs = std::filesystem;

namespace {

struct AudioMemoryTest : ::testing::Test {
    fs::path file = fs::path(HEP_TEST_TMP_DIR) / "audio-memory.json";
    void SetUp() override { fs::remove(file); }
    void TearDown() override { fs::remove(file); }
    void write(const std::string& text) const { std::ofstream(file, std::ios::binary) << text; }
};

} // namespace

TEST_F(AudioMemoryTest, NothingIsRememberedAtFirst) {
    const AudioMemory memory(file);
    EXPECT_FALSE(memory.last().has_value());
    EXPECT_FALSE(memory.forDevice("dev.a").has_value());
}

TEST_F(AudioMemoryTest, TheLastSetupSurvivesARestart) {
    {
        AudioMemory memory(file);
        ASSERT_TRUE(memory.remember({"dev.a", "dev.in", 96000.0, 128}));
    }
    const AudioMemory again(file);
    ASSERT_TRUE(again.last().has_value());
    EXPECT_EQ(again.last()->device, "dev.a");
    EXPECT_EQ(again.last()->inputDevice, "dev.in");
    EXPECT_DOUBLE_EQ(again.last()->sampleRate, 96000.0);
    EXPECT_EQ(again.last()->bufferFrames, 128u);
}

TEST_F(AudioMemoryTest, EachDeviceKeepsItsOwnSetup) {
    AudioMemory memory(file);
    ASSERT_TRUE(memory.remember({"dev.a", "", 44100.0, 64}));
    ASSERT_TRUE(memory.remember({"dev.b", "", 48000.0, 256}));
    EXPECT_EQ(memory.last()->device, "dev.b");
    ASSERT_TRUE(memory.forDevice("dev.a").has_value());
    EXPECT_DOUBLE_EQ(memory.forDevice("dev.a")->sampleRate, 44100.0);
    EXPECT_EQ(memory.forDevice("dev.a")->bufferFrames, 64u);
    ASSERT_TRUE(memory.remember({"dev.a", "", 48000.0, 32}));
    EXPECT_EQ(AudioMemory(file).forDevice("dev.a")->bufferFrames, 32u);
}

TEST_F(AudioMemoryTest, ABrokenOrHostileFileIsIgnored) {
    write("{not json");
    EXPECT_FALSE(AudioMemory(file).last().has_value());
    write(R"({"version":1,"devices":[{"device":"x","sampleRate":-5,"bufferFrames":99999999}]})");
    EXPECT_FALSE(AudioMemory(file).last().has_value());
    write(R"({"version":1,"devices":[{"device":"x","sampleRate":"fast"},{"device":7}]})");
    EXPECT_FALSE(AudioMemory(file).last().has_value());
    write(R"({"version":1,"devices":[{"device":"ok","sampleRate":48000,"bufferFrames":64},{"device":"bad"}]})");
    EXPECT_EQ(AudioMemory(file).last()->device, "ok");
}

TEST_F(AudioMemoryTest, AnInvalidChoiceIsNotStored) {
    AudioMemory memory(file);
    EXPECT_FALSE(memory.remember({"", "", 48000.0, 64}));
    EXPECT_FALSE(memory.remember({"dev.a", "", -1.0, 64}));
    EXPECT_FALSE(memory.last().has_value());
}

TEST_F(AudioMemoryTest, OnlyTheMostRecentDevicesAreKept) {
    AudioMemory memory(file);
    ASSERT_TRUE(memory.remember({"zz.first", "", 48000.0, 64}));
    for (int i = 0; i < 40; ++i) ASSERT_TRUE(memory.remember({"dev." + std::to_string(i), "", 48000.0, 64}));
    ASSERT_TRUE(memory.remember({"dev.12", "", 48000.0, 64})); // used again: becomes the most recent
    const AudioMemory again(file);
    EXPECT_FALSE(again.forDevice("zz.first").has_value());
    EXPECT_FALSE(again.forDevice("dev.0").has_value());
    EXPECT_TRUE(again.forDevice("dev.39").has_value());
    EXPECT_TRUE(again.forDevice("dev.12").has_value());
    EXPECT_EQ(again.last()->device, "dev.12");
}

TEST_F(AudioMemoryTest, WithoutAFileNothingIsSavedButTheChoiceIsKept) {
    AudioMemory memory{fs::path()};
    EXPECT_TRUE(memory.remember({"dev.a", "", 48000.0, 64}));
    EXPECT_EQ(memory.last()->device, "dev.a");
}
