// NamProcessor: loading/validation of .nam files, equivalence with
// NeuralAmpModelerCore, block-size independence, fixed-latency resampling at
// 44.1/96 kHz, reset, real-time safety, and a CPU micro-benchmark (print only).

#include "hep/dsp/fixed_latency_resampler.hpp"
#include "hep/dsp/nam_model_check.hpp"
#include "hep/dsp/nam_processor.hpp"
#include "alloc_guard.hpp"

#include "NAM/dsp.h"
#include "NAM/get_dsp.h"
#include <Eigen/Core>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <functional>
#include <numbers>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using hep::dsp::FixedLatencyResampler;
using hep::dsp::NamFamily;
using hep::dsp::NamProcessor;
using json = nlohmann::json;

namespace {

constexpr double kModelRate = 48000.0;
const char* const kFixtures[] = {"wavenet.nam", "wavenet_a1_standard.nam", "A2.nam"};

std::string fixture(const std::string& name) {
    std::ifstream f(std::string(HEP_SOURCE_DIR) + "/tests/fixtures/nam/" + name, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::unique_ptr<NamProcessor> load(const std::string& name, double sr, std::uint32_t maxBlock) {
    auto r = NamProcessor::create(fixture(name), sr, maxBlock);
    EXPECT_TRUE(r.error.empty()) << name << ": " << r.error;
    return std::move(r.processor);
}

std::vector<float> sine(double hz, double amp, std::size_t frames, double sr) {
    std::vector<float> v(frames);
    for (std::size_t i = 0; i < frames; ++i) {
        v[i] = static_cast<float>(amp * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / sr));
    }
    return v;
}

std::vector<float> noise(std::size_t frames, float amp, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(-amp, amp);
    std::vector<float> v(frames);
    for (auto& x : v) x = dist(rng);
    return v;
}

std::vector<float> run(NamProcessor& p, const std::vector<float>& in, std::uint32_t block) {
    std::vector<float> out(in.size());
    for (std::size_t pos = 0; pos < in.size(); pos += block) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, in.size() - pos));
        p.process(in.data() + pos, out.data() + pos, n);
    }
    return out;
}

std::vector<float> runRandomBlocks(NamProcessor& p, const std::vector<float>& in, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<std::uint32_t> dist(1, p.maxBlock());
    std::vector<float> out(in.size());
    for (std::size_t pos = 0; pos < in.size();) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(dist(rng), in.size() - pos));
        p.process(in.data() + pos, out.data() + pos, n);
        pos += n;
    }
    return out;
}

float peakAbs(const std::vector<float>& v) {
    float m = 0.0f;
    for (float x : v) m = std::max(m, std::fabs(x));
    return m;
}

// Single-bin DFT of x[start, start+n) at `hz`, normalised to the sine amplitude.
std::complex<double> dftBin(const std::vector<float>& x, std::size_t start, std::size_t n, double hz, double sr) {
    std::complex<double> acc{};
    for (std::size_t i = 0; i < n; ++i) {
        const double w = -2.0 * std::numbers::pi * hz * static_cast<double>(i) / sr;
        acc += static_cast<double>(x[start + i]) * std::complex<double>(std::cos(w), std::sin(w));
    }
    return acc * (2.0 / static_cast<double>(n));
}

// Energy outside the harmonics of `fundamental` over a window holding a whole
// number of periods, relative to the fundamental (dB).
double nonHarmonicDb(const std::vector<float>& x, std::size_t start, std::size_t n, double sr, double fundamental) {
    const double binHz = sr / static_cast<double>(n);
    const auto perHarmonic = static_cast<std::size_t>(std::lround(fundamental / binHz));
    double other = 0.0;
    for (std::size_t k = 1; k < n / 2; ++k) {
        if (k % perHarmonic == 0) continue;
        other += std::norm(dftBin(x, start, n, static_cast<double>(k) * binHz, sr));
    }
    const double tone = std::norm(dftBin(x, start, n, fundamental, sr));
    return 10.0 * std::log10(std::max(other, 1e-300) / tone);
}

double wrapPi(double a) { return std::remainder(a, 2.0 * std::numbers::pi); }

} // namespace

// --- Loading and validation ---------------------------------------------------

