#include "hep/engine/nodes/pan_node.hpp"
#include "hep/engine/node_registry.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;

NodeDescriptor makeDescriptor(std::uint32_t inputs) {
    NodeDescriptor d;
    d.typeId = PanNode::kTypeId;
    d.name = "Pan";
    d.category = "utility";
    d.description = inputs == 2 ? "Stereo balance, constant power" : "Mono to stereo, constant power";
    d.numInputs = inputs; // 2: stereo in, the dry path keeps the image
    d.numOutputs = 2;
    d.maxChannels = 2;
    if (inputs == 2) d.inputNames = {"L", "R"};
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

PanNode::PanNode(std::uint32_t inputs) : descriptor_(makeDescriptor(inputs)), inputs_(inputs) {}

std::unique_ptr<Node> PanNode::create(const NodeConfig& config) {
    return std::make_unique<PanNode>(configUint(config, "channels", 1, 1, 2));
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
    const double p = std::clamp(value, -1.0, 1.0);
    if (inputs_ == 2) {
        // Balance: centre is unity, turning one way fades the other side out (constant power).
        left_.setTarget(p > 0.0 ? std::cos(p * std::numbers::pi / 2.0) : 1.0);
        right_.setTarget(p < 0.0 ? std::cos(-p * std::numbers::pi / 2.0) : 1.0);
        return;
    }
    const double theta = (p + 1.0) * std::numbers::pi / 4.0;
    left_.setTarget(std::cos(theta));
    right_.setTarget(std::sin(theta));
}

void PanNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* srcL = in.channels[0];
    const float* srcR = in.channels[inputs_ == 2 ? 1 : 0];
    float* l = out.channels[0];
    float* r = out.channels[1];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        l[i] = srcL[i] * static_cast<float>(left_.next());
        r[i] = srcR[i] * static_cast<float>(right_.next());
    }
}

} // namespace hep::nodes
