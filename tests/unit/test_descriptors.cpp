#include "hep/engine/node_registry.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace hep;

TEST(Descriptors, EveryBuiltinNodeIsConsistent) {
    const NodeRegistry registry = NodeRegistry::withBuiltins();
    for (const std::string& id : registry.typeIds()) {
        const auto problems = checkDescriptor(registry.create(id, {})->descriptor());
        EXPECT_TRUE(problems.empty()) << id << ": " << problems.front();
    }
}

TEST(Descriptors, BuildersProduceTypedParams) {
    const auto freq = continuousParam("freq", "Frequency", "Hz", 20.0, 20000.0, 1000.0, 20.0)
                          .withTaper(ParamTaper::Logarithmic)
                          .withDecimals(0)
                          .withGroup("Tone");
    EXPECT_EQ(freq.taper, ParamTaper::Logarithmic);
    EXPECT_EQ(freq.group, "Tone");
    const auto mode = enumParam("mode", "Mode", {"Tape", "Digital", "Analog"}, 1);
    EXPECT_EQ(mode.type, ParamType::Enum);
    EXPECT_DOUBLE_EQ(mode.maxValue, 2.0);
    EXPECT_DOUBLE_EQ(mode.defaultValue, 1.0);
    EXPECT_FALSE(triggerParam("tap", "Tap").automatable);
    EXPECT_EQ(boolParam("on", "On", true, 0.0).defaultValue, 1.0);
}

TEST(Descriptors, CheckFindsInconsistencies) {
    NodeDescriptor d;
    d.typeId = "x.bad";
    d.name = "Bad";
    d.numOutputs = 2;
    d.outputNames = {"L"};
    d.params = {continuousParam("f", "F", "Hz", 0.0, 100.0, 200.0, 0.0).withTaper(ParamTaper::Logarithmic),
                continuousParam("f", "F2", "", 0.0, 1.0, 0.5, 0.0)};
    d.meters = {{"gr", "GR", "dB", MeterKind::GainReduction, 0.0, 0.0}};
    const auto problems = checkDescriptor(d);
    EXPECT_GE(problems.size(), 5u); // names size, default range, log taper, duplicate id, meter range
}

TEST(Descriptors, InputRolesMatchTheInputs) {
    NodeDescriptor d;
    d.typeId = "x.roles";
    d.name = "Roles";
    d.numInputs = 2;
    d.inputRoles = {PortRole::Aux};
    EXPECT_FALSE(checkDescriptor(d).empty()); // one role for two inputs
    d.inputRoles = {PortRole::Aux, PortRole::Main};
    EXPECT_FALSE(checkDescriptor(d).empty()); // the first input carries the signal
    d.inputRoles = {PortRole::Main, PortRole::Aux};
    EXPECT_TRUE(checkDescriptor(d).empty());
}

TEST(Descriptors, TheVocoderVoiceIsAnAuxiliaryInput) {
    const auto node = NodeRegistry::withBuiltins().create("hep.vocoder", {});
    const auto& roles = node->descriptor().inputRoles;
    ASSERT_EQ(roles.size(), 2u);
    EXPECT_EQ(roles[0], PortRole::Main);
    EXPECT_EQ(roles[1], PortRole::Aux);
}

// Every built-in effect must stay finite and bounded on loud, silent and
// impulsive input, at 44.1 and 48 kHz, with any block split.
namespace {

double renderPeak(const std::string& typeId, double sampleRate, std::uint32_t block) {
    const NodeRegistry registry = NodeRegistry::withBuiltins();
    auto node = registry.create(typeId, {});
    const auto& d = node->descriptor();
    node->prepare({sampleRate, 4096});
    for (std::uint32_t p = 0; p < d.params.size(); ++p) node->setParam(p, d.params[p].defaultValue);
    node->reset();
    constexpr std::uint32_t kFrames = 48000;
    std::vector<float> in(kFrames), outL(kFrames), outR(kFrames);
    for (std::uint32_t i = 0; i < kFrames; ++i) in[i] = i < 24000 ? 0.9f * std::sin(0.05f * static_cast<float>(i)) : 0.0f;
    in[100] = 1.0f;
    double peak = 0.0;
    for (std::uint32_t pos = 0; pos < kFrames; pos += block) {
        const std::uint32_t n = std::min(block, kFrames - pos);
        const float* ins[2] = {in.data() + pos, in.data() + pos}; // stereo inputs get the same signal
        float* outs[2] = {outL.data() + pos, outR.data() + pos};
        node->process({n}, {ins, d.numInputs}, {outs, d.numOutputs});
        for (std::uint32_t c = 0; c < d.numOutputs; ++c) {
            for (std::uint32_t i = 0; i < n; ++i) {
                const float v = outs[c][i];
                if (!std::isfinite(v)) return -1.0;
                peak = std::max(peak, static_cast<double>(std::fabs(v)));
            }
        }
    }
    return peak;
}

} // namespace

TEST(Effects, StayFiniteAndBounded) {
    for (const char* type : {"hep.gate", "hep.comp", "hep.drive", "hep.amp", "hep.cabsim", "hep.delay", "hep.reverb", "hep.limiter", "hep.synth"}) {
        for (double sr : {44100.0, 48000.0}) {
            for (std::uint32_t block : {1u, 37u, 256u}) {
                const double peak = renderPeak(type, sr, block);
                EXPECT_GE(peak, 0.01) << type << " is silent";
                EXPECT_LE(peak, 4.0) << type << " at " << sr << " block " << block;
            }
        }
    }
}

TEST(Effects, OutputDoesNotDependOnBlockSize) {
    for (const char* type : {"hep.gate", "hep.comp", "hep.drive", "hep.amp", "hep.cabsim", "hep.delay", "hep.reverb", "hep.limiter", "hep.synth"}) {
        EXPECT_EQ(renderPeak(type, 48000.0, 1), renderPeak(type, 48000.0, 256)) << type;
    }
}