TEST(Nam, LoadsA1FixtureAndReadsMetadata) {
    const auto p = load("wavenet.nam", kModelRate, 64);
    ASSERT_NE(p, nullptr);
    const auto& m = p->metadata();
    EXPECT_EQ(m.architecture, "WaveNet");
    EXPECT_EQ(m.version, "0.5.4");
    EXPECT_EQ(m.family, NamFamily::A1);
    EXPECT_TRUE(m.sampleRateKnown);
    EXPECT_DOUBLE_EQ(m.sampleRate, 48000.0);
    ASSERT_TRUE(m.loudnessDb && m.inputLevelDbu && m.outputLevelDbu);
    EXPECT_NEAR(*m.loudnessDb, -20.0207, 1e-3);
    EXPECT_DOUBLE_EQ(*m.inputLevelDbu, 18.3);
    EXPECT_DOUBLE_EQ(*m.outputLevelDbu, 12.3);
    EXPECT_EQ(m.name, "Test Model");
    EXPECT_EQ(m.modeledBy, "Steve");
    EXPECT_EQ(m.gearMake, "Darkglass Electronics");
    EXPECT_EQ(m.gearModel, "Microtubes 900 v2");
    EXPECT_EQ(m.gearType, "amp");
    EXPECT_EQ(m.toneType, "clean");
    EXPECT_EQ(p->latencySamples(), 0u);
}

TEST(Nam, LoadsA1StandardWithoutSampleRateAsFortyEightK) {
    const auto p = load("wavenet_a1_standard.nam", kModelRate, 64);
    ASSERT_NE(p, nullptr);
    EXPECT_FALSE(p->metadata().sampleRateKnown);
    EXPECT_DOUBLE_EQ(p->metadata().sampleRate, 48000.0);
    EXPECT_EQ(p->metadata().family, NamFamily::A1);
    EXPECT_FALSE(p->metadata().loudnessDb.has_value());
}

TEST(Nam, LoadsA2Container) {
    const auto p = load("A2.nam", kModelRate, 64);
    ASSERT_NE(p, nullptr);
    const auto& m = p->metadata();
    EXPECT_EQ(m.architecture, "SlimmableContainer");
    EXPECT_EQ(m.family, NamFamily::A2);
    EXPECT_EQ(m.version, "0.7.0");
    ASSERT_TRUE(m.inputLevelDbu.has_value());
    EXPECT_DOUBLE_EQ(*m.inputLevelDbu, 14.76);
    EXPECT_FALSE(m.outputLevelDbu.has_value());
    EXPECT_NEAR(*m.loudnessDb, -26.3839, 1e-3);
}

TEST(Nam, WeightCounterMatchesEveryFixtureIncludingAllA2Options) {
    for (const char* name : {"wavenet.nam", "wavenet_a1_standard.nam", "wavenet_a2_feature_test.nam"}) {
        json root = json::parse(fixture(name));
        json cond = root["config"].value("condition_dsp", json());
        root["config"].erase("condition_dsp"); // its weights live in its own document
        EXPECT_EQ(hep::dsp::nam_check::expectedWaveNetWeights(root["config"]), root["weights"].size()) << name;
        if (!cond.is_null()) {
            EXPECT_EQ(hep::dsp::nam_check::expectedWaveNetWeights(cond["config"]), cond["weights"].size()) << name;
        }
    }
    const json a2 = json::parse(fixture("A2.nam"));
    for (const auto& sub : a2["config"]["submodels"]) {
        EXPECT_EQ(hep::dsp::nam_check::expectedWaveNetWeights(sub["model"]["config"]), sub["model"]["weights"].size());
    }
}

namespace {

std::string failure(const std::string& text, double sr = kModelRate, std::uint32_t block = 64) {
    auto r = NamProcessor::create(text, sr, block);
    EXPECT_EQ(r.processor, nullptr);
    EXPECT_FALSE(r.error.empty());
    return r.error;
}

std::string mutated(const std::string& name, const std::function<void(json&)>& edit) {
    json j = json::parse(fixture(name));
    edit(j);
    return j.dump();
}

} // namespace

