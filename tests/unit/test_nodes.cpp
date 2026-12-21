#include "hep/engine/node_registry.hpp"
#include "hep/engine/nodes/gain_node.hpp"
#include "hep/engine/nodes/pan_node.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <stdexcept>
#include <vector>

using namespace hep;

namespace {

constexpr double kSr = 48000.0;
constexpr std::uint32_t kBlock = 64;

// Runs a node over `blocks` blocks of constant input and returns all outputs.
std::vector<std::vector<float>> run(Node& node, float inputValue, int blocks) {
    const auto& d = node.descriptor();
    std::vector<std::vector<float>> in(d.numInputs, std::vector<float>(kBlock, inputValue));
    std::vector<std::vector<float>> out(d.numOutputs, std::vector<float>(kBlock));
    std::vector<std::vector<float>> all(d.numOutputs);
    std::vector<const float*> ip;
    std::vector<float*> op;
    for (auto& c : in) ip.push_back(c.data());
    for (auto& c : out) op.push_back(c.data());
    for (int b = 0; b < blocks; ++b) {
        node.process({kBlock, false}, {ip.data(), d.numInputs}, {op.data(), d.numOutputs});
        for (std::uint32_t c = 0; c < d.numOutputs; ++c) {
            all[c].insert(all[c].end(), out[c].begin(), out[c].end());
        }
    }
    return all;
}

void init(Node& node) {
    node.prepare({kSr, kBlock});
    for (std::uint32_t p = 0; p < node.descriptor().params.size(); ++p) {
        node.setParam(p, node.descriptor().params[p].defaultValue);
    }
    node.reset();
}

} // namespace

TEST(GainNode, UnityByDefaultAndBitExact) {
    nodes::GainNode g(2);
    init(g);
    const auto out = run(g, 0.123456f, 2);
    for (const auto& ch : out) {
        for (float v : ch) {
            EXPECT_EQ(v, 0.123456f);
        }
    }
}

TEST(GainNode, RampsToNewGainWithoutJumps) {
    nodes::GainNode g(1);
    init(g);
    g.setParam(nodes::GainNode::kGainDb, -6.0206);
    const auto out = run(g, 1.0f, 30); // 30*64 = 1920 samples > 20 ms (960)
    const auto& ch = out[0];
    for (std::size_t i = 1; i < ch.size(); ++i) {
        EXPECT_LE(std::fabs(ch[i] - ch[i - 1]), 0.5f / 960.0f + 1e-6f);
    }
    EXPECT_NEAR(ch.back(), 0.5f, 1e-5f);
}

TEST(GainNode, MuteAndInvert) {
    nodes::GainNode g(1);
    init(g);
    g.setParam(nodes::GainNode::kMute, 1.0);
    EXPECT_EQ(run(g, 1.0f, 20)[0].back(), 0.0f);
    g.setParam(nodes::GainNode::kMute, 0.0);
    g.setParam(nodes::GainNode::kInvert, 1.0);
    EXPECT_FLOAT_EQ(run(g, 1.0f, 20)[0].back(), -1.0f);
}

TEST(GainNode, MinimumGainIsSilence) {
    nodes::GainNode g(1);
    init(g);
    g.setParam(nodes::GainNode::kGainDb, -120.0);
    g.reset();
    EXPECT_EQ(run(g, 1.0f, 1)[0].back(), 0.0f);
}

TEST(GainNode, ConfigValidation) {
    EXPECT_EQ(nodes::GainNode::create({{"channels", 8}})->descriptor().numInputs, 8u);
    EXPECT_THROW(nodes::GainNode::create({{"channels", 0}}), std::invalid_argument);
    EXPECT_THROW(nodes::GainNode::create({{"channels", 2.5}}), std::invalid_argument);
    EXPECT_THROW(nodes::GainNode::create({{"bogus", 1}}), std::invalid_argument);
}

TEST(PanNode, ConstantPowerLaw) {
    nodes::PanNode p;
    init(p);
    auto out = run(p, 1.0f, 1);
    EXPECT_NEAR(out[0].back(), std::sqrt(0.5f), 1e-6f); // -3 dB centre
    EXPECT_NEAR(out[1].back(), std::sqrt(0.5f), 1e-6f);

    for (double pan : {-1.0, -0.5, 0.3, 1.0}) {
        p.setParam(nodes::PanNode::kPan, pan);
        p.reset();
        out = run(p, 1.0f, 1);
        const float l = out[0].back();
        const float r = out[1].back();
        EXPECT_NEAR(l * l + r * r, 1.0f, 1e-6f) << "pan " << pan;
    }
    p.setParam(nodes::PanNode::kPan, -1.0);
    p.reset();
    out = run(p, 1.0f, 1);
    EXPECT_NEAR(out[0].back(), 1.0f, 1e-6f);
    EXPECT_NEAR(out[1].back(), 0.0f, 1e-6f);
}

