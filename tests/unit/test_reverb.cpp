#include "hep/dsp/svf.hpp"
#include "hep/engine/nodes/reverb_node.hpp"
#include "alloc_guard.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using hep::nodes::ReverbNode;
using hep::test::kSr;
constexpr double kPi = 3.14159265358979323846;

namespace {

enum Model : int { kRoom = 0, kHall, kPlate, kSpring, kAmbient, kShimmer };

using Params = std::vector<std::pair<std::string, double>>;

struct Stereo {
    std::vector<float> l, r;
};

void setParam(hep::Node& node, const std::string& id, double value) {
    const auto index = node.descriptor().findParam(id);
    ASSERT_TRUE(index.has_value()) << id;
    node.setParam(*index, value);
}

// Defaults, then `params`; fully wet with an open tone and no pre-delay unless overridden.
std::unique_ptr<ReverbNode> makeReverb(const Params& params, std::uint32_t inputs = 1) {
    auto node = std::make_unique<ReverbNode>(inputs);
    node->prepare({kSr, 256});
    const auto& d = node->descriptor();
    for (std::uint32_t p = 0; p < d.params.size(); ++p) node->setParam(p, d.params[p].defaultValue);
    const Params base{{"mix", 100.0}, {"predelay_ms", 0.0}, {"low_cut", 20.0}, {"high_cut", 20000.0}};
    for (const auto& [id, v] : base) setParam(*node, id, v);
    for (const auto& [id, v] : params) setParam(*node, id, v);
    node->reset();
    return node;
}

Stereo render(hep::Node& node, const std::vector<float>& in, std::uint32_t block = 64, double bpm = 120.0) {
    Stereo out{std::vector<float>(in.size()), std::vector<float>(in.size())};
    for (std::size_t pos = 0; pos < in.size(); pos += block) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, in.size() - pos));
        const float* ins[1] = {in.data() + pos};
        float* outs[2] = {out.l.data() + pos, out.r.data() + pos};
        hep::ProcessContext ctx{};
        ctx.frames = n;
        ctx.tempoBpm = bpm;
        node.process(ctx, {ins, 1}, {outs, 2});
    }
    return out;
}

std::vector<float> impulse(double seconds) {
    std::vector<float> x(static_cast<std::size_t>(seconds * kSr), 0.0f);
    x[0] = 1.0f;
    return x;
}

std::vector<float> sine(double hz, double seconds, float amp = 0.5f) {
    std::vector<float> x(static_cast<std::size_t>(seconds * kSr));
    for (std::size_t i = 0; i < x.size(); ++i) {
        x[i] = amp * static_cast<float>(std::sin(2.0 * kPi * hz * static_cast<double>(i) / kSr));
    }
    return x;
}

double d(float x) { return static_cast<double>(x); }

std::vector<double> energy(const Stereo& s) {
    std::vector<double> e(s.l.size());
    for (std::size_t i = 0; i < e.size(); ++i) {
        e[i] = d(s.l[i]) * d(s.l[i]) + d(s.r[i]) * d(s.r[i]);
    }
    return e;
}

// RT60 from the Schroeder energy decay curve: slope of the −hi…−lo dB range
// (default T20: −5…−25 dB), extrapolated to 60 dB.
double measureRt60(const Stereo& ir, double hi = 5.0, double lo = 25.0) {
    const auto e = energy(ir);
    std::vector<double> edc(e.size());
    double acc = 0.0;
    for (std::size_t i = e.size(); i-- > 0;) edc[i] = (acc += e[i]);
    std::size_t t5 = 0;
    std::size_t t25 = 0;
    for (std::size_t i = 0; i < edc.size(); ++i) {
        const double db = 10.0 * std::log10(edc[i] / edc[0] + 1e-30);
        if (t5 == 0 && db <= -hi) t5 = i;
        if (db <= -lo) {
            t25 = i;
            break;
        }
    }
    return 60.0 / (lo - hi) * static_cast<double>(t25 - t5) / kSr;
}

