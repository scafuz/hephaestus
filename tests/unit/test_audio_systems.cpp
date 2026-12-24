#include "hep/audio/audio_system.hpp"
#include "hep/audio_systems/audio_systems.hpp"

#include <gtest/gtest.h>

#include <string>

using namespace hep;

TEST(AudioSystems, ThePlatformBackendsAreListed) {
    const auto systems = audio_systems::create();
#if defined(__APPLE__)
    ASSERT_EQ(systems.size(), 1u);
    EXPECT_EQ(systems[0]->driver(), "coreaudio");
    EXPECT_EQ(systems[0]->name(), "CoreAudio");
    EXPECT_TRUE(systems[0]->canPairDevices()) << "CoreAudio joins two devices in a private aggregate";
#elif defined(_WIN32)
    ASSERT_GE(systems.size(), 1u);
    EXPECT_EQ(systems.back()->driver(), "wasapi");
    EXPECT_TRUE(systems.back()->canPairDevices()) << "a USB interface is a capture and a render endpoint";
#else
    for (const auto& s : systems) EXPECT_FALSE(s->driver().empty());
#endif
}

TEST(AudioSystems, EveryDeviceSaysWhichDriverItComesFrom) {
    for (const auto& system : audio_systems::create()) {
        for (const auto& d : system->enumerateDevices()) {
            EXPECT_EQ(d.driver, system->driver()) << d.name;
            EXPECT_FALSE(d.uid.empty()) << d.name;
        }
    }
}

TEST(AudioSystems, FindsASystemByDriver) {
    const auto systems = audio_systems::create();
    EXPECT_EQ(audio_systems::find(systems, "no-such-driver"), nullptr);
    if (!systems.empty()) {
        EXPECT_EQ(audio_systems::find(systems, systems[0]->driver()), systems[0].get());
        EXPECT_EQ(audio_systems::find(systems, ""), systems[0].get()) << "empty: the platform's first backend";
    }
}

TEST(AudioStatus, AFailedStreamSaysWhy) {
    audio::StreamStatus ok;
    EXPECT_EQ(audio::streamFailure(ok), nullptr);
    audio::StreamStatus gone;
    gone.deviceAlive = false;
    EXPECT_STREQ(audio::streamFailure(gone), audio::kDeviceLost);
    audio::StreamStatus rate;
    rate.sampleRateChanged = true;
    EXPECT_STREQ(audio::streamFailure(rate), audio::kRateChanged);
    audio::StreamStatus big;
    big.oversizedBuffers = 1;
    EXPECT_NE(audio::streamFailure(big), nullptr);
}
