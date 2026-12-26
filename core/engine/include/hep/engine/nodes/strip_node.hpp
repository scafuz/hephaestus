#pragma once

#include "hep/dsp/biquad.hpp"
#include "hep/dsp/control_rate.hpp"
#include "hep/dsp/smoother.hpp"
#include "hep/engine/node.hpp"
#include "hep/engine/node_registry.hpp"
#include "hep/engine/nodes/console_sections.hpp"

#include <array>
#include <cstdint>

namespace hep::nodes {

// "hep.strip" — console input channel (ADR-0005), mono.
// Chain: trim → polarity → high-pass → gate → compressor (internal or
// external key) → 4-band EQ → [direct out] → fader × mute → pan.
// Outputs: main L/R, sub 1–4 L/R, FX send 1–4 L/R, direct (post-EQ, pre-fader,
// not muted: for keys and the matrix). Assigns (main, sub1–4) and sends are
// parameters, so a show is wired once and never recompiles. Pre-fader sends
// are centred; post-fader sends follow the pan. Inputs: audio, key.
// Meters: "post" (post-fader peak, dBFS), "gr" (compressor), "gate".
class StripNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.strip";
    static constexpr std::uint32_t kSubs = 4;
    static constexpr std::uint32_t kSends = 4;

    enum Port : std::uint32_t {
        kOutMainL = 0, kOutMainR = 1,
        kOutSub0 = 2,                       // sub k: 2 + 2k (L), 3 + 2k (R)
        kOutSend0 = kOutSub0 + 2 * kSubs,   // send k: 10 + 2k (L), 11 + 2k (R)
        kOutDirect = kOutSend0 + 2 * kSends,
        kNumOutputs,
    };
    static constexpr std::uint32_t subLeft(std::uint32_t k) { return kOutSub0 + 2 * k; }
    static constexpr std::uint32_t sendLeft(std::uint32_t k) { return kOutSend0 + 2 * k; }
    enum Input : std::uint32_t { kInAudio = 0, kInKey = 1 };
    enum Meter : std::uint32_t { kMeterPost = 0, kMeterGr, kMeterGate };

    StripNode();
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    float front(float x, float key) noexcept; // trim … EQ
    void route(std::uint32_t i, float s, AudioBus out) noexcept;
    void updatePan() noexcept;

    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    dsp::LinearSmoother trim_, polarity_, hpf_, fader_, open_, pan_;
    dsp::Biquad hpfFilter_;
    console::GateSection gate_;
    console::CompSection comp_;
    console::EqSection<1> eq_;
    std::array<dsp::LinearSmoother, kSubs + 1> assign_; // main, sub1–4
    std::array<dsp::LinearSmoother, kSends> send_;
    std::array<dsp::LinearSmoother, kSends> pre_; // 1 = pre-fader
    bool mute_ = false, cut_ = false, hpfDirty_ = true, hpfRunning_ = false;
    console::PanGains panGains_{};
    dsp::ControlRate control_;
    double postEnvelope_ = 0.0, postRelease_ = 0.0;
};

} // namespace hep::nodes
