// The ALSA backend's duplex loop (backends/alsa/src/duplex.hpp), driven by a fake
// PCM: read a period, convert, run the engine, convert, write; recover from xruns;
// stop on a lost device. The real snd_pcm adapter is tested on the hardware.

#include "duplex.hpp"

#include <gtest/gtest.h>

#include <cerrno>
#include <cmath>
#include <cstring>
#include <deque>
#include <vector>

using namespace hep;
using namespace hep::alsa;

namespace {

// Interleaved int32 frames in memory; scripted errors.
class FakePcm final : public Pcm {
public:
    explicit FakePcm(std::uint32_t channels) : channels_(channels) {}
    std::deque<long> readErrors;  // returned by the next reads, before any data
    std::deque<long> writeErrors;
    std::vector<std::int32_t> source; // what capture delivers, looping
    std::vector<std::int32_t> written;
    int prepares = 0, starts = 0, drops = 0, links = 0;
    bool linkable = true;

    long read(void* buffer, std::uint32_t frames) noexcept override {
        if (!readErrors.empty()) {
            const long e = readErrors.front();
            readErrors.pop_front();
            return e;
        }
        auto* out = static_cast<std::int32_t*>(buffer);
        for (std::uint32_t i = 0; i < frames * channels_; ++i) out[i] = source.empty() ? 0 : source[cursor_++ % source.size()];
        return frames;
    }
    long write(const void* buffer, std::uint32_t frames) noexcept override {
        if (!writeErrors.empty()) {
            const long e = writeErrors.front();
            writeErrors.pop_front();
            return e;
        }
        const auto* in = static_cast<const std::int32_t*>(buffer);
        written.insert(written.end(), in, in + frames * channels_);
        return frames;
    }
    int prepare() noexcept override { ++prepares; return 0; }
    int start() noexcept override { ++starts; return 0; }
    int drop() noexcept override { ++drops; return 0; }
    int link(Pcm&) noexcept override {
        ++links;
        if (!linkable) return -EINVAL;
        if (linkedNow) return -EALREADY;
        linkedNow = true;
        return 0;
    }
    int unlink() noexcept override { ++unlinks; linkedNow = false; return 0; }
    int resume() noexcept override { ++resumes; return 0; }
    int unlinks = 0, resumes = 0;
    bool linkedNow = false;

private:
    std::uint32_t channels_;
    std::size_t cursor_ = 0;
};

// Copies input channel c to output channel c, then adds a marker on output 1.
class Through final : public audio::AudioCallback {
public:
    std::uint32_t calls = 0, lastIn = 0, lastOut = 0, lastFrames = 0;
    void process(const float* const* in, std::uint32_t nIn, float* const* out, std::uint32_t nOut,
                 std::uint32_t frames) noexcept override {
        ++calls;
        lastIn = nIn;
        lastOut = nOut;
        lastFrames = frames;
        for (std::uint32_t c = 0; c < nOut; ++c) {
            for (std::uint32_t i = 0; i < frames; ++i) out[c][i] = c < nIn ? in[c][i] : 0.0f;
        }
    }
};

PcmFormat format(std::uint32_t channels, std::uint32_t period = 32) {
    return {channels, audio::SampleFormat::Int32, period, 2};
}

} // namespace

TEST(AlsaDuplex, StartsWithSilenceQueuedAndLinkedStreams) {
    FakePcm cap(2), play(2);
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    EXPECT_EQ(cap.links, 1);
    EXPECT_EQ(play.starts, 1); // linked: starting one starts both
    EXPECT_EQ(cap.starts, 0);
    ASSERT_EQ(play.written.size(), 2u * 32u * 2u); // two periods of silence ahead of the first read
    for (auto v : play.written) EXPECT_EQ(v, 0);
}

TEST(AlsaDuplex, UnlinkableStreamsAreStartedOneByOne) {
    FakePcm cap(2), play(2);
    cap.linkable = false;
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    EXPECT_EQ(cap.starts, 1);
    EXPECT_EQ(play.starts, 1);
}

TEST(AlsaDuplex, APeriodGoesThroughTheEngineUnchanged) {
    FakePcm cap(2), play(2);
    cap.source = {1 << 30, -(1 << 29)}; // L = 0.5, R = -0.25
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    play.written.clear();
    ASSERT_TRUE(d.runPeriod());
    EXPECT_EQ(cb.calls, 1u);
    EXPECT_EQ(cb.lastIn, 2u);
    EXPECT_EQ(cb.lastOut, 2u);
    EXPECT_EQ(cb.lastFrames, 32u);
    ASSERT_EQ(play.written.size(), 64u);
    EXPECT_EQ(play.written[0], 1 << 30);
    EXPECT_EQ(play.written[1], -(1 << 29));
    EXPECT_EQ(d.status().callbacks, 1u);
}

