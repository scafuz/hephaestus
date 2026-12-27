// Protocol messages about the audio stream: hello, setup, device.select.

#include "hep/control/protocol.hpp"
#include "protocol_util.hpp"

#include <cmath>

namespace hep::control {
namespace {

using detail::ack;
using detail::diagnosticsJson;
using detail::dumpSafe;
using detail::errorMessage;
using detail::json;

constexpr std::size_t kMaxDeviceIdBytes = 512;

// Empty string when the message is a valid request, else what is wrong.
std::string parseRequest(const json& msg, AudioRequest& out) {
    const auto device = msg.find("device");
    if (device == msg.end() || !device->is_string() || device->get<std::string>().empty() ||
        device->get<std::string>().size() > kMaxDeviceIdBytes) {
        return "device.select needs a non-empty string 'device'";
    }
    out.device = device->get<std::string>();
    if (const auto input = msg.find("inputDevice"); input != msg.end() && !input->is_null()) {
        if (!input->is_string() || input->get<std::string>().size() > kMaxDeviceIdBytes) {
            return "'inputDevice' must be null (same device) or a device uid";
        }
        out.inputDevice = input->get<std::string>();
    }
    if (const auto rate = msg.find("sampleRate"); rate != msg.end() && !rate->is_null()) {
        if (!rate->is_number() || !std::isfinite(rate->get<double>()) || rate->get<double>() < 0.0 ||
            rate->get<double>() > kMaxRequestSampleRate) {
            return "'sampleRate' must be null (automatic) or a number of Hz";
        }
        out.sampleRate = rate->get<double>();
    }
    if (const auto frames = msg.find("bufferFrames"); frames != msg.end() && !frames->is_null()) {
        if (!frames->is_number_unsigned() || frames->get<std::uint64_t>() > kMaxRequestBufferFrames) {
            return "'bufferFrames' must be null (keep) or an integer up to " + std::to_string(kMaxRequestBufferFrames);
        }
        out.bufferFrames = static_cast<std::uint32_t>(frames->get<std::uint64_t>());
    }
    return {};
}

} // namespace

std::string ProtocolHandler::helloMessage() const {
    const ServerInfo info = host_.info();
    json hello{{"type", "hello"},
               {"protocol", kProtocolVersion},
               {"server", "hephaestus"},
               {"mode", info.mode},
               {"device", info.device},
               {"sampleRate", info.sampleRate},
               {"bufferFrames", info.bufferFrames}};
    if (!unitJson_.empty()) {
        const json unit = json::parse(unitJson_, nullptr, false);
        if (unit.is_object()) {
            for (const char* key : {"unit", "capabilities"}) {
                if (unit.contains(key)) hello[key] = unit[key];
            }
        }
    }
    return dumpSafe(hello);
}

std::string ProtocolHandler::setupMessage() const {
    return dumpSafe(json{{"type", "setup"}, {"setup", json::parse(host_.setupJson())}});
}

std::vector<std::string> ProtocolHandler::audioChanged() const { return {helloMessage(), setupMessage(), graphMessage()}; }

ProtocolHandler::Outgoing ProtocolHandler::handleDeviceSelect(const std::string& text, const std::string& idJson) {
    AudioRequest request;
    if (const std::string problem = parseRequest(json::parse(text), request); !problem.empty()) {
        return {{errorMessage(idJson, "bad_request", problem)}, {}};
    }
    const AudioSwitch result = host_.select(request);
    if (!result.ok) {
        std::vector<std::string> told;
        if (result.changed) told = audioChanged(); // the stream that runs now is not the one clients know
        return {{errorMessage(idJson, result.code, result.message, result.notes)}, told};
    }
    return {{ack(idJson, {{"notes", diagnosticsJson(result.notes)}})}, audioChanged()};
}

} // namespace hep::control