TEST(NodeRegistry, BuiltinsAndErrors) {
    const auto r = NodeRegistry::withBuiltins();
    EXPECT_TRUE(r.contains("hep.gain"));
    EXPECT_TRUE(r.contains("hep.pan"));
    EXPECT_THROW(r.create("hep.nope", {}), std::invalid_argument);
    NodeRegistry r2 = r;
    EXPECT_THROW(r2.add("hep.gain", &nodes::GainNode::create), std::invalid_argument);
}

// ---- hep.drive ------------------------------------------------------------

#include "hep/engine/nodes/drive_node.hpp"
#include "node_test_util.hpp"
#include "signal_test_util.hpp"

namespace {

using nodes::DriveNode;
namespace ht = hep::test;

void initDrive(DriveNode& d, double model, double drive = 5.0) {
    ht::initNode(d);
    d.setParam(DriveNode::kModel, model);
    d.setParam(DriveNode::kDrive, drive);
    d.setParam(DriveNode::kLevel, 0.0);
    d.reset();
}

} // namespace

TEST(DriveNode, DescriptorListsModelsFirst) {
    DriveNode d;
    const auto& desc = d.descriptor();
    ASSERT_EQ(desc.params.size(), 9u);
    EXPECT_EQ(desc.params[DriveNode::kModel].id, "model");
    EXPECT_EQ(desc.params[DriveNode::kModel].enumLabels.size(), 5u);
    EXPECT_EQ(desc.params[DriveNode::kGate].id, "gate");
    EXPECT_FALSE(desc.findParam("shape").has_value()); // retired: models + bias replace it
    EXPECT_EQ(d.latencySamples(), dsp::Oversampler2x::kLatency);
}

TEST(DriveNode, EveryModelIsFiniteOnLoudAndSilentInput) {
    for (int m = 0; m < 5; ++m) {
        for (double bias : {-100.0, 0.0, 100.0}) {
            DriveNode d;
            initDrive(d, m, 10.0);
            d.setParam(DriveNode::kBias, bias);
            d.setParam(DriveNode::kBass, 12.0);
            d.setParam(DriveNode::kTreble, 12.0);
            const auto loud = ht::render(d, ht::sine(80.0, 1.0f, 9600), 64);
            EXPECT_TRUE(ht::allFinite(loud)) << m;
            EXPECT_LT(ht::rms(loud), 8.0) << m;
            const auto silent = ht::render(d, std::vector<float>(48000, 0.0f), 64);
            EXPECT_TRUE(ht::allFinite(silent)) << m;
            EXPECT_LT(std::fabs(silent.back()), 1e-4f) << m << " bias " << bias;
        }
    }
}

// Boost is left out: its drive is a volume boost on purpose.
TEST(DriveNode, ModelsHaveSimilarLoudnessAtTheSameDrive) {
    const auto in = ht::pluck(0.25f, 48000);
    std::vector<double> levels;
    for (int m = DriveNode::kOverdrive; m < static_cast<int>(DriveNode::kModelCount); ++m) {
        DriveNode d;
        initDrive(d, m, 5.0);
        levels.push_back(ht::rmsDb(ht::render(d, in, 64), 0, 24000));
    }
    const auto [lo, hi] = std::minmax_element(levels.begin(), levels.end());
    EXPECT_LT(*hi - *lo, 4.0);
}

namespace {

// 3rd harmonic / fundamental of a 220 Hz sine of peak `amplitude` through a drive (tone wide open).
double thirdHarmonicRatio(int model, double drive, float amplitude) {
    DriveNode d;
    initDrive(d, model, drive);
    d.setParam(DriveNode::kTone, 12000.0);
    const auto y = ht::render(d, ht::sine(220.0, amplitude, 24000), 64);
    return ht::toneAmplitude(y, 660.0, 4800) / std::max(ht::toneAmplitude(y, 220.0, 4800), 1e-12);
}

// Level of the last quarter second against the first: how well a 2 s note sustains (dB, 0 = no decay).
double sustainDb(const std::vector<float>& y) {
    return ht::rmsDb(y, 84000, 96000) - ht::rmsDb(y, 2400, 14400);
}

} // namespace

