#include "hep/engine/nodes/matrix_node.hpp"

#include "hep/dsp/gain.hpp"
#include "hep/engine/nodes/console_sections.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kSwitchMs = 10.0;
constexpr std::uint32_t kCrosspoints = MatrixNode::kMaxRows * MatrixNode::kMaxOutputs;
constexpr std::uint32_t kPerOutput = 3; // level, delay, mute

NodeDescriptor makeDescriptor(std::uint32_t rows, std::uint32_t outputs) {
    NodeDescriptor d;
    d.typeId = MatrixNode::kTypeId;
    d.name = "Mix Matrix";
    d.category = "console";
    d.description = "Console mix matrix: each output mixes the buses with its own level and alignment delay";
    d.numInputs = rows;
    d.numOutputs = outputs;
    for (std::uint32_t r = 1; r <= MatrixNode::kMaxRows; ++r) {
        for (std::uint32_t c = 1; c <= MatrixNode::kMaxOutputs; ++c) {
            const std::string id = "x_" + std::to_string(r) + "_" + std::to_string(c);
            d.params.push_back(continuousParam(id, "Row " + std::to_string(r) + " → out " + std::to_string(c), "dB",
                                               console::kOffDb, console::kMaxLevelDb, console::kOffDb, kSmoothingMs)
                                   .withStep(0.5).withGroup("Crosspoints"));
        }
    }
    for (std::uint32_t c = 1; c <= MatrixNode::kMaxOutputs; ++c) {
        const std::string n = std::to_string(c);
        d.params.push_back(continuousParam("out_" + n + "_level", "Out " + n + " level", "dB", console::kOffDb,
                                           console::kMaxLevelDb, 0.0, kSmoothingMs).withStep(0.1).withGroup("Outputs"));
        d.params.push_back(continuousParam("out_" + n + "_delay", "Out " + n + " delay", "ms", 0.0, MatrixNode::kMaxDelayMs,
                                           0.0, 0.0).withStep(0.1).withGroup("Outputs")
                               .withDescription("Alignment delay for fill or delay speakers"));
        d.params.push_back(boolParam("out_" + n + "_mute", "Out " + n + " mute", false, kSwitchMs).withGroup("Outputs"));
    }
    return d;
}

} // namespace

MatrixNode::MatrixNode(std::uint32_t rows, std::uint32_t outputs)
    : descriptor_(makeDescriptor(rows, outputs)), rows_(rows), outputs_(outputs) {
    for (auto& o : out_) o.open.snapTo(1.0);
    for (std::uint32_t p = 0; p < descriptor_.params.size(); ++p) setParam(p, descriptor_.params[p].defaultValue);
}

std::unique_ptr<Node> MatrixNode::create(const NodeConfig& config) {
    checkConfigKeys(config, {"rows", "outputs"});
    return std::make_unique<MatrixNode>(configUintValue(config, "rows", 2, 1, kMaxRows),
                                        configUintValue(config, "outputs", 2, 1, kMaxOutputs));
}

void MatrixNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (auto& g : cross_) g.prepare(sampleRate_, kSmoothingMs);
    const auto length = static_cast<std::size_t>(std::ceil(kMaxDelayMs * 0.001 * sampleRate_)) + 1;
    for (std::uint32_t c = 0; c < kMaxOutputs; ++c) {
        Output& o = out_[c];
        o.level.prepare(sampleRate_, kSmoothingMs);
        o.open.prepare(sampleRate_, kSwitchMs);
        o.line.assign(c < outputs_ ? length : 0, 0.0f);
        o.delay = static_cast<std::uint32_t>(std::lround(o.delayMs * 0.001 * sampleRate_));
    }
}

void MatrixNode::reset() noexcept {
    for (auto& g : cross_) g.snapTo(g.target());
    for (auto& o : out_) {
        o.level.snapTo(o.level.target());
        o.open.snapTo(o.open.target());
        std::fill(o.line.begin(), o.line.end(), 0.0f);
        o.write = 0;
    }
}

void MatrixNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    if (paramIndex >= descriptor_.params.size()) return;
    const ParamDescriptor& p = descriptor_.params[paramIndex];
    const double v = std::clamp(value, p.minValue, p.maxValue);
    if (paramIndex < kCrosspoints) {
        cross_[paramIndex].setTarget(console::levelGain(v));
        return;
    }
    Output& o = out_[(paramIndex - kCrosspoints) / kPerOutput];
    switch ((paramIndex - kCrosspoints) % kPerOutput) {
    case 0: o.level.setTarget(console::levelGain(v)); break;
    case 1:
        o.delayMs = v;
        o.delay = static_cast<std::uint32_t>(std::lround(v * 0.001 * sampleRate_));
        break;
    default:
        o.mute = v >= 0.5;
        o.open.setTarget(o.mute ? 0.0 : 1.0);
        break;
    }
}

void MatrixNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    for (std::uint32_t c = 0; c < outputs_; ++c) {
        Output& o = out_[c];
        float* y = out.channels[c];
        const auto size = static_cast<std::uint32_t>(o.line.size());
        if (size == 0) { // not prepared: nothing to delay into
            std::fill(y, y + ctx.frames, 0.0f);
            continue;
        }
        const std::uint32_t delay = std::min(o.delay, size - 1);
        for (std::uint32_t i = 0; i < ctx.frames; ++i) {
            double acc = 0.0;
            for (std::uint32_t r = 0; r < rows_; ++r) {
                dsp::LinearSmoother& g = cross_[r * kMaxOutputs + c];
                const double gain = g.next();
                if (gain != 0.0) acc += gain * static_cast<double>(in.channels[r][i]);
            }
            o.line[o.write] = static_cast<float>(acc * o.level.next() * o.open.next());
            const std::uint32_t read = o.write >= delay ? o.write - delay : o.write + size - delay;
            y[i] = o.line[read];
            o.write = o.write + 1 == size ? 0 : o.write + 1;
        }
    }
}

} // namespace hep::nodes