TEST(Nam, RejectsBrokenFilesWithAnErrorString) {
    EXPECT_NE(failure("{ not json").find("JSON"), std::string::npos);
    EXPECT_NE(failure("").find("JSON"), std::string::npos);
    EXPECT_NE(failure("[1, 2, 3]").find("object"), std::string::npos);
    EXPECT_NE(failure(mutated("wavenet.nam", [](json& j) { j["architecture"] = "Transformer"; }))
                  .find("unsupported architecture"),
              std::string::npos);
    EXPECT_NE(failure(mutated("wavenet.nam", [](json& j) { j["architecture"] = "LSTM"; })).find("LSTM"),
              std::string::npos);
    const auto truncated = mutated("wavenet_a1_standard.nam", [](json& j) { j["weights"].erase(100); });
    EXPECT_NE(failure(truncated).find("weight count mismatch"), std::string::npos);
    const auto fewWeights = mutated("wavenet_a1_standard.nam", [](json& j) { j["weights"] = json::array({1.0}); });
    EXPECT_NE(failure(fewWeights).find("weight count mismatch"), std::string::npos);
    const auto extra = mutated("wavenet.nam", [](json& j) { j["weights"].push_back(0.5); });
    EXPECT_NE(failure(extra).find("weight count mismatch"), std::string::npos);
    const auto noWeights = mutated("wavenet.nam", [](json& j) { j.erase("weights"); });
    EXPECT_NE(failure(noWeights).find("weights"), std::string::npos);
    const auto badWeight = mutated("wavenet.nam", [](json& j) { j["weights"][3] = "x"; });
    EXPECT_NE(failure(badWeight).find("finite"), std::string::npos);
    const auto hugeDilation =
        mutated("wavenet.nam", [](json& j) { j["config"]["layers"][0]["dilations"][0] = 1000000000; });
    EXPECT_NE(failure(hugeDilation).find("dilation"), std::string::npos);
    const auto hugeChannels = mutated("wavenet.nam", [](json& j) { j["config"]["layers"][0]["channels"] = 1 << 20; });
    EXPECT_NE(failure(hugeChannels).find("channels"), std::string::npos);
    const auto wrongType = mutated("wavenet.nam", [](json& j) { j["config"]["layers"][0]["channels"] = "three"; });
    EXPECT_NE(failure(wrongType).find("channels"), std::string::npos);
    const auto badRate = mutated("wavenet.nam", [](json& j) { j["sample_rate"] = 12.5; });
    EXPECT_NE(failure(badRate).find("sample_rate"), std::string::npos);
    EXPECT_NE(failure(fixture("wavenet_a2_feature_test.nam")).find("condition_dsp"), std::string::npos);
    const auto badSub = mutated("A2.nam", [](json& j) { j["config"]["submodels"][1]["model"]["weights"].erase(7); });
    EXPECT_NE(failure(badSub).find("weight count mismatch"), std::string::npos);
}

TEST(Nam, RejectsBadHostSettings) {
    const auto text = fixture("wavenet.nam");
    EXPECT_FALSE(NamProcessor::create(text, 0.0, 64).error.empty());
    EXPECT_FALSE(NamProcessor::create(text, 44100.5, 64).error.empty());
    EXPECT_FALSE(NamProcessor::create(text, 48000.0, 0).error.empty());
    EXPECT_FALSE(NamProcessor::create(text, 48000.0, NamProcessor::kMaxBlockLimit + 1).error.empty());
    EXPECT_FALSE(NamProcessor::create(text, 47999.0, 64).error.empty()); // 47999 phases: ratio too complex
}

// --- Equivalence with NAM core at the model rate --------------------------------

TEST(Nam, MatchesNamCoreBitExactlyAtModelRate) {
    constexpr std::uint32_t kBlock = 64;
    for (const char* name : kFixtures) {
        auto reference = nam::get_dsp(json::parse(fixture(name)));
        reference->Reset(kModelRate, static_cast<int>(kBlock));
        const auto p = load(name, kModelRate, kBlock);
        ASSERT_NE(p, nullptr);
        const auto in = noise(kBlock * 190, 0.3f, 7); // whole blocks
        std::vector<float> expected(in.size());
        for (std::size_t pos = 0; pos < in.size(); pos += kBlock) {
            std::vector<float> chunk(in.begin() + static_cast<long>(pos), in.begin() + static_cast<long>(pos + kBlock));
            float* ip = chunk.data();
            float* op = expected.data() + pos;
            reference->process(&ip, &op, static_cast<int>(kBlock));
        }
        const auto got = run(*p, in, kBlock);
        for (std::size_t i = 0; i < in.size(); ++i) ASSERT_EQ(got[i], expected[i]) << name << " sample " << i;
    }
}

TEST(Nam, OutputDoesNotDependOnBlockSizes) {
    for (const double sr : {48000.0, 44100.0, 96000.0}) {
        for (const char* name : kFixtures) {
            const auto a = load(name, sr, 256);
            const auto b = load(name, sr, 256);
            ASSERT_TRUE(a && b);
            const auto in = noise(static_cast<std::size_t>(sr / 5), 0.3f, 11);
            const auto fixed = run(*a, in, 256);
            const auto random = runRandomBlocks(*b, in, 5);
            const float tol = 1e-5f * std::max(1.0f, peakAbs(fixed));
            for (std::size_t i = 0; i < in.size(); ++i) {
                ASSERT_NEAR(random[i], fixed[i], tol) << name << " @" << sr << " sample " << i;
            }
        }
    }
}

