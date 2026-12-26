#include "hep/control/midi_service.hpp"
#include "hep/control/midi_json.hpp"
#include "hep/control/user_dirs.hpp"
#include "file_util.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>

namespace hep::control {
namespace {

using json = nlohmann::json;
namespace fs = std::filesystem;

constexpr std::uintmax_t kMaxFileBytes = 1u << 20;

std::optional<midi::MidiSettings> readFile(const fs::path& file) {
    std::error_code ec;
    if (file.empty() || !fs::is_regular_file(fs::symlink_status(file, ec)) || ec) return std::nullopt;
    if (fs::file_size(file, ec) > kMaxFileBytes) return std::nullopt;
    std::ifstream in(file, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    auto parsed = parseMidiSettings(text.str());
    if (!parsed.settings) {
        std::cerr << "midi: ignoring " << file.string() << ": " << parsed.errors.front().path << " "
                  << parsed.errors.front().message << "\n";
    }
    return std::move(parsed.settings);
}

bool sameTarget(const midi::Mapping& a, const midi::Mapping& b) {
    return a.action == b.action && a.node == b.node && a.param == b.param && a.rig == b.rig;
}

const char* messageName(midi::Kind k) {
    switch (k) {
    case midi::Kind::ControlChange: return "cc";
    case midi::Kind::ProgramChange: return "pc";
    case midi::Kind::NoteOn: return "note";
    case midi::Kind::NoteOff: return "noteOff";
    case midi::Kind::PitchBend: return "bend";
    default: return "other";
    }
}

} // namespace

MidiService::MidiService(const ControlPlane& plane, fs::path settingsFile) : plane_(plane), file_(std::move(settingsFile)) {
    if (auto saved = readFile(file_)) mapper_.setSettings(std::move(*saved));
}

fs::path MidiService::defaultFile() {
    const auto dirs = userDirectories();
    return dirs ? dirs->config / "midi.json" : fs::path();
}

bool MidiService::save(const midi::MidiSettings& settings) const {
    if (file_.empty()) return true;
    std::error_code ec;
    fs::create_directories(file_.parent_path(), ec);
    const std::string text = midiSettingsToJson(settings, 2);
    return detail::writeAtomically(file_, {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
}

bool MidiService::setSettings(midi::MidiSettings settings) {
    if (!save(settings)) return false;
    mapper_.setSettings(std::move(settings));
    return true;
}

void MidiService::learn(midi::Mapping pending) { learn_ = std::move(pending); }
void MidiService::cancelLearn() { learn_.reset(); }

midi::GraphLookup MidiService::lookup() const {
    const auto paramOf = [this](const std::string& node, const std::string& param) -> const ParamDescriptor* {
        const NodeDescriptor* d = plane_.descriptorOf(node);
        if (d == nullptr) return nullptr;
        const auto index = d->findParam(param);
        return index ? &d->params[*index] : nullptr;
    };
    return {paramOf,
            [this, paramOf](const std::string& node, const std::string& param) {
                for (const NodeSpec& n : plane_.graph().nodes) {
                    if (n.id != node) continue;
                    if (const auto it = n.params.find(param); it != n.params.end()) return it->second;
                }
                const ParamDescriptor* p = paramOf(node, param);
                return p != nullptr ? p->defaultValue : 0.0;
            },
            [this](const std::string& node) {
                for (const NodeSpec& n : plane_.graph().nodes) {
                    if (n.id == node) return n.bypass;
                }
                return false;
            }};
}

MidiService::Received MidiService::receive(const std::string& port, const midi::Message& m, double now) {
    Received r;
    if (!m.isChannel() || !mapper_.accepts(port, m)) return r;
    double& last = lastActivity_[port];
    r.activity = last <= 0.0 || (now - last) * 1000.0 >= kActivityMs;
    if (r.activity) last = now;
    midi::Source source;
    if (learn_ && midi::learnSource(port, m, source)) {
        midi::MidiSettings next = settings();
        midi::Mapping learned = *learn_;
        learned.source = source;
        // Not the port: its name changes with the USB socket or a second identical device,
        // and a footswitch must keep working on stage. Ports can be turned off instead.
        learned.source.port.clear();
        std::erase_if(next.mappings, [&](const midi::Mapping& x) { return sameTarget(x, learned); });
        next.mappings.push_back(std::move(learned));
        learn_.reset();
        r.learned = setSettings(std::move(next));
        return r;
    }
    r.commands = mapper_.handle(port, m, now, lookup());
    return r;
}

bool MidiService::setConnectedPorts(std::vector<std::string> ports) {
    std::sort(ports.begin(), ports.end());
    if (ports == connected_) return false;
    connected_ = std::move(ports);
    return true;
}

std::string MidiService::stateMessage() const {
    json ports = json::array();
    const auto add = [&](const std::string& name, bool connected) {
        const midi::PortSetting* s = settings().port(name);
        ports.push_back({{"port", name}, {"connected", connected}, {"enabled", s == nullptr || s->enabled},
                         {"channel", s != nullptr ? s->channel : midi::kOmni}});
    };
    for (const auto& name : connected_) add(name, true);
    for (const auto& p : settings().ports) {
        if (!std::binary_search(connected_.begin(), connected_.end(), p.port)) add(p.port, false);
    }
    const json saved = json::parse(midiSettingsToJson(settings()));
    json learning = nullptr;
    if (learn_) learning = json::parse(midiSettingsToJson({{}, {*learn_}}))["mappings"][0];
    const json doc = {{"type", "midi"}, {"ports", std::move(ports)}, {"mappings", saved["mappings"]}, {"learning", learning}};
    return doc.dump(-1, ' ', false, json::error_handler_t::replace);
}

std::string MidiService::activityMessage(const std::string& port, const midi::Message& m) {
    const json doc = {{"type", "midi.activity"}, {"port", port}, {"message", messageName(m.kind)},
                      {"channel", m.channel + 1}, {"number", m.data1}, {"value", m.value()}};
    return doc.dump(-1, ' ', false, json::error_handler_t::replace);
}

} // namespace hep::control