TEST(AlsaDuplex, DifferentChannelCountsEachWay) {
    FakePcm cap(8), play(2);
    Through cb;
    Duplex d(&cap, format(8), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    ASSERT_TRUE(d.runPeriod());
    EXPECT_EQ(cb.lastIn, 8u);
    EXPECT_EQ(cb.lastOut, 2u);
}

TEST(AlsaDuplex, OutputOnlyRunsWithoutCapture) {
    FakePcm play(2);
    Through cb;
    Duplex d(nullptr, {}, play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    ASSERT_TRUE(d.runPeriod());
    EXPECT_EQ(cb.lastIn, 0u);
}

TEST(AlsaDuplex, AnXrunIsCountedAndRecovered) {
    FakePcm cap(2), play(2);
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    cap.readErrors.push_back(-EPIPE);
    EXPECT_TRUE(d.runPeriod()); // the period is lost, the stream goes on
    EXPECT_EQ(d.status().overloads, 1u);
    EXPECT_GE(play.prepares, 2); // prepared again after the xrun
    EXPECT_GE(play.starts, 2);
    play.written.clear();
    ASSERT_TRUE(d.runPeriod());
    EXPECT_FALSE(play.written.empty());
    EXPECT_TRUE(d.status().deviceAlive);
}

TEST(AlsaDuplex, APlaybackUnderrunIsRecoveredToo) {
    FakePcm cap(2), play(2);
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    play.writeErrors.push_back(-EPIPE);
    EXPECT_TRUE(d.runPeriod());
    EXPECT_EQ(d.status().overloads, 1u);
}

TEST(AlsaDuplex, ALostDeviceStopsTheLoop) {
    FakePcm cap(2), play(2);
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    cap.readErrors.push_back(-ENODEV);
    EXPECT_FALSE(d.runPeriod());
    EXPECT_FALSE(d.status().deviceAlive);
}

TEST(AlsaDuplex, AShortReadIsCompleted) {
    FakePcm cap(2), play(2);
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    cap.readErrors.push_back(-EAGAIN); // interrupted: tried again
    EXPECT_TRUE(d.runPeriod());
    EXPECT_EQ(cb.calls, 1u);
    EXPECT_EQ(d.status().overloads, 0u);
}

TEST(AlsaDuplex, RefusesFormatsItCannotRun) {
    FakePcm cap(2), play(2);
    Through cb;
    Duplex zero(&cap, format(2, 0), play, format(2), cb);
    EXPECT_NE(zero.start(), "");
    Duplex mismatch(&cap, format(2, 32), play, format(2, 64), cb);
    EXPECT_NE(mismatch.start(), "");
    Duplex none(&cap, format(2), play, format(0), cb);
    EXPECT_NE(none.start(), "");
}

TEST(AlsaDuplex, StopDropsBothStreams) {
    FakePcm cap(2), play(2);
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    d.stop();
    EXPECT_EQ(cap.drops, 1);
    EXPECT_EQ(play.drops, 1);
}

TEST(AlsaDuplex, AStoppedStreamStartsAgain) {
    FakePcm cap(2), play(2);
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    d.stop();
    EXPECT_EQ(cap.unlinks, 1);
    ASSERT_EQ(d.start(), "");
    EXPECT_EQ(play.starts, 2);
    EXPECT_EQ(cap.starts, 0); // linked again, not started on its own
    EXPECT_TRUE(d.runPeriod());
}

TEST(AlsaDuplex, AStreamThatDiedCanBeStartedAgain) {
    FakePcm cap(2), play(2);
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    cap.readErrors.push_back(-ENODEV);
    EXPECT_FALSE(d.runPeriod());
    d.stop();
    ASSERT_EQ(d.start(), "");
    EXPECT_TRUE(d.runPeriod());
    EXPECT_TRUE(d.status().deviceAlive);
}

TEST(AlsaDuplex, EndlessXrunsEndTheStream) {
    FakePcm cap(2), play(2);
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    for (std::uint32_t i = 0; i < kMaxRecoveriesInARow + 5; ++i) cap.readErrors.push_back(-EPIPE);
    std::uint32_t periods = 0;
    while (d.runPeriod() && periods < 1000) ++periods;
    EXPECT_LE(periods, kMaxRecoveriesInARow);
    EXPECT_FALSE(d.status().deviceAlive);
}

TEST(AlsaDuplex, XrunsWithGoodPeriodsInBetweenGoOn) {
    FakePcm cap(2), play(2);
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    for (std::uint32_t i = 0; i < kMaxRecoveriesInARow * 2; ++i) {
        cap.readErrors.push_back(-EPIPE);
        ASSERT_TRUE(d.runPeriod());
        ASSERT_TRUE(d.runPeriod());
    }
    EXPECT_TRUE(d.status().deviceAlive);
}

TEST(AlsaDuplex, InterruptionsAreRetriedWithoutLimit) {
    FakePcm cap(2), play(2);
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    for (int i = 0; i < 500; ++i) cap.readErrors.push_back(-EINTR);
    EXPECT_TRUE(d.runPeriod());
    EXPECT_EQ(cb.calls, 1u);
}

#if defined(ESTRPIPE)
TEST(AlsaDuplex, ASuspendedDeviceIsResumed) {
    FakePcm cap(2), play(2);
    Through cb;
    Duplex d(&cap, format(2), play, format(2), cb);
    ASSERT_EQ(d.start(), "");
    cap.readErrors.push_back(-ESTRPIPE);
    EXPECT_TRUE(d.runPeriod());
    EXPECT_EQ(cap.resumes + play.resumes, 1);
}
#endif
