#include "hep/audio/io_profile.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <set>

namespace hep::audio {
namespace {

using Severity = Diagnostic::Severity;

constexpr std::array<const char*, kReferencePorts> kInputNames = {
    "Guitar Hi-Z 1", "Guitar/Bass Hi-Z 2", "FX Return 1 L", "FX Return 1 R",
    "FX Return 2 L", "FX Return 2 R",      "AUX In L",      "AUX In R"};
constexpr std::array<const char*, kReferencePorts> kOutputNames = {
    "Main L", "Main R", "FX Send 1 L", "FX Send 1 R", "FX Send 2 L", "FX Send 2 R", "AUX Out L", "AUX Out R"};

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

struct Side {
    bool isOutput;
    std::uint32_t graphPorts;
    std::uint32_t deviceChannels;
    const char* key() const { return isOutput ? "outputs" : "inputs"; }
    const char* label() const { return isOutput ? "output" : "input"; }
};

int specificity(const ProfileMatch& m) { return !m.uid.empty() ? 3 : !m.nameContains.empty() ? 2 : 1; }

bool matches(const ProfileMatch& m, const DeviceInfo& d) {
    if (m.empty()) return false;
    if (!m.uid.empty() && m.uid != d.uid) return false;
    if (!m.nameContains.empty() && lower(d.name).find(lower(m.nameContains)) == std::string::npos) return false;
    if (m.inputChannels && *m.inputChannels != d.inputChannels) return false;
    if (m.outputChannels && *m.outputChannels != d.outputChannels) return false;
    return true;
}

// Auto mapping: port i → channel i when the device has it.
void autoBind(const Side& side, std::vector<std::int32_t>& channels, std::vector<std::string>& names) {
    channels.assign(side.graphPorts, ChannelMap::kUnbound);
    names.resize(side.graphPorts);
    for (std::uint32_t p = 0; p < side.graphPorts; ++p) {
        names[p] = referencePortName(side.isOutput, p);
        if (p < side.deviceChannels) channels[p] = static_cast<std::int32_t>(p);
    }
}

void validateBindings(const std::vector<PortBinding>& bindings, const Side& side, ChannelMapResult& result) {
    std::set<std::uint32_t> ports;
    std::set<std::uint32_t> outChannels;
    for (std::size_t i = 0; i < bindings.size(); ++i) {
        const PortBinding& b = bindings[i];
        const std::string path = std::string("/") + side.key() + "/" + std::to_string(i);
        if (!ports.insert(b.port).second) {
            result.errors.push_back({Severity::Error, path, "port " + std::to_string(b.port + 1) + " listed twice"});
        }
        if (side.isOutput && b.channel && !outChannels.insert(*b.channel).second) {
            result.errors.push_back(
                {Severity::Error, path, "output channel " + std::to_string(*b.channel + 1) + " used by two ports"});
        }
    }
}

// Applies a validated binding list over the auto map. A listed output port may
// take a channel the auto map had given to another port.
void applyBindings(const std::vector<PortBinding>& bindings, const Side& side, std::vector<std::int32_t>& channels,
                   std::vector<std::string>& names, ChannelMapResult& result) {
    for (const PortBinding& b : bindings) {
        if (b.port >= side.graphPorts) continue;
        if (!b.name.empty()) names[b.port] = b.name;
        if (side.isOutput && b.channel) {
            for (auto& ch : channels) {
                if (ch == static_cast<std::int32_t>(*b.channel)) ch = ChannelMap::kUnbound;
            }
        }
        if (!b.channel) {
            channels[b.port] = ChannelMap::kUnbound;
        } else if (*b.channel < side.deviceChannels) {
            channels[b.port] = static_cast<std::int32_t>(*b.channel);
        } else {
            channels[b.port] = ChannelMap::kUnbound;
            result.warnings.push_back({Severity::Warning, std::string("/") + side.key(),
                                       "'" + names[b.port] + "' is set to " + side.label() + " " +
                                           std::to_string(*b.channel + 1) + " but the device has only " +
                                           std::to_string(side.deviceChannels)});
        }
    }
}

// One summary line per direction instead of one warning per missing port.
void reportUnbound(bool isOutput, const std::vector<std::int32_t>& channels, const std::vector<std::string>& names,
                   ChannelMapResult& result) {
    std::string missing;
    for (std::size_t p = 0; p < channels.size(); ++p) {
        if (channels[p] == ChannelMap::kUnbound) missing += (missing.empty() ? "" : ", ") + names[p];
    }
    if (!missing.empty()) {
        result.warnings.push_back({Severity::Warning, isOutput ? "/outputs" : "/inputs",
                                   std::string("not connected on this device (") +
                                       (isOutput ? "discarded" : "silence") + "): " + missing});
    }
}

ChannelMapResult finish(ChannelMap map, ChannelMapResult result) {
    if (!result.errors.empty()) return result;
    reportUnbound(false, map.inputs, map.inputNames, result);
    reportUnbound(true, map.outputs, map.outputNames, result);
    result.map = std::move(map);
    return result;
}

bool parseNumber(std::string_view s, std::uint32_t& out) {
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return !s.empty() && ec == std::errc{} && end == s.data() + s.size();
}

std::string slug(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c)) {
            out += static_cast<char>(std::tolower(c));
        } else if (!out.empty() && out.back() != '-') {
            out += '-';
        }
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? "device" : out;
}