// --- Resampling ------------------------------------------------------------------

TEST(Nam, ResamplerRoundTripDelaysAnImpulseByExactlyTheLatency) {
    for (const std::uint32_t host : {44100u, 96000u, 88200u, 32000u}) {
        const double lowNyquist = 0.5 * std::min(host, 48000u);
        const auto d = FixedLatencyResampler::design(0.86 * lowNyquist, lowNyquist, 90.0, host);
        FixedLatencyResampler up;
        FixedLatencyResampler down;
        ASSERT_TRUE(up.configure(host, 48000, d));
        ASSERT_TRUE(down.configure(48000, host, d));
        const auto latency = 2 * static_cast<std::size_t>(std::lround(d.delaySeconds * host));
        std::vector<float> in(host / 10, 0.0f);
        in[100] = 1.0f;
        std::vector<float> out;
        std::vector<float> mid(up.maxOutputsPerInput());
        std::vector<float> tmp(down.maxOutputsPerInput());
        for (std::size_t k = 0; k < in.size(); ++k) {
            const auto m = up.push(in[k], mid.data());
            for (std::uint32_t i = 0; i < m; ++i) {
                const auto n = down.push(mid[i], tmp.data());
                out.insert(out.end(), tmp.begin(), tmp.begin() + n);
            }
            ASSERT_GE(out.size(), k + 1) << "output k must be ready once input k is in @" << host;
            ASSERT_LE(out.size(), k + 4) << host;
        }
        const auto peak = std::max_element(out.begin(), out.end()) - out.begin();
        EXPECT_EQ(static_cast<std::size_t>(peak), 100 + latency) << host;
        // A 1 kHz sine comes out delayed by exactly `latency` samples.
        const auto s = sine(1000.0, 0.5, host / 5, host);
        std::vector<float> y;
        for (float x : s) {
            const auto m = up.push(x, mid.data());
            for (std::uint32_t i = 0; i < m; ++i) {
                const auto n = down.push(mid[i], tmp.data());
                y.insert(y.end(), tmp.begin(), tmp.begin() + n);
            }
        }
        const std::size_t start = host / 10;
        const std::size_t n = host / 20;
        const auto shifted = dftBin(y, start, n, 1000.0, host);
        const auto direct = dftBin(s, start - latency, n, 1000.0, host);
        EXPECT_NEAR(std::abs(shifted), 0.5, 0.5 * 0.01) << host;
        EXPECT_NEAR(wrapPi(std::arg(shifted) - std::arg(direct)), 0.0, 1e-3) << host;
    }
}

TEST(Nam, ResampledToneKeepsLevelDelayAndHasNoImages) {
    constexpr double kTone = 1000.0;
    constexpr double kAmp = 0.01; // −40 dBFS: quasi-linear range of the models
    for (const char* name : kFixtures) {
        const auto ref = load(name, kModelRate, 64);
        ASSERT_NE(ref, nullptr);
        const auto refOut = run(*ref, sine(kTone, kAmp, 48000 / 2, kModelRate), 64);
        const std::size_t refStart = 48000 / 4;
        const auto refBin = dftBin(refOut, refStart, 48000 / 20, kTone, kModelRate);
        for (const double sr : {44100.0, 96000.0}) {
            const auto p = load(name, sr, 64);
            ASSERT_NE(p, nullptr);
            EXPECT_GT(p->latencySamples(), 0u);
            const auto out = run(*p, sine(kTone, kAmp, static_cast<std::size_t>(sr / 2), sr), 64);
            const auto start = static_cast<std::size_t>(sr / 4); // same instant as refStart
            const auto window = static_cast<std::size_t>(sr / 20); // 50 whole periods
            const auto bin = dftBin(out, start, window, kTone, sr);
            const double levelDb = 20.0 * std::log10(std::abs(bin) / std::abs(refBin));
            EXPECT_NEAR(levelDb, 0.0, 1.0) << name << " @" << sr;
            // Phase lag vs the model-rate run = exactly latencySamples() at the host rate.
            const double expectedLag = 2.0 * std::numbers::pi * kTone * p->latencySamples() / sr;
            const double lag = std::arg(refBin) - std::arg(bin);
            const double tolerance = 2.0 * std::numbers::pi * kTone * 0.05 / sr; // 0.05 samples
            EXPECT_NEAR(wrapPi(lag - expectedLag), 0.0, tolerance) << name << " @" << sr;
            EXPECT_LT(nonHarmonicDb(out, start, window, sr, kTone), -60.0) << name << " @" << sr;
            std::printf("[nam] %-26s @%6.0f Hz  latency %3u  level %+.3f dB  images %.1f dB\n", name, sr,
                        p->latencySamples(), levelDb, nonHarmonicDb(out, start, window, sr, kTone));
        }
    }
}

