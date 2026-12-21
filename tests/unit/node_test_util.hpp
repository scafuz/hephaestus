#pragma once

// Helpers for single-node tests: prepare with defaults, run constant input.

#include "hep/engine/node.hpp"

#include <gtest/gtest.h>

#include <memory>
#include <stdexcept>
#include <string>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <numbers>
#include <string_view>
#include <vector>

namespace hep::test {

inline constexpr double kSr = 48000.0;
inline constexpr std::uint32_t kBlock = 64;

// prepare → all params at their default → reset.
inline void initNode(Node& node) {
    node.prepare({kSr, kBlock});
    const auto& d = node.descriptor();
    for (std::uint32_t p = 0; p < d.params.size(); ++p) node.setParam(p, d.params[p].defaultValue);
    node.reset();
}

// Runs a mono node on `frames` samples (rounded up to whole blocks) of
// constant `value`; returns its output.
inline std::vector<float> runMono(Node& node, float value, std::uint32_t frames) {
    std::vector<float> in(kBlock, value), out(kBlock), all;
    for (std::uint32_t pos = 0; pos < frames; pos += kBlock) {
        const float* ip[1] = {in.data()};
        float* op[1] = {out.data()};
        node.process({kBlock}, {ip, 1}, {op, 1});
        all.insert(all.end(), out.begin(), out.end());
    }
    return all;
}

// Sets a parameter by id (fails the test when the id is unknown).
inline void setById(Node& node, std::string_view id, double value) {
    const auto index = node.descriptor().findParam(id);
    if (!index) throw std::invalid_argument(std::string(id));
    node.setParam(*index, value);
}

inline float sineAt(double hz, std::uint32_t n, double amp = 0.5) {
    return static_cast<float>(amp * std::sin(2.0 * std::numbers::pi * hz * n / kSr));
}

using StereoOut = std::array<std::vector<float>, 2>;

// Renders `frames` samples of gen(n) (the same signal on every input) through
// a node with 1 or 2 inputs and 2 outputs, in blocks of `block` frames at
// tempo `bpm`. onBlock(pos) runs before each block (parameter changes).
struct RenderOptions {
    std::uint32_t block = kBlock;
    std::function<double(std::uint32_t)> bpm = [](std::uint32_t) { return 120.0; };
    std::function<void(std::uint32_t)> onBlock = [](std::uint32_t) {};
};

template <typename Gen> StereoOut render(Node& node, Gen gen, std::uint32_t frames, const RenderOptions& opt = {}) {
    std::vector<float> in(opt.block), l(opt.block), r(opt.block);
    StereoOut all;
    const std::uint32_t inputs = node.descriptor().numInputs;
    for (std::uint32_t pos = 0; pos < frames; pos += opt.block) {
        const std::uint32_t n = std::min(opt.block, frames - pos);
        opt.onBlock(pos);
        for (std::uint32_t i = 0; i < n; ++i) in[i] = gen(pos + i);
        const float* ip[2] = {in.data(), in.data()};
        float* op[2] = {l.data(), r.data()};
        ProcessContext ctx;
        ctx.frames = n;
        ctx.tempoBpm = opt.bpm(pos);
        node.process(ctx, {ip, inputs}, {op, 2});
        all[0].insert(all[0].end(), l.begin(), l.begin() + n);
        all[1].insert(all[1].end(), r.begin(), r.begin() + n);
    }
    return all;
}

// Largest sample-to-sample step of x from `from` on.
inline float maxStep(const std::vector<float>& x, std::size_t from = 1) {
    float m = 0.0f;
    for (std::size_t i = std::max<std::size_t>(from, 1); i < x.size(); ++i) m = std::max(m, std::fabs(x[i] - x[i - 1]));
    return m;
}

inline double rms(const std::vector<float>& x, std::size_t from = 0, std::size_t to = 0) {
    if (to == 0 || to > x.size()) to = x.size();
    double e = 0.0;
    for (std::size_t i = from; i < to; ++i) e += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    return std::sqrt(e / static_cast<double>(std::max<std::size_t>(to - from, 1)));
}

// RMS over consecutive windows of `window` samples.
inline std::vector<double> envelope(const std::vector<float>& x, std::size_t window, std::size_t from = 0) {
    std::vector<double> env;
    for (std::size_t i = from; i + window <= x.size(); i += window) env.push_back(rms(x, i, i + window));
    return env;
}

// Pearson correlation of a and b at lag `lag` (b shifted).
inline double correlation(const std::vector<double>& a, const std::vector<double>& b, std::size_t lag = 0) {
    const std::size_t n = std::min(a.size(), b.size() - std::min(lag, b.size()));
    double ma = 0.0, mb = 0.0;
    for (std::size_t i = 0; i < n; ++i) { ma += a[i]; mb += b[i + lag]; }
    ma /= static_cast<double>(n);
    mb /= static_cast<double>(n);
    double sab = 0.0, saa = 0.0, sbb = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        sab += (a[i] - ma) * (b[i + lag] - mb);
        saa += (a[i] - ma) * (a[i] - ma);
        sbb += (b[i + lag] - mb) * (b[i + lag] - mb);
    }
    return sab / std::sqrt(saa * sbb + 1e-30);
}