std::vector<PortBinding> bindingsFromMap(const std::vector<std::int32_t>& channels,
                                         const std::vector<std::string>& names) {
    std::vector<PortBinding> out;
    for (std::uint32_t port = 0; port < channels.size(); ++port) {
        std::optional<std::uint32_t> ch;
        if (channels[port] != ChannelMap::kUnbound) ch = static_cast<std::uint32_t>(channels[port]);
        out.push_back({port, names[port], ch});
    }
    return out;
}

} // namespace

std::string referencePortName(bool isOutput, std::uint32_t port) {
    if (port < kReferencePorts) return isOutput ? kOutputNames[port] : kInputNames[port];
    return std::string(isOutput ? "Out " : "In ") + std::to_string(port + 1);
}

std::vector<const IoProfile*> matchingProfiles(const std::vector<IoProfile>& profiles, const DeviceInfo& device) {
    std::vector<const IoProfile*> out;
    for (const IoProfile& p : profiles) {
        if (matches(p.match, device)) out.push_back(&p);
    }
    std::stable_sort(out.begin(), out.end(), [](const IoProfile* a, const IoProfile* b) {
        return specificity(a->match) > specificity(b->match);
    });
    return out;
}

const IoProfile* matchProfile(const std::vector<IoProfile>& profiles, const DeviceInfo& device) {
    const auto all = matchingProfiles(profiles, device);
    return all.empty() ? nullptr : all.front();
}

ChannelMapResult buildChannelMap(const IoProfile* profile, std::uint32_t graphInputs, std::uint32_t graphOutputs,
                                 std::uint32_t deviceInputs, std::uint32_t deviceOutputs) {
    ChannelMapResult result;
    ChannelMap map;
    map.profileId = profile != nullptr ? profile->id : "auto";
    const Side in{false, graphInputs, deviceInputs};
    const Side out{true, graphOutputs, deviceOutputs};
    autoBind(in, map.inputs, map.inputNames);
    autoBind(out, map.outputs, map.outputNames);
    if (profile != nullptr) {
        validateBindings(profile->inputs, in, result);
        validateBindings(profile->outputs, out, result);
        if (result.errors.empty()) {
            applyBindings(profile->inputs, in, map.inputs, map.inputNames, result);
            applyBindings(profile->outputs, out, map.outputs, map.outputNames, result);
        }
    }
    return finish(std::move(map), std::move(result));
}

std::vector<PortOverride> parsePortOverrides(std::string_view text, std::vector<Diagnostic>& errors) {
    std::vector<PortOverride> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t comma = std::min(text.find(',', start), text.size());
        const std::string_view item = text.substr(start, comma - start);
        start = comma + 1;
        if (item.empty()) continue;
        const std::size_t eq = item.find('=');
        const bool isOutput = item.substr(0, 3) == "out";
        const std::size_t prefix = isOutput ? 3 : (item.substr(0, 2) == "in" ? 2 : 0);
        const std::string_view value = eq == std::string_view::npos ? std::string_view{} : item.substr(eq + 1);
        const bool unbind = value == "none" || value == "off";
        std::uint32_t port = 0;
        std::uint32_t channel = 0;
        if (prefix == 0 || eq == std::string_view::npos || !parseNumber(item.substr(prefix, eq - prefix), port) ||
            port == 0 || (!unbind && (!parseNumber(value, channel) || channel == 0))) {
            errors.push_back({Severity::Error, "/map",
                              "invalid override '" + std::string(item) +
                                  "' (expected e.g. in1=3 or out3=none; ports and channels start at 1)"});
            continue;
        }
        std::optional<std::uint32_t> ch;
        if (!unbind) ch = channel - 1;
        out.push_back({isOutput, port - 1, ch});
    }
    return out;
}

