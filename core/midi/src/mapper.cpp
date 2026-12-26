#include "hep/midi/mapper.hpp"

#include "hep/engine/sidechain.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace hep::midi {

namespace {

constexpr int kBankMsb = 0;
constexpr int kBankLsb = 32;
constexpr int kPickupWindow = 2; // controller steps around the value that count as caught

// Controller value of a message for an Absolute mapping: CC value, 127 for a
// press (note-on, program change), 0 for a release (note-off).
int controllerOf(const Message& m) noexcept {
    if (m.kind == Kind::ControlChange) return m.data2;
    return m.kind == Kind::NoteOff ? 0 : kMaxData;
}

} // namespace

double valueFor(const ParamDescriptor& p, const Mapping& map, int controller) noexcept {
    const double c = std::clamp(controller, 0, static_cast<int>(kMaxData)) / 127.0;
    const double travel = map.rangeLo + (map.rangeHi - map.rangeLo) * c;
    return paramFromNormalized(p, travel / 127.0);
}

int controllerFor(const ParamDescriptor& p, const Mapping& map, double value) noexcept {
    int best = 0;
    double bestError = std::numeric_limits<double>::infinity();
    for (int c = 0; c <= kMaxData; ++c) { // 128 steps: exact for any taper, step or enum
        const double error = std::fabs(valueFor(p, map, c) - value);
        if (error < bestError) {
            best = c;
            bestError = error;
        }
    }
    return best;
}

bool isPress(const Mapping& map, const Message& m) noexcept {
    switch (m.kind) {
    case Kind::ControlChange: return m.data2 >= map.threshold;
    case Kind::NoteOn:
    case Kind::ProgramChange: return true;
    default: return false;
    }
}

Mapper::Mapper(MidiSettings settings) { setSettings(std::move(settings)); }

void Mapper::setSettings(MidiSettings settings) {
    settings_ = std::move(settings);
    state_.assign(settings_.mappings.size(), State{});
    banks_.clear();
    tap_.reset();
}

void Mapper::graphChanged() {
    for (auto& s : state_) {
        s.caught = false;
        s.last = -1;
    }
}

bool Mapper::accepts(const std::string& port, const Message& m) const {
    const PortSetting* setting = settings_.port(port);
    if (setting == nullptr) return true;
    if (!setting->enabled) return false;
    return !m.isChannel() || setting->channel == kOmni || setting->channel == m.channel + 1;
}

int Mapper::bankOf(const std::string& port, std::uint8_t channel) const {
    const auto it = banks_.find({port, channel});
    return it != banks_.end() ? it->second : 0;
}

void Mapper::trackBank(const std::string& port, const Message& m) {
    if (m.kind != Kind::ControlChange || (m.data1 != kBankMsb && m.data1 != kBankLsb)) return;
    int& bank = banks_[{port, m.channel}];
    bank = m.data1 == kBankMsb ? (m.data2 << 7) | (bank & 0x7F) : (bank & ~0x7F) | m.data2;
}

bool Mapper::matches(const Mapping& map, const std::string& port, const Message& m) const {
    const Source& s = map.source;
    if (!s.port.empty() && s.port != port) return false;
    if (s.channel != kOmni && s.channel != m.channel + 1) return false;
    if (s.number != m.data1) return false;
    switch (s.type) {
    case SourceType::ControlChange: return m.kind == Kind::ControlChange;
    case SourceType::ProgramChange:
        return m.kind == Kind::ProgramChange && (s.bank == kAnyBank || s.bank == bankOf(port, m.channel));
    case SourceType::Note: return m.kind == Kind::NoteOn || m.kind == Kind::NoteOff;
    }
    return false;
}

std::vector<Command> Mapper::handle(const std::string& port, const Message& m, double nowSeconds,
                                    const GraphLookup& graph) {
    std::vector<Command> out;
    if (!m.isChannel() || !accepts(port, m)) return out;
    trackBank(port, m);
    for (std::size_t i = 0; i < settings_.mappings.size(); ++i) {
        const Mapping& map = settings_.mappings[i];
        if (!matches(map, port, m)) continue;
        if (auto command = act(map, state_[i], m, nowSeconds, graph)) out.push_back(std::move(*command));
    }
    return out;
}

std::optional<Command> Mapper::act(const Mapping& map, State& state, const Message& m, double now,
                                   const GraphLookup& graph) {
    if (map.action == Action::Param) return actParam(map, state, m, graph);
    if (map.action == Action::Bypass) return actBypass(map, state, m, graph);
    const bool pressed = isPress(map, m);
    const bool edge = pressed && !(m.kind == Kind::ControlChange && state.pressed);
    if (m.kind == Kind::ControlChange) state.pressed = pressed;
    if (!edge) return std::nullopt;
    if (map.action == Action::Rig) return Command{Action::Rig, {}, {}, map.rig, 0.0, false};
    if (map.action == Action::Snapshot || map.action == Action::SnapshotNext || map.action == Action::SnapshotPrev) {
        return Command{map.action, {}, {}, {}, 0.0, false, map.snapshot};
    }
    const auto bpm = tap_.tap(now);
    if (!bpm) return std::nullopt;
    return Command{Action::Tap, {}, {}, {}, *bpm, false};
}

std::optional<Command> Mapper::actParam(const Mapping& map, State& state, const Message& m, const GraphLookup& graph) {
    const ParamDescriptor* p = graph.param ? graph.param(map.node, map.param) : nullptr;
    if (p == nullptr) return std::nullopt; // not in this rig
    if (map.mode == Mode::Toggle) {
        const bool pressed = isPress(map, m);
        const bool edge = pressed && !(m.kind == Kind::ControlChange && state.pressed);
        if (m.kind == Kind::ControlChange) state.pressed = pressed;
        if (!edge) return std::nullopt;
        const double lo = valueFor(*p, map, 0);
        const double hi = valueFor(*p, map, kMaxData);
        const double now = graph.value(map.node, map.param);
        const double next = std::fabs(now - hi) <= std::fabs(now - lo) ? lo : hi;
        return Command{Action::Param, map.node, map.param, {}, next, false};
    }
    const int controller = controllerOf(m);
    if (map.pickup && m.kind == Kind::ControlChange && !state.caught) {
        const int target = controllerFor(*p, map, graph.value(map.node, map.param));
        const bool crossed = state.last >= 0 && (state.last - target) * (controller - target) <= 0;
        state.caught = std::abs(controller - target) <= kPickupWindow || crossed;
        state.last = controller;
        if (!state.caught) return std::nullopt;
    }
    return Command{Action::Param, map.node, map.param, {}, valueFor(*p, map, controller), false};
}

// Absolute: on (the block runs) while the controller is pressed; lo > hi inverts.
// Toggle: every press flips the block.
std::optional<Command> Mapper::actBypass(const Mapping& map, State& state, const Message& m, const GraphLookup& graph) {
    const bool pressed = isPress(map, m);
    const bool edge = pressed && !(m.kind == Kind::ControlChange && state.pressed);
    if (m.kind == Kind::ControlChange) state.pressed = pressed;
    const bool current = graph.bypassed ? graph.bypassed(map.node) : false;
    bool bypass = current;
    if (map.mode == Mode::Toggle) {
        if (!edge) return std::nullopt;
        bypass = !current;
    } else {
        if (m.kind == Kind::ProgramChange && !pressed) return std::nullopt;
        const bool on = map.rangeLo > map.rangeHi ? !pressed : pressed;
        bypass = !on;
    }
    if (bypass == current) return std::nullopt;
    return Command{Action::Bypass, map.node, {}, {}, 0.0, bypass};
}

} // namespace hep::midi