// Every model of a node: finite and audible on a 220 Hz sine.
inline void expectModelsAudible(const std::function<std::unique_ptr<Node>()>& make) {
    const auto probe = make();
    const auto& model = probe->descriptor().params[*probe->descriptor().findParam("model")];
    for (std::size_t m = 0; m < model.enumLabels.size(); ++m) {
        auto node = make();
        initNode(*node);
        setById(*node, "model", static_cast<double>(m));
        node->reset();
        const StereoOut y = render(*node, [](std::uint32_t n) { return sineAt(220.0, n); }, 24000);
        for (const auto& ch : y) {
            for (float v : ch) ASSERT_TRUE(std::isfinite(v)) << model.enumLabels[m];
            EXPECT_GT(rms(ch, 12000), 0.05) << model.enumLabels[m];
            EXPECT_LT(rms(ch, 12000), 1.0) << model.enumLabels[m];
        }
    }
}

// Sync on, 1/4: at 120 BPM the LFO runs at 2 Hz, at 60 BPM at 1 Hz. The synced
// node must render exactly what the free node renders at those rates.
inline void expectSyncFollowsTempo(const std::function<std::unique_ptr<Node>()>& make) {
    constexpr std::uint32_t kChange = 24000; // a block boundary
    auto synced = make();
    initNode(*synced);
    setById(*synced, "sync", 1.0);
    setById(*synced, "division", 3.0); // 1/4
    synced->reset();
    auto free = make();
    initNode(*free);
    setById(*free, "rate", 2.0);
    free->reset();
    const auto gen = [](std::uint32_t n) { return sineAt(330.0, n); };
    RenderOptions a;
    a.bpm = [](std::uint32_t pos) { return pos < kChange ? 120.0 : 60.0; };
    RenderOptions b;
    b.onBlock = [&](std::uint32_t pos) { if (pos == kChange) setById(*free, "rate", 1.0); };
    const StereoOut ys = render(*synced, gen, 2 * kChange, a);
    const StereoOut yf = render(*free, gen, 2 * kChange, b);
    for (int c = 0; c < 2; ++c)
        for (std::size_t i = 0; i < ys[c].size(); ++i) ASSERT_EQ(ys[c][i], yf[c][i]) << "channel " << c << " sample " << i;
}

// Same output with 64- and 7-frame blocks, every model, sync on.
inline void expectBlockSizeIndependent(const std::function<std::unique_ptr<Node>()>& make) {
    const auto probe = make();
    const auto models = probe->descriptor().params[*probe->descriptor().findParam("model")].enumLabels.size();
    for (std::size_t m = 0; m < models; ++m) {
        StereoOut y[2];
        const std::uint32_t blocks[2] = {64, 7};
        for (int k = 0; k < 2; ++k) {
            auto node = make();
            initNode(*node);
            setById(*node, "model", static_cast<double>(m));
            if (node->descriptor().findParam("sync")) setById(*node, "sync", 1.0);
            node->reset();
            RenderOptions opt;
            opt.block = blocks[k];
            y[k] = render(*node, [](std::uint32_t n) { return sineAt(220.0, n) + sineAt(3100.0, n, 0.2); }, 19200, opt);
        }
        for (int c = 0; c < 2; ++c)
            for (std::size_t i = 0; i < y[0][c].size(); ++i) ASSERT_EQ(y[0][c][i], y[1][c][i]) << "model " << m << " sample " << i;
    }
}

// Switching models every 0.25 s while a 220 Hz sine plays: no sample step
// larger than the largest any model makes on its own (plus a small margin;
// a 0.5-amplitude 220 Hz sine steps by up to 0.0144).
inline void expectModelSwitchIsSmooth(const std::function<std::unique_ptr<Node>()>& make) {
    constexpr std::uint32_t kSegment = 12032; // a block boundary every 0.25 s
    const auto gen = [](std::uint32_t n) { return sineAt(220.0, n); };
    const auto probe = make();
    const auto models = probe->descriptor().params[*probe->descriptor().findParam("model")].enumLabels.size();
    float steady = 0.0f;
    for (std::size_t m = 0; m < models; ++m) {
        auto node = make();
        initNode(*node);
        setById(*node, "model", static_cast<double>(m));
        node->reset();
        const StereoOut y = render(*node, gen, kSegment * 4);
        for (const auto& ch : y) steady = std::max(steady, maxStep(ch, 4800));
    }
    auto node = make();
    initNode(*node);
    RenderOptions opt;
    std::size_t next = 0;
    opt.onBlock = [&](std::uint32_t pos) {
        if (pos > 0 && pos % kSegment == 0) setById(*node, "model", static_cast<double>(++next % models));
    };
    const StereoOut y = render(*node, gen, kSegment * 8, opt);
    EXPECT_GE(next, 7u);
    for (const auto& ch : y) EXPECT_LT(maxStep(ch, 4800), steady * 1.2f + 0.003f) << "steady max step " << steady;
}

} // namespace hep::test
