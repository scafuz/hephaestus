#include "hep/audio/device.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace hep::audio {
namespace {

using Severity = Diagnostic::Severity;

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string describe(const DeviceInfo& d) {
    std::ostringstream ss;
    ss << "'" << d.name << "' (" << d.inputChannels << " in / " << d.outputChannels << " out";
    if (!d.transport.empty()) ss << ", " << d.transport;
    ss << ")";
    return ss.str();
}

std::string formatRate(double sr) {
    std::ostringstream ss;
    ss << sr;
    return ss.str();
}

std::string supportedRates(const DeviceInfo& d) {
    std::string out;
    for (const auto& r : d.sampleRates) {
        out += (out.empty() ? "" : ", ") + formatRate(r.minimum);
        if (r.maximum > r.minimum + 0.5) out += "-" + formatRate(r.maximum);
    }
    return out.empty() ? "none reported" : out;
}

bool usable(const DeviceInfo& d, const StreamRequest& req) {
    const bool hasPorts = req.outputOnly ? d.outputChannels > 0 : d.isFullDuplex();
    return hasPorts && d.supportsSampleRate(req.sampleRate);
}

// Output-only: the system output (where the user is listening) wins.
long outputScore(const DeviceInfo& d) {
    long s = static_cast<long>(d.outputChannels);
    if (d.isAggregate()) s -= 100000;
    if (d.isDefaultOutput) s += 10000;
    return s;
}

// Higher is better.
long score(const DeviceInfo& d) {
    long s = static_cast<long>(d.inputChannels + d.outputChannels) * 10;
    if (d.isAggregate()) s -= 100000; // independent clocks: last resort only
    if (d.isDefaultInput) s += 2;
    if (d.isDefaultOutput) s += 1;
    return s;
}

std::vector<const DeviceInfo*> findByRequest(const std::vector<DeviceInfo>& devices, const std::string& wanted) {
    std::vector<const DeviceInfo*> exact;
    std::vector<const DeviceInfo*> partial;
    const std::string needle = lower(wanted);
    for (const auto& d : devices) {
        if (d.uid == wanted || lower(d.name) == needle) {
            exact.push_back(&d);
        } else if (lower(d.name).find(needle) != std::string::npos) {
            partial.push_back(&d);
        }
    }
    return exact.empty() ? partial : exact;
}

const DeviceInfo* chooseDevice(const std::vector<DeviceInfo>& devices, const StreamRequest& req, DeviceSelection& sel) {
    if (devices.empty()) {
        sel.errors.push_back({Severity::Error, "/device", "no audio devices found"});
        return nullptr;
    }
    if (!req.device.empty()) {
        const auto matches = findByRequest(devices, req.device);
        if (matches.empty()) {
            sel.errors.push_back({Severity::Error, "/device", "no device matches '" + req.device + "'"});
            return nullptr;
        }
        if (matches.size() > 1) {
            std::string names;
            for (const auto* d : matches) names += (names.empty() ? "" : ", ") + describe(*d) + " uid=" + d->uid;
            sel.errors.push_back({Severity::Error, "/device", "'" + req.device + "' is ambiguous: " + names});
            return nullptr;
        }
        return matches.front();
    }

    const auto rank = [&req](const DeviceInfo& d) { return req.outputOnly ? outputScore(d) : score(d); };
    const DeviceInfo* best = nullptr;
    for (const auto& d : devices) {
        if (usable(d, req) && (best == nullptr || rank(d) > rank(*best))) best = &d;
    }
    if (best == nullptr) {
        std::string names;
        for (const auto& d : devices) names += (names.empty() ? "" : ", ") + describe(d);
        sel.errors.push_back({Severity::Error, "/device",
                              std::string(req.outputOnly ? "no output device" : "no full-duplex device") +
                                  " supports " + formatRate(req.sampleRate) +
                                  " Hz. Connect the audio interface or pick one with --device. Found: " + names});
        return nullptr;
    }
    sel.notes.push_back({Severity::Warning, "/device", "selected " + describe(*best) + " automatically"});
    for (const auto& d : devices) {
        if (&d != best && usable(d, req) && rank(d) == rank(*best)) {
            sel.notes.push_back({Severity::Warning, "/device",
                                 "equivalent device " + describe(d) + " uid=" + d.uid +
                                     " also available: pass --device to choose explicitly"});
        }
    }
    return best;
}

std::uint32_t negotiateBuffer(const DeviceInfo& d, std::uint32_t wanted, DeviceSelection& sel) {
    std::uint32_t frames = wanted;
    if (d.minBufferFrames != 0 && frames < d.minBufferFrames) frames = d.minBufferFrames;
    if (d.maxBufferFrames != 0 && frames > d.maxBufferFrames) frames = d.maxBufferFrames;
    if (frames != wanted) {
        sel.notes.push_back({Severity::Warning, "/bufferFrames",
                             "buffer of " + std::to_string(wanted) + " frames not supported (range " +
                                 std::to_string(d.minBufferFrames) + "-" + std::to_string(d.maxBufferFrames) +
                                 "): using " + std::to_string(frames)});
    }
    return frames;
}

} // namespace

bool DeviceInfo::supportsSampleRate(double sr) const noexcept {
    return std::any_of(sampleRates.begin(), sampleRates.end(), [sr](const SampleRateRange& r) { return r.contains(sr); });
}

DeviceSelection selectDevice(const std::vector<DeviceInfo>& devices, const StreamRequest& request) {
    DeviceSelection sel;
    if (!(request.sampleRate > 0.0) || !std::isfinite(request.sampleRate) || request.bufferFrames == 0) {
        sel.errors.push_back({Severity::Error, "/", "sample rate and buffer size must be > 0"});
        return sel;
    }
    const DeviceInfo* d = chooseDevice(devices, request, sel);
    if (d == nullptr) {
        return sel;
    }
    if (request.outputOnly ? d->outputChannels == 0 : !d->isFullDuplex()) {
        sel.errors.push_back({Severity::Error, "/device",
                              describe(*d) + (request.outputOnly ? " has no outputs"
                                                                 : " is not full duplex: one device with both inputs and "
                                                                   "outputs is required (aggregate devices are not used "
                                                                   "by default)")});
    }
    if (!d->supportsSampleRate(request.sampleRate)) {
        sel.errors.push_back({Severity::Error, "/sampleRate",
                              describe(*d) + " does not support " + formatRate(request.sampleRate) +
                                  " Hz (supported: " + supportedRates(*d) + "). No resampling is applied."});
    }
    if (d->isAggregate()) {
        sel.notes.push_back({Severity::Warning, "/device",
                             describe(*d) + " is an aggregate/virtual device: clocks may drift; not valid for "
                                            "reference measurements"});
    }
    if (!sel.errors.empty()) {
        return sel;
    }
    StreamConfig cfg;
    cfg.device = *d;
    cfg.sampleRate = request.sampleRate;
    cfg.bufferFrames = negotiateBuffer(*d, request.bufferFrames, sel);
    cfg.inputChannels = request.outputOnly ? 0 : d->inputChannels;
    cfg.outputChannels = d->outputChannels;
    sel.config = std::move(cfg);
    return sel;
}

} // namespace hep::audio