double sum(const std::vector<double>& v, std::size_t from, std::size_t to) {
    double s = 0.0;
    for (std::size_t i = from; i < std::min(to, v.size()); ++i) s += v[i];
    return s;
}

// Normalised echo density (Abel & Huang): share of samples beyond one standard
// deviation in a window, over the Gaussian share (1 = fully diffuse).
double echoDensity(const std::vector<float>& x, std::size_t from, std::size_t to) {
    double var = 0.0;
    for (std::size_t i = from; i < to; ++i) var += d(x[i]) * d(x[i]);
    const double sd = std::sqrt(var / static_cast<double>(to - from));
    std::size_t outside = 0;
    for (std::size_t i = from; i < to; ++i) outside += std::fabs(d(x[i])) > sd ? 1 : 0;
    return static_cast<double>(outside) / static_cast<double>(to - from) / 0.3173;
}

// Energy-weighted arrival time (seconds) of a band of `x` within [0, window).
double bandCentroid(const std::vector<float>& x, double hz, bool lowpass, double window) {
    hep::dsp::Svf f;
    f.setCoeffs(kSr, hz, lowpass ? 0.707 : 2.0);
    const auto n = static_cast<std::size_t>(window * kSr);
    double num = 0.0;
    double den = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const auto o = f.process(x[i]);
        const double v = d(lowpass ? o.low : o.band);
        num += v * v * static_cast<double>(i);
        den += v * v;
    }
    return num / den / kSr;
}

// Amplitude of `hz` in x[from, to) (Goertzel).
double toneLevel(const std::vector<float>& x, double hz, std::size_t from, std::size_t to) {
    const double w = 2.0 * kPi * hz / kSr;
    const double c = 2.0 * std::cos(w);
    double s1 = 0.0;
    double s2 = 0.0;
    for (std::size_t i = from; i < to; ++i) {
        const double s0 = d(x[i]) + c * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return std::sqrt(s1 * s1 + s2 * s2 - c * s1 * s2) / static_cast<double>(to - from);
}

} // namespace

TEST(Reverb, DescriptorStartsWithModelAndUsesSeconds) {
    const ReverbNode node;
    const auto& d = node.descriptor();
    ASSERT_FALSE(d.params.empty());
    EXPECT_EQ(d.params[0].id, "model");
    EXPECT_EQ(d.params[0].enumLabels.size(), 6u);
    const auto decay = d.findParam("decay");
    ASSERT_TRUE(decay.has_value());
    EXPECT_EQ(d.params[*decay].unit, "s");
    for (const char* id : {"predelay_ms", "damping", "mix", "width", "size", "diffusion", "modulation", "low_cut",
                           "high_cut", "shimmer", "sync", "division", "kill_dry", "bass", "crossover", "ducking"}) {
        EXPECT_TRUE(d.findParam(id).has_value()) << id;
    }
    EXPECT_EQ(d.version, 3u);
    EXPECT_EQ(d.params[*d.findParam("low_cut")].defaultValue, 150.0); // guitar reverbs: keep the low end clean
}

TEST(Reverb, HallRt60MatchesDecay) {
    for (const double decay : {1.0, 3.0}) {
        auto node = makeReverb({{"model", kHall}, {"decay", decay}, {"damping", 0.0}});
        const double rt = measureRt60(render(*node, impulse(decay * 2.0 + 0.5)));
        EXPECT_NEAR(rt, decay, 0.25 * decay) << "decay " << decay;
    }
}

TEST(Reverb, EveryModelDecaysNearItsSetting) {
    // −10…−30 dB: past Room's early reflections, the tail proper.
    for (const int model : {kRoom, kPlate, kSpring, kAmbient}) {
        auto node = makeReverb({{"model", model}, {"decay", 2.0}, {"damping", 0.0}});
        const double rt = measureRt60(render(*node, impulse(4.5)), 10.0, 30.0);
        EXPECT_NEAR(rt, 2.0, 0.6) << "model " << model;
    }
}

