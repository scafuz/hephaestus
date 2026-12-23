#include "hep/engine/nodes/geq_node.hpp"

#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace hep::nodes {
namespace {

constexpr double kSmoothingMs = 20.0;
constexpr double kMaxGainDb = 12.0;
constexpr double kMinLevelDb = -24.0;
constexpr double kMaxLevelDb = 12.0;

// Centre frequencies. Guitar: the classic octave and 2/3-octave pedal
// layouts. Bass: the same counts one to two octaves lower at the bottom,
// still reaching the string attack at the top.
constexpr double kGuitar5[] = {100, 300, 800, 2000, 5000};
constexpr double kGuitar7[] = {100, 200, 400, 800, 1600, 3200, 6400};
constexpr double kGuitar11[] = {63, 100, 160, 250, 400, 630, 1000, 1600, 2500, 4000, 6300};
constexpr double kBass5[] = {40, 100, 300, 800, 2500};
constexpr double kBass7[] = {40, 80, 160, 320, 640, 1600, 4000};
constexpr double kBass11[] = {31, 50, 80, 125, 200, 315, 500, 800, 1250, 2500, 5000};

constexpr std::uint32_t kLayouts[] = {5, 7, 11};

NodeDescriptor makeDescriptor(GraphicEqNode::Voicing voicing) {
    const bool bass = voicing == GraphicEqNode::Voicing::Bass;
    NodeDescriptor d;
    d.typeId = bass ? GraphicEqNode::kBassTypeId : GraphicEqNode::kGuitarTypeId;
    d.name = bass ? "Bass Graphic EQ" : "Graphic EQ";
    d.category = "filter";
    d.description = bass ? "Graphic EQ for bass: 5, 7 or 11 bands from 31-40 Hz up"
                         : "Graphic EQ for guitar: 5, 7 or 11 bands from 63-100 Hz up";
    d.numInputs = 1;
    d.numOutputs = 1;
    d.maxChannels = 2;
    d.params.push_back(enumParam("bands", "Bands", {"5", "7", "11"}, 1).withDescription("How many bands the EQ has"));
    for (std::uint32_t k = 1; k <= GraphicEqNode::kMaxBands; ++k) {
        d.params.push_back(continuousParam("band_" + std::to_string(k), "Band " + std::to_string(k), "dB", -kMaxGainDb,
                                           kMaxGainDb, 0.0, kSmoothingMs)
                               .withStep(0.1)
                               .withDescription("Boost or cut of band " + std::to_string(k) + "; unused beyond the band count"));
    }
    d.params.push_back(continuousParam("level", "Level", "dB", kMinLevelDb, kMaxLevelDb, 0.0, kSmoothingMs).withStep(0.1));
    return d;
}

// Bandwidth in octaves up to the midpoints with the neighbours (one side for the end bands) → peaking Q.
double qFor(std::span<const double> c, std::size_t i) {
    const double lo = i > 0 ? c[i - 1] : c[i] * c[i] / c[i + 1];
    const double hi = i + 1 < c.size() ? c[i + 1] : c[i] * c[i] / c[i - 1];
    const double octaves = std::log2(hi / lo) / 2.0;
    const double r = std::pow(2.0, octaves);
    return std::sqrt(r) / (r - 1.0);
}

std::uint32_t bandCountOf(double index) {
    const auto i = static_cast<std::size_t>(std::clamp(std::round(index), 0.0, 2.0));
    return kLayouts[i];
}

} // namespace

GraphicEqNode::GraphicEqNode(Voicing voicing) : voicing_(voicing), descriptor_(makeDescriptor(voicing)) {
    for (std::uint32_t p = 0; p < descriptor_.params.size(); ++p) setParam(p, descriptor_.params[p].defaultValue);
}

std::unique_ptr<Node> GraphicEqNode::createGuitar(const NodeConfig&) { return std::make_unique<GraphicEqNode>(Voicing::Guitar); }
std::unique_ptr<Node> GraphicEqNode::createBass(const NodeConfig&) { return std::make_unique<GraphicEqNode>(Voicing::Bass); }

std::span<const double> GraphicEqNode::centres(Voicing voicing, std::uint32_t bandCount) noexcept {
    const bool bass = voicing == Voicing::Bass;
    if (bandCount == 5) return bass ? std::span<const double>(kBass5) : std::span<const double>(kGuitar5);
    if (bandCount == 11) return bass ? std::span<const double>(kBass11) : std::span<const double>(kGuitar11);
    return bass ? std::span<const double>(kBass7) : std::span<const double>(kGuitar7);
}

void GraphicEqNode::prepare(const PrepareSpec& spec) {
    sampleRate_ = spec.sampleRate;
    for (Band& b : bands_) {
        b.gainDb.prepare(spec.sampleRate, kSmoothingMs);
        b.dirty = true;
    }
    level_.prepare(spec.sampleRate, kSmoothingMs);
}

void GraphicEqNode::reset() noexcept {
    for (Band& b : bands_) {
        b.gainDb.snapTo(b.gainDb.target());
        updateCoeffs(b);
        b.filter.reset();
    }
    level_.snapTo(level_.target());
    control_.reset();
}

// A new band count: the active bands take the layout's centres and Q.
void GraphicEqNode::useLayout(std::uint32_t bandCount) noexcept {
    const auto c = centres(voicing_, bandCount);
    active_ = static_cast<std::uint32_t>(c.size());
    for (std::uint32_t k = 0; k < active_; ++k) {
        bands_[k].hz = c[k];
        bands_[k].q = qFor(c, k);
        bands_[k].dirty = true;
    }
}

void GraphicEqNode::setParam(std::uint32_t paramIndex, double value) noexcept {
    if (paramIndex == kBands) {
        const std::uint32_t n = bandCountOf(value);
        if (n != active_ || bands_[0].hz != centres(voicing_, n)[0]) useLayout(n);
        return;
    }
    if (paramIndex == kLevel) {
        level_.setTarget(dsp::dbToGain(std::clamp(value, kMinLevelDb, kMaxLevelDb)));
        return;
    }
    if (paramIndex < kBand1 || paramIndex >= kBand1 + kMaxBands) return;
    Band& b = bands_[paramIndex - kBand1];
    b.gainDb.setTarget(std::clamp(value, -kMaxGainDb, kMaxGainDb));
    b.dirty = true;
}

void GraphicEqNode::updateCoeffs(Band& b) noexcept {
    b.filter.setCoeffs(dsp::rbj::peak(sampleRate_, b.hz, b.q, b.gainDb.current()));
}

void GraphicEqNode::process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept {
    const float* x = in.channels[0];
    float* y = out.channels[0];
    for (std::uint32_t i = 0; i < ctx.frames; ++i) {
        const bool tick = control_.tick();
        float s = x[i];
        for (std::uint32_t k = 0; k < active_; ++k) {
            Band& b = bands_[k];
            b.gainDb.next();
            if (tick && b.dirty) {
                updateCoeffs(b);
                b.dirty = b.gainDb.isSmoothing(); // until a recompute has seen the settled gain
            }
            s = b.filter.process(s);
        }
        y[i] = s * static_cast<float>(level_.next());
    }
}

} // namespace hep::nodes
