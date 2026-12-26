#include "hep/midi/mapping.hpp"

namespace hep::midi {

namespace {

bool inRange(int v, int lo, int hi) noexcept { return v >= lo && v <= hi; }
bool onScale(double v) noexcept { return v >= 0.0 && v <= 127.0; }

std::string checkSource(const Source& s) {
    if (!inRange(s.channel, kOmni, kChannels)) return "channel must be 0 (any) or 1..16";
    if (!inRange(s.number, 0, kMaxData)) return "number must be 0..127";
    if (s.bank != kAnyBank && (s.type != SourceType::ProgramChange || !inRange(s.bank, 0, 16383))) {
        return "bank is for program changes only, 0..16383";
    }
    if (s.port.size() > 256) return "port name too long";
    return {};
}

} // namespace

const PortSetting* MidiSettings::port(const std::string& name) const {
    for (const auto& p : ports) {
        if (p.port == name) return &p;
    }
    return nullptr;
}

std::string checkMapping(const Mapping& m) {
    if (auto error = checkSource(m.source); !error.empty()) return error;
    if ((m.action == Action::Param || m.action == Action::Bypass) && m.node.empty()) return "missing node";
    if (m.action == Action::Param && m.param.empty()) return "missing param";
    if (m.action == Action::Rig && m.rig.empty()) return "missing rig";
    if (m.action == Action::Snapshot && !inRange(m.snapshot, 1, kMaxSnapshot)) return "snapshot must be 1..999";
    if (!onScale(m.rangeLo) || !onScale(m.rangeHi)) return "range must be within 0..127";
    if (!inRange(m.threshold, 1, kMaxData)) return "threshold must be 1..127";
    return {};
}

bool learnSource(const std::string& port, const Message& m, Source& out) {
    SourceType type;
    switch (m.kind) {
    case Kind::ControlChange: type = SourceType::ControlChange; break;
    case Kind::ProgramChange: type = SourceType::ProgramChange; break;
    case Kind::NoteOn: type = SourceType::Note; break;
    default: return false;
    }
    out = Source{port, m.channel + 1, type, m.data1, kAnyBank};
    return true;
}

} // namespace hep::midi
