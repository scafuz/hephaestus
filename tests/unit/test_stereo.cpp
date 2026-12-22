// Stereo inputs: every mono-input node accepts config "channels": 2.
#include "hep/engine/node_registry.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <memory>
#include <string>
#include <vector>

using namespace hep;
using namespace hep::test;

namespace {

const NodeRegistry& registry() {
    static const NodeRegistry r = NodeRegistry::withBuiltins();
    return r;
}

std::unique_ptr<Node> make(const std::string& type, std::uint32_t channels) {
    auto node = registry().create(type, channels == 1 ? NodeConfig{} : NodeConfig{{"channels", channels}});
    initNode(*node);
    return node;
}

void setParam(Node& node, std::string_view id, double value) {
    const auto index = node.descriptor().findParam(id);
    ASSERT_TRUE(index.has_value()) << id;
    node.setParam(*index, value);
}

struct Stereo {
    std::vector<float> l, r;
};

// Runs a 2-in node on a 220 Hz sine on the left and silence on the right.
Stereo runLeftOnly(Node& node, std::uint32_t frames) {
    std::vector<float> inL(kBlock), inR(kBlock, 0.0f), outL(kBlock), outR(kBlock);
    Stereo all;
    for (std::uint32_t pos = 0; pos < frames; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i)
            inL[i] = static_cast<float>(0.5 * std::sin(2.0 * 3.141592653589793 * 220.0 * (pos + i) / kSr));
        const float* ip[2] = {inL.data(), inR.data()};
        float* op[2] = {outL.data(), outR.data()};
        node.process({kBlock}, {ip, 2}, {op, 2});
        all.l.insert(all.l.end(), outL.begin(), outL.end());
        all.r.insert(all.r.end(), outR.begin(), outR.end());
    }
    return all;
}

double energy(const std::vector<float>& x) {
    double e = 0.0;
    for (float v : x) e += static_cast<double>(v) * static_cast<double>(v);
    return e;
}

const char* const kMonoInput[] = {"hep.gate",  "hep.comp",   "hep.drive",  "hep.amp", "hep.cabsim", "hep.eq",  "hep.wah",  "hep.pitch",
                                  "hep.tuner", "hep.chorus", "hep.delay", "hep.reverb", "hep.rotary", "hep.pan", "hep.synth"};

} // namespace

TEST(Stereo, EveryMonoInputNodeTakesTwoChannels) {
    for (const char* type : kMonoInput) {
        const auto mono = make(type, 1);
        EXPECT_EQ(mono->descriptor().maxChannels, 2u) << type;
        EXPECT_EQ(mono->descriptor().numInputs, 1u) << type;
        const auto stereo = make(type, 2);
        EXPECT_EQ(stereo->descriptor().numInputs, 2u) << type;
        EXPECT_EQ(stereo->descriptor().numOutputs, 2u) << type;
        EXPECT_EQ(stereo->descriptor().params.size(), mono->descriptor().params.size()) << type;
        EXPECT_TRUE(checkDescriptor(stereo->descriptor()).empty()) << type;
        EXPECT_THROW(registry().create(type, {{"channels", 3}}), std::invalid_argument) << type;
    }
}

TEST(Stereo, DualMonoKeepsChannelsApart) {
    // Drive on a stereo pair: what goes in left never leaks into right.
    const auto drive = make("hep.drive", 2);
    const Stereo out = runLeftOnly(*drive, 9600);
    EXPECT_GT(energy(out.l), 1.0);
    EXPECT_EQ(energy(out.r), 0.0);
}

TEST(Stereo, DualMonoMatchesTheMonoNode) {
    const auto mono = make("hep.comp", 1);
    const auto stereo = make("hep.comp", 2);
    const auto a = runMono(*mono, 0.5f, 4800);
    const float in = 0.5f;
    std::vector<float> l(kBlock), r(kBlock);
    std::vector<float> b;
    std::vector<float> src(kBlock, in);
    for (std::uint32_t pos = 0; pos < 4800; pos += kBlock) {
        const float* ip[2] = {src.data(), src.data()};
        float* op[2] = {l.data(), r.data()};
        stereo->process({kBlock}, {ip, 2}, {op, 2});
        b.insert(b.end(), l.begin(), l.end());
    }
    ASSERT_EQ(a.size(), b.size());
    for (std::size_t i = 0; i < a.size(); ++i) ASSERT_FLOAT_EQ(a[i], b[i]) << i;
}

TEST(Stereo, DualMonoGainReductionMeterIsTheDeeper) {
    const auto comp = make("hep.comp", 2);
    runLeftOnly(*comp, 9600); // only the left compresses
    EXPECT_LT(comp->meter(0), -1.0f);
}

TEST(Stereo, MixingEffectsKeepTheDryImage) {
    // At mix 0 a stereo-in chorus/delay/reverb/rotary passes left and right through untouched.
    for (const char* type : {"hep.chorus", "hep.delay", "hep.reverb", "hep.rotary"}) {
        const auto node = make(type, 2);
        setParam(*node, "mix", 0.0);
        node->reset();
        const Stereo out = runLeftOnly(*node, 9600);
        EXPECT_GT(energy(out.l), 100.0) << type;
        EXPECT_LT(energy(out.r), 1e-6) << type;
    }
}

TEST(Stereo, WetPartReachesBothSidesFromOneInput) {
    // Fully wet, a left-only input still produces a right channel: reverb and
    // rotary are fed by the mid. (The chorus is true stereo: each side
    // modulates its own input.)
    for (const char* type : {"hep.reverb", "hep.rotary"}) {
        const auto node = make(type, 2);
        setParam(*node, "mix", 100.0);
        node->reset();
        const Stereo out = runLeftOnly(*node, 24000);
        EXPECT_GT(energy(out.r), 1.0) << type;
    }
}

TEST(Stereo, PanOnAStereoPairIsABalance) {
    const auto pan = make("hep.pan", 2);
    setParam(*pan, "pan", 0.0);
    pan->reset();
    Stereo out = runLeftOnly(*pan, 4800);
    std::vector<float> l(kBlock), r(kBlock);
    // Centre: unity on both sides (the left input comes out at full level).
    EXPECT_NEAR(*std::max_element(out.l.begin(), out.l.end()), 0.5f, 1e-3f);
    EXPECT_EQ(energy(out.r), 0.0);
    setParam(*pan, "pan", 1.0); // hard right: left side faded out
    pan->reset();
    out = runLeftOnly(*pan, 4800);
    EXPECT_LT(*std::max_element(out.l.begin(), out.l.end()), 1e-3f);
}
