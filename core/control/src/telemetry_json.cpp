#include "hep/control/telemetry_json.hpp"

#include "hep/dsp/gain.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>

namespace hep::control {
namespace {

using json = nlohmann::json;

// One decimal is enough for meters and keeps ~15 Hz messages small.
double round1(double v) { return std::round(v * 10.0) / 10.0; }
double toDb(double linear) { return round1(linear > 0.0 ? std::max(dsp::gainToDb(linear), dsp::kSilenceDb) : dsp::kSilenceDb); }

template <typename T> void dropOlder(std::deque<T>& q, double limitMs, double (*at)(const T&)) {
    while (!q.empty() && at(q.front()) < limitMs) q.pop_front();
}

// Whole dB for the bands (a display), one decimal for the marks.
json analysisJson(const NodeReading& n) {
    json bands = json::array();
    for (const float b : n.bands) bands.push_back(std::isfinite(b) ? std::max(std::round(static_cast<double>(b)), -120.0) : -120.0);
    json marks = json::array();
    for (const auto& [hz, db] : n.marks) marks.push_back({std::round(static_cast<double>(hz)), round1(static_cast<double>(db))});
    return {{"lo", n.bandLoHz}, {"hi", n.bandHiHz}, {"bands", std::move(bands)}, {"notches", std::move(marks)}};
}

} // namespace

TelemetryAggregator::Levels TelemetryAggregator::advance(LevelState& s, const LevelReading& now, double nowMs) {
    // The first reading counts everything since the meter started (clips included).
    if (resetRequested_) {
        s.clipBase = now.clips;
        s.holdPeak = 0.0f;
    }
    // Cumulative counters may restart only if the engine is recreated; treat a decrease as a fresh start.
    const bool restarted = now.samples < s.last.samples;
    const double rawSum = restarted ? now.sumSquares : now.sumSquares - s.last.sumSquares;
    const double dSum = std::isfinite(rawSum) ? rawSum : 0.0;
    const std::uint64_t dSamples = restarted ? now.samples : now.samples - s.last.samples;
    s.last = now;
    if (dSamples > 0) s.windows.push_back({nowMs, std::max(dSum, 0.0), dSamples});
    dropOlder<Window>(s.windows, nowMs - options_.rmsWindowMs, [](const Window& w) { return w.atMs; });

    double sum = 0.0;
    std::uint64_t samples = 0;
    for (const Window& w : s.windows) {
        sum += w.sumSquares;
        samples += w.samples;
    }
    if (now.peak >= s.holdPeak || nowMs - s.holdAtMs > options_.peakHoldMs) {
        s.holdPeak = now.peak;
        s.holdAtMs = nowMs;
    }
    const double rms = samples > 0 ? std::sqrt(sum / static_cast<double>(samples)) : 0.0;
    return {toDb(static_cast<double>(now.peak)), toDb(rms), toDb(static_cast<double>(s.holdPeak)), now.clips >= s.clipBase ? now.clips - s.clipBase : 0};
}

std::pair<double, double> TelemetryAggregator::advanceCpu(CpuState& s, const TimingReading& now, double nowMs) {
    const std::uint64_t dCalls = now.calls >= s.last.calls ? now.calls - s.last.calls : 0;
    const std::uint64_t dNs = now.totalNs >= s.last.totalNs ? now.totalNs - s.last.totalNs : 0;
    s.last = now;
    if (dCalls > 0) s.maxima.emplace_back(nowMs, now.maxNs);
    dropOlder<std::pair<double, std::uint32_t>>(s.maxima, nowMs - options_.cpuWindowMs,
                                                [](const std::pair<double, std::uint32_t>& m) { return m.first; });
    std::uint32_t maxNs = 0;
    for (const auto& m : s.maxima) maxNs = std::max(maxNs, m.second);
    const double meanUs = dCalls > 0 ? static_cast<double>(dNs) / static_cast<double>(dCalls) / 1000.0 : 0.0;
    return {std::round(meanUs * 100.0) / 100.0, std::round(maxNs / 10.0) / 100.0};
}

void TelemetryAggregator::resetHolds() { resetRequested_ = true; }

std::string TelemetryAggregator::update(const TelemetrySnapshot& snap, const HostStatus& host, double nowMs) {
    if (snap.generation != generation_) {
        generation_ = snap.generation; // new graph: node set may differ
        nodeIn_.clear();
        nodeOut_.clear();
        nodeCpu_.clear();
    }
    auto levelJson = [](const Levels& l) {
        return json{{"peak", l.peakDb}, {"rms", l.rmsDb}, {"hold", l.holdDb}, {"clips", l.clips}};
    };
    auto ports = [&](std::vector<LevelState>& states, const std::vector<LevelReading>& readings) {
        states.resize(readings.size());
        json arr = json::array();
        for (std::size_t i = 0; i < readings.size(); ++i) arr.push_back(levelJson(advance(states[i], readings[i], nowMs)));
        return arr;
    };
    json msg = {{"type", "telemetry"}, {"t", round1(nowMs)}, {"generation", snap.generation}};
    msg["inputs"] = ports(inputs_, snap.inputs);
    msg["outputs"] = ports(outputs_, snap.outputs);

    json nodes = json::object();
    for (const NodeReading& n : snap.nodes) {
        const auto [meanUs, maxUs] = advanceCpu(nodeCpu_[n.id], n.timing, nowMs);
        json meters = json::object();
        for (std::size_t m = 0; m < n.meters.size() && m < n.meterIds.size(); ++m) {
            meters[n.meterIds[m]] = std::isfinite(n.meters[m]) ? round1(static_cast<double>(n.meters[m])) : 0.0;
        }
        nodes[n.id] = {{"in", levelJson(advance(nodeIn_[n.id], n.input, nowMs))},
                       {"out", levelJson(advance(nodeOut_[n.id], n.output, nowMs))},
                       {"cpu", {{"meanUs", meanUs}, {"maxUs", maxUs}}},
                       {"meters", std::move(meters)}};
        if (!n.modIds.empty()) {
            json mods = json::object();
            for (std::size_t m = 0; m < n.mods.size() && m < n.modIds.size(); ++m) {
                // Full precision: a driven knob is drawn from it.
                mods[n.modIds[m]] = std::isfinite(n.mods[m]) ? static_cast<double>(n.mods[m]) : 0.0;
            }
            nodes[n.id]["mods"] = std::move(mods);
        }
        if (n.hasAnalysis) nodes[n.id]["analysis"] = analysisJson(n);
    }
    msg["nodes"] = std::move(nodes);
    const double budgetUs = host.sampleRate > 0.0 ? host.bufferFrames / host.sampleRate * 1e6 : 0.0;
    msg["engine"] = {{"latencySamples", snap.latencySamples},
                     {"blocks", snap.blocksProcessed},
                     {"nonFiniteSamples", snap.nonFiniteSamples}};
    msg["host"] = {{"running", host.running},
                   {"sampleRate", host.sampleRate},
                   {"bufferFrames", host.bufferFrames},
                   {"budgetUs", round1(budgetUs)},
                   {"callbacks", host.callbacks},
                   {"overloads", host.overloads},
                   {"maxCallbackUs", round1(host.maxCallbackUs)}};
    resetRequested_ = false;
    return msg.dump();
}

} // namespace hep::control
