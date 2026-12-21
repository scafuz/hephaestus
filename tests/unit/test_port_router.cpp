#include "alloc_guard.hpp"

#include "hep/audio/port_router.hpp"
#include "hep/audio/safety_ramp.hpp"
#include "hep/engine/engine.hpp"

#include <gtest/gtest.h>

#include <vector>

using namespace hep;
using namespace hep::audio;

namespace {

struct DeviceBuffers {
    std::vector<std::vector<float>> in, out;
    std::vector<const float*> inPtrs;
    std::vector<float*> outPtrs;
    DeviceBuffers(std::uint32_t nIn, std::uint32_t nOut, std::uint32_t frames)
        : in(nIn, std::vector<float>(frames)), out(nOut, std::vector<float>(frames, 9.0f)) {
        for (std::uint32_t c = 0; c < nIn; ++c) {
            for (auto& v : in[c]) v = static_cast<float>(c + 1) * 0.1f;
            inPtrs.push_back(in[c].data());
        }
        for (auto& c : out) outPtrs.push_back(c.data());
    }
};

} // namespace

TEST(PortRouter, Reference8x8PassthroughOn4x4Device) {
    IoProfile p;
    p.inputs = {{0, "A", 0}, {1, "B", 1}, {2, "C", 2}, {3, "D", 3}};
    p.outputs = {{0, "A", 0}, {1, "B", 1}, {2, "C", 2}, {3, "D", 3}};
    const ChannelMap map = *buildChannelMap(&p, 8, 8, 4, 4).map;

    GraphDesc g;
    g.numInputs = 8;
    g.numOutputs = 8;
    for (std::uint32_t c = 0; c < 8; ++c) g.connections.push_back({Endpoint::graphInput(c), Endpoint::graphOutput(c)});
    Engine engine;
    engine.publish(compileGraph(g, NodeRegistry::withBuiltins(), {48000.0, 32}).graph);

    PortRouter router;
    router.prepare(map, 4, 4, 64);
    DeviceBuffers dev(4, 4, 32);
    {
        const test::AllocationGuard guard;
        router.route(dev.inPtrs.data(), dev.outPtrs.data(), 32);
        engine.process(router.portInputs(), router.numPortInputs(), router.portOutputs(), router.numPortOutputs(), 32);
        EXPECT_EQ(guard.count(), 0u);
    }
    for (std::uint32_t c = 0; c < 4; ++c) EXPECT_EQ(dev.out[c], dev.in[c]) << c;
}

TEST(PortRouter, RemappedAndUnusedDeviceOutputs) {
    IoProfile p;
    p.inputs = {{0, "Guitar", 3}};                 // guitar on device input 4
    p.outputs = {{0, "Main L", 2}, {1, "Main R", 3}}; // mains on device outputs 3/4
    const ChannelMap map = *buildChannelMap(&p, 1, 2, 4, 4).map;
    PortRouter router;
    router.prepare(map, 4, 4, 32);
    DeviceBuffers dev(4, 4, 16);
    router.route(dev.inPtrs.data(), dev.outPtrs.data(), 16);
    EXPECT_EQ(router.portInputs()[0], dev.in[3].data());
    EXPECT_EQ(router.portOutputs()[0], dev.out[2].data());
    EXPECT_EQ(router.portOutputs()[1], dev.out[3].data());
    for (std::uint32_t c = 0; c < 2; ++c)
        for (float v : dev.out[c]) EXPECT_EQ(v, 0.0f) << "unused device output " << c << " must be silent";
}

TEST(PortRouter, UnboundPortsReadSilenceAndWriteToScratch) {
    const ChannelMap map = *buildChannelMap(nullptr, 4, 4, 2, 2).map;
    PortRouter router;
    router.prepare(map, 2, 2, 32);
    DeviceBuffers dev(2, 2, 32);
    router.route(dev.inPtrs.data(), dev.outPtrs.data(), 32);
    for (float v : std::vector<float>(router.portInputs()[3], router.portInputs()[3] + 32)) EXPECT_EQ(v, 0.0f);
    router.portOutputs()[3][0] = 1.0f; // must not touch any device buffer
    EXPECT_EQ(dev.out[0][0], 9.0f);
    EXPECT_EQ(dev.out[1][0], 9.0f);
}

TEST(SafetyRamp, HoldsMutedThenFadesInWithoutJumps) {
    SafetyRamp ramp;
    ramp.prepare(1000.0, 10.0, 20.0); // 10 samples hold, 20 samples ramp
    std::vector<float> ch(64, 1.0f);
    float* ptr = ch.data();
    ramp.apply(&ptr, 1, 64);
    for (int i = 0; i < 10; ++i) EXPECT_EQ(ch[i], 0.0f);
    for (int i = 11; i < 30; ++i) {
        EXPECT_GT(ch[i], ch[i - 1]);
        EXPECT_LE(ch[i] - ch[i - 1], 1.0f / 20.0f + 1e-6f);
    }
    EXPECT_EQ(ch[40], 1.0f);
    EXPECT_TRUE(ramp.isOpen());
}
