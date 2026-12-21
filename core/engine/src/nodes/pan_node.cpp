#include "hep/engine/nodes/pan_node.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;

NodeDescriptor makeDescriptor() {
    NodeDescriptor d;
    d.typeId = PanNode::kTypeId;
    d.name = "Pan";
    d.category = "utility";
    d.description = "Mono to stereo, constant power";
    d.numInputs = 1;
    d.numOutputs = 2;
    d.outputNames = {"L", "R"};
    d.params = {
        continuousParam("pan", "Pan", "", -1.0, 1.0, 0.0, kSmoothingMs)
            .withStep(0.01)
            .withDecimals(2)
            .withDescription("-1 left, 0 centre, +1 right"),
    };
    return d;
}

} // namespace

PanNode::PanNode() : descriptor_(makeDescriptor()) {}

std::unique_ptr<Node> PanNode::create(const NodeConfig& config) {
    if (!config.empty()) {
        throw std::invalid_argument("hep.pan takes no configuration");
    }
    return std::make_unique<PanNode>();
}

void PanNode::prepare(const PrepareSpec& spec) {
    left_.prepare(spec.sampleRate, kSmoothingMs);
    right_.prepare(spec.sampleRate, kSmoothingMs);
}

void PanNode::reset() noexcept {
    left_.snapTo(left_.target());
    right_.snapTo(right_.target());
}

void PanNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    if (paramIndex != kPan) {
        return;
    }
    const double theta = (std::clamp(value, -1.0, 1.0) + 1.0) * std::numbers::pi / 4.0;
    left_.setTarget(std::cos(theta));
    right_.setTarget(std::sin(theta));
}

void PanNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* src = in.channels[0];
    float* l = out.channels[0];
    float* r = out.channels[1];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        l[i] = src[i] * static_cast<float>(left_.next());
        r[i] = src[i] * static_cast<float>(right_.next());
    }
}

} // namespace hep::nodes
