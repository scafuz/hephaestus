// midi.* and rig.* messages, and what a MIDI controller changes (docs/midi.md).

#include "hep/control/graph_json.hpp"
#include "hep/control/midi_json.hpp"
#include "hep/control/midi_service.hpp"
#include "hep/control/protocol.hpp"
#include "hep/control/rig_store.hpp"
#include "protocol_util.hpp"

#include <exception>

namespace hep::control {

using namespace detail;

void ProtocolHandler::attachMidi(MidiService* midi, RigStore* rigs) {
    midi_ = midi;
    rigs_ = rigs;
}

std::string ProtocolHandler::midiMessage() const { return midi_ != nullptr ? midi_->stateMessage() : std::string(); }
std::string ProtocolHandler::rigsListMessage() const { return rigs_ != nullptr ? rigsMessage(*rigs_) : std::string(); }

ProtocolHandler::Outgoing ProtocolHandler::midiInput(const std::string& port, const midi::Message& message, double now) {
    Outgoing out;
    if (midi_ == nullptr) return out;
    const auto received = midi_->receive(port, message, now);
    if (received.activity) out.broadcast.push_back(MidiService::activityMessage(port, message));
    if (received.learned) out.broadcast.push_back(midi_->stateMessage());
    try {
        applyMidi(received.commands, out); // the host calls this from its MIDI callback: nothing may escape
    } catch (const std::exception&) {
        out.broadcast.push_back(dumpSafe({{"type", "error"}, {"code", "internal_error"}, {"message", "a MIDI action failed"}}));
    }
    return out;
}

void ProtocolHandler::applyMidi(const std::vector<midi::Command>& commands, Outgoing& out) {
    for (const midi::Command& c : commands) {
        switch (c.action) {
        case midi::Action::Param:
            if (const auto r = plane_.setParam(c.node, c.param, c.value); r.ok) {
                out.broadcast.push_back(dumpSafe({{"type", "param"}, {"node", c.node}, {"param", c.param}, {"value", r.value}}));
            }
            break;
        case midi::Action::Bypass:
            if (plane_.setBypass(c.node, c.bypass).ok) {
                out.broadcast.push_back(dumpSafe({{"type", "bypass"}, {"node", c.node}, {"bypass", c.bypass}}));
            }
            break;
        case midi::Action::Rig: {
            auto loaded = loadRig(c.rig, "null");
            out.broadcast.insert(out.broadcast.end(), loaded.broadcast.begin(), loaded.broadcast.end());
            break;
        }
        case midi::Action::Tap:
            out.broadcast.push_back(dumpSafe({{"type", "tempo"}, {"bpm", plane_.setTempo(c.value)}}));
            break;
        case midi::Action::Snapshot:
        case midi::Action::SnapshotNext:
        case midi::Action::SnapshotPrev: {
            const auto step = c.action == midi::Action::Snapshot ? SnapshotStep::Absolute
                              : c.action == midi::Action::SnapshotNext ? SnapshotStep::Next : SnapshotStep::Previous;
            recallSnapshot(step, c.snapshot - 1, out.broadcast); // a missing show or snapshot: nothing happens
            break;
        }
        }
    }
}

ProtocolHandler::Outgoing ProtocolHandler::handleMidi(const std::string& type, const std::string& text, const std::string& idJson) {
    if (midi_ == nullptr) return {{errorMessage(idJson, "unavailable", "MIDI is not available in this host")}, {}};
    if (type == "midi.settings") return handleMidiSettings(text, idJson);
    if (type == "midi.learn") return handleMidiLearn(text, idJson);
    if (type == "midi.learn.cancel") {
        midi_->cancelLearn();
        return {{ack(idJson)}, {midi_->stateMessage()}};
    }
    if (type == "midi.state") return {{midi_->stateMessage()}, {}};
    return {{errorMessage(idJson, "unknown_type", "unknown message type '" + type + "'")}, {}};
}

ProtocolHandler::Outgoing ProtocolHandler::handleMidiSettings(const std::string& text, const std::string& idJson) {
    const json msg = json::parse(text);
    const auto settings = msg.find("settings");
    if (settings == msg.end() || !settings->is_object()) {
        return {{errorMessage(idJson, "bad_request", "midi.settings needs object 'settings'")}, {}};
    }
    auto parsed = parseMidiSettings(settings->dump());
    if (!parsed.settings) return {{errorMessage(idJson, "invalid_settings", "MIDI settings are invalid", parsed.errors)}, {}};
    if (!midi_->setSettings(std::move(*parsed.settings))) {
        return {{errorMessage(idJson, "io_error", "cannot save the MIDI settings")}, {}};
    }
    return {{ack(idJson)}, {midi_->stateMessage()}};
}

// The mapping to make, without its source: the next controller provides it.
ProtocolHandler::Outgoing ProtocolHandler::handleMidiLearn(const std::string& text, const std::string& idJson) {
    const json msg = json::parse(text);
    const auto mapping = msg.find("mapping");
    if (mapping == msg.end() || !mapping->is_object()) {
        return {{errorMessage(idJson, "bad_request", "midi.learn needs object 'mapping'")}, {}};
    }
    json withSource = *mapping;
    withSource["message"] = "cc";
    withSource["number"] = 0;
    withSource.erase("bank");
    auto parsed = parseMidiSettings(json{{"mappings", json::array({withSource})}}.dump());
    if (!parsed.settings) return {{errorMessage(idJson, "invalid_settings", "the mapping is invalid", parsed.errors)}, {}};
    const midi::Mapping& m = parsed.settings->mappings.front();
    if (m.action == midi::Action::Param || m.action == midi::Action::Bypass) {
        const NodeDescriptor* d = plane_.descriptorOf(m.node);
        if (d == nullptr) return {{errorMessage(idJson, "unknown_node", "no node '" + m.node + "'")}, {}};
        if (m.action == midi::Action::Param && !d->findParam(m.param)) {
            return {{errorMessage(idJson, "unknown_param", "node '" + m.node + "' has no parameter '" + m.param + "'")}, {}};
        }
    }
    midi_->learn(m);
    return {{ack(idJson)}, {midi_->stateMessage()}};
}

ProtocolHandler::Outgoing ProtocolHandler::loadRig(const std::string& name, const std::string& idJson) {
    const GraphDesc* graph = rigs_->find(name);
    if (graph == nullptr) return {{errorMessage(idJson, "not_found", "no rig named '" + name + "'")}, {}};
    const auto loaded = plane_.load(*graph);
    if (!loaded.ok) return {{errorMessage(idJson, "invalid_graph", "the rig does not compile", loaded.errors)}, {}};
    if (midi_ != nullptr) midi_->graphChanged();
    return {{ack(idJson, {{"generation", plane_.generation()}})}, {graphMessage()}};
}

ProtocolHandler::Outgoing ProtocolHandler::handleRig(const std::string& type, const std::string& text, const std::string& idJson) {
    if (rigs_ == nullptr) return {{errorMessage(idJson, "unavailable", "the rig library is not available in this host")}, {}};
    if (type == "rig.list") return {{rigsMessage(*rigs_)}, {}};
    const json msg = json::parse(text);
    const auto name = msg.find("name");
    if (name == msg.end() || !name->is_string()) return {{errorMessage(idJson, "bad_request", type + " needs string 'name'")}, {}};
    if (type == "rig.load") return loadRig(name->get<std::string>(), idJson);
    RigStore::Result result;
    if (type == "rig.save") {
        GraphDesc graph = plane_.graph(); // the current rig, live values included
        if (const auto given = msg.find("graph"); given != msg.end()) {
            auto parsed = parseGraphJson(given->dump());
            if (!parsed.graph) return {{errorMessage(idJson, "invalid_graph", "graph document is invalid", parsed.errors)}, {}};
            graph = std::move(*parsed.graph);
        }
        result = rigs_->save(name->get<std::string>(), std::move(graph));
    } else if (type == "rig.remove") {
        result = rigs_->remove(name->get<std::string>());
    } else {
        return {{errorMessage(idJson, "unknown_type", "unknown message type '" + type + "'")}, {}};
    }
    if (!result.ok) return {{errorMessage(idJson, result.code, result.message)}, {}};
    return {{ack(idJson)}, {rigsMessage(*rigs_)}};
}

} // namespace hep::control
