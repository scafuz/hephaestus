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

// "hep.strip" — console input channel (ADR-0005), mono or stereo.
// Chain: trim → polarity → high-pass → gate → compressor (internal or
// external key) → 4-band EQ → [direct out] → fader × mute → pan.
// Outputs: main L/R, sub 1–S L/R, send 1–F L/R, direct (post-EQ, pre-fader,
// not muted: for keys and the matrix). Config: subs S and sends F (0–8, default
// 4 each); the parameters always cover 8 of each, so a snapshot fits any size.
// Assigns (main, subs) and sends are parameters, so a show plays without
// recompiling. Pre-fader sends are centred; post-fader sends follow the pan.
// Inputs: audio (left), key, and with config stereo=1 the right side. A stereo
// strip (keyboard, stereo outboard) links its gate and compressor on the louder
// side, its pan is a balance, its pre-fader sends keep the image and its direct
// out is the mono sum.
// Meters: "post" (post-fader peak, dBFS), "gr" (compressor), "gate".
class StripNode final : public Node {
public:
    static constexpr const char* kTypeId = "hep.strip";
    static constexpr std::uint32_t kMaxSubs = 8;
    static constexpr std::uint32_t kMaxSends = 8;
    static constexpr std::uint32_t kDefaultSubs = 4;
    static constexpr std::uint32_t kDefaultSends = 4;

    enum Port : std::uint32_t { kOutMainL = 0, kOutMainR = 1, kOutSub0 = 2 };
    // sub k: 2 + 2k (L); send k after the subs; direct last.
    std::uint32_t subLeft(std::uint32_t k) const { return kOutSub0 + 2 * k; }
    std::uint32_t sendLeft(std::uint32_t k) const { return kOutSub0 + 2 * subs_ + 2 * k; }
    std::uint32_t directPort() const { return kOutSub0 + 2 * (subs_ + sends_); }
    enum Input : std::uint32_t { kInAudio = 0, kInKey = 1, kInRight = 2 };
    enum Meter : std::uint32_t { kMeterPost = 0, kMeterGr, kMeterGate };

    StripNode(std::uint32_t subs = kDefaultSubs, std::uint32_t sends = kDefaultSends, bool stereo = false);
    static std::unique_ptr<Node> create(const NodeConfig& config);

    const NodeDescriptor& descriptor() const noexcept override { return descriptor_; }
    void prepare(const PrepareSpec& spec) override;
    void reset() noexcept override;
    void setParam(std::uint32_t paramIndex, double value) noexcept override;
    void process(const ProcessContext& ctx, ConstAudioBus in, AudioBus out) noexcept override;

private:
    struct Frame { float l, r; };
    Frame front(Frame x, float key) noexcept; // trim … EQ
    float detector(Frame x) const noexcept;
    void route(std::uint32_t i, Frame s, AudioBus out) noexcept;
    void updatePan() noexcept;

    std::uint32_t subs_, sends_;
    bool stereo_;
    NodeDescriptor descriptor_;
    double sampleRate_ = 48000.0;
    dsp::LinearSmoother trim_, polarity_, hpf_, fader_, open_, pan_;
    std::array<dsp::Biquad, 2> hpfFilter_{};
    console::GateSection gate_;
    console::CompSection comp_;
    console::EqSection<2> eq_;
    std::array<dsp::LinearSmoother, kMaxSubs + 1> assign_; // main, sub1–8
    std::array<dsp::LinearSmoother, kMaxSends> send_;
    std::array<dsp::LinearSmoother, kMaxSends> pre_; // 1 = pre-fader
    bool mute_ = false, cut_ = false, hpfDirty_ = true, hpfRunning_ = false;
    console::PanGains panGains_{}; // a stereo strip: the balance gains
    dsp::ControlRate control_;
    double postEnvelope_ = 0.0, postRelease_ = 0.0;
};

} // namespace hep::nodes