// At noon the distortions must distort a normal note, not only a hard pick
// (a DI guitar peaks around −10 dBFS; a soft note or a tail is near −40).
TEST(DriveNode, NoonSettingsSaturateLikePedals) {
    EXPECT_GT(thirdHarmonicRatio(DriveNode::kDistortion, 5.0, 0.01f), 0.1);  // soft note: already clipped
    EXPECT_GT(thirdHarmonicRatio(DriveNode::kFuzz, 5.0, 0.01f), 0.1);
    EXPECT_GT(thirdHarmonicRatio(DriveNode::kOverdrive, 5.0, 0.1f), 0.1);    // firm pick: clearly driven
    EXPECT_LT(thirdHarmonicRatio(DriveNode::kOverdrive, 0.0, 0.01f), 0.05);  // but it cleans up at 0
}

// Level 0 dB is unity: a typical note comes out about as loud as it went in, so
// switching a drive on does not jump in volume and the next block gets a real signal.
TEST(DriveNode, LevelZeroIsAboutUnity) {
    const auto in = ht::pluck(0.16f, 48000); // rms ≈ −24 dBFS: a typical DI guitar
    const double inDb = ht::rmsDb(in, 0, 24000);
    for (int m = DriveNode::kOverdrive; m < static_cast<int>(DriveNode::kModelCount); ++m) {
        DriveNode d;
        initDrive(d, m, 5.0);
        EXPECT_NEAR(ht::rmsDb(ht::render(d, in, 64), 0, 24000), inDb, 4.0) << m;
    }
    DriveNode boost;
    initDrive(boost, DriveNode::kBoost, 0.0);
    EXPECT_NEAR(ht::rmsDb(ht::render(boost, in, 64), 0, 24000), inDb, 1.5);
}

// Two drives in series: the second must still add saturation (more sustain),
// as an overdrive pushing a distortion does.
TEST(DriveNode, SecondDriveInSeriesAddsSustain) {
    const auto in = ht::pluck(0.1f, 96000);
    DriveNode first;
    initDrive(first, DriveNode::kOverdrive, 5.0);
    const auto one = ht::render(first, in, 64);
    DriveNode second;
    initDrive(second, DriveNode::kDistortion, 5.0);
    const auto two = ht::render(second, one, 64);
    EXPECT_GT(sustainDb(two), sustainDb(one) + 6.0);
    EXPECT_GT(sustainDb(two), -6.0); // a distortion at noon holds the note
}

// Odd-harmonic ratio (3rd / fundamental) and crest factor tell the clippers apart.
TEST(DriveNode, ModelsDifferInHarmonicsAndCrest) {
    // −34 dBFS, a normal note: the models clip it differently (much louder and all of them are square).
    const auto in = ht::sine(200.0, 0.02f, 24000);
    auto measure = [&](int model) {
        DriveNode d;
        initDrive(d, model, 6.0);
        d.setParam(DriveNode::kTone, 12000.0);
        const auto y = ht::render(d, in, 64);
        const double h1 = ht::toneAmplitude(y, 200.0, 4800);
        const double h3 = ht::toneAmplitude(y, 600.0, 4800);
        float peak = 0.0f;
        for (std::size_t i = 4800; i < y.size(); ++i) peak = std::max(peak, std::fabs(y[i]));
        return std::pair{h3 / h1, static_cast<double>(peak) / ht::rms(y, 4800)};
    };
    const auto boost = measure(DriveNode::kBoost);
    const auto od = measure(DriveNode::kOverdrive);
    const auto dist = measure(DriveNode::kDistortion);
    const auto fuzz = measure(DriveNode::kFuzz);
    EXPECT_LT(boost.first, 0.05);         // mild: almost clean
    EXPECT_GT(od.first, boost.first * 3.0);
    EXPECT_GT(dist.first, od.first);      // hard clipping: stronger odd harmonics
    EXPECT_LT(dist.second, od.second);    // squarer wave: lower crest factor
    EXPECT_LT(fuzz.second, boost.second); // fully saturated
}

TEST(DriveNode, BiasAddsEvenHarmonics) {
    auto secondHarmonic = [](double bias) {
        DriveNode d;
        initDrive(d, DriveNode::kOverdrive, 6.0);
        d.setParam(DriveNode::kTone, 12000.0);
        d.setParam(DriveNode::kBias, bias);
        const auto y = ht::render(d, ht::sine(200.0, 0.02f, 24000), 64);
        return ht::toneAmplitude(y, 400.0, 4800) / ht::toneAmplitude(y, 200.0, 4800);
    };
    EXPECT_LT(secondHarmonic(0.0), 0.01);
    EXPECT_GT(secondHarmonic(80.0), 0.05);
}

TEST(DriveNode, FuzzWithNegativeBiasGatesLowInput) {
    auto levelDb = [](double bias) {
        DriveNode d;
        initDrive(d, DriveNode::kFuzz, 5.0);
        d.setParam(DriveNode::kBias, bias);
        return ht::rmsDb(ht::render(d, ht::sine(220.0, 0.005f, 24000), 64), 4800); // −46 dBFS
    };
    EXPECT_LT(levelDb(-100.0), levelDb(0.0) - 12.0);
}