ChannelMapResult applyOverrides(const ChannelMap& map, const std::vector<PortOverride>& overrides,
                                std::uint32_t deviceInputs, std::uint32_t deviceOutputs) {
    ChannelMapResult result;
    ChannelMap next = map;
    for (const PortOverride& o : overrides) {
        auto& channels = o.isOutput ? next.outputs : next.inputs;
        const auto& names = o.isOutput ? next.outputNames : next.inputNames;
        const std::uint32_t limit = o.isOutput ? deviceOutputs : deviceInputs;
        const std::string what = std::string(o.isOutput ? "out" : "in") + std::to_string(o.port + 1);
        if (o.port >= channels.size()) {
            result.errors.push_back({Severity::Error, "/map", what + ": the graph has no such port"});
            continue;
        }
        if (o.channel && *o.channel >= limit) {
            result.errors.push_back({Severity::Error, "/map",
                                     what + ": the device has only " + std::to_string(limit) +
                                         (o.isOutput ? " outputs" : " inputs")});
            continue;
        }
        if (o.isOutput && o.channel) {
            for (std::size_t p = 0; p < channels.size(); ++p) {
                if (p != o.port && channels[p] == static_cast<std::int32_t>(*o.channel)) {
                    channels[p] = ChannelMap::kUnbound;
                    result.warnings.push_back({Severity::Warning, "/map",
                                               "'" + names[p] + "' gave output " + std::to_string(*o.channel + 1) +
                                                   " to '" + names[o.port] + "'"});
                }
            }
        }
        channels[o.port] = o.channel ? static_cast<std::int32_t>(*o.channel) : ChannelMap::kUnbound;
    }
    if (!overrides.empty() && result.errors.empty()) next.profileId += "+overrides";
    return finish(std::move(next), std::move(result));
}

IoProfile profileForDevice(const ChannelMap& map, const DeviceInfo& device) {
    IoProfile p;
    p.id = slug(device.name) + "-" + slug(device.uid).substr(0, 12);
    p.name = device.name;
    p.match.uid = device.uid;
    p.inputs = bindingsFromMap(map.inputs, map.inputNames);
    p.outputs = bindingsFromMap(map.outputs, map.outputNames);
    return p;
}

std::vector<Diagnostic> checkGraphAgainstMap(const GraphDesc& graph, const ChannelMap& map) {
    std::vector<Diagnostic> out;
    for (std::size_t i = 0; i < graph.connections.size(); ++i) {
        const Connection& c = graph.connections[i];
        const std::string path = "/connections/" + std::to_string(i);
        if (c.from.kind == Endpoint::Kind::GraphInput && c.from.port < map.inputs.size() &&
            map.inputs[c.from.port] == ChannelMap::kUnbound) {
            out.push_back({Severity::Warning, path + "/from",
                           "reads '" + map.inputNames[c.from.port] + "', not connected on this device (silence)"});
        }
        if (c.to.kind == Endpoint::Kind::GraphOutput && c.to.port < map.outputs.size() &&
            map.outputs[c.to.port] == ChannelMap::kUnbound) {
            out.push_back({Severity::Warning, path + "/to",
                           "feeds '" + map.outputNames[c.to.port] + "', not connected on this device (discarded)"});
        }
    }
    return out;
}

ChannelMap shiftMap(const ChannelMap& map, std::uint32_t inputOffset, std::uint32_t outputOffset) {
    const auto shift = [](std::vector<std::int32_t> channels, std::uint32_t offset) {
        for (auto& c : channels) {
            if (c != ChannelMap::kUnbound) c += static_cast<std::int32_t>(offset);
        }
        return channels;
    };
    ChannelMap out = map;
    out.inputs = shift(map.inputs, inputOffset);
    out.outputs = shift(map.outputs, outputOffset);
    return out;
}

} // namespace hep::audio
