#include "hep/offline/pcm.hpp"
#include "hep/offline/renderer.hpp"
#include "hep/offline/wav_io.hpp"

#include <gtest/gtest.h>

#include <array>
#include <random>
#include <stdexcept>
#include <string>

using namespace hep;
using namespace hep::offline;

namespace {

std::string tmpPath(const std::string& name) { return std::string(HEP_TEST_TMP_DIR) + "/" + name; }

AudioFile pcm24Noise(std::uint32_t channels, std::uint32_t frames) {
    AudioFile a;
    a.sampleRate = 48000;
    a.channels.assign(channels, std::vector<float>(frames));
    std::mt19937 rng(42);
    std::uniform_int_distribution<std::int32_t> dist(-8388608, 8388607);
    for (auto& c : a.channels)
        for (float& v : c) v = pcm24ToFloat(dist(rng));
    return a;
}

} // namespace

TEST(Pcm, SaturatesInsteadOfWrapping) {
    EXPECT_EQ(floatToPcm24(1.0f), 8388607);
    EXPECT_EQ(floatToPcm24(2.0f), 8388607);
    EXPECT_EQ(floatToPcm24(-1.0f), -8388608);
    EXPECT_EQ(floatToPcm24(-5.0f), -8388608);
    EXPECT_EQ(floatToPcm24(0.0f), 0);
    EXPECT_EQ(floatToPcm24(std::numeric_limits<float>::quiet_NaN()), 0);
    EXPECT_EQ(floatToPcm16(1.5f), 32767);
    EXPECT_EQ(floatToPcm16(-1.5f), -32768);
}

TEST(Pcm, Int24RoundTripIsExact) {
    for (std::int32_t v : {-8388608, -1, 0, 1, 12345, 8388607}) {
        EXPECT_EQ(floatToPcm24(pcm24ToFloat(v)), v);
    }
}

TEST(WavIo, Pcm24FileRoundTripIsBitExact) {
    const AudioFile a = pcm24Noise(8, 4800);
    const std::string path = tmpPath("roundtrip24.wav");
    writeWav(path, a, SampleFormat::Pcm24);
    const AudioFile b = readWav(path);
    EXPECT_EQ(b.sampleRate, 48000u);
    ASSERT_EQ(b.numChannels(), 8u);
    EXPECT_EQ(b.channels, a.channels);
}

TEST(WavIo, Float32FileRoundTripIsBitExact) {
    AudioFile a = pcm24Noise(2, 1000);
    a.channels[0][5] = 1.75f; // float keeps over-range values
    const std::string path = tmpPath("roundtrip32f.wav");
    writeWav(path, a, SampleFormat::Float32);
    EXPECT_EQ(readWav(path).channels, a.channels);
}

TEST(WavIo, ErrorsAreReported) {
    EXPECT_THROW(readWav(tmpPath("does-not-exist.wav")), std::runtime_error);
    AudioFile ragged;
    ragged.sampleRate = 48000;
    ragged.channels = {std::vector<float>(10), std::vector<float>(9)};
    EXPECT_THROW(writeWav(tmpPath("ragged.wav"), ragged, SampleFormat::Float32), std::runtime_error);
}

TEST(Renderer, PassthroughFileToFileIsBitExact) {
    GraphDesc g;
    g.numInputs = 8;
    g.numOutputs = 8;
    for (std::uint32_t c = 0; c < 8; ++c) g.connections.push_back({Endpoint::graphInput(c), Endpoint::graphOutput(c)});
    auto compiled = compileGraph(g, NodeRegistry::withBuiltins(), {48000.0, 32});
    ASSERT_TRUE(compiled.ok());
    Engine engine;
    engine.publish(std::move(compiled.graph));

    const AudioFile input = pcm24Noise(8, 4800);
    const std::array<std::uint32_t, 3> pattern{32, 7, 100};
    const AudioFile out = render(engine, input, {pattern, 8, 0});
    const std::string path = tmpPath("render24.wav");
    writeWav(path, out, SampleFormat::Pcm24);
    EXPECT_EQ(readWav(path).channels, input.channels);
}

TEST(Renderer, AppendsTailAndValidatesOptions) {
    Engine engine;
    const AudioFile input = pcm24Noise(1, 100);
    const std::array<std::uint32_t, 1> block{32};
    EXPECT_EQ(render(engine, input, {block, 2, 50}).numFrames(), 150u);
    EXPECT_THROW(render(engine, input, {{}, 2, 0}), std::invalid_argument);
    const std::array<std::uint32_t, 1> zero{0};
    EXPECT_THROW(render(engine, input, {zero, 2, 0}), std::invalid_argument);
}