TEST(DriveNode, BassOdKeepsTheLowEndThatDistortionLoses) {
    auto lowDb = [](int model, float amplitude) {
        DriveNode d;
        initDrive(d, model, 7.0);
        const auto y = ht::render(d, ht::sine(50.0, amplitude, 48000), 64);
        return 20.0 * std::log10(ht::toneAmplitude(y, 50.0, 9600));
    };
    // 20 dB more input: Bass OD's clean lows follow it, Distortion clips them flat.
    EXPECT_GT(lowDb(DriveNode::kBassOd, 0.2f) - lowDb(DriveNode::kBassOd, 0.02f), 15.0);
    EXPECT_LT(lowDb(DriveNode::kDistortion, 0.2f) - lowDb(DriveNode::kDistortion, 0.02f), 8.0);
}

TEST(DriveNode, FullBlendIsTheDrySignalDelayedByTheLatency) {
    DriveNode d;
    initDrive(d, DriveNode::kDistortion, 8.0);
    d.setParam(DriveNode::kBlend, 100.0);
    d.reset();
    const auto in = ht::pluck(0.5f, 4800);
    const auto y = ht::render(d, in, 64);
    const std::uint32_t lat = d.latencySamples();
    for (std::size_t i = lat; i < y.size(); ++i) ASSERT_NEAR(y[i], in[i - lat], 1e-6f) << i;
}

TEST(DriveNode, GateSilencesQuietInputAndPassesNotes) {
    DriveNode d;
    initDrive(d, DriveNode::kDistortion, 8.0);
    d.setParam(DriveNode::kGate, -50.0);
    d.reset();
    const auto hiss = ht::render(d, ht::sine(3000.0, 0.001f, 24000), 64); // −60 dBFS "noise"
    EXPECT_LT(ht::rms(hiss, 12000), 1e-4);
    const auto note = ht::render(d, ht::sine(220.0, 0.1f, 24000), 64);
    EXPECT_GT(ht::rms(note, 4800), 0.02); // at unity level: about as loud as the input (0.07)
}

TEST(DriveNode, ShelvesShapeTheOutput) {
    auto bandLevel = [](int param, double db, double hz) {
        DriveNode d;
        initDrive(d, DriveNode::kBoost, 0.0);
        d.setParam(DriveNode::kTone, 12000.0);
        d.setParam(param, db);
        d.reset();
        return ht::toneAmplitude(ht::render(d, ht::sine(hz, 0.01f, 24000), 64), hz, 4800);
    };
    EXPECT_GT(bandLevel(DriveNode::kBass, 12.0, 50.0), 2.5 * bandLevel(DriveNode::kBass, 0.0, 50.0));
    EXPECT_GT(bandLevel(DriveNode::kTreble, 12.0, 8000.0), 2.5 * bandLevel(DriveNode::kTreble, 0.0, 8000.0));
}

TEST(DriveNode, ModelSwitchWhilePlayingDoesNotClick) {
    const auto in = ht::sine(110.0, 0.3f, 48000);
    for (int from = 0; from < 5; ++from) {
        const int to = (from + 2) % 5;
        DriveNode d;
        initDrive(d, from, 6.0);
        const auto y = ht::render(d, in, 64, [&](std::uint32_t pos) {
            if (pos == 24000) d.setParam(DriveNode::kModel, to);
        });
        const float steady = std::max(ht::maxStep(y, 12000, 24000), ht::maxStep(y, 36000, 48000));
        EXPECT_LE(ht::maxStep(y, 24000, 36000), steady * 1.2f + 0.01f) << from << "->" << to;
    }
}

TEST(DriveNode, OutputDoesNotDependOnBlockSize) {
    const auto in = ht::pluck(0.4f, 24000);
    for (int m = 0; m < 5; ++m) {
        auto renderWith = [&](std::uint32_t block) {
            DriveNode d;
            initDrive(d, m, 6.0);
            d.setParam(DriveNode::kBias, -60.0);
            d.setParam(DriveNode::kGate, -60.0);
            d.reset();
            return ht::render(d, in, block, [&](std::uint32_t pos) {
                if (pos == 8960) d.setParam(DriveNode::kModel, (m + 1) % 5); // 8960 = 20 · 448 = 20 · 7 · 64
                if (pos == 12096) d.setParam(DriveNode::kTreble, 8.0);       // 27 · 448
            });
        };
        EXPECT_EQ(renderWith(64), renderWith(7)) << m;
    }
}
