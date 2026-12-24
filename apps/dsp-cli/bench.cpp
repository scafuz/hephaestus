// `dsp-cli bench`: per-callback timing of a graph (spec §6.2).
//
// This measures DSP cost on the build machine without a device. It is a
// development benchmark, not a real-time qualification: no backend, no
// conversion, no scheduling. Results are labelled accordingly.

#include "cli_common.hpp"

#if defined(_WIN32)
#include <cstdlib>
#else
#include <sys/utsname.h>
#endif

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>

namespace hep::cli {
namespace {

// Targets from spec §6.2 (T): P99.9 ≤ 70 % of the period, max ≤ 90 %.
constexpr double kP999BudgetRatio = 0.70;
constexpr double kMaxBudgetRatio = 0.90;
constexpr double kWarmupSeconds = 1.0;

double percentile(const std::vector<double>& sorted, double p) {
    if (sorted.empty()) return 0.0;
    const auto idx = static_cast<std::size_t>(p * static_cast<double>(sorted.size() - 1) + 0.5);
    return sorted[std::min(idx, sorted.size() - 1)];
}

std::string platformName() {
#if defined(_WIN32)
    char* arch = nullptr;
    std::size_t size = 0;
    std::string name = "Windows";
    if (_dupenv_s(&arch, &size, "PROCESSOR_ARCHITECTURE") == 0 && arch != nullptr) name += std::string(" ") + arch;
    std::free(arch);
    return name;
#else
    utsname u{};
    if (uname(&u) != 0) return "unknown";
    return std::string(u.sysname) + " " + u.release + " " + u.machine;
#endif
}

std::string compilerName() {
#if defined(_MSC_VER) && !defined(__clang__)
    return "MSVC " + std::to_string(_MSC_FULL_VER);
#else
    return __VERSION__;
#endif
}

struct Signal {
    std::vector<std::vector<float>> data;
    std::vector<const float*> in;
    std::vector<float*> out;
};

Signal makeSignal(std::uint32_t inputs, std::uint32_t outputs, std::uint32_t frames) {
    Signal s;
    std::mt19937 rng(1234);
    std::uniform_real_distribution<float> dist(-0.5f, 0.5f);
    s.data.assign(inputs + outputs, std::vector<float>(frames));
    for (std::uint32_t c = 0; c < inputs; ++c) {
        for (float& v : s.data[c]) v = dist(rng);
        s.in.push_back(s.data[c].data());
    }
    for (std::uint32_t c = 0; c < outputs; ++c) s.out.push_back(s.data[inputs + c].data());
    return s;
}

} // namespace

int cmdBench(const Args& args) {
    if (args.positional().size() != 1) {
        throw std::invalid_argument("expected <graph.json>");
    }
    const double sr = args.number("sr", 48000.0);
    const std::uint32_t block = args.uint("block", 32, 1, 8192);
    const double seconds = args.number("seconds", 10.0);
    if (sr <= 0.0 || seconds <= 0.0 || seconds > 86400.0) {
        throw std::invalid_argument("--sr must be > 0 and --seconds in (0, 86400]");
    }

    LoadedGraph loaded = loadGraph(args.positional()[0], PrepareSpec{sr, block}, args);
    const std::uint32_t nodes = loaded.graph->nodeCount();
    Engine engine;
    engine.publish(std::move(loaded.graph));
    Signal sig = makeSignal(loaded.desc.numInputs, loaded.desc.numOutputs, block);
    const auto nIn = static_cast<std::uint32_t>(sig.in.size());
    const auto nOut = static_cast<std::uint32_t>(sig.out.size());

    const auto warmup = static_cast<std::size_t>(kWarmupSeconds * sr / block) + 1;
    for (std::size_t i = 0; i < warmup; ++i) {
        engine.process(sig.in.data(), nIn, sig.out.data(), nOut, block);
    }
    engine.collectGarbage();

    const auto calls = static_cast<std::size_t>(seconds * sr / block) + 1;
    std::vector<double> us(calls);
    using clock = std::chrono::steady_clock;
    for (std::size_t i = 0; i < calls; ++i) {
        const auto t0 = clock::now();
        engine.process(sig.in.data(), nIn, sig.out.data(), nOut, block);
        us[i] = std::chrono::duration<double, std::micro>(clock::now() - t0).count();
    }
    std::sort(us.begin(), us.end());

    const double budget = block / sr * 1e6;
    const double p999 = percentile(us, 0.999);
    const double maxUs = us.back();
    const nlohmann::json report = {
        {"kind", "offline-dsp-bench"},
        {"note", "DSP cost only, no audio device: not a real-time qualification"},
        {"platform", platformName()},
        {"compiler", compilerName()},
        {"graph", args.positional()[0]},
        {"nodes", nodes},
        {"sample_rate", sr},
        {"block_frames", block},
        {"inputs", nIn},
        {"outputs", nOut},
        {"callbacks", calls},
        {"budget_us", budget},
        {"p50_us", percentile(us, 0.50)},
        {"p95_us", percentile(us, 0.95)},
        {"p99_us", percentile(us, 0.99)},
        {"p999_us", p999},
        {"max_us", maxUs},
        {"p999_budget_ratio", p999 / budget},
        {"max_budget_ratio", maxUs / budget},
        {"within_spec_targets", p999 <= kP999BudgetRatio * budget && maxUs <= kMaxBudgetRatio * budget},
    };
    std::cout << report.dump(2) << "\n";
    if (const std::string path = args.text("json", ""); !path.empty()) {
        std::ofstream f(path);
        if (!f) {
            throw std::runtime_error("cannot write '" + path + "'");
        }
        f << report.dump(2) << "\n";
    }
    return kExitOk;
}

} // namespace hep::cli