TEST(Reverb, RoomHasMoreEarlyEnergyAndPlateBuildsDensityFaster) {
    auto room = makeReverb({{"model", kRoom}, {"decay", 1.5}});
    auto plate = makeReverb({{"model", kPlate}, {"decay", 1.5}});
    const auto roomIr = render(*room, impulse(3.0));
    const auto plateIr = render(*plate, impulse(3.0));
    const auto early = static_cast<std::size_t>(0.08 * kSr);
    const auto er = energy(roomIr);
    const auto ep = energy(plateIr);
    const double roomShare = sum(er, 0, early) / sum(er, 0, er.size());
    const double plateShare = sum(ep, 0, early) / sum(ep, 0, ep.size());
    EXPECT_GT(roomShare, plateShare);

    const auto from = static_cast<std::size_t>(0.002 * kSr);
    const auto to = static_cast<std::size_t>(0.030 * kSr);
    EXPECT_GT(echoDensity(plateIr.l, from, to), echoDensity(roomIr.l, from, to));
}

TEST(Reverb, SpringIsDispersive) {
    // Highs and lows of the first spring round trips arrive at different times;
    // in the hall they arrive together.
    auto spread = [](int model) {
        auto node = makeReverb({{"model", model}, {"decay", 1.0}});
        const auto ir = render(*node, impulse(0.2));
        return bandCentroid(ir.l, 3500.0, false, 0.06) - bandCentroid(ir.l, 300.0, true, 0.06);
    };
    const double spring = spread(kSpring);
    const double hall = spread(kHall);
    EXPECT_GT(std::fabs(spring), 0.003) << "spring spread " << spring;
    EXPECT_GT(std::fabs(spring), 2.0 * std::fabs(hall)) << "hall spread " << hall;
}

TEST(Reverb, ShimmerAddsTheOctaveAbove) {
    auto octave = [](double amount) {
        auto node = makeReverb({{"model", kShimmer}, {"decay", 4.0}, {"shimmer", amount}, {"damping", 20.0}});
        const auto out = render(*node, sine(440.0, 3.0));
        const auto from = static_cast<std::size_t>(2.0 * kSr);
        return toneLevel(out.l, 880.0, from, out.l.size()) + toneLevel(out.r, 880.0, from, out.r.size());
    };
    const double none = octave(0.0);
    const double half = octave(50.0);
    const double full = octave(100.0);
    EXPECT_GT(half, 3.0 * none);
    EXPECT_GT(full, half);
}

TEST(Reverb, EveryModelStableAtExtremeSettings) {
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> noise(-0.5f, 0.5f);
    std::vector<float> in(static_cast<std::size_t>(25.0 * kSr), 0.0f);
    for (std::size_t i = 0; i < static_cast<std::size_t>(20.0 * kSr); ++i) in[i] = noise(rng);
    const std::vector<std::pair<int, double>> cases{{kRoom, 100.0},   {kHall, 100.0},    {kPlate, 100.0},
                                                    {kSpring, 100.0}, {kAmbient, 100.0}, {kShimmer, 25.0},
                                                    {kShimmer, 50.0}, {kShimmer, 100.0}};
    for (const auto& [model, shimmer] : cases) {
        auto node = makeReverb({{"model", model}, {"decay", 20.0}, {"shimmer", shimmer}, {"modulation", 100.0},
                                {"diffusion", 100.0}, {"damping", 0.0}, {"size", 100.0}});
        const auto out = render(*node, in, 256);
        double peak = 0.0;
        for (std::size_t i = 0; i < out.l.size(); ++i) {
            ASSERT_TRUE(std::isfinite(out.l[i]) && std::isfinite(out.r[i])) << "model " << model << " at " << i;
            peak = std::max({peak, static_cast<double>(std::fabs(out.l[i])), static_cast<double>(std::fabs(out.r[i]))});
        }
        EXPECT_LT(peak, 8.0) << "model " << model;
        // Once the input stops the tail only falls.
        const auto e = energy(out);
        const auto s = static_cast<std::size_t>(kSr);
        EXPECT_LT(sum(e, 24 * s, 25 * s), sum(e, 20 * s, 21 * s)) << "model " << model;
    }
}