TEST(Nam, ReportedLatencyAtCommonHostRates) {
    const auto at441 = load("wavenet.nam", 44100.0, 64);
    const auto at96 = load("wavenet.nam", 96000.0, 64);
    ASSERT_TRUE(at441 && at96);
    std::printf("[nam] latency: 44.1 kHz %u samples (%.2f ms), 96 kHz %u samples (%.2f ms)\n",
                at441->latencySamples(), 1000.0 * at441->latencySamples() / 44100.0, at96->latencySamples(),
                1000.0 * at96->latencySamples() / 96000.0);
    EXPECT_LT(at441->latencySamples(), 128u);
    EXPECT_LT(at96->latencySamples(), 256u);
}

// --- Reset ---------------------------------------------------------------------

TEST(Nam, ResetReproducesTheOutputOfAFreshProcessor) {
    for (const double sr : {48000.0, 44100.0}) {
        for (const char* name : kFixtures) {
            const auto fresh = load(name, sr, 128);
            const auto reused = load(name, sr, 128);
            ASSERT_TRUE(fresh && reused);
            const auto in = noise(static_cast<std::size_t>(sr / 10), 0.5f, 3);
            run(*reused, noise(5000, 0.8f, 99), 100); // dirty the state
            reused->reset();
            const auto a = run(*fresh, in, 128);
            const auto b = run(*reused, in, 128);
            for (std::size_t i = 0; i < in.size(); ++i) ASSERT_EQ(a[i], b[i]) << name << " @" << sr << " " << i;
            reused->reset();
            const auto c = run(*reused, in, 128);
            for (std::size_t i = 0; i < in.size(); ++i) ASSERT_EQ(a[i], c[i]) << name << " @" << sr << " " << i;
        }
    }
}

// --- Real-time safety --------------------------------------------------------------

TEST(Nam, ProcessAndResetNeverAllocate) {
    constexpr std::uint32_t kMax = 512;
    for (const double sr : {48000.0, 44100.0, 96000.0}) {
        for (const char* name : kFixtures) {
            const auto p = load(name, sr, kMax);
            ASSERT_NE(p, nullptr);
            const auto in = noise(20000, 0.5f, 1);
            std::vector<float> out(in.size());
            const std::uint32_t sizes[] = {1, 7, 64, kMax, 3, kMax - 1, 128, 1, 33};
            Eigen::internal::set_is_malloc_allowed(false); // asserts on Eigen heap use (non-NDEBUG builds)
            hep::test::AllocationGuard guard;
            std::size_t pos = 0;
            for (int round = 0; round < 4; ++round) {
                for (const auto n : sizes) {
                    p->process(in.data() + pos, out.data() + pos, n);
                    pos += n;
                }
                p->reset();
            }
            p->process(out.data(), out.data(), 64); // in place
            const auto allocations = guard.count();
            Eigen::internal::set_is_malloc_allowed(true);
            EXPECT_EQ(allocations, 0u) << name << " @" << sr;
        }
    }
}

// --- Micro-benchmark (prints only) ---------------------------------------------------

TEST(Nam, BenchmarkMicrosecondsPer64FrameBlock) {
    constexpr std::uint32_t kBlock = 64;
    constexpr int kBlocks = 500;
    for (const char* name : kFixtures) {
        for (const double sr : {48000.0, 44100.0}) {
            const auto p = load(name, sr, kBlock);
            ASSERT_NE(p, nullptr);
            const auto in = noise(kBlock, 0.3f, 2);
            std::vector<float> out(kBlock);
            for (int i = 0; i < 100; ++i) p->process(in.data(), out.data(), kBlock);
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < kBlocks; ++i) p->process(in.data(), out.data(), kBlock);
            const std::chrono::duration<double, std::micro> dt = std::chrono::steady_clock::now() - t0;
            const double perBlock = dt.count() / kBlocks;
            const double budget = 1e6 * kBlock / sr;
            std::printf("[nam-bench] %-26s @%6.0f Hz: %7.2f us / 64-frame block (%.1f%% of %.0f us)\n", name, sr,
                        perBlock, 100.0 * perBlock / budget, budget);
            EXPECT_TRUE(std::isfinite(out[0]));
        }
    }
}