TEST(Reverb, MixZeroIsExactlyDry) {
    for (int model = kRoom; model <= kShimmer; ++model) {
        auto node = makeReverb({{"model", model}, {"mix", 0.0}});
        const auto in = sine(330.0, 0.5);
        const auto out = render(*node, in);
        for (std::size_t i = 0; i < in.size(); ++i) {
            ASSERT_EQ(out.l[i], in[i]);
            ASSERT_EQ(out.r[i], in[i]);
        }
    }
}

TEST(Reverb, ModelSwitchDoesNotClickTheDry) {
    auto node = makeReverb({{"model", kHall}, {"mix", 50.0}});
    const auto in = sine(220.0, 1.0);
    const std::size_t half = in.size() / 2;
    const std::vector<float> first(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(half));
    const std::vector<float> second(in.begin() + static_cast<std::ptrdiff_t>(half), in.end());
    const auto a = render(*node, first);
    setParam(*node, "model", kSpring);
    const auto b = render(*node, second);
    auto maxStep = [](const std::vector<float>& x, std::size_t from, std::size_t to) {
        float m = 0.0f;
        for (std::size_t i = from + 1; i < to; ++i) m = std::max(m, std::fabs(x[i] - x[i - 1]));
        return m;
    };
    const float before = maxStep(a.l, half / 2, half);
    const float during = maxStep(b.l, 0, static_cast<std::size_t>(0.1 * kSr));
    EXPECT_LT(during, 1.3f * before);
    // Mid-switch (wet silent) the dry half is still there.
    const auto quiet = static_cast<std::size_t>(0.015 * kSr);
    EXPECT_NEAR(b.l[quiet] - second[quiet], 0.0f, 0.02f); // mix 50 %: dry at unity
}

TEST(Reverb, OutputDoesNotDependOnBlockSize) {
    for (const int model : {kHall, kSpring, kShimmer, kRoom}) {
        auto x = sine(196.0, 1.5);
        x[100] += 1.0f;
        constexpr std::size_t kSwitchAt = 8960; // a multiple of 64 and 7
        auto run = [&](std::uint32_t block) {
            auto node = makeReverb({{"model", model}, {"modulation", 80.0}, {"mix", 40.0}});
            const std::vector<float> head(x.begin(), x.begin() + kSwitchAt);
            const std::vector<float> tail(x.begin() + kSwitchAt, x.end());
            auto a = render(*node, head, block);
            setParam(*node, "model", model == kHall ? kPlate : kHall);
            setParam(*node, "decay", 5.0);
            setParam(*node, "size", 90.0);
            const auto b = render(*node, tail, block);
            a.l.insert(a.l.end(), b.l.begin(), b.l.end());
            return a.l;
        };
        EXPECT_EQ(run(64), run(7)) << "model " << model;
    }
}

TEST(Reverb, TailLengthFollowsDecay) {
    for (const double decay : {0.5, 4.0}) {
        auto node = makeReverb({{"model", kHall}, {"decay", decay}});
        const std::uint32_t tail = node->tailSamples();
        EXPECT_GE(tail, static_cast<std::uint32_t>(decay * kSr));
        EXPECT_LE(tail, static_cast<std::uint32_t>((decay + 1.0) * kSr));
        const auto ir = render(*node, impulse(static_cast<double>(tail) / kSr + 0.5));
        const auto e = energy(ir);
        const double peak = *std::max_element(e.begin(), e.end());
        const double after = *std::max_element(e.begin() + tail, e.end());
        EXPECT_LT(after, peak * 1e-5) << "decay " << decay; // below −50 dB of the peak
    }
}

TEST(Reverb, SyncedPreDelayFollowsTempo) {
    auto firstArrival = [](const Params& params, double bpm) {
        auto node = makeReverb(params);
        const auto ir = render(*node, impulse(0.4), 64, bpm);
        std::size_t first = 0;
        while (first < ir.l.size() && std::fabs(ir.l[first]) < 1e-6f && std::fabs(ir.r[first]) < 1e-6f) ++first;
        return first;
    };
    const std::size_t free0 = firstArrival({{"model", kPlate}}, 120.0);
    const std::size_t synced = firstArrival({{"model", kPlate}, {"sync", 1.0}, {"division", 9.0}}, 120.0); // 1/16
    EXPECT_EQ(synced, free0 + static_cast<std::size_t>(0.125 * kSr));
    const std::size_t faster = firstArrival({{"model", kPlate}, {"sync", 1.0}, {"division", 9.0}}, 240.0);
    EXPECT_EQ(faster, free0 + static_cast<std::size_t>(0.0625 * kSr));
}

TEST(Reverb, ParamSweepsNeverAllocateOrBlowUp) {
    auto node = makeReverb({});
    const auto& d = node->descriptor();
    const auto x = sine(150.0, 0.005); // one block within maxBlockFrames
    std::vector<float> l(x.size()), r(x.size());
    bool finite = true;
    std::size_t allocations = 0;
    {
        const hep::test::AllocationGuard guard;
        for (std::uint32_t p = 0; p < d.params.size(); ++p) {
            for (const double v : {d.params[p].minValue, d.params[p].maxValue, d.params[p].defaultValue}) {
                node->setParam(p, v);
                const float* ins[1] = {x.data()};
                float* outs[2] = {l.data(), r.data()};
                hep::ProcessContext ctx{};
                ctx.frames = static_cast<std::uint32_t>(x.size());
                node->process(ctx, {ins, 1}, {outs, 2});
                for (std::size_t i = 0; i < l.size(); ++i) {
                    finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]);
                }
            }
        }
        node->reset();
        allocations = guard.count();
    }
    EXPECT_TRUE(finite);
    EXPECT_EQ(allocations, 0u);
}

// --- v3: mix law, kill dry, bass decay, ducking --------------------------------------

TEST(ReverbMix, DryStaysAtUnityUpToHalfAndKillDryRemovesIt) {
    for (const auto& [mix, kill, dry] : {std::tuple{50.0, 0.0, 1.0f}, std::tuple{75.0, 0.0, 0.5f}, std::tuple{30.0, 1.0, 0.0f}}) {
        auto node = makeReverb({{"mix", mix}, {"kill_dry", kill}, {"predelay_ms", 20.0}});
        const auto out = render(*node, impulse(0.05));
        EXPECT_EQ(out.l[0], dry) << mix; // the reverb has not started yet
    }
}

namespace {
// RT60 of one band of the impulse response: low-pass (lowpass) or band-pass.
double bandRt60(const Params& params, double hz, bool lowpass) {
    auto node = makeReverb(params);
    const Stereo ir = render(*node, impulse(5.0));
    Stereo band{ir.l, ir.r};
    for (auto* ch : {&band.l, &band.r}) {
        hep::dsp::Svf f;
        f.setCoeffs(kSr, hz, lowpass ? 0.707 : 2.0);
        for (auto& v : *ch) v = lowpass ? f.process(v).low : f.process(v).band;
    }
    return measureRt60(band);
}
} // namespace

TEST(ReverbBass, BassMultiplierStretchesOnlyTheLowDecay) {
    const Params base{{"model", kHall}, {"decay", 1.0}, {"damping", 0.0}, {"crossover", 400.0}};
    Params longBass = base;
    longBass.emplace_back("bass", 2.0);
    const double low = bandRt60(longBass, 80.0, true) / bandRt60(base, 80.0, true);
    const double high = bandRt60(longBass, 4000.0, false) / bandRt60(base, 4000.0, false);
    EXPECT_NEAR(low, 2.0, 0.4);
    EXPECT_NEAR(high, 1.0, 0.15);
}

TEST(ReverbDucking, TailComesDownWhileYouPlay) {
    const auto tail = [](double duckDb) {
        auto node = makeReverb({{"ducking", duckDb}});
        const auto out = render(*node, sine(220.0, 1.5));
        double e = 0.0;
        for (std::size_t i = out.l.size() / 2; i < out.l.size(); ++i) e += d(out.l[i]) * d(out.l[i]);
        return e;
    };
    EXPECT_LT(tail(-18.0), 0.05 * tail(0.0));
}
